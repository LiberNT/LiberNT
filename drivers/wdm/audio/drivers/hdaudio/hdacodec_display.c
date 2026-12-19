/*
 * PROJECT:     LiberNT HD Audio function driver
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Display codecs whose ports share a few converters: one endpoint per converter, bound to a connected port
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

/* Included by hdacodec.c.
 * The codec code sees one pin per converter. Its verbs go to the port bound to that pin, or are kept for the next one. */

#define DISPLAY_VERB(Verb) (((Verb) >> 8) & 0xfff)
#define DISPLAY_IS_GET(Verb) ((((Verb) >> 16) & 0xf) >= 0xa)
#define DISPLAY_IS_SET_AMP(Verb) ((((Verb) >> 16) & 0xf) == 0x3)

#define DISPLAY_GET_PARAMETER 0xf00
#define DISPLAY_GET_SELECT 0xf01
#define DISPLAY_SET_SELECT 0x701
#define DISPLAY_GET_CONNECTION 0xf02
#define DISPLAY_GET_POWER 0xf05
#define DISPLAY_SET_POWER 0x705
#define DISPLAY_GET_PIN_CONTROL 0xf07
#define DISPLAY_SET_PIN_CONTROL 0x707
#define DISPLAY_GET_UNSOLICITED 0xf08
#define DISPLAY_SET_UNSOLICITED 0x708
#define DISPLAY_GET_SENSE 0xf09
#define DISPLAY_GET_CONFIG 0xf1c

/* Intel: bit 0 makes every port and converter of the display codec visible */
#define DISPLAY_INTEL_GET_FEATURES 0xf81
#define DISPLAY_INTEL_SET_FEATURES 0x781
#define DISPLAY_INTEL_ALL_PORTS 0x01

#define DISPLAY_CONFIG_UNUSED 0x411111f0U
#define DISPLAY_CONFIG_ASSOCIATION_MASK 0x000000ffU

static uint32_t
hdacodec_raw(struct hdacodec *codec, unsigned node, unsigned verb, unsigned payload)
{
    return codec->host.Command(codec->host.Context,
        ((uint32_t)hda_get_codec_id(&codec->afg) << 28) | ((uint32_t)node << 20) | ((uint32_t)verb << 8) | payload);
}

static unsigned
hdacodec_nodes(struct hdacodec *codec, unsigned node, unsigned *first)
{
    uint32_t count = hdacodec_raw(codec, node, DISPLAY_GET_PARAMETER, HDA_PARAM_SUB_NODE_COUNT);

    *first = 0;
    if (count == HDA_INVALID)
        return 0;
    *first = HDA_PARAM_SUB_NODE_COUNT_START(count);
    return HDA_PARAM_SUB_NODE_COUNT_TOTAL(count);
}

/* The node that takes Intel's own verbs: a vendor function group or widget, or the unlisted node before the first widget */
static unsigned
hdacodec_intel_node(struct hdacodec *codec)
{
    unsigned afg = hda_get_node_id(&codec->afg), first, count, i;
    uint32_t value;

    count = hdacodec_nodes(codec, 0, &first);
    for (i = 0; i < count; i++)
    {
        if (first + i == afg)
            continue;
        value = hdacodec_raw(codec, first + i, DISPLAY_GET_PARAMETER, HDA_PARAM_FCT_GRP_TYPE);
        if (value != HDA_INVALID && HDA_PARAM_FCT_GRP_TYPE_NODE_TYPE(value) != HDA_PARAM_FCT_GRP_TYPE_NODE_TYPE_AUDIO)
            return first + i;
    }
    count = hdacodec_nodes(codec, afg, &first);
    for (i = 0; i < count; i++)
    {
        value = hdacodec_raw(codec, first + i, DISPLAY_GET_PARAMETER, HDA_PARAM_AUDIO_WIDGET_CAP);
        if (value != HDA_INVALID && HDA_PARAM_AUDIO_WIDGET_CAP_TYPE(value) == HDA_PARAM_AUDIO_WIDGET_CAP_TYPE_VENDOR_WIDGET)
            return first + i;
    }
    if (count != 0 && first > afg + 1 &&
        hdacodec_raw(codec, first - 1, DISPLAY_INTEL_GET_FEATURES, 0) != HDA_INVALID)
    {
        return first - 1;
    }
    return 0;
}

static void
hdacodec_display_power_up(struct hdacodec *codec)
{
    hdacodec_raw(codec, hda_get_node_id(&codec->afg), DISPLAY_SET_POWER, HDA_CMD_POWER_STATE_D0);
    DELAY(1000);
}

static void
hdacodec_display_enable_ports(struct hdacodec *codec)
{
    struct hdacodec_display *display = &codec->display;
    uint32_t features;

    if (display->vendornode == 0)
        return;
    features = hdacodec_raw(codec, display->vendornode, DISPLAY_INTEL_GET_FEATURES, 0);
    if (features == HDA_INVALID || (features & DISPLAY_INTEL_ALL_PORTS))
        return;
    hdacodec_raw(codec, display->vendornode, DISPLAY_INTEL_SET_FEATURES, (features & 0xff) | DISPLAY_INTEL_ALL_PORTS);
}

static int
hdacodec_display_port_index(const struct hdacodec_display *display, unsigned node)
{
    unsigned i;

    for (i = 0; i < display->portcount; i++)
    {
        if (display->ports[i] == node)
            return (int)i;
    }
    return -1;
}

/* The place of Converter in the connection list of Port, which is only readable while a monitor is connected */
static unsigned
hdacodec_display_selection(struct hdacodec *codec, unsigned port, unsigned slot)
{
    struct hdacodec_display *display = &codec->display;
    uint32_t entries = 0;
    unsigned i;

    for (i = 0; i < display->slotcount; i++)
    {
        if ((i & 3) == 0)
            entries = hdacodec_raw(codec, port, DISPLAY_GET_CONNECTION, i);
        if (((entries >> ((i & 3) * 8)) & 0xff) == display->slots[slot].converter)
            return i;
    }
    return slot;
}

static void
hdacodec_display_bind(struct hdacodec *codec, unsigned index, unsigned port)
{
    struct hdacodec_display_slot *slot = &codec->display.slots[index];

    KASSERT(slot->port == 0 && port != 0, ("slot already bound"));
    slot->port = (uint8_t)port;
    if (slot->set & HDACODEC_DISPLAY_POWER)
        hdacodec_raw(codec, port, DISPLAY_SET_POWER, slot->power);
    hdacodec_raw(codec, port, DISPLAY_SET_SELECT, hdacodec_display_selection(codec, port, index));
    if (slot->set & HDACODEC_DISPLAY_CONTROL)
        hdacodec_raw(codec, port, DISPLAY_SET_PIN_CONTROL, slot->control);
    if (slot->set & HDACODEC_DISPLAY_AMP)
    {
        hdacodec_raw(codec, port, 0x300 | (slot->amp[0] >> 8), slot->amp[0] & 0xff);
        if (slot->amp[1] != slot->amp[0])
            hdacodec_raw(codec, port, 0x300 | (slot->amp[1] >> 8), slot->amp[1] & 0xff);
    }
}

static int
hdacodec_display_connected(struct hdacodec *codec, unsigned port)
{
    uint32_t sense = hdacodec_raw(codec, port, DISPLAY_GET_SENSE, 0);

    return sense != HDA_INVALID && (sense & HDA_CMD_GET_PIN_SENSE_PRESENCE_DETECT) != 0;
}

static void
hdacodec_display_refresh(struct hdacodec *codec, unsigned index)
{
    struct hdaa_devinfo *devinfo = &codec->devinfo;
    struct hdaa_widget *w;

    if (devinfo->widget == NULL)
        return;
    w = hdaa_widget_get(devinfo, codec->display.slots[index].pin);
    if (w != NULL)
        hdaa_eld_handler(w);
}

static void
hdacodec_display_restart(struct hdacodec *codec, unsigned index)
{
    struct hdaa_devinfo *devinfo = &codec->devinfo;
    int i, j;

    for (i = 0; i < devinfo->num_chans; i++)
    {
        struct hdaa_chan *ch = &devinfo->chans[i];

        if (!(ch->flags & HDAA_CHN_RUNNING))
            continue;
        for (j = 0; ch->io[j] != -1; j++)
        {
            if (ch->io[j] == codec->display.slots[index].converter)
            {
                hdaa_audio_setup(ch);
                break;
            }
        }
    }
}

/* Frees the endpoints whose monitor went away, then gives every new monitor the first free endpoint */
static void
hdacodec_display_rescan(struct hdacodec *codec)
{
    struct hdacodec_display *display = &codec->display;
    unsigned connected = 0, bound = 0, i, port;

    for (i = 0; i < display->portcount; i++)
    {
        if (hdacodec_display_connected(codec, display->ports[i]))
            connected |= 1U << i;
    }
    for (i = 0; i < display->slotcount; i++)
    {
        struct hdacodec_display_slot *slot = &display->slots[i];

        if (slot->port == 0)
            continue;
        port = (unsigned)hdacodec_display_port_index(display, slot->port);
        if (connected & (1U << port))
        {
            bound |= 1U << port;
            hdacodec_display_refresh(codec, i);
            continue;
        }
        slot->port = 0;
        hdacodec_display_refresh(codec, i);
    }
    for (port = 0; port < display->portcount; port++)
    {
        if (!(connected & ~bound & (1U << port)))
            continue;
        for (i = 0; i < display->slotcount && display->slots[i].port != 0; i++)
            ;
        if (i == display->slotcount)
            break;
        hdacodec_display_bind(codec, i, display->ports[port]);
        hdacodec_display_refresh(codec, i);
        hdacodec_display_restart(codec, i);
    }
}

static void
hdacodec_display_poll(void *argument)
{
    struct hdaa_devinfo *devinfo = argument;
    struct hdacodec *codec = hdacodec_from_device(devinfo->dev);

    hdacodec_display_rescan(codec);
    callout_reset(&codec->display.poll, 2 * hz, hdacodec_display_poll, devinfo);
}

static void
hdacodec_display_listen(struct hdacodec *codec)
{
    struct hdacodec_display *display = &codec->display;
    unsigned i;

    if (display->tag < 0)
        return;
    for (i = 0; i < display->portcount; i++)
    {
        hdacodec_raw(codec, display->ports[i], DISPLAY_SET_UNSOLICITED,
            HDA_CMD_SET_UNSOLICITED_RESPONSE_ENABLE | (unsigned)display->tag);
    }
}

/* Finds out whether the codec's ports share its converters, before the codec code reads it */
static void
hdacodec_display_attach(struct hdacodec *codec, uint16_t vendor)
{
    struct hdacodec_display *display = &codec->display;
    unsigned first, count, node, converters = 0, i;
    uint32_t cap, list;

    display->tag = -1;
    if (vendor == INTEL_VENDORID)
    {
        display->vendornode = hdacodec_intel_node(codec);
        hdacodec_display_power_up(codec);
        hdacodec_display_enable_ports(codec);
    }

    count = hdacodec_nodes(codec, hda_get_node_id(&codec->afg), &first);
    for (node = first; node < first + count; node++)
    {
        cap = hdacodec_raw(codec, node, DISPLAY_GET_PARAMETER, HDA_PARAM_AUDIO_WIDGET_CAP);
        if (cap == HDA_INVALID)
            return;
        if (HDA_PARAM_AUDIO_WIDGET_CAP_TYPE(cap) == HDA_PARAM_AUDIO_WIDGET_CAP_TYPE_AUDIO_OUTPUT)
        {
            if (converters < nitems(display->slots))
                display->slots[converters++].converter = (uint8_t)node;
        }
        else if (HDA_PARAM_AUDIO_WIDGET_CAP_TYPE(cap) == HDA_PARAM_AUDIO_WIDGET_CAP_TYPE_PIN_COMPLEX)
        {
            cap = hdacodec_raw(codec, node, DISPLAY_GET_PARAMETER, HDA_PARAM_PIN_CAP);
            if (cap == HDA_INVALID || !(HDA_PARAM_PIN_CAP_HDMI(cap) || HDA_PARAM_PIN_CAP_DP(cap)) ||
                display->portcount == nitems(display->ports))
            {
                display->portcount = 0;
                return;
            }
            display->ports[display->portcount++] = (uint8_t)node;
        }
    }
    for (i = 0; i < display->portcount; i++)
    {
        list = hdacodec_raw(codec, display->ports[i], DISPLAY_GET_PARAMETER, HDA_PARAM_CONN_LIST_LENGTH);
        if (list == HDA_INVALID || HDA_PARAM_CONN_LIST_LENGTH_LIST_LENGTH(list) != converters)
            break;
    }
    if (converters < 2 || display->portcount < converters || i != display->portcount)
    {
        display->portcount = 0;
        return;
    }

    for (i = 0; i < converters; i++)
        display->slots[i].pin = display->ports[i];
    display->slotcount = converters;
    if (codec->host.UnsolAlloc != NULL)
        display->tag = codec->host.UnsolAlloc(codec->host.Context);
    hdacodec_display_listen(codec);
    hdacodec_display_rescan(codec);
}

static void
hdacodec_display_start(struct hdacodec *codec)
{
    if (codec->display.slotcount == 0)
        return;
    callout_init(&codec->display.poll, 1);
    if (codec->display.tag < 0)
        callout_reset(&codec->display.poll, 2 * hz, hdacodec_display_poll, &codec->devinfo);
}

static void
hdacodec_display_suspend(struct hdacodec *codec)
{
    if (codec->display.slotcount != 0)
        callout_drain(&codec->display.poll);
}

static void
hdacodec_display_resume(struct hdacodec *codec)
{
    unsigned i;

    if (codec->display.vendornode == 0 && codec->display.slotcount == 0)
        return;
    hdacodec_display_power_up(codec);
    hdacodec_display_enable_ports(codec);
    if (codec->display.slotcount == 0)
        return;
    for (i = 0; i < codec->display.slotcount; i++)
        codec->display.slots[i].port = 0;
    hdacodec_display_listen(codec);
    hdacodec_display_rescan(codec);
    hdacodec_display_start(codec);
}

static void
hdacodec_display_detach(struct hdacodec *codec)
{
    struct hdacodec_display *display = &codec->display;
    unsigned i;

    if (display->slotcount == 0)
        return;
    for (i = 0; i < display->portcount; i++)
        hdacodec_raw(codec, display->ports[i], DISPLAY_SET_UNSOLICITED, 0);
    if (display->tag >= 0 && codec->host.UnsolFree != NULL)
        codec->host.UnsolFree(codec->host.Context, display->tag);
    display->tag = -1;
}

/* Returns whether Verb was for a port; Response is its answer */
static int
hdacodec_display_command(struct hdacodec *codec, uint32_t verb, uint32_t *response)
{
    struct hdacodec_display *display = &codec->display;
    unsigned node = (verb >> 20) & 0xff, payload = verb & 0xff;
    struct hdacodec_display_slot *slot = NULL;
    int index;

    if (display->slotcount == 0)
        return 0;
    index = hdacodec_display_port_index(display, node);
    if (index < 0)
        return 0;
    if ((unsigned)index < display->slotcount)
        slot = &display->slots[index];

    *response = 0;
    if (DISPLAY_VERB(verb) == DISPLAY_GET_PARAMETER && payload != HDA_PARAM_CONN_LIST_LENGTH)
    {
        *response = codec->host.Command(codec->host.Context, verb);
        return 1;
    }
    if (DISPLAY_VERB(verb) == DISPLAY_GET_CONFIG)
    {
        if (slot == NULL)
        {
            *response = DISPLAY_CONFIG_UNUSED;
            return 1;
        }
        *response = codec->host.Command(codec->host.Context, verb);
        if (*response != HDA_INVALID)
            *response = (*response & ~DISPLAY_CONFIG_ASSOCIATION_MASK) | ((unsigned)(index + 1) << 4);
        return 1;
    }
    if (slot == NULL)
        return 1;

    switch (DISPLAY_VERB(verb))
    {
    case DISPLAY_GET_PARAMETER:
        *response = 1;
        return 1;
    case DISPLAY_GET_CONNECTION:
        *response = payload == 0 ? slot->converter : 0;
        return 1;
    case DISPLAY_GET_SELECT:
    case DISPLAY_SET_SELECT:
    case DISPLAY_GET_UNSOLICITED:
    case DISPLAY_SET_UNSOLICITED:
        return 1;
    case DISPLAY_SET_POWER:
        slot->power = (uint8_t)payload;
        slot->set |= HDACODEC_DISPLAY_POWER;
        break;
    case DISPLAY_SET_PIN_CONTROL:
        slot->control = (uint8_t)payload;
        slot->set |= HDACODEC_DISPLAY_CONTROL;
        break;
    default:
        if (DISPLAY_IS_SET_AMP(verb))
        {
            uint16_t amp = (uint16_t)verb;

            if ((amp & HDA_CMD_SET_AMP_GAIN_MUTE_LEFT) || !(slot->set & HDACODEC_DISPLAY_AMP))
                slot->amp[0] = amp;
            if ((amp & HDA_CMD_SET_AMP_GAIN_MUTE_RIGHT) || !(slot->set & HDACODEC_DISPLAY_AMP))
                slot->amp[1] = amp;
            slot->set |= HDACODEC_DISPLAY_AMP;
        }
        break;
    }
    if (slot->port != 0)
        *response = codec->host.Command(codec->host.Context, (verb & ~(0xffU << 20)) | ((uint32_t)slot->port << 20));
    else if (DISPLAY_VERB(verb) == DISPLAY_GET_POWER)
        *response = slot->power | ((uint32_t)slot->power << 4);
    else if (DISPLAY_VERB(verb) == DISPLAY_GET_PIN_CONTROL)
        *response = slot->control;
    return 1;
}
