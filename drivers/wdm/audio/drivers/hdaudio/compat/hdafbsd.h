/*
 * PROJECT:     LiberNT HD Audio function driver
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The FreeBSD kernel interfaces the vendored HD Audio codec code uses
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdarg.h>
#include <string.h>

#ifndef __cplusplus
#if !defined(__bool_true_false_are_defined) && (!defined(__STDC_VERSION__) || __STDC_VERSION__ < 202311L)
typedef _Bool bool;
#define true 1
#define false 0
#define __bool_true_false_are_defined 1
#endif
#endif

typedef unsigned int u_int;
typedef unsigned char u_char;
typedef unsigned short u_short;
typedef unsigned long u_long;
typedef void *kobj_t;
typedef int (*kobjop_t)(void);

#undef __unused
#undef __printflike
#undef __DECONST
#define __unused __attribute__((unused))
#define __inline inline
/* FreeBSD's printf knows %b, which the host printf checker does not */
#define __printflike(a, b)
#define __DECONST(type, var) ((type)(uintptr_t)(const void *)(var))
#define nitems(x) (sizeof(x) / sizeof((x)[0]))
#define howmany(x, y) (((x) + ((y) - 1)) / (y))
#define roundup(x, y) ((((x) + ((y) - 1)) / (y)) * (y))
#define roundup2(x, y) (((x) + ((y) - 1)) & (~((y) - 1)))
#define rounddown(x, y) (((x) / (y)) * (y))

#define EINVAL 22
#define ENXIO 6
#define EBUSY 16
#define ENOENT 2
#define ENOMEM 12
#define ENODEV 19

static inline u_int min(u_int a, u_int b) { return a < b ? a : b; }
static inline u_int max(u_int a, u_int b) { return a > b ? a : b; }
static inline int imin(int a, int b) { return a < b ? a : b; }
static inline int imax(int a, int b) { return a > b ? a : b; }
#define ffs hdafbsd_ffs
#define fls hdafbsd_fls
static inline int ffs(int mask)
{
    unsigned bits = (unsigned)mask;
    int bit = 0;

    while (bits != 0)
    {
        bit++;
        if (bits & 1)
            break;
        bits >>= 1;
    }
    return bit;
}
static inline int fls(int mask)
{
    unsigned bits = (unsigned)mask;
    int bit = 0;

    for (; bits != 0; bits >>= 1)
        bit++;
    return bit;
}

/* Logging, memory, time and strings, provided by hdacodec.c */
extern int bootverbose;
extern int snd_verbose;
extern int hz;
#define printf hdafbsd_printf
#define snprintf hdafbsd_snprintf
#undef strlcpy
#undef strlcat
#define strlcpy hdafbsd_strlcpy
#define strlcat hdafbsd_strlcat
#define strsep hdafbsd_strsep
#undef strcasecmp
#define strcasecmp hdafbsd_strcasecmp
#define strtol hdafbsd_strtol
int hdafbsd_printf(const char *format, ...);
int hdafbsd_snprintf(char *buffer, size_t size, const char *format, ...);
size_t hdafbsd_strlcpy(char *destination, const char *source, size_t size);
size_t hdafbsd_strlcat(char *destination, const char *source, size_t size);
char *hdafbsd_strsep(char **string, const char *delimiters);
int hdafbsd_strcasecmp(const char *a, const char *b);
long hdafbsd_strtol(const char *string, char **end, int base);
void DELAY(int microseconds);
void hdafbsd_panic(const char *message);

#define KASSERT(expression, message) do { if (!(expression)) hdafbsd_panic(#expression); } while (0)

struct malloc_type { const char *name; };
#define MALLOC_DEFINE(type, shortname, longname) struct malloc_type type[1] = { { shortname } }
#define MALLOC_DECLARE(type) extern struct malloc_type type[1]
#define M_NOWAIT 0x0001
#define M_WAITOK 0x0002
#define M_ZERO 0x0100
#define malloc(size, type, flags) hdafbsd_malloc((size), (type), (flags))
#define free(address, type) hdafbsd_free((address), (type))
#define realloc(address, size, type, flags) hdafbsd_realloc((address), (size), (type), (flags))
void *hdafbsd_malloc(size_t size, struct malloc_type *type, int flags);
void hdafbsd_free(void *address, struct malloc_type *type);
void *hdafbsd_realloc(void *address, size_t size, struct malloc_type *type, int flags);
#undef bzero
#define bzero(address, length) memset((address), 0, (length))

struct mtx { int unused; };
#define MA_OWNED 0x04
#define mtx_lock(m) ((void)(m))
#define mtx_unlock(m) ((void)(m))
#define mtx_assert(m, what) ((void)(m))

struct callout { void *owner; void (*function)(void *); void *argument; };
void callout_init(struct callout *callout, int mpsafe);
void callout_reset(struct callout *callout, int ticks, void (*function)(void *), void *argument);
int callout_stop(struct callout *callout);
int callout_drain(struct callout *callout);

/* Devices */
#define BUS_IVARS_PRIVATE 0
#define HDAFBSD_IVARS 16
struct device
{
    struct device *parent;
    void *softc;
    void *ivars;
    const char *name;
    int unit;
    uintptr_t ivarvalue[HDAFBSD_IVARS];
    void *host;
};
typedef struct device *device_t;
typedef struct { const char *name; void *function; } device_method_t, kobj_method_t;
typedef struct { const char *name; device_method_t *methods; size_t size; } driver_t;
#define DEVMETHOD(name, function) { #name, (void *)(function) }
#define DEVMETHOD_END { NULL, NULL }
#define KOBJMETHOD(name, function) { #name, (void *)(function) }
#define KOBJMETHOD_END { NULL, NULL }
#define DRIVER_MODULE(name, busname, driver, evh, arg) extern int hdafbsd_unused_##name
#define MODULE_DEPEND(module, mdepend, vmin, vpref, vmax) extern int hdafbsd_unused_depend_##module
#define MODULE_VERSION(module, version) extern int hdafbsd_unused_version_##module
#define CHANNEL_DECLARE(name) static struct { kobj_method_t *methods; } name##_class = { name##_methods }
#define MIXER_DECLARE(name) static struct { kobj_method_t *methods; } name##_class = { name##_methods }
#define BUS_PROBE_SPECIFIC 0
#define BUS_PROBE_DEFAULT (-20)
#define DEVICE_UNIT_ANY (-1)

static inline void *device_get_softc(device_t dev) { return dev->softc; }
static inline device_t device_get_parent(device_t dev) { return dev->parent; }
static inline void *device_get_ivars(device_t dev) { return dev->ivars; }
static inline void device_set_ivars(device_t dev, void *ivars) { dev->ivars = ivars; }
static inline int device_get_unit(device_t dev) { return dev->unit; }
static inline const char *device_get_name(device_t dev) { return dev->name; }
static inline const char *device_get_nameunit(device_t dev) { return dev->name; }
static inline const char *device_get_desc(device_t dev) { (void)dev; return ""; }
int device_printf(device_t dev, const char *format, ...) __printflike(2, 3);
void device_set_descf(device_t dev, const char *format, ...) __printflike(2, 3);
device_t device_add_child(device_t dev, const char *name, int unit);
int device_delete_children(device_t dev);
int device_probe(device_t dev);
int device_attach(device_t dev);
int device_detach(device_t dev);
int device_suspend(device_t dev);
int device_resume(device_t dev);
void bus_attach_children(device_t dev);
int bus_generic_detach(device_t dev);
void bus_topo_lock(void);
void bus_topo_unlock(void);
int bus_print_child_header(device_t dev, device_t child);
int bus_print_child_footer(device_t dev, device_t child);
void *bus_get_dma_tag(device_t dev);
struct sbuf;
int bus_child_location(device_t child, struct sbuf *sb);
void devctl_notify(const char *system, const char *subsystem, const char *type, const char *data);
int resource_int_value(const char *name, int unit, const char *resname, int *result);
int resource_string_value(const char *name, int unit, const char *resname, const char **result);
#define BUS_DMA_NOCACHE 0x0800
#define BUS_DMA_COHERENT 0x8000
#define bus_print_child(dev, child) bus_print_child_header(dev, child)

#define __BUS_ACCESSOR(varp, var, ivarp, ivar, type)                         \
    static __inline type varp##_get_##var(device_t dev)                       \
    {                                                                         \
        return (type)dev->ivarvalue[ivarp##_IVAR_##ivar - BUS_IVARS_PRIVATE];      \
    }                                                                         \
    static __inline void varp##_set_##var(device_t dev, type t)               \
    {                                                                         \
        dev->ivarvalue[ivarp##_IVAR_##ivar - BUS_IVARS_PRIVATE] = (uintptr_t)t;    \
    }

/* Event handlers */
#define EVENTHANDLER_DECLARE(name, type) typedef type hdafbsd_##name##_handler_t
#define EVENTHANDLER_INVOKE(name, ...) ((void)0)

/* Sysctl and string buffers: the codec is configured from code, never through them */
struct sysctl_oid { void *oid_arg1; intmax_t oid_arg2; };
struct sysctl_req { void *newptr; size_t newlen; };
struct sysctl_ctx_list { int unused; };
#define SYSCTL_HANDLER_ARGS struct sysctl_oid *oidp, void *arg1, intmax_t arg2, struct sysctl_req *req
#define OID_AUTO (-1)
#define CTLTYPE_INT 2
#define CTLTYPE_STRING 3
#define CTLFLAG_RD 0x80000000
#define CTLFLAG_WR 0x40000000
#define CTLFLAG_RW (CTLFLAG_RD | CTLFLAG_WR)
#define CTLFLAG_MPSAFE 0x00040000
#define SYSCTL_CHILDREN(oid) ((void)(oid), NULL)
#define SYSCTL_ADD_PROC(...) ((void)0)
#define SYSCTL_ADD_INT(...) ((void)0)
#define device_get_sysctl_ctx(dev) ((void)(dev), (struct sysctl_ctx_list *)NULL)
#define device_get_sysctl_tree(dev) ((void)(dev), (struct sysctl_oid *)NULL)
int sysctl_handle_int(struct sysctl_oid *oidp, void *arg1, intmax_t arg2, struct sysctl_req *req);
int sysctl_handle_string(struct sysctl_oid *oidp, void *arg1, intmax_t arg2, struct sysctl_req *req);
struct sbuf *sbuf_new_for_sysctl(struct sbuf *s, char *buf, int length, struct sysctl_req *req);
struct sbuf { char *buffer; size_t length; size_t size; };
int sbuf_printf(struct sbuf *s, const char *format, ...) __printflike(2, 3);
int sbuf_finish(struct sbuf *s);
void sbuf_delete(struct sbuf *s);

/* Character classes */
static inline int isspace(int c) { return c == ' ' || (c >= '\t' && c <= '\r'); }
static inline int isdigit(int c) { return c >= '0' && c <= '9'; }
static inline int isalpha(int c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
static inline int isupper(int c) { return c >= 'A' && c <= 'Z'; }
static inline int tolower(int c) { return isupper(c) ? c - 'A' + 'a' : c; }

/* Sound framework (OSS mixer devices, sample formats, channel maps) */
#define SOUND_MIXER_VOLUME 0
#define SOUND_MIXER_BASS 1
#define SOUND_MIXER_TREBLE 2
#define SOUND_MIXER_SYNTH 3
#define SOUND_MIXER_PCM 4
#define SOUND_MIXER_SPEAKER 5
#define SOUND_MIXER_LINE 6
#define SOUND_MIXER_MIC 7
#define SOUND_MIXER_CD 8
#define SOUND_MIXER_IMIX 9
#define SOUND_MIXER_ALTPCM 10
#define SOUND_MIXER_RECLEV 11
#define SOUND_MIXER_IGAIN 12
#define SOUND_MIXER_OGAIN 13
#define SOUND_MIXER_LINE1 14
#define SOUND_MIXER_LINE2 15
#define SOUND_MIXER_LINE3 16
#define SOUND_MIXER_DIGITAL1 17
#define SOUND_MIXER_DIGITAL2 18
#define SOUND_MIXER_DIGITAL3 19
#define SOUND_MIXER_PHONEIN 20
#define SOUND_MIXER_PHONEOUT 21
#define SOUND_MIXER_VIDEO 22
#define SOUND_MIXER_RADIO 23
#define SOUND_MIXER_MONITOR 24
#define SOUND_MIXER_NRDEVICES 25
#define SOUND_MIXER_NONE 31
#define SOUND_MASK_VOLUME (1 << SOUND_MIXER_VOLUME)
#define SOUND_MASK_PCM (1 << SOUND_MIXER_PCM)
#define SOUND_MASK_SPEAKER (1 << SOUND_MIXER_SPEAKER)
#define SOUND_MASK_LINE (1 << SOUND_MIXER_LINE)
#define SOUND_MASK_MIC (1 << SOUND_MIXER_MIC)
#define SOUND_MASK_CD (1 << SOUND_MIXER_CD)
#define SOUND_MASK_IMIX (1 << SOUND_MIXER_IMIX)
#define SOUND_MASK_RECLEV (1 << SOUND_MIXER_RECLEV)
#define SOUND_MASK_IGAIN (1 << SOUND_MIXER_IGAIN)
#define SOUND_MASK_OGAIN (1 << SOUND_MIXER_OGAIN)
#define SOUND_MASK_MONITOR (1 << SOUND_MIXER_MONITOR)
#define SOUND_DEVICE_NAMES { "vol", "bass", "treble", "synth", "pcm", "speaker", "line", "mic", "cd", "mix", \
                             "pcm2", "rec", "igain", "ogain", "line1", "line2", "line3", "dig1", "dig2", "dig3", \
                             "phin", "phout", "video", "radio", "monitor" }

#define AFMT_U8 0x00000008
#define AFMT_S16_LE 0x00000010
#define AFMT_AC3 0x00000400
#define AFMT_S32_LE 0x00001000
#define AFMT_S24_LE 0x00010000
#define AFMT_CHANNEL_SHIFT 20
#define AFMT_CHANNEL_MASK 0x01f00000
#define AFMT_EXTCHANNEL_SHIFT 25
#define AFMT_EXTCHANNEL_MASK 0x0e000000
#define AFMT_ENCODING(v) ((v) & ~(AFMT_CHANNEL_MASK | AFMT_EXTCHANNEL_MASK))
#define AFMT_CHANNEL(v) (((v) & AFMT_CHANNEL_MASK) >> AFMT_CHANNEL_SHIFT)
#define AFMT_EXTCHANNEL(v) (((v) & AFMT_EXTCHANNEL_MASK) >> AFMT_EXTCHANNEL_SHIFT)
#define SND_FORMAT(f, c, e) (AFMT_ENCODING(f) | (((c) << AFMT_CHANNEL_SHIFT) & AFMT_CHANNEL_MASK) | \
                             (((e) << AFMT_EXTCHANNEL_SHIFT) & AFMT_EXTCHANNEL_MASK))

/* Channel positions use the bits of the speaker positions a channel mask names */
#define SND_CHN_T_MASK_FL 0x00000001
#define SND_CHN_T_MASK_FR 0x00000002
#define SND_CHN_T_MASK_FC 0x00000004
#define SND_CHN_T_MASK_LF 0x00000008
#define SND_CHN_T_MASK_BL 0x00000010
#define SND_CHN_T_MASK_BR 0x00000020
#define SND_CHN_T_MASK_FLC 0x00000040
#define SND_CHN_T_MASK_FRC 0x00000080
#define SND_CHN_T_MASK_BC 0x00000100
#define SND_CHN_T_MASK_SL 0x00000200
#define SND_CHN_T_MASK_SR 0x00000400
#define SND_CHN_T_MAX 18
#define SND_CHN_T_NAMES { "front left", "front right", "front center", "low frequency", "back left", "back right", \
                          "front left center", "front right center", "back center", "side left", "side right", \
                          "top center", "top front left", "top front center", "top front right", "top back left", \
                          "top back center", "top back right" }

struct pcmchan_matrix { int id; int channels; int ext; uint32_t mask; };
#define HDAFBSD_MATRIX(c, e, m) { 0, (c), (e), (m) }
#define SND_CHN_MATRIX_MAP_1_0 HDAFBSD_MATRIX(1, 0, SND_CHN_T_MASK_FC)
#define SND_CHN_MATRIX_MAP_2_0 HDAFBSD_MATRIX(2, 0, 0x003)
#define SND_CHN_MATRIX_MAP_2_1 HDAFBSD_MATRIX(3, 1, 0x00b)
#define SND_CHN_MATRIX_MAP_3_0 HDAFBSD_MATRIX(3, 0, 0x103)
#define SND_CHN_MATRIX_MAP_3_1 HDAFBSD_MATRIX(4, 1, 0x10b)
#define SND_CHN_MATRIX_MAP_4_0 HDAFBSD_MATRIX(4, 0, 0x033)
#define SND_CHN_MATRIX_MAP_4_1 HDAFBSD_MATRIX(5, 1, 0x03b)
#define SND_CHN_MATRIX_MAP_5_0 HDAFBSD_MATRIX(5, 0, 0x037)
#define SND_CHN_MATRIX_MAP_5_1 HDAFBSD_MATRIX(6, 1, 0x03f)
#define SND_CHN_MATRIX_MAP_6_0 HDAFBSD_MATRIX(6, 0, 0x137)
#define SND_CHN_MATRIX_MAP_6_1 HDAFBSD_MATRIX(7, 1, 0x13f)
#define SND_CHN_MATRIX_MAP_7_0 HDAFBSD_MATRIX(7, 0, 0x637)
#define SND_CHN_MATRIX_MAP_7_1 HDAFBSD_MATRIX(8, 1, 0x63f)

struct pcmchan_caps { uint32_t minspeed, maxspeed; uint32_t *fmtlist; uint32_t caps; };
#define PCMDIR_PLAY 1
#define PCMDIR_REC (-1)
#define PCMTRIG_START 1
#define PCMTRIG_EMLDMAWR 2
#define PCMTRIG_EMLDMARD 3
#define PCMTRIG_STOP 0
#define PCMTRIG_ABORT (-1)
#define PCMTRIG_COMMON(x) ((x) == PCMTRIG_START || (x) == PCMTRIG_STOP || (x) == PCMTRIG_ABORT)
#define SD_F_MPSAFE 0x00000004
#define SD_F_SOFTPCMVOL 0x00000080
#define SND_STATUSLEN 128
#define PCM_SOFTC_SIZE 64

struct snd_dbuf { void *buffer; unsigned int maxsize, bufsize, blksz, blkcnt, align; uint64_t buf_addr; };
struct snddev_info { struct sysctl_ctx_list play_sysctl_ctx, rec_sysctl_ctx; struct sysctl_oid *play_sysctl_tree, *rec_sysctl_tree; uint32_t flags; };
struct pcm_channel;
struct snd_mixer { void *devinfo; uint32_t devs; uint32_t recdevs; uint32_t realdev[SOUND_MIXER_NRDEVICES]; uint32_t parentchild[SOUND_MIXER_NRDEVICES]; };
static inline void *mix_getdevinfo(struct snd_mixer *m) { return m->devinfo; }
static inline void mix_setdevs(struct snd_mixer *m, uint32_t v) { m->devs = v; }
static inline void mix_setrecdevs(struct snd_mixer *m, uint32_t v) { m->recdevs = v; }
static inline uint32_t mix_getrecdevs(struct snd_mixer *m) { return m->recdevs; }
static inline void mix_setrealdev(struct snd_mixer *m, uint32_t dev, uint32_t realdev) { m->realdev[dev] = realdev; }
static inline void mix_setparentchild(struct snd_mixer *m, uint32_t parent, uint32_t children) { m->parentchild[parent] = children; }
int mix_set(struct snd_mixer *m, u_int dev, u_int left, u_int right);
int mix_setrecsrc(struct snd_mixer *m, uint32_t src);
int mixer_init(device_t dev, void *cls, void *devinfo);
int mixer_reinit(device_t dev);
int mixer_set(struct snd_mixer *m, u_int dev, u_int left, u_int right);
int mixer_setrecsrc(struct snd_mixer *m, uint32_t src);

int pcm_register(device_t dev, char *str);
int pcm_unregister(device_t dev);
void pcm_init(device_t dev, void *devinfo);
int pcm_addchan(device_t dev, int dir, void *cls, void *devinfo);
uint32_t pcm_getflags(device_t dev);
void pcm_setflags(device_t dev, uint32_t val);
unsigned int pcm_getbuffersize(device_t dev, unsigned int minbufsz, unsigned int deflt, unsigned int maxbufsz);
int sndbuf_alloc(struct snd_dbuf *b, void *dmatag, int dmaflags, unsigned int size);
int sndbuf_resize(struct snd_dbuf *b, unsigned int blkcnt, unsigned int blksz);
void chn_intr(struct pcm_channel *c);
extern int snd_unit;
