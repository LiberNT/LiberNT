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

static const GUID TopologyCategory = { STATIC_KSCATEGORY_TOPOLOGY };
static const GUID TopologySet = { STATIC_KSPROPSETID_Topology };
static const GUID AudioSet = { STATIC_KSPROPSETID_Audio };
static const GUID VolumeNode = { STATIC_KSNODETYPE_VOLUME };

#define DB(x) ((LONG)((x) * 65536))

struct volume_node
{
    HANDLE filter;
    ULONG node;
    WCHAR name[32];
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
        KSPROPERTY prop = { { 0 } };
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
        const struct volume_node *n = &nodes[i];
        BYTE buffer[256];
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
        ok(returned == sizeof(*desc) + sizeof(*members) + 2 * sizeof(*range), "%ls: returned %lu\n", n->name, returned);
        ok(desc->AccessFlags == (KSPROPERTY_TYPE_BASICSUPPORT | KSPROPERTY_TYPE_GET | KSPROPERTY_TYPE_SET),
           "%ls: access %#lx\n", n->name, desc->AccessFlags);
        ok(desc->DescriptionSize == returned, "%ls: description size %lu\n", n->name, desc->DescriptionSize);
        ok(desc->MembersListCount == 1, "%ls: members lists %lu\n", n->name, desc->MembersListCount);
        ok(members->MembersFlags == KSPROPERTY_MEMBER_STEPPEDRANGES && members->MembersSize == sizeof(*range) &&
           members->MembersCount == 2 && members->Flags == KSPROPERTY_MEMBER_FLAG_BASICSUPPORT_MULTICHANNEL,
           "%ls: members flags %#lx size %lu count %lu flags %#lx\n", n->name, members->MembersFlags,
           members->MembersSize, members->MembersCount, members->Flags);
        for (j = 0; j < 2 && returned >= sizeof(*desc) + sizeof(*members) + (j + 1) * sizeof(*range); j++)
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
        ok(!node_level(n, KSPROPERTY_TYPE_GET, 2, &level), "%ls: channel 2 readable\n", n->name);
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

START_TEST(endpointvolume)
{
    ULONG i;

    find_nodes();
    test_ks_volume_nodes();
    for (i = 0; i < node_count; i++)
        if (!i || nodes[i].filter != nodes[i - 1].filter) CloseHandle(nodes[i].filter);
}
