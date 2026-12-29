/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     KS volume nodes and IAudioEndpointVolume ranges, channels, defaults and taper
 * COPYRIGHT:   Copyright 2026 Ostap Brehin <osbre@protonmail.com>
 */
#define COBJMACROS
#include <apitest.h>
#include <math.h>
#include <mmdeviceapi.h>
#include <endpointvolume.h>
#include <ks.h>
#include <ksmedia.h>
#include <setupapi.h>
#include <cfgmgr32.h>

static const GUID TopologyCategory = { STATIC_KSCATEGORY_TOPOLOGY };
static const GUID TopologySet = { STATIC_KSPROPSETID_Topology };
static const GUID AudioSet = { STATIC_KSPROPSETID_Audio };
static const GUID VolumeNode = { STATIC_KSNODETYPE_VOLUME };
static const GUID MuteNode = { STATIC_KSNODETYPE_MUTE };

#define DB(x) ((LONG)((x) * 65536))

struct volume_node
{
    HANDLE filter;
    ULONG node;
    WCHAR name[32];
    ULONG channels;
    LONG minimum, maximum, step;
};

static struct volume_node nodes[8];
static ULONG node_count;

static BOOL ks_property(HANDLE filter, void *in, ULONG insize, void *out, ULONG outsize, ULONG *returned)
{
    OVERLAPPED ov = { 0 };
    ULONG dummy;
    BOOL ret;

    if (!returned) returned = &dummy;
    *returned = 0;
    ov.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    ret = DeviceIoControl(filter, IOCTL_KS_PROPERTY, in, insize, out, outsize, returned, &ov);
    if (!ret && GetLastError() == ERROR_IO_PENDING) ret = GetOverlappedResult(filter, &ov, returned, TRUE);
    CloseHandle(ov.hEvent);
    return ret;
}

static BOOL node_level(const struct volume_node *n, ULONG flags, LONG channel, LONG *level)
{
    KSNODEPROPERTY_AUDIO_CHANNEL prop;

    ZeroMemory(&prop, sizeof(prop));
    prop.NodeProperty.Property.Set = AudioSet;
    prop.NodeProperty.Property.Id = KSPROPERTY_AUDIO_VOLUMELEVEL;
    prop.NodeProperty.Property.Flags = flags | KSPROPERTY_TYPE_TOPOLOGY;
    prop.NodeProperty.NodeId = n->node;
    prop.Channel = channel;
    return ks_property(n->filter, &prop, sizeof(prop), level, sizeof(*level), NULL);
}

static LONG get_level(const struct volume_node *n, LONG channel)
{
    LONG level = 0x7fffffff;
    BOOL ret = node_level(n, KSPROPERTY_TYPE_GET, channel, &level);

    ok(ret, "%ls node %lu channel %ld: get %lu\n", n->name, n->node, channel, GetLastError());
    return level;
}

static void set_level(const struct volume_node *n, LONG channel, LONG level)
{
    BOOL ret = node_level(n, KSPROPERTY_TYPE_SET, channel, &level);

    ok(ret, "%ls node %lu channel %ld: set %#lx %lu\n", n->name, n->node, channel, level, GetLastError());
}

static void find_nodes(void)
{
    SP_DEVICE_INTERFACE_DETAIL_DATA_W *detail;
    SP_DEVICE_INTERFACE_DATA iface;
    BYTE buffer[2048], items[1024];
    HDEVINFO set;
    DWORD i;

    set = SetupDiGetClassDevsW(&TopologyCategory, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    ok(set != INVALID_HANDLE_VALUE, "SetupDiGetClassDevs %lu\n", GetLastError());
    if (set == INVALID_HANDLE_VALUE) return;
    detail = (SP_DEVICE_INTERFACE_DETAIL_DATA_W *)buffer;
    for (i = 0; node_count < ARRAY_SIZE(nodes); i++)
    {
        KSPROPERTY prop = { 0 };
        const WCHAR *tail;
        HANDLE filter;
        ULONG returned, count, j;
        BOOL used = FALSE;

        iface.cbSize = sizeof(iface);
        if (!SetupDiEnumDeviceInterfaces(set, NULL, &TopologyCategory, i, &iface)) break;
        detail->cbSize = sizeof(*detail);
        if (!SetupDiGetDeviceInterfaceDetailW(set, &iface, detail, sizeof(buffer), NULL, NULL)) continue;
        if (_wcsnicmp(detail->DevicePath, L"\\\\?\\hdaudio#", 12)) continue;
        filter = CreateFileW(detail->DevicePath, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
        ok(filter != INVALID_HANDLE_VALUE, "open %ls: %lu\n", detail->DevicePath, GetLastError());
        if (filter == INVALID_HANDLE_VALUE) continue;
        prop.Set = TopologySet;
        prop.Id = KSPROPERTY_TOPOLOGY_NODES;
        prop.Flags = KSPROPERTY_TYPE_GET;
        if (ks_property(filter, &prop, sizeof(prop), items, sizeof(items), &returned) && returned >= sizeof(KSMULTIPLE_ITEM))
        {
            count = ((KSMULTIPLE_ITEM *)items)->Count;
            for (j = 0; j < count && node_count < ARRAY_SIZE(nodes); j++)
            {
                if (!IsEqualGUID((GUID *)(items + sizeof(KSMULTIPLE_ITEM)) + j, &VolumeNode)) continue;
                nodes[node_count].filter = filter;
                nodes[node_count].node = j;
                tail = wcsrchr(detail->DevicePath, '\\');
                lstrcpynW(nodes[node_count].name, tail ? tail + 1 : detail->DevicePath, ARRAY_SIZE(nodes[node_count].name));
                node_count++;
                used = TRUE;
            }
        }
        if (!used) CloseHandle(filter);
    }
    SetupDiDestroyDeviceInfoList(set);
}

static void test_ks_volume_nodes(void)
{
    LONG saved[ARRAY_SIZE(nodes)][2], level;
    ULONG i, j;

    if (!node_count)
    {
        skip("No HD Audio volume node\n");
        return;
    }
    for (i = 0; i < node_count; i++)
    {
        struct volume_node *n = &nodes[i];
        BYTE buffer[1024];
        KSPROPERTY_DESCRIPTION *desc = (KSPROPERTY_DESCRIPTION *)buffer;
        KSPROPERTY_MEMBERSHEADER *members = (KSPROPERTY_MEMBERSHEADER *)(desc + 1);
        KSPROPERTY_STEPPING_LONG *range = (KSPROPERTY_STEPPING_LONG *)(members + 1);
        KSNODEPROPERTY_AUDIO_CHANNEL prop;
        ULONG returned;
        BOOL ret;

        ZeroMemory(&prop, sizeof(prop));
        prop.NodeProperty.Property.Set = AudioSet;
        prop.NodeProperty.Property.Id = KSPROPERTY_AUDIO_VOLUMELEVEL;
        prop.NodeProperty.Property.Flags = KSPROPERTY_TYPE_BASICSUPPORT | KSPROPERTY_TYPE_TOPOLOGY;
        prop.NodeProperty.NodeId = n->node;
        ret = ks_property(n->filter, &prop, sizeof(prop), buffer, sizeof(buffer), &returned);
        ok(ret, "%ls: basic support %lu\n", n->name, GetLastError());
        if (!ret) continue;
        ok(returned >= sizeof(*desc) + sizeof(*members) + 2 * sizeof(*range), "%ls: returned %lu\n", n->name, returned);
        if (returned < sizeof(*desc) + sizeof(*members) + 2 * sizeof(*range)) continue;
        n->channels = members->MembersCount;
        n->minimum = range[0].Bounds.SignedMinimum;
        n->maximum = range[0].Bounds.SignedMaximum;
        n->step = range[0].SteppingDelta;
        ok(returned == sizeof(*desc) + sizeof(*members) + n->channels * sizeof(*range),
           "%ls: returned %lu for %lu channels\n", n->name, returned, n->channels);
        ok(desc->AccessFlags == (KSPROPERTY_TYPE_BASICSUPPORT | KSPROPERTY_TYPE_GET | KSPROPERTY_TYPE_SET),
           "%ls: access %#lx\n", n->name, desc->AccessFlags);
        ok(desc->DescriptionSize == returned, "%ls: description size %lu\n", n->name, desc->DescriptionSize);
        ok(desc->MembersListCount == 1, "%ls: members lists %lu\n", n->name, desc->MembersListCount);
        ok(members->MembersFlags == KSPROPERTY_MEMBER_STEPPEDRANGES && members->MembersSize == sizeof(*range) &&
           members->Flags == KSPROPERTY_MEMBER_FLAG_BASICSUPPORT_MULTICHANNEL,
           "%ls: members flags %#lx size %lu count %lu flags %#lx\n", n->name, members->MembersFlags,
           members->MembersSize, members->MembersCount, members->Flags);
        for (j = 0; j < n->channels && returned >= sizeof(*desc) + sizeof(*members) + (j + 1) * sizeof(*range); j++)
        {
            trace("%ls channel %lu: step %#lx range %#lx..%#lx\n", n->name, j, range[j].SteppingDelta,
                  range[j].Bounds.SignedMinimum, range[j].Bounds.SignedMaximum);
            ok(range[j].SteppingDelta > 0 && range[j].Bounds.SignedMinimum < range[j].Bounds.SignedMaximum,
               "%ls channel %lu: step %#lx range %#lx..%#lx\n", n->name, j, range[j].SteppingDelta,
               range[j].Bounds.SignedMinimum, range[j].Bounds.SignedMaximum);
            if (range[j].Bounds.SignedMinimum == DB(-74) && range[j].Bounds.SignedMaximum == 0)
                ok(range[j].SteppingDelta == DB(1), "%ls channel %lu: step %#lx\n", n->name, j, range[j].SteppingDelta);
        }

        saved[i][0] = get_level(n, 0);
        saved[i][1] = get_level(n, 1);
        ok(saved[i][0] == DB(-6) && saved[i][1] == DB(-6), "%ls: default levels %#lx %#lx\n", n->name, saved[i][0], saved[i][1]);
        level = 0;
        for (j = 2; j < n->channels; j++)
            get_level(n, j);
        ok(!node_level(n, KSPROPERTY_TYPE_GET, n->channels, &level), "%ls: channel %lu readable\n", n->name,
           n->channels);
    }

    set_level(&nodes[0], 1, DB(-20));
    ok(get_level(&nodes[0], 1) == DB(-20), "%ls: channel 1 not set\n", nodes[0].name);
    ok(get_level(&nodes[0], 0) == saved[0][0], "%ls: channel 0 changed with channel 1\n", nodes[0].name);
    for (i = 1; i < node_count; i++)
        ok(get_level(&nodes[i], 0) == saved[i][0] && get_level(&nodes[i], 1) == saved[i][1],
           "%ls changed with %ls\n", nodes[i].name, nodes[0].name);
    set_level(&nodes[0], 0, -1358271);
    level = get_level(&nodes[0], 0);
    ok(level == -1358271, "%ls: off-step level read back %#lx\n", nodes[0].name, level);
    level = DB(-100);
    SetLastError(0xdeadbeef);
    ok(!node_level(&nodes[0], KSPROPERTY_TYPE_SET, 0, &level) && GetLastError() == ERROR_INVALID_PARAMETER,
       "%ls: -100 dB set error %lu\n", nodes[0].name, GetLastError());
    level = DB(5);
    SetLastError(0xdeadbeef);
    ok(!node_level(&nodes[0], KSPROPERTY_TYPE_SET, 0, &level) && GetLastError() == ERROR_INVALID_PARAMETER,
       "%ls: +5 dB set error %lu\n", nodes[0].name, GetLastError());
    level = get_level(&nodes[0], 0);
    ok(level == -1358271, "%ls: level after rejected sets %#lx\n", nodes[0].name, level);

    for (i = 0; i < node_count; i++)
    {
        set_level(&nodes[i], 0, saved[i][0]);
        set_level(&nodes[i], 1, saved[i][1]);
    }
}

static const struct volume_node *direction_node(EDataFlow flow)
{
    ULONG i;

    for (i = 0; i < node_count; i++)
        if (!_wcsicmp(nodes[i].name, flow == eRender ? L"elineouttopo" : L"elineintopo")) return &nodes[i];
    return NULL;
}

static BOOL close_to(float value, float expected, float tolerance)
{
    return fabsf(value - expected) <= tolerance;
}

/* An amplifier of QEMU's codec, and the volume that the system applies itself when there is none */
static const struct expected_volume
{
    DWORD support;
    float mindb, inc, default_db, default_scalar;
    UINT default_step;
    struct { float scalar, db; } taper[8];
    struct { float db, scalar; } inverse[4];
    float channel1_db, step_down_db;
} hardware_volume =
{
    ENDPOINT_HARDWARE_SUPPORT_VOLUME | ENDPOINT_HARDWARE_SUPPORT_MUTE, -74.0f, 1.0f, -6.0f, 0.6713f, 34,
    {
        { 0.0f, -74.0f }, { 0.01f, -61.3990f }, { 0.1f, -33.9833f }, { 0.25f, -20.7256f }, { 0.5f, -10.4197f },
        { 0.75f, -4.3340f }, { 0.99f, -0.1516f }, { 1.0f, 0.0f }
    },
    { { -73.0f, 0.0005f }, { -24.0f, 0.2000f }, { -6.0f, 0.6713f }, { -1.0f, 0.9358f } },
    -20.1197f, -0.3047f
},
software_volume =
{
    ENDPOINT_HARDWARE_SUPPORT_MUTE, -96.0f, 1.5f, 0.0f, 1.0f, 50,
    {
        { 0.0f, -96.0f }, { 0.01f, -67.4974f }, { 0.1f, -34.7547f }, { 0.25f, -20.9899f }, { 0.5f, -10.5086f },
        { 0.75f, -4.3637f }, { 0.99f, -0.1525f }, { 1.0f, 0.0f }
    },
    { { -73.0f, 0.0064f }, { -24.0f, 0.2048f }, { -6.0f, 0.6733f }, { -1.0f, 0.9362f } },
    -20.2086f, -0.3065f
};

static void test_endpoint(IMMDeviceEnumerator *enumerator, EDataFlow flow)
{
    const struct expected_volume *expected;
    const struct volume_node *node = direction_node(flow);
    IAudioEndpointVolume *volume = NULL;
    float mindb = 0, maxdb = 0, inc = 0, db = 0, scalar = 0, saved[2] = { 0 }, ch0 = 0, ch1 = 0;
    UINT channels = 0, step = 0, steps = 0, i;
    IMMDevice *device = NULL;
    DWORD mask = 0;
    BOOL mute = TRUE;
    HRESULT hr;

    hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(enumerator, flow, eConsole, &device);
    if (FAILED(hr))
    {
        skip("flow %u: no endpoint %#lx\n", flow, hr);
        return;
    }
    hr = IMMDevice_Activate(device, &IID_IAudioEndpointVolume, CLSCTX_ALL, NULL, (void **)&volume);
    ok(hr == S_OK, "flow %u: Activate %#lx\n", flow, hr);
    if (FAILED(hr)) goto done;

    hr = IAudioEndpointVolume_GetChannelCount(volume, &channels);
    ok(hr == S_OK && channels != 0, "flow %u: channels %#lx %u\n", flow, hr, channels);
    hr = IAudioEndpointVolume_QueryHardwareSupport(volume, &mask);
    ok(hr == S_OK, "flow %u: QueryHardwareSupport %#lx\n", flow, hr);
    if (FAILED(hr)) goto done;
    if (!node && (mask & ENDPOINT_HARDWARE_SUPPORT_VOLUME))
    {
        skip("flow %u: the levels of this device are not known\n", flow);
        goto done;
    }
    if (node)
    {
        ok(mask & ENDPOINT_HARDWARE_SUPPORT_VOLUME, "flow %u: the device has a volume node, hardware %#lx\n", flow, mask);
        ok(channels == node->channels, "flow %u: %u channels, the device has %lu\n", flow, channels, node->channels);
        if (node->minimum != DB(-74) || node->maximum != 0 || node->step != DB(1) || channels != 2)
        {
            hr = IAudioEndpointVolume_GetVolumeRange(volume, &mindb, &maxdb, &inc);
            ok(hr == S_OK && mindb == node->minimum / 65536.0f && maxdb == node->maximum / 65536.0f &&
               inc == node->step / 65536.0f, "flow %u: range %#lx %f..%f %f, the device has %#lx..%#lx %#lx\n",
               flow, hr, mindb, maxdb, inc, node->minimum, node->maximum, node->step);
            skip("flow %u: this is not the codec of QEMU\n", flow);
            goto done;
        }
    }
    ok(channels == 2, "flow %u: %u channels\n", flow, channels);
    expected = node ? &hardware_volume : &software_volume;
    ok(mask == expected->support, "flow %u: hardware %#lx\n", flow, mask);
    hr = IAudioEndpointVolume_GetVolumeRange(volume, &mindb, &maxdb, &inc);
    ok(hr == S_OK && mindb == expected->mindb && maxdb == 0.0f && inc == expected->inc, "flow %u: range %#lx %f..%f %f\n", flow, hr, mindb, maxdb, inc);
    hr = IAudioEndpointVolume_GetMute(volume, &mute);
    ok(hr == S_OK && !mute, "flow %u: mute %#lx %d\n", flow, hr, mute);
    if (channels != 2) goto done;

    IAudioEndpointVolume_GetChannelVolumeLevel(volume, 0, &saved[0]);
    IAudioEndpointVolume_GetChannelVolumeLevel(volume, 1, &saved[1]);
    ok(saved[0] == expected->default_db && saved[1] == expected->default_db, "flow %u: default channels %f %f\n", flow, saved[0], saved[1]);
    IAudioEndpointVolume_GetMasterVolumeLevel(volume, &db);
    IAudioEndpointVolume_GetMasterVolumeLevelScalar(volume, &scalar);
    IAudioEndpointVolume_GetVolumeStepInfo(volume, &step, &steps);
    ok(db == expected->default_db && close_to(scalar, expected->default_scalar, 0.0001f) && step == expected->default_step && steps == 51,
       "flow %u: default %f dB scalar %f step %u/%u\n", flow, db, scalar, step, steps);

    for (i = 0; i < ARRAY_SIZE(expected->taper); i++)
    {
        hr = IAudioEndpointVolume_SetMasterVolumeLevelScalar(volume, expected->taper[i].scalar, NULL);
        ok(hr == S_OK, "flow %u scalar %f: %#lx\n", flow, expected->taper[i].scalar, hr);
        IAudioEndpointVolume_GetMasterVolumeLevel(volume, &db);
        IAudioEndpointVolume_GetMasterVolumeLevelScalar(volume, &scalar);
        ok(close_to(db, expected->taper[i].db, 0.0002f) && close_to(scalar, expected->taper[i].scalar, 0.0001f),
           "flow %u scalar %f: %f dB, reads %f\n", flow, expected->taper[i].scalar, db, scalar);
    }
    for (i = 0; i < ARRAY_SIZE(expected->inverse); i++)
    {
        hr = IAudioEndpointVolume_SetMasterVolumeLevel(volume, expected->inverse[i].db, NULL);
        ok(hr == S_OK, "flow %u %f dB: %#lx\n", flow, expected->inverse[i].db, hr);
        IAudioEndpointVolume_GetMasterVolumeLevel(volume, &db);
        IAudioEndpointVolume_GetMasterVolumeLevelScalar(volume, &scalar);
        ok(db == expected->inverse[i].db && close_to(scalar, expected->inverse[i].scalar, 0.0001f), "flow %u %f dB: %f dB scalar %f\n",
           flow, expected->inverse[i].db, db, scalar);
    }
    ok(IAudioEndpointVolume_SetMasterVolumeLevel(volume, mindb - 1.0f, NULL) == E_INVALIDARG, "flow %u: %f dB accepted\n", flow, mindb - 1.0f);
    ok(IAudioEndpointVolume_SetMasterVolumeLevel(volume, 1.0f, NULL) == E_INVALIDARG, "flow %u: +1 dB accepted\n", flow);
    ok(IAudioEndpointVolume_SetMasterVolumeLevelScalar(volume, 1.1f, NULL) == E_INVALIDARG, "flow %u: scalar 1.1 accepted\n", flow);
    ok(IAudioEndpointVolume_SetMasterVolumeLevelScalar(volume, -0.1f, NULL) == E_INVALIDARG, "flow %u: scalar -0.1 accepted\n", flow);
    IAudioEndpointVolume_GetMasterVolumeLevel(volume, &db);
    ok(db == -1.0f, "flow %u: rejected sets changed the level to %f\n", flow, db);

    IAudioEndpointVolume_SetMasterVolumeLevel(volume, -10.3f, NULL);
    hr = IAudioEndpointVolume_SetChannelVolumeLevel(volume, 1, -20.0f, NULL);
    ok(hr == S_OK, "flow %u: channel 1 %#lx\n", flow, hr);
    IAudioEndpointVolume_GetMasterVolumeLevel(volume, &db);
    IAudioEndpointVolume_GetChannelVolumeLevel(volume, 0, &ch0);
    IAudioEndpointVolume_GetChannelVolumeLevel(volume, 1, &ch1);
    IAudioEndpointVolume_GetVolumeStepInfo(volume, &step, &steps);
    ok(close_to(db, -10.3f, 0.0001f) && close_to(ch0, -10.3f, 0.0001f) && close_to(ch1, -20.0f, 0.0001f) && step == 25,
       "flow %u: master %f channels %f %f step %u\n", flow, db, ch0, ch1, step);
    IAudioEndpointVolume_SetMasterVolumeLevelScalar(volume, 0.5f, NULL);
    IAudioEndpointVolume_GetMasterVolumeLevel(volume, &db);
    IAudioEndpointVolume_GetChannelVolumeLevel(volume, 0, &ch0);
    IAudioEndpointVolume_GetChannelVolumeLevel(volume, 1, &ch1);
    ok(close_to(db, expected->taper[4].db, 0.0002f) && close_to(ch0, expected->taper[4].db, 0.0002f) && close_to(ch1, expected->channel1_db, 0.0002f),
       "flow %u: master 0.5 gives %f, channels %f %f\n", flow, db, ch0, ch1);

    IAudioEndpointVolume_SetMasterVolumeLevel(volume, mindb, NULL);
    hr = IAudioEndpointVolume_VolumeStepUp(volume, NULL);
    IAudioEndpointVolume_GetMasterVolumeLevelScalar(volume, &scalar);
    IAudioEndpointVolume_GetVolumeStepInfo(volume, &step, &steps);
    ok(hr == S_OK && close_to(scalar, 0.02f, 0.0001f) && step == 1, "flow %u: step up %#lx %f %u\n", flow, hr, scalar, step);
    IAudioEndpointVolume_SetMasterVolumeLevel(volume, maxdb, NULL);
    hr = IAudioEndpointVolume_VolumeStepDown(volume, NULL);
    IAudioEndpointVolume_GetMasterVolumeLevel(volume, &db);
    IAudioEndpointVolume_GetVolumeStepInfo(volume, &step, &steps);
    ok(hr == S_OK && close_to(db, expected->step_down_db, 0.0002f) && step == 49, "flow %u: step down %#lx %f %u\n", flow, hr, db, step);

    IAudioEndpointVolume_SetMasterVolumeLevelScalar(volume, 0.25f, NULL);
    IAudioEndpointVolume_GetVolumeStepInfo(volume, &step, &steps);
    ok(step == 12, "flow %u: scalar 0.25 step %u\n", flow, step);
    if (node)
    {
        LONG level = get_level(node, 0);
        ok(level == -1358271 && get_level(node, 1) == -1358271, "flow %u: %ls level %#lx\n", flow, node->name, level);
    }
    IAudioEndpointVolume_SetChannelVolumeLevel(volume, 0, saved[0], NULL);
    IAudioEndpointVolume_SetChannelVolumeLevel(volume, 1, saved[1], NULL);
done:
    if (volume) IAudioEndpointVolume_Release(volume);
    IMMDevice_Release(device);
}

START_TEST(endpointvolume)
{
    IMMDeviceEnumerator *enumerator = NULL;
    ULONG i;
    HRESULT hr;

    find_nodes();
    test_ks_volume_nodes();
    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(SUCCEEDED(hr), "CoInitializeEx %#lx\n", hr);
    hr = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &IID_IMMDeviceEnumerator, (void **)&enumerator);
    ok(hr == S_OK, "Create enumerator %#lx\n", hr);
    if (enumerator)
    {
        test_endpoint(enumerator, eRender);
        test_endpoint(enumerator, eCapture);
        IMMDeviceEnumerator_Release(enumerator);
    }
    CoUninitialize();
    for (i = 0; i < node_count; i++)
        if (!i || nodes[i].filter != nodes[i - 1].filter) CloseHandle(nodes[i].filter);
}

static BOOL node_mute(HANDLE filter, ULONG node, ULONG flags, LONG channel, BOOL *mute)
{
    KSNODEPROPERTY_AUDIO_CHANNEL prop;

    ZeroMemory(&prop, sizeof(prop));
    prop.NodeProperty.Property.Set = AudioSet;
    prop.NodeProperty.Property.Id = KSPROPERTY_AUDIO_MUTE;
    prop.NodeProperty.Property.Flags = flags | KSPROPERTY_TYPE_TOPOLOGY;
    prop.NodeProperty.NodeId = node;
    prop.Channel = channel;
    return ks_property(filter, &prop, sizeof(prop), mute, sizeof(*mute), NULL);
}

static BOOL multiple_item_fits(const KSMULTIPLE_ITEM *item, ULONG returned, ULONG entry)
{
    return returned >= sizeof(*item) && item->Count <= (returned - sizeof(*item)) / entry;
}

/* The nodes of an analog codec's topology filter form one chain from pin to pin, and each of them works */
static void test_analog_topology(HANDLE filter, const WCHAR *name)
{
    BYTE nodes_buffer[1024], links_buffer[1024];
    KSMULTIPLE_ITEM *node_item = (KSMULTIPLE_ITEM *)nodes_buffer, *link_item = (KSMULTIPLE_ITEM *)links_buffer;
    const GUID *types = (const GUID *)(node_item + 1);
    const KSTOPOLOGY_CONNECTION *links = (const KSTOPOLOGY_CONNECTION *)(link_item + 1);
    KSPROPERTY prop = { 0 };
    ULONG i, j, from, to, entries = 0, exits = 0, mutes = 0, node_bytes, link_bytes;
    BOOL saved, mute, ret;
    LONG level;

    prop.Set = TopologySet;
    prop.Flags = KSPROPERTY_TYPE_GET;
    prop.Id = KSPROPERTY_TOPOLOGY_NODES;
    ret = ks_property(filter, &prop, sizeof(prop), nodes_buffer, sizeof(nodes_buffer), &node_bytes);
    ok(ret, "%ls: nodes %lu\n", name, GetLastError());
    if (!ret) return;
    ret = multiple_item_fits(node_item, node_bytes, sizeof(*types));
    ok(ret, "%ls: %lu bytes of nodes\n", name, node_bytes);
    if (!ret) return;
    prop.Id = KSPROPERTY_TOPOLOGY_CONNECTIONS;
    ret = ks_property(filter, &prop, sizeof(prop), links_buffer, sizeof(links_buffer), &link_bytes);
    ok(ret, "%ls: connections %lu\n", name, GetLastError());
    if (!ret) return;
    ret = multiple_item_fits(link_item, link_bytes, sizeof(*links));
    ok(ret, "%ls: %lu bytes of connections\n", name, link_bytes);
    if (!ret) return;
    trace("%ls: %lu nodes, %lu connections\n", name, node_item->Count, link_item->Count);

    for (j = 0; j < link_item->Count; j++)
    {
        ok(links[j].FromNode == KSFILTER_NODE || links[j].FromNode < node_item->Count, "%ls: connection %lu from node %lu\n", name, j, links[j].FromNode);
        ok(links[j].ToNode == KSFILTER_NODE || links[j].ToNode < node_item->Count, "%ls: connection %lu to node %lu\n", name, j, links[j].ToNode);
        entries += links[j].FromNode == KSFILTER_NODE;
        exits += links[j].ToNode == KSFILTER_NODE;
    }
    ok(entries == 1 && exits == 1, "%ls: %lu entries, %lu exits\n", name, entries, exits);
    for (i = 0; i < node_item->Count; i++)
    {
        for (j = from = to = 0; j < link_item->Count; j++)
        {
            from += links[j].FromNode == i;
            to += links[j].ToNode == i;
        }
        ok(from == 1 && to == 1, "%ls node %lu: %lu connections from it, %lu to it\n", name, i, from, to);
        if (IsEqualGUID(&types[i], &VolumeNode))
        {
            struct volume_node volume = { filter, i };

            ret = node_level(&volume, KSPROPERTY_TYPE_GET, 0, &level);
            ok(ret, "%ls node %lu: volume %lu\n", name, i, GetLastError());
        }
        if (!IsEqualGUID(&types[i], &MuteNode)) continue;
        mutes++;
        for (j = 0; j < 2; j++)
        {
            saved = 0x55;
            ret = node_mute(filter, i, KSPROPERTY_TYPE_GET, j, &saved);
            ok(ret && (saved == FALSE || saved == TRUE), "%ls node %lu channel %lu: get mute %lu, %d\n", name, i, j, GetLastError(), saved);
            if (!ret) continue;
            mute = !saved;
            ret = node_mute(filter, i, KSPROPERTY_TYPE_SET, j, &mute);
            ok(ret, "%ls node %lu channel %lu: set mute %d %lu\n", name, i, j, mute, GetLastError());
            mute = 0x55;
            ret = node_mute(filter, i, KSPROPERTY_TYPE_GET, j, &mute);
            ok(ret && mute == !saved, "%ls node %lu channel %lu: mute reads %d, expected %d\n", name, i, j, mute, !saved);
            ret = node_mute(filter, i, KSPROPERTY_TYPE_SET, j, &saved);
            ok(ret, "%ls node %lu channel %lu: restore mute %lu\n", name, i, j, GetLastError());
            mute = 0x55;
            ret = node_mute(filter, i, KSPROPERTY_TYPE_GET, j, &mute);
            ok(ret && mute == saved, "%ls node %lu channel %lu: mute reads %d, expected %d\n", name, i, j, mute, saved);
        }
        SetLastError(0xdeadbeef);
        ret = node_mute(filter, i, KSPROPERTY_TYPE_GET, 2, &mute);
        ok(!ret && GetLastError() == ERROR_INVALID_PARAMETER, "%ls node %lu: channel 2 %d %lu\n", name, i, ret, GetLastError());
    }
    ok(mutes == 1, "%ls: %lu mute nodes\n", name, mutes);
}

static const WCHAR *const analog[] = { L"\\elineouttopo", L"\\eheadphonetopo", L"\\espeakertopo", L"\\elineintopo", L"\\emicintopo" };

START_TEST(topologynodes)
{
    SP_DEVICE_INTERFACE_DETAIL_DATA_W *detail;
    SP_DEVICE_INTERFACE_DATA iface;
    BYTE buffer[2048];
    const WCHAR *name;
    ULONG tested = 0, i, j;
    HANDLE filter;
    HDEVINFO set;

    set = SetupDiGetClassDevsW(&TopologyCategory, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    ok(set != INVALID_HANDLE_VALUE, "SetupDiGetClassDevs %lu\n", GetLastError());
    if (set == INVALID_HANDLE_VALUE) return;
    detail = (SP_DEVICE_INTERFACE_DETAIL_DATA_W *)buffer;
    iface.cbSize = sizeof(iface);
    for (i = 0; SetupDiEnumDeviceInterfaces(set, NULL, &TopologyCategory, i, &iface); i++)
    {
        detail->cbSize = sizeof(*detail);
        if (!SetupDiGetDeviceInterfaceDetailW(set, &iface, detail, sizeof(buffer), NULL, NULL)) continue;
        name = wcsrchr(detail->DevicePath, '\\');
        if (_wcsnicmp(detail->DevicePath, L"\\\\?\\hdaudio#", 12) || !name) continue;
        for (j = 0; j < ARRAY_SIZE(analog) && _wcsicmp(name, analog[j]); j++);
        if (j == ARRAY_SIZE(analog)) continue;
        filter = CreateFileW(detail->DevicePath, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
        ok(filter != INVALID_HANDLE_VALUE, "open %ls: %lu\n", detail->DevicePath, GetLastError());
        if (filter == INVALID_HANDLE_VALUE) continue;
        test_analog_topology(filter, name + 1);
        CloseHandle(filter);
        tested++;
    }
    SetupDiDestroyDeviceInfoList(set);
    if (!tested) skip("No analog HD Audio topology filter\n");
}

/* The path and the adapter of the first topology filter whose reference string is name, on any adapter when wanted is 0 */
static BOOL find_analog_filter(const WCHAR *name, DEVINST wanted, WCHAR *path, ULONG length, DEVINST *adapter)
{
    BYTE buffer[2048];
    SP_DEVICE_INTERFACE_DETAIL_DATA_W *detail = (SP_DEVICE_INTERFACE_DETAIL_DATA_W *)buffer;
    SP_DEVICE_INTERFACE_DATA iface;
    SP_DEVINFO_DATA info;
    const WCHAR *reference;
    BOOL found = FALSE;
    HDEVINFO set;
    ULONG i;

    set = SetupDiGetClassDevsW(&TopologyCategory, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (set == INVALID_HANDLE_VALUE) return FALSE;
    iface.cbSize = sizeof(iface);
    for (i = 0; !found && SetupDiEnumDeviceInterfaces(set, NULL, &TopologyCategory, i, &iface); i++)
    {
        detail->cbSize = sizeof(*detail);
        info.cbSize = sizeof(info);
        if (!SetupDiGetDeviceInterfaceDetailW(set, &iface, detail, sizeof(buffer), NULL, &info)) continue;
        reference = wcsrchr(detail->DevicePath, '\\');
        found = !_wcsnicmp(detail->DevicePath, L"\\\\?\\hdaudio#", 12) && reference && !_wcsicmp(reference, name) &&
                (!wanted || info.DevInst == wanted);
        if (found)
        {
            lstrcpynW(path, detail->DevicePath, length);
            *adapter = info.DevInst;
        }
    }
    SetupDiDestroyDeviceInfoList(set);
    return found;
}

/* Opens a topology filter and finds its first node of the given type */
static HANDLE open_filter_node(const WCHAR *path, const GUID *type, ULONG *node)
{
    BYTE buffer[1024];
    KSMULTIPLE_ITEM *item = (KSMULTIPLE_ITEM *)buffer;
    const GUID *types = (const GUID *)(item + 1);
    KSPROPERTY prop = { 0 };
    ULONG returned;
    HANDLE filter;
    BOOL ret;

    filter = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
    ok(filter != INVALID_HANDLE_VALUE, "open %ls: %lu\n", path, GetLastError());
    if (filter == INVALID_HANDLE_VALUE) return NULL;
    prop.Set = TopologySet;
    prop.Id = KSPROPERTY_TOPOLOGY_NODES;
    prop.Flags = KSPROPERTY_TYPE_GET;
    ret = ks_property(filter, &prop, sizeof(prop), buffer, sizeof(buffer), &returned);
    ok(ret, "nodes %lu\n", GetLastError());
    if (ret)
    {
        ret = multiple_item_fits(item, returned, sizeof(*types));
        ok(ret, "%lu bytes of nodes\n", returned);
    }
    for (*node = 0; ret && *node < item->Count && !IsEqualGUID(&types[*node], type); (*node)++);
    if (ret && *node < item->Count) return filter;
    CloseHandle(filter);
    return NULL;
}

static BOOL filter_mute(const WCHAR *path, ULONG flags, BOOL *mute)
{
    HANDLE filter;
    ULONG node;
    BOOL ret;

    filter = open_filter_node(path, &MuteNode, &node);
    ok(filter != NULL, "%ls: no mute node\n", path);
    if (!filter) return FALSE;
    ret = node_mute(filter, node, flags, 0, mute);
    ok(ret, "%ls: mute request %#lx: %lu\n", path, flags, GetLastError());
    CloseHandle(filter);
    return ret;
}

/* The level of the first count channels; done gets the channels that succeeded, 0 without a message when the filter has no volume node */
static void filter_levels(const WCHAR *path, ULONG flags, LONG *levels, ULONG count, ULONG *done)
{
    struct volume_node volume;
    BOOL ret = TRUE;

    *done = 0;
    volume.filter = open_filter_node(path, &VolumeNode, &volume.node);
    if (!volume.filter) return;
    for (; *done < count; (*done)++)
    {
        ret = node_level(&volume, flags, *done, &levels[*done]);
        ok(ret, "%ls: volume request %#lx channel %lu: %lu\n", path, flags, *done, GetLastError());
        if (!ret) break;
    }
    CloseHandle(volume.filter);
}

/* The adapter MMDEVAPI_RESTART_ADAPTER names by its instance ID, which the test may stop and start */
static DEVINST prepared_adapter(void)
{
    WCHAR id[MAX_DEVICE_ID_LEN], path[512];
    DEVINST adapter = 0, owner;
    CONFIGRET cr;
    ULONG i;

    if (!GetEnvironmentVariableW(L"MMDEVAPI_RESTART_ADAPTER", id, ARRAY_SIZE(id)))
    {
        for (i = 0; i < ARRAY_SIZE(analog); i++)
            if (find_analog_filter(analog[i], 0, path, ARRAY_SIZE(path), &owner) &&
                CM_Get_Device_IDW(owner, id, ARRAY_SIZE(id), 0) == CR_SUCCESS)
                trace("%ls is on %ls\n", analog[i] + 1, id);
        skip("MMDEVAPI_RESTART_ADAPTER names no HD Audio function that may be restarted\n");
        return 0;
    }
    cr = CM_Locate_DevNodeW(&adapter, id, CM_LOCATE_DEVNODE_NORMAL);
    ok(cr == CR_SUCCESS, "CM_Locate_DevNodeW %ls: %lu\n", id, cr);
    return cr == CR_SUCCESS ? adapter : 0;
}

/* Each analog filter of the prepared adapter keeps its mute state and its levels when the adapter is stopped and started */
START_TEST(muterestart)
{
    WCHAR path[ARRAY_SIZE(analog)][512], name[MAX_PATH] = L"";
    BOOL saved[ARRAY_SIZE(analog)], found[ARRAY_SIZE(analog)], muted[ARRAY_SIZE(analog)], mute;
    ULONG leveled[ARRAY_SIZE(analog)], done;
    LONG saved_levels[ARRAY_SIZE(analog)][2], levels[2], expected[ARRAY_SIZE(analog)][2];
    PNP_VETO_TYPE veto = PNP_VetoTypeUnknown;
    BOOL removed = FALSE, any = FALSE;
    DEVINST adapter, owner;
    CONFIGRET cr;
    ULONG i;

    adapter = prepared_adapter();
    if (!adapter) return;
    for (i = 0; i < ARRAY_SIZE(analog); i++)
    {
        muted[i] = FALSE;
        leveled[i] = 0;
        found[i] = find_analog_filter(analog[i], adapter, path[i], ARRAY_SIZE(path[i]), &owner) &&
                   filter_mute(path[i], KSPROPERTY_TYPE_GET, &saved[i]);
        if (!found[i]) continue;
        any = TRUE;
        mute = !saved[i];
        muted[i] = filter_mute(path[i], KSPROPERTY_TYPE_SET, &mute);
        filter_levels(path[i], KSPROPERTY_TYPE_GET, saved_levels[i], 2, &done);
        if (done != 2) continue;
        expected[i][0] = (saved_levels[i][0] == -12 * 0x10000) ? -20 * 0x10000 : -12 * 0x10000;
        expected[i][1] = expected[i][0] - 3 * 0x10000;
        filter_levels(path[i], KSPROPERTY_TYPE_SET, expected[i], 2, &leveled[i]);
    }
    if (!any)
    {
        skip("The prepared adapter has no analog HD Audio topology filter\n");
        return;
    }

    cr = CM_Query_And_Remove_SubTreeW(adapter, &veto, name, ARRAY_SIZE(name), CM_REMOVE_NO_RESTART);
    if (cr == CR_ACCESS_DENIED)
    {
        skip("Removing a device needs administrator rights\n");
    }
    else
    {
        ok(cr == CR_SUCCESS, "CM_Query_And_Remove_SubTreeW %lu, veto %d %ls\n", cr, veto, name);
        removed = cr == CR_SUCCESS;
    }
    if (removed)
    {
        cr = CM_Setup_DevNode(adapter, CM_SETUP_DEVNODE_READY);
        ok(cr == CR_SUCCESS, "CM_Setup_DevNode %lu\n", cr);
    }
    for (i = 0; i < ARRAY_SIZE(analog); i++)
    {
        if (!found[i]) continue;
        if (removed)
        {
            found[i] = find_analog_filter(analog[i], adapter, path[i], ARRAY_SIZE(path[i]), &owner);
            ok(found[i], "%ls is not back after the restart\n", analog[i] + 1);
            if (!found[i]) continue;
            mute = 0x55;
            if (muted[i] && filter_mute(path[i], KSPROPERTY_TYPE_GET, &mute))
                ok(mute == !saved[i], "%ls: mute reads %d after the restart, expected %d\n", analog[i] + 1, mute, !saved[i]);
            levels[0] = levels[1] = 0x55;
            if (leveled[i] == 2)
                filter_levels(path[i], KSPROPERTY_TYPE_GET, levels, 2, &done);
            if (leveled[i] == 2 && done == 2)
                ok(levels[0] == expected[i][0] && levels[1] == expected[i][1], "%ls: levels read %#lx %#lx after the restart, expected %#lx %#lx\n",
                   analog[i] + 1, levels[0], levels[1], expected[i][0], expected[i][1]);
        }
        if (muted[i])
            filter_mute(path[i], KSPROPERTY_TYPE_SET, &saved[i]);
        if (leveled[i])
            filter_levels(path[i], KSPROPERTY_TYPE_SET, saved_levels[i], leveled[i], &done);
    }
}
