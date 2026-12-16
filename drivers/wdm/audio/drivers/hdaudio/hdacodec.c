/*
 * PROJECT:     LiberNT HD Audio function driver
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Runs the FreeBSD HD Audio codec code on one audio function group
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hdafbsd.h>
#include "hdacodec.h"

#include <dev/sound/pci/hda/hdaa.c>
#include <dev/sound/pci/hda/hdaa_patches.c>
#include "hdacodec_level.c"

#define HDACODEC_DISPLAY_PORTS 16
#define HDACODEC_DISPLAY_SLOTS 8

#define HDACODEC_DISPLAY_POWER 0x1
#define HDACODEC_DISPLAY_CONTROL 0x2
#define HDACODEC_DISPLAY_AMP 0x4

#define HDACODEC_ALLOCATION_ALIGN 16
/* FIXME: Windows 11 starts the volume nodes of the one codec measured at -6 dB; other codecs are not checked */
#define HDACODEC_INITIAL_QUARTER_DB (-6 * 4)

int bootverbose;
int snd_verbose;
int hz = 1000;
int snd_unit = -1;

/* An endpoint of a display codec: the pin the codec code knows, its converter, and the port it plays on, 0 for none */
struct hdacodec_display_slot
{
    uint8_t pin;
    uint8_t converter;
    uint8_t port;
    uint8_t set;
    uint8_t power;
    uint8_t control;
    uint16_t amp[2];
};

struct hdacodec_display
{
    unsigned vendornode;
    unsigned portcount;
    uint8_t ports[HDACODEC_DISPLAY_PORTS];
    unsigned slotcount;
    struct hdacodec_display_slot slots[HDACODEC_DISPLAY_SLOTS];
    int tag;
    struct callout poll;
};

struct hdacodec
{
    struct device controller;
    struct device bus;
    struct device afg;
    struct hdaa_devinfo devinfo;
    struct mtx lock;
    HDACODEC_HOST host;
    unsigned endpointcount;
    struct hdacodec_endpoint
    {
        struct hdaa_pcm_devinfo *pdevinfo;
        int as;
        int render;
        int pinmute;
        int pinstale;
    } endpoints[32];
    struct snd_mixer *mixers;
    struct snd_dbuf *buffers;
    int *streamids;
    struct callout pinretry;
    struct hdacodec_display display;
};

static struct hdacodec *
hdacodec_from_device(device_t dev)
{
    while (dev->parent != NULL)
        dev = dev->parent;
    return dev->host;
}

/* Memory, strings and output for the FreeBSD code */

typedef union hdacodec_header
{
    size_t size;
    char align[HDACODEC_ALLOCATION_ALIGN];
} hdacodec_header;

void *
hdafbsd_malloc(size_t size, struct malloc_type *type, int flags)
{
    hdacodec_header *header;

    (void)type;
    if (size > (size_t)-1 - sizeof(*header))
        return NULL;
    header = HdaHostAllocate(sizeof(*header) + size);
    if (header == NULL)
        return NULL;
    header->size = size;
    if (flags & M_ZERO)
        memset(header + 1, 0, size);
    return header + 1;
}

void
hdafbsd_free(void *address, struct malloc_type *type)
{
    (void)type;
    if (address != NULL)
        HdaHostFree((hdacodec_header *)address - 1);
}

void *
hdafbsd_realloc(void *address, size_t size, struct malloc_type *type, int flags)
{
    void *replacement;
    size_t old;

    if (address == NULL)
        return hdafbsd_malloc(size, type, flags);
    old = ((hdacodec_header *)address - 1)->size;
    replacement = hdafbsd_malloc(size, type, flags & ~M_ZERO);
    if (replacement == NULL)
        return NULL;
    memcpy(replacement, address, old < size ? old : size);
    if ((flags & M_ZERO) && size > old)
        memset((char *)replacement + old, 0, size - old);
    hdafbsd_free(address, type);
    return replacement;
}

int
hdafbsd_printf(const char *format, ...)
{
    va_list arguments;
    int result;

    va_start(arguments, format);
    result = HdaHostVPrint(format, arguments);
    va_end(arguments);
    return result;
}

int
hdafbsd_snprintf(char *buffer, size_t size, const char *format, ...)
{
    va_list arguments;
    int result;

    va_start(arguments, format);
    result = HdaHostVFormat(buffer, size, format, arguments);
    va_end(arguments);
    return result;
}

int
device_printf(device_t dev, const char *format, ...)
{
    va_list arguments;
    int result;

    hdafbsd_printf("hdaudio %s: ", dev->name);
    va_start(arguments, format);
    result = HdaHostVPrint(format, arguments);
    va_end(arguments);
    return result;
}

void
device_set_descf(device_t dev, const char *format, ...)
{
    (void)dev;
    (void)format;
}

size_t
hdafbsd_strlcpy(char *destination, const char *source, size_t size)
{
    size_t length = strlen(source);

    if (size != 0)
    {
        size_t copy = length < size - 1 ? length : size - 1;
        memcpy(destination, source, copy);
        destination[copy] = '\0';
    }
    return length;
}

size_t
hdafbsd_strlcat(char *destination, const char *source, size_t size)
{
    size_t used = strnlen(destination, size);

    if (used == size)
        return size + strlen(source);
    return used + hdafbsd_strlcpy(destination + used, source, size - used);
}

char *
hdafbsd_strsep(char **string, const char *delimiters)
{
    char *start = *string;
    char *scan;

    if (start == NULL)
        return NULL;
    for (scan = start; *scan != '\0'; scan++)
    {
        if (strchr(delimiters, *scan) != NULL)
        {
            *scan = '\0';
            *string = scan + 1;
            return start;
        }
    }
    *string = NULL;
    return start;
}

int
hdafbsd_strcasecmp(const char *a, const char *b)
{
    while (*a != '\0' && tolower((unsigned char)*a) == tolower((unsigned char)*b))
    {
        a++;
        b++;
    }
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

long
hdafbsd_strtol(const char *string, char **end, int base)
{
    long value = 0;
    int negative = 0;
    int digit;

    while (isspace((unsigned char)*string))
        string++;
    if (*string == '-' || *string == '+')
        negative = (*string++ == '-');
    if ((base == 0 || base == 16) && string[0] == '0' && (string[1] == 'x' || string[1] == 'X'))
    {
        string += 2;
        base = 16;
    }
    else if (base == 0)
    {
        base = (string[0] == '0') ? 8 : 10;
    }
    for (;; string++)
    {
        if (isdigit((unsigned char)*string))
            digit = *string - '0';
        else if (isalpha((unsigned char)*string))
            digit = tolower((unsigned char)*string) - 'a' + 10;
        else
            break;
        if (digit >= base)
            break;
        value = value * base + digit;
    }
    if (end != NULL)
        *end = (char *)string;
    return negative ? -value : value;
}

void
DELAY(int microseconds)
{
    if (microseconds > 0)
        HdaHostStall((unsigned)microseconds);
}

void
hdafbsd_panic(const char *message)
{
    HdaHostPanic(message);
}

/* Devices and the frameworks the codec code reaches but LiberNT does not use */

device_t
device_add_child(device_t dev, const char *name, int unit)
{
    device_t child = hdafbsd_malloc(sizeof(*child), M_HDAA, M_ZERO | M_NOWAIT);

    (void)unit;
    if (child == NULL)
        return NULL;
    child->parent = dev;
    child->name = name;
    return child;
}

int
device_delete_children(device_t dev)
{
    struct hdaa_devinfo *devinfo = dev->softc;
    int i;

    for (i = 0; i < devinfo->num_devs; i++)
    {
        hdafbsd_free(devinfo->devs[i].dev, M_HDAA);
        devinfo->devs[i].dev = NULL;
    }
    return 0;
}

int device_probe(device_t dev) { (void)dev; return 0; }
int device_attach(device_t dev) { (void)dev; return 0; }
int device_detach(device_t dev) { (void)dev; return 0; }
int device_suspend(device_t dev) { (void)dev; return 0; }
int device_resume(device_t dev) { (void)dev; return 0; }
void bus_attach_children(device_t dev) { (void)dev; }
int bus_generic_detach(device_t dev) { return device_delete_children(dev); }
void bus_topo_lock(void) { }
void bus_topo_unlock(void) { }
int bus_print_child_header(device_t dev, device_t child) { (void)dev; (void)child; return 0; }
int bus_print_child_footer(device_t dev, device_t child) { (void)dev; (void)child; return 0; }
void *bus_get_dma_tag(device_t dev) { (void)dev; return NULL; }
int bus_child_location(device_t child, struct sbuf *sb) { (void)child; (void)sb; return 0; }
void devctl_notify(const char *system, const char *subsystem, const char *type, const char *data) { (void)system; (void)subsystem; (void)type; (void)data; }
int resource_int_value(const char *name, int unit, const char *resname, int *result) { (void)name; (void)unit; (void)resname; (void)result; return ENOENT; }
int resource_string_value(const char *name, int unit, const char *resname, const char **result) { (void)name; (void)unit; (void)resname; (void)result; return ENOENT; }
int sysctl_handle_int(struct sysctl_oid *oidp, void *arg1, intmax_t arg2, struct sysctl_req *req) { (void)oidp; (void)arg1; (void)arg2; (void)req; return EINVAL; }
int sysctl_handle_string(struct sysctl_oid *oidp, void *arg1, intmax_t arg2, struct sysctl_req *req) { (void)oidp; (void)arg1; (void)arg2; (void)req; return EINVAL; }
struct sbuf *sbuf_new_for_sysctl(struct sbuf *s, char *buf, int length, struct sysctl_req *req) { (void)s; (void)buf; (void)length; (void)req; return NULL; }
int sbuf_printf(struct sbuf *s, const char *format, ...) { (void)s; (void)format; return 0; }
int sbuf_finish(struct sbuf *s) { (void)s; return 0; }
void sbuf_delete(struct sbuf *s) { (void)s; }
int mix_setrecsrc(struct snd_mixer *m, uint32_t src) { (void)m; (void)src; return 0; }
int mixer_init(device_t dev, void *cls, void *devinfo) { (void)dev; (void)cls; (void)devinfo; return 0; }
int mixer_reinit(device_t dev) { (void)dev; return 0; }
int mixer_setrecsrc(struct snd_mixer *m, uint32_t src) { (void)m; (void)src; return 0; }
int pcm_register(device_t dev, char *str) { (void)dev; (void)str; return 0; }
int pcm_unregister(device_t dev) { (void)dev; return 0; }
void pcm_init(device_t dev, void *devinfo) { (void)dev; (void)devinfo; }
int pcm_addchan(device_t dev, int dir, void *cls, void *devinfo) { (void)dev; (void)dir; (void)cls; (void)devinfo; return 0; }
uint32_t pcm_getflags(device_t dev) { (void)dev; return 0; }
void pcm_setflags(device_t dev, uint32_t val) { (void)dev; (void)val; }
unsigned int pcm_getbuffersize(device_t dev, unsigned int minbufsz, unsigned int deflt, unsigned int maxbufsz) { (void)dev; (void)minbufsz; (void)maxbufsz; return deflt; }
int sndbuf_alloc(struct snd_dbuf *b, void *dmatag, int dmaflags, unsigned int size) { (void)b; (void)dmatag; (void)dmaflags; (void)size; return ENOMEM; }
int sndbuf_resize(struct snd_dbuf *b, unsigned int blkcnt, unsigned int blksz) { (void)b; (void)blkcnt; (void)blksz; return ENOMEM; }
void chn_intr(struct pcm_channel *c) { (void)c; }

int
mix_set(struct snd_mixer *m, u_int dev, u_int left, u_int right)
{
    return hdaa_audio_ctl_ossmixer_set(m, dev, left, right) < 0 ? EINVAL : 0;
}

int
mixer_set(struct snd_mixer *m, u_int dev, u_int left, u_int right)
{
    return mix_set(m, dev, left, right);
}

void
callout_init(struct callout *callout, int mpsafe)
{
    (void)mpsafe;
    memset(callout, 0, sizeof(*callout));
}

void
callout_reset(struct callout *callout, int ticks, void (*function)(void *), void *argument)
{
    struct hdaa_devinfo *devinfo = argument;
    struct hdacodec *codec = hdacodec_from_device(devinfo->dev);

    callout->function = function;
    callout->argument = argument;
    callout->owner = codec;
    if (codec->host.ScheduleCallout != NULL)
        codec->host.ScheduleCallout(codec->host.Context, callout, (unsigned)(ticks < 1 ? 1 : ticks) * 1000U / (unsigned)hz);
}

int
callout_stop(struct callout *callout)
{
    struct hdacodec *codec = callout->owner;

    if (codec != NULL && codec->host.CancelCallout != NULL)
        codec->host.CancelCallout(codec->host.Context, callout);
    callout->function = NULL;
    return 0;
}

int
callout_drain(struct callout *callout)
{
    return callout_stop(callout);
}

#include "hdacodec_display.c"

/* The controller methods */

struct mtx *
HDAC_GET_MTX(device_t dev, device_t child)
{
    (void)child;
    return &hdacodec_from_device(dev)->lock;
}

/* Clears the enable bit of the pins of muted endpoints, so that the codec code can write pin controls at any time */
static uint32_t
hdacodec_mask_pin_control(const struct hdacodec *codec, uint32_t verb)
{
    unsigned i, j;

    if (((verb >> 8) & 0xfffU) != HDA_CMD_VERB_SET_PIN_WIDGET_CTRL)
        return verb;
    for (i = 0; i < codec->endpointcount; i++)
    {
        const struct hdacodec_endpoint *entry = &codec->endpoints[i];

        if (!entry->pinmute)
            continue;
        for (j = 0; j < nitems(codec->devinfo.as[entry->as].pins); j++)
        {
            if (codec->devinfo.as[entry->as].pins[j] == (int)((verb >> 20) & 0xffU))
                return verb & ~(uint32_t)(HDA_CMD_SET_PIN_WIDGET_CTRL_OUT_ENABLE | HDA_CMD_SET_PIN_WIDGET_CTRL_IN_ENABLE);
        }
    }
    return verb;
}

uint32_t
HDAC_CODEC_COMMAND(device_t dev, device_t child, uint32_t verb)
{
    struct hdacodec *codec = hdacodec_from_device(dev);
    uint32_t response;

    (void)child;
    verb = (verb & 0x0fffffffU) | ((uint32_t)hda_get_codec_id(&codec->afg) << 28);
    verb = hdacodec_mask_pin_control(codec, verb);
    if (hdacodec_display_command(codec, verb, &response))
        return response;
    return codec->host.Command(codec->host.Context, verb);
}

int
HDAC_STREAM_ALLOC(device_t dev, device_t child, int dir, int format, int stripe, uint32_t **dmapos)
{
    struct hdacodec *codec = hdacodec_from_device(dev);
    struct hdaa_chan *ch = (struct hdaa_chan *)((char *)dmapos - offsetof(struct hdaa_chan, dmapos));
    ptrdiff_t index = ch - codec->devinfo.chans;

    (void)child;
    (void)dir;
    (void)format;
    (void)stripe;
    KASSERT(index >= 0 && index < codec->devinfo.num_chans, ("channel out of range"));
    *dmapos = NULL;
    return codec->streamids[index];
}

void HDAC_STREAM_FREE(device_t dev, device_t child, int dir, int stream) { (void)dev; (void)child; (void)dir; (void)stream; }
int HDAC_STREAM_START(device_t dev, device_t child, int dir, int stream, uint64_t buf, int blksz, int blkcnt) { (void)dev; (void)child; (void)dir; (void)stream; (void)buf; (void)blksz; (void)blkcnt; return 0; }
void HDAC_STREAM_STOP(device_t dev, device_t child, int dir, int stream) { (void)dev; (void)child; (void)dir; (void)stream; }
void HDAC_STREAM_RESET(device_t dev, device_t child, int dir, int stream) { (void)dev; (void)child; (void)dir; (void)stream; }
uint32_t HDAC_STREAM_GETPTR(device_t dev, device_t child, int dir, int stream) { (void)dev; (void)child; (void)dir; (void)stream; return 0; }

int
HDAC_UNSOL_ALLOC(device_t dev, device_t child, int wanted)
{
    struct hdacodec *codec = hdacodec_from_device(dev);

    (void)child;
    if (codec->display.slotcount != 0 && hdacodec_display_port_index(&codec->display, (unsigned)wanted) >= 0)
        return codec->display.tag;
    if (codec->host.UnsolAlloc == NULL)
        return -1;
    return codec->host.UnsolAlloc(codec->host.Context);
}

void
HDAC_UNSOL_FREE(device_t dev, device_t child, int tag)
{
    struct hdacodec *codec = hdacodec_from_device(dev);

    (void)child;
    if (codec->display.slotcount != 0 && tag == codec->display.tag)
        return;
    if (codec->host.UnsolFree != NULL)
        codec->host.UnsolFree(codec->host.Context, tag);
}

/* The LiberNT interface */

static void
hdacodec_add_endpoints(struct hdacodec *codec)
{
    struct hdaa_devinfo *devinfo = &codec->devinfo;
    int i;

    codec->endpointcount = 0;
    for (i = 0; i < devinfo->num_devs; i++)
    {
        struct hdaa_pcm_devinfo *pdevinfo = &devinfo->devs[i];

        if (pdevinfo->playas >= 0 && codec->endpointcount < nitems(codec->endpoints))
        {
            codec->endpoints[codec->endpointcount].pdevinfo = pdevinfo;
            codec->endpoints[codec->endpointcount].as = pdevinfo->playas;
            codec->endpoints[codec->endpointcount].render = 1;
            codec->endpointcount++;
        }
        if (pdevinfo->recas >= 0 && codec->endpointcount < nitems(codec->endpoints))
        {
            codec->endpoints[codec->endpointcount].pdevinfo = pdevinfo;
            codec->endpoints[codec->endpointcount].as = pdevinfo->recas;
            codec->endpoints[codec->endpointcount].render = 0;
            codec->endpointcount++;
        }
    }
}

/* The mixer device that carries an endpoint's level, or -1 when its path has no amplifier */
static int hdacodec_level_device(const struct hdacodec_endpoint *entry);

/* Calls Visit for each amplifier control that sets the endpoint's level */
static void
hdacodec_each_level_control(struct hdacodec *codec, const struct hdacodec_endpoint *entry, int dev,
    void (*visit)(struct hdacodec *, struct hdaa_audio_ctl *, void *), void *context)
{
    struct hdaa_audio_ctl *ctl;
    int i = 0;

    while ((ctl = hdaa_audio_ctl_each(&codec->devinfo, &i)) != NULL)
    {
        if (ctl->enable == 0 || ctl->widget == NULL || (ctl->ossmask & (1U << dev)) == 0)
            continue;
        if (ctl->widget->bindas != entry->as)
            continue;
        visit(codec, ctl, context);
    }
}

static void
hdacodec_visit_step(struct hdacodec *codec, struct hdaa_audio_ctl *ctl, void *context)
{
    int *step = context;

    (void)codec;
    if (*step == 0 || ctl->size + 1 < *step)
        *step = ctl->size + 1;
}

/* The codec code leaves every amplifier a mixer controls muted, also the ones that carry no level */
static void
hdacodec_unmute_stages(struct hdacodec *codec, unsigned index)
{
    struct hdacodec_endpoint *entry = &codec->endpoints[index];
    struct hdaa_pcm_devinfo *pdevinfo = entry->pdevinfo;
    static const int render[] = { SOUND_MIXER_VOLUME, SOUND_MIXER_PCM, SOUND_MIXER_OGAIN };
    static const int capture[] = { SOUND_MIXER_RECLEV, SOUND_MIXER_MIC, SOUND_MIXER_LINE };
    const int *devices = entry->render ? render : capture;
    size_t count = entry->render ? nitems(render) : nitems(capture);
    int dev = hdacodec_level_device(entry);
    size_t i;

    for (i = 0; i < count; i++)
    {
        int level;

        if (devices[i] == dev || !(pdevinfo->ossmask & (1U << devices[i])))
            continue;
        level = imax(imin(0, pdevinfo->maxamp[devices[i]]), pdevinfo->minamp[devices[i]]);
        hdacodec_dev_volume(pdevinfo, (unsigned)devices[i], HDAA_AMP_MUTE_NONE, level, level);
    }
}

static void
hdacodec_restore_initial(struct hdacodec *codec, unsigned index)
{
    struct hdacodec_endpoint *entry = &codec->endpoints[index];
    int dev = hdacodec_level_device(entry);
    int qdb[2], mute[2] = { 0, 0 };

    hdacodec_unmute_stages(codec, index);
    if (dev < 0)
        return;
    qdb[0] = qdb[1] = imax(imin(HDACODEC_INITIAL_QUARTER_DB, entry->pdevinfo->maxamp[dev]), entry->pdevinfo->minamp[dev]);
    HdaCodecSetQuarterDb(codec, index, qdb, mute);
}

int
HdaCodecAttach(const HDACODEC_HOST *Host, const HDACODEC_IDENTITY *Identity, HDACODEC **Codec)
{
    struct hdacodec *codec;
    struct hdaa_devinfo *devinfo;
    int i;

    *Codec = NULL;
    if (Host == NULL || Host->Command == NULL || Identity == NULL)
        return EINVAL;
    codec = hdafbsd_malloc(sizeof(*codec), M_HDAA, M_ZERO | M_NOWAIT);
    if (codec == NULL)
        return ENOMEM;

    codec->host = *Host;
    codec->controller.name = "hdac";
    codec->controller.host = codec;
    codec->bus.parent = &codec->controller;
    codec->bus.name = "hdacc";
    codec->afg.parent = &codec->bus;
    codec->afg.softc = &codec->devinfo;
    codec->afg.name = "hdaa";
    hda_set_codec_id(&codec->afg, Identity->CodecAddress);
    hda_set_node_id(&codec->afg, Identity->FunctionGroupNode);
    hda_set_vendor_id(&codec->afg, Identity->VendorId);
    hda_set_device_id(&codec->afg, Identity->DeviceId);
    hda_set_revision_id(&codec->afg, Identity->RevisionId);
    hda_set_stepping_id(&codec->afg, Identity->SteppingId);
    hda_set_subvendor_id(&codec->afg, (uint16_t)Identity->SubsystemId);
    hda_set_subdevice_id(&codec->afg, (uint16_t)(Identity->SubsystemId >> 16));
    hda_set_subsystem_id(&codec->afg, Identity->SubsystemId);
    hda_set_node_type(&codec->afg, HDA_PARAM_FCT_GRP_TYPE_NODE_TYPE_AUDIO);
    hda_set_stripes_mask(&codec->afg, Identity->StripesMask ? Identity->StripesMask : 1);

    callout_init(&codec->pinretry, 1);
    hdacodec_display_attach(codec, Identity->VendorId);
    hdaa_attach(&codec->afg);
    hdacodec_display_start(codec);
    devinfo = &codec->devinfo;

    codec->mixers = hdafbsd_malloc(sizeof(*codec->mixers) * (size_t)imax(devinfo->num_devs, 1), M_HDAA, M_ZERO | M_NOWAIT);
    codec->buffers = hdafbsd_malloc(sizeof(*codec->buffers) * (size_t)imax(devinfo->num_chans, 1), M_HDAA, M_ZERO | M_NOWAIT);
    codec->streamids = hdafbsd_malloc(sizeof(*codec->streamids) * (size_t)imax(devinfo->num_chans, 1), M_HDAA, M_ZERO | M_NOWAIT);
    if (codec->mixers == NULL || codec->buffers == NULL || codec->streamids == NULL)
    {
        HdaCodecDetach(codec);
        return ENOMEM;
    }

    for (i = 0; i < devinfo->num_chans; i++)
        devinfo->chans[i].b = &codec->buffers[i];
    for (i = 0; i < devinfo->num_devs; i++)
    {
        codec->mixers[i].devinfo = &devinfo->devs[i];
        hdaa_audio_ctl_ossmixer_init(&codec->mixers[i]);
    }

    hdacodec_add_endpoints(codec);
    for (i = 0; i < (int)codec->endpointcount; i++)
        hdacodec_restore_initial(codec, (unsigned)i);
    *Codec = codec;
    return 0;
}

void
HdaCodecDetach(HDACODEC *Codec)
{
    if (Codec == NULL)
        return;
    callout_drain(&Codec->pinretry);
    hdacodec_display_suspend(Codec);
    if (Codec->devinfo.dev != NULL)
        hdaa_detach(&Codec->afg);
    hdacodec_display_detach(Codec);
    hdafbsd_free(Codec->mixers, M_HDAA);
    hdafbsd_free(Codec->buffers, M_HDAA);
    hdafbsd_free(Codec->streamids, M_HDAA);
    hdafbsd_free(Codec, M_HDAA);
}

unsigned
HdaCodecEndpointCount(HDACODEC *Codec)
{
    return Codec->endpointcount;
}

static uint32_t
hdacodec_channel_mask(unsigned channels, int lowfrequency)
{
    switch (channels)
    {
    case 1: return SND_CHN_T_MASK_FC;
    case 2: return SND_CHN_T_MASK_FL | SND_CHN_T_MASK_FR;
    case 3: return lowfrequency ? 0x00b : 0x007;
    case 4: return lowfrequency ? 0x10b : 0x033;
    case 5: return lowfrequency ? 0x03b : 0x037;
    case 6: return lowfrequency ? 0x03f : 0x137;
    case 7: return lowfrequency ? 0x13f : 0x637;
    case 8: return 0x63f;
    default: return 0;
    }
}

/* The mixer device that carries an endpoint's level, or -1 when its path has no amplifier */
static int
hdacodec_level_device(const struct hdacodec_endpoint *entry)
{
    const struct hdaa_pcm_devinfo *pdevinfo = entry->pdevinfo;
    static const int render[] = { SOUND_MIXER_VOLUME, SOUND_MIXER_PCM };
    static const int capture[] = { SOUND_MIXER_RECLEV };
    const int *devices = entry->render ? render : capture;
    size_t count = entry->render ? nitems(render) : nitems(capture);
    size_t i;

    for (i = 0; i < count; i++)
    {
        int dev = devices[i];

        if ((pdevinfo->ossmask & (1U << dev)) && pdevinfo->maxamp[dev] > pdevinfo->minamp[dev])
            return dev;
    }
    return -1;
}

int
HdaCodecGetEndpoint(HDACODEC *Codec, unsigned Index, HDACODEC_ENDPOINT *Endpoint)
{
    struct hdaa_devinfo *devinfo = &Codec->devinfo;
    struct hdacodec_endpoint *entry;
    struct hdaa_audio_as *as;
    struct hdaa_chan *ch;
    int i, level, lowfrequency = 0;

    if (Index >= Codec->endpointcount)
        return EINVAL;
    entry = &Codec->endpoints[Index];
    as = &devinfo->as[entry->as];
    KASSERT(as->num_chans > 0, ("association without a channel"));
    ch = &devinfo->chans[as->chans[0]];

    memset(Endpoint, 0, sizeof(*Endpoint));
    Endpoint->Device = (unsigned)entry->pdevinfo->index;
    Endpoint->Render = entry->render;
    Endpoint->Digital = as->digital;
    for (i = 0; ch->fmtlist[i] != 0; i++)
    {
        unsigned channels = AFMT_CHANNEL(ch->fmtlist[i]);

        if (channels > Endpoint->MaxChannels || (channels == Endpoint->MaxChannels && AFMT_EXTCHANNEL(ch->fmtlist[i])))
        {
            Endpoint->MaxChannels = channels;
            lowfrequency = AFMT_EXTCHANNEL(ch->fmtlist[i]) != 0;
        }
        if (ch->fmtlist[i] & AFMT_S16_LE)
            Endpoint->Supports16Bit = 1;
    }
    Endpoint->ChannelMask = hdacodec_channel_mask(Endpoint->MaxChannels, lowfrequency);
    Endpoint->ContainerBits32ValidBits = ch->bit32 == 2 ? 20 : ch->bit32 == 3 ? 24 : ch->bit32 == 4 ? 32 : 0;
    for (i = 0; ch->pcmrates[i] != 0 && Endpoint->RateCount < HDACODEC_MAX_RATES; i++)
        Endpoint->Rates[Endpoint->RateCount++] = ch->pcmrates[i];
    for (i = 0; i < 16 && Endpoint->PinCount < HDACODEC_MAX_PINS; i++)
    {
        struct hdaa_widget *w;

        if (as->pins[i] <= 0)
            continue;
        w = hdaa_widget_get(devinfo, as->pins[i]);
        if (w == NULL)
            continue;
        Endpoint->Pins[Endpoint->PinCount].Node = (uint8_t)w->nid;
        Endpoint->Pins[Endpoint->PinCount].Config = w->wclass.pin.config;
        Endpoint->Pins[Endpoint->PinCount].Capabilities = w->wclass.pin.cap;
        Endpoint->PinCount++;
    }
    level = hdacodec_level_device(entry);
    if (level >= 0)
    {
        int step = 0;

        hdacodec_each_level_control(Codec, entry, level, hdacodec_visit_step, &step);
        Endpoint->MinimumQuarterDb = entry->pdevinfo->minamp[level];
        Endpoint->MaximumQuarterDb = entry->pdevinfo->maxamp[level];
        Endpoint->StepQuarterDb = step ? step : 1;
        for (i = 0; i < 2; i++)
        {
            Endpoint->InitialQuarterDb[i] = imax(imin(HDACODEC_INITIAL_QUARTER_DB, Endpoint->MaximumQuarterDb), Endpoint->MinimumQuarterDb);
            Endpoint->InitialMute[i] = 0;
        }
    }
    Endpoint->MutesPins = level < 0 && Endpoint->Digital == 0 && Endpoint->PinCount != 0;
    return 0;
}

static int hdacodec_restore_pins(struct hdacodec *codec, struct hdacodec_endpoint *entry);

int
HdaCodecStreamStart(HDACODEC *Codec, unsigned Index, unsigned StreamId, uint32_t Rate, unsigned ContainerBits, unsigned Channels, int LowFrequency)
{
    struct hdaa_devinfo *devinfo = &Codec->devinfo;
    struct hdacodec_endpoint *entry;
    struct hdaa_audio_as *as;
    struct hdaa_chan *ch;
    uint32_t format;
    int error;

    if (Index >= Codec->endpointcount || StreamId == 0 || StreamId > 15)
        return EINVAL;
    entry = &Codec->endpoints[Index];
    as = &devinfo->as[entry->as];
    ch = &devinfo->chans[as->chans[0]];
    if (ch->flags & HDAA_CHN_RUNNING)
        return EBUSY;
    error = hdacodec_restore_pins(Codec, entry);
    if (error != 0 && entry->pinmute)
        return error;

    if (ContainerBits == 16)
        format = AFMT_S16_LE;
    else if (ContainerBits == 32)
        format = AFMT_S32_LE;
    else
        return EINVAL;
    format = SND_FORMAT(format, Channels, LowFrequency ? 1 : 0);
    error = hdaa_channel_setformat(NULL, ch, format);
    if (error != 0)
        return error;
    if (hdaa_channel_setspeed(NULL, ch, Rate) != Rate)
        return EINVAL;

    ch->dir = entry->render ? PCMDIR_PLAY : PCMDIR_REC;
    Codec->streamids[as->chans[0]] = (int)StreamId;
    return hdaa_channel_trigger(NULL, ch, PCMTRIG_START);
}

void
HdaCodecStreamStop(HDACODEC *Codec, unsigned Index)
{
    struct hdaa_devinfo *devinfo = &Codec->devinfo;
    struct hdaa_audio_as *as;

    if (Index >= Codec->endpointcount)
        return;
    as = &devinfo->as[Codec->endpoints[Index].as];
    hdaa_channel_trigger(NULL, &devinfo->chans[as->chans[0]], PCMTRIG_STOP);
}

int
HdaCodecSetLevel(HDACODEC *Codec, unsigned Index, unsigned Left, unsigned Right)
{
    struct hdacodec_endpoint *entry;
    int dev;

    if (Index >= Codec->endpointcount || Left > 100 || Right > 100)
        return EINVAL;
    entry = &Codec->endpoints[Index];
    dev = hdacodec_level_device(entry);
    if (dev < 0)
        return ENOENT;
    return mix_set(&Codec->mixers[entry->pdevinfo->index], (u_int)dev, Left, Right);
}

int
HdaCodecSetQuarterDb(HDACODEC *Codec, unsigned Index, const int QuarterDb[2], const int Mute[2])
{
    struct hdacodec_endpoint *entry;
    struct hdaa_pcm_devinfo *pdevinfo;
    uint32_t mute = 0;
    int dev, side;

    if (Index >= Codec->endpointcount)
        return EINVAL;
    entry = &Codec->endpoints[Index];
    pdevinfo = entry->pdevinfo;
    dev = hdacodec_level_device(entry);
    if (dev < 0)
        return ENOENT;
    for (side = 0; side < 2; side++)
    {
        if (QuarterDb[side] < pdevinfo->minamp[dev] || QuarterDb[side] > pdevinfo->maxamp[dev])
            return EINVAL;
        if (Mute[side])
            mute |= side ? HDAA_AMP_MUTE_RIGHT : HDAA_AMP_MUTE_LEFT;
    }
    hdacodec_dev_volume(pdevinfo, (unsigned)dev, mute, QuarterDb[0], QuarterDb[1]);
    return 0;
}

/* Writes the pin controls of an endpoint again; every pin is written even when one fails */
static int
hdacodec_write_pin_controls(struct hdacodec *codec, const struct hdacodec_endpoint *entry)
{
    struct hdaa_devinfo *devinfo = &codec->devinfo;
    struct hdaa_audio_as *as = &devinfo->as[entry->as];
    int error = 0;
    size_t i;

    for (i = 0; i < nitems(as->pins); i++)
    {
        struct hdaa_widget *w;

        if (as->pins[i] <= 0)
            continue;
        w = hdaa_widget_get(devinfo, as->pins[i]);
        if (w == NULL)
            continue;
        if (hda_command(devinfo->dev, HDA_CMD_SET_PIN_WIDGET_CTRL(0, w->nid, w->wclass.pin.ctrl)) == HDA_INVALID)
            error = ENXIO;
    }
    return error;
}

/* Brings the pins of an endpoint back to its mute after a write that also failed to be undone */
static int
hdacodec_restore_pins(struct hdacodec *codec, struct hdacodec_endpoint *entry)
{
    int error;

    if (!entry->pinstale)
        return 0;
    error = hdacodec_write_pin_controls(codec, entry);
    if (error == 0)
        entry->pinstale = 0;
    return error;
}

static void
hdacodec_retry_pins(void *argument)
{
    struct hdaa_devinfo *devinfo = argument;
    struct hdacodec *codec = hdacodec_from_device(devinfo->dev);
    int error = 0;
    unsigned i;

    for (i = 0; i < codec->endpointcount; i++)
    {
        if (hdacodec_restore_pins(codec, &codec->endpoints[i]) != 0)
            error = ENXIO;
    }
    if (error != 0)
        callout_reset(&codec->pinretry, hz, hdacodec_retry_pins, devinfo);
}

int
HdaCodecSetPinMute(HDACODEC *Codec, unsigned Index, int Mute)
{
    struct hdacodec_endpoint *entry;
    HDACODEC_ENDPOINT endpoint;
    int error, old;

    error = HdaCodecGetEndpoint(Codec, Index, &endpoint);
    if (error != 0)
        return error;
    if (!endpoint.MutesPins)
        return ENOENT;
    entry = &Codec->endpoints[Index];
    old = entry->pinmute;
    entry->pinmute = Mute != 0;
    error = hdacodec_write_pin_controls(Codec, entry);
    if (error == 0)
    {
        entry->pinstale = 0;
        return 0;
    }
    entry->pinmute = old;
    entry->pinstale = 1;
    if (hdacodec_restore_pins(Codec, entry) != 0)
        callout_reset(&Codec->pinretry, hz, hdacodec_retry_pins, &Codec->devinfo);
    return error;
}

int
HdaCodecRestorePins(HDACODEC *Codec, unsigned Index)
{
    if (Index >= Codec->endpointcount)
        return EINVAL;
    return hdacodec_restore_pins(Codec, &Codec->endpoints[Index]);
}

int
HdaCodecPinPresent(HDACODEC *Codec, uint8_t Node)
{
    struct hdaa_widget *w = hdaa_widget_get(&Codec->devinfo, Node);
    uint32_t sense;

    if (w == NULL || w->type != HDA_PARAM_AUDIO_WIDGET_CAP_TYPE_PIN_COMPLEX)
        return -1;
    if (!HDA_PARAM_PIN_CAP_PRESENCE_DETECT_CAP(w->wclass.pin.cap) ||
        HDA_CONFIG_DEFAULTCONF_MISC(w->wclass.pin.config) & 1)
        return -1;
    sense = hda_command(&Codec->afg, HDA_CMD_GET_PIN_SENSE(0, Node));
    if (sense == HDA_INVALID)
        return -1;
    return (sense & HDA_CMD_GET_PIN_SENSE_PRESENCE_DETECT) ? 1 : 0;
}

void
HdaCodecUnsolicited(HDACODEC *Codec, uint32_t Response)
{
    if (Codec->display.slotcount != 0 && (int)(Response >> 26) == Codec->display.tag)
        hdacodec_display_rescan(Codec);
    else
        hdaa_unsol_intr(&Codec->afg, Response);
}

void
HdaCodecRunCallout(HDACODEC *Codec, struct callout *Callout)
{
    void (*function)(void *) = Callout->function;

    (void)Codec;
    if (function != NULL)
        function(Callout->argument);
}

void
HdaCodecSuspend(HDACODEC *Codec)
{
    callout_drain(&Codec->pinretry);
    hdacodec_display_suspend(Codec);
    hdaa_suspend(&Codec->afg);
}

void
HdaCodecResume(HDACODEC *Codec)
{
    unsigned i;

    hdacodec_display_resume(Codec);
    hdaa_resume(&Codec->afg);
    for (i = 0; i < Codec->endpointcount; i++)
        hdacodec_unmute_stages(Codec, i);
    hdacodec_retry_pins(&Codec->devinfo);
}
