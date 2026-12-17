/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Volume and mute of HD Audio topology filters, with and without an amplifier in the codec
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <setupapi.h>
#include <mmreg.h>
#include <ks.h>
#include <ksmedia.h>

static const GUID CategoryTopology = { STATIC_KSCATEGORY_TOPOLOGY };
static const GUID TopologySet = { STATIC_KSPROPSETID_Topology };
static const GUID AudioSet = { STATIC_KSPROPSETID_Audio };
static const GUID MuteType = { STATIC_KSNODETYPE_MUTE };
static const GUID VolumeType = { STATIC_KSNODETYPE_VOLUME };

static DWORD KsProperty(HANDLE Filter, PVOID Request, ULONG RequestSize, PVOID Data, ULONG DataSize, PULONG Returned)
{
    *Returned = 0;
    return DeviceIoControl(Filter, IOCTL_KS_PROPERTY, Request, RequestSize, Data, DataSize, Returned, NULL) ? ERROR_SUCCESS : GetLastError();
}

static DWORD NodeProperty(HANDLE Filter, ULONG Node, ULONG Id, ULONG Flags, LONG Channel, PVOID Data, ULONG Size, PULONG Returned)
{
    KSNODEPROPERTY_AUDIO_CHANNEL Request;

    ZeroMemory(&Request, sizeof(Request));
    Request.NodeProperty.Property.Set = AudioSet;
    Request.NodeProperty.Property.Id = Id;
    Request.NodeProperty.Property.Flags = Flags | KSPROPERTY_TYPE_TOPOLOGY;
    Request.NodeProperty.NodeId = Node;
    Request.Channel = Channel;
    return KsProperty(Filter, &Request, sizeof(Request), Data, Size, Returned);
}

static LONG GetChannel(HANDLE Filter, ULONG Node, ULONG Id, LONG Channel)
{
    LONG Value = 0xdeadbeef;
    ULONG Returned;

    ok_dec(NodeProperty(Filter, Node, Id, KSPROPERTY_TYPE_GET, Channel, &Value, sizeof(Value), &Returned), ERROR_SUCCESS);
    ok_dec(Returned, (ULONG)sizeof(Value));
    return Value;
}

/* Both properties have a value per channel. Channel -1 does not stand for all of them: as a volume it stays at 0 dB, and it has no mute */
static void TestNode(HANDLE Filter, ULONG Node, ULONG Id, ULONG Type, LONG Value)
{
    struct { KSPROPERTY_DESCRIPTION Description; KSPROPERTY_MEMBERSHEADER Members; KSPROPERTY_STEPPING_LONG Ranges[16]; } Support;
    ULONG Returned, Access = 0, Channels, i;
    LONG Before[2], Channel, New;

    ZeroMemory(&Support, sizeof(Support));
    ok_dec(NodeProperty(Filter, Node, Id, KSPROPERTY_TYPE_BASICSUPPORT, 0, &Access, sizeof(Access), &Returned), ERROR_SUCCESS);
    ok_hex(Access, KSPROPERTY_TYPE_BASICSUPPORT | KSPROPERTY_TYPE_GET | KSPROPERTY_TYPE_SET);
    ok_dec(NodeProperty(Filter, Node, Id, KSPROPERTY_TYPE_BASICSUPPORT, 0, &Support, sizeof(Support), &Returned), ERROR_SUCCESS);
    ok_hex(Support.Description.AccessFlags, KSPROPERTY_TYPE_BASICSUPPORT | KSPROPERTY_TYPE_GET | KSPROPERTY_TYPE_SET);
    ok_dec(Support.Description.DescriptionSize, Returned);
    ok_dec(Support.Description.PropTypeSet.Id, Type);
    ok_dec(Support.Description.MembersListCount, 1UL);
    ok_hex(Support.Members.MembersFlags, KSPROPERTY_MEMBER_STEPPEDRANGES);
    ok_dec(Support.Members.MembersSize, (ULONG)sizeof(Support.Ranges[0]));
    ok_hex(Support.Members.Flags, KSPROPERTY_MEMBER_FLAG_BASICSUPPORT_MULTICHANNEL);
    Channels = Support.Members.MembersCount;
    trace("%lu channels\n", Channels);
    ok(Channels >= 2 && Channels <= _countof(Support.Ranges), "%lu channels\n", Channels);
    ok_dec(Returned, (ULONG)(sizeof(Support) - (_countof(Support.Ranges) - Channels) * sizeof(Support.Ranges[0])));
    if (Channels < 2 || Channels > _countof(Support.Ranges))
        return;
    for (i = 0; i < Channels && Type == VT_BOOL; i++)
    {
        ok_dec(Support.Ranges[i].SteppingDelta, 1UL);
        ok_long(Support.Ranges[i].Bounds.SignedMinimum, 0);
        ok_long(Support.Ranges[i].Bounds.SignedMaximum, 1);
    }

    Before[0] = GetChannel(Filter, Node, Id, 0);
    Before[1] = GetChannel(Filter, Node, Id, 1);
    New = 0xdeadbeef;
    ok_dec(NodeProperty(Filter, Node, Id, KSPROPERTY_TYPE_GET, -1, &New, sizeof(New), &Returned), Type == VT_BOOL ? ERROR_INVALID_PARAMETER : ERROR_SUCCESS);
    if (Type != VT_BOOL)
        ok_long(New, 0);
    ok_dec(NodeProperty(Filter, Node, Id, KSPROPERTY_TYPE_GET, Channels, &New, sizeof(New), &Returned), ERROR_INVALID_PARAMETER);
    New = Value;
    ok_dec(NodeProperty(Filter, Node, Id, KSPROPERTY_TYPE_SET, -1, &New, sizeof(New), &Returned), Type == VT_BOOL ? ERROR_NOT_SUPPORTED : ERROR_INVALID_PARAMETER);
    ok_dec(NodeProperty(Filter, Node, Id, KSPROPERTY_TYPE_SET, Channels, &New, sizeof(New), &Returned), ERROR_INVALID_PARAMETER);
    ok_long(GetChannel(Filter, Node, Id, 0), Before[0]);
    ok_long(GetChannel(Filter, Node, Id, 1), Before[1]);
    for (Channel = 0; Channel < 2; Channel++)
    {
        ok_dec(NodeProperty(Filter, Node, Id, KSPROPERTY_TYPE_SET, Channel, &New, sizeof(New), &Returned), ERROR_SUCCESS);
        ok_long(GetChannel(Filter, Node, Id, Channel), Value);
        ok_long(GetChannel(Filter, Node, Id, !Channel), Before[!Channel]);
        ok_dec(NodeProperty(Filter, Node, Id, KSPROPERTY_TYPE_SET, Channel, &Before[Channel], sizeof(Before[Channel]), &Returned), ERROR_SUCCESS);
        ok_long(GetChannel(Filter, Node, Id, Channel), Before[Channel]);
    }
}

static void TestFilter(const WCHAR *Path)
{
    struct { KSMULTIPLE_ITEM Header; GUID Types[16]; } Nodes;
    struct { KSMULTIPLE_ITEM Header; KSTOPOLOGY_CONNECTION Connections[16]; } Links;
    ULONG Returned, MuteNodes = 0, VolumeNodes = 0, Mute = 0, Volume = 0, i;
    KSPROPERTY Request;
    HANDLE Filter;

    Filter = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(Filter != INVALID_HANDLE_VALUE, "%ls: error %lu\n", Path, GetLastError());
    if (Filter == INVALID_HANDLE_VALUE)
        return;

    Request.Set = TopologySet;
    Request.Id = KSPROPERTY_TOPOLOGY_NODES;
    Request.Flags = KSPROPERTY_TYPE_GET;
    ZeroMemory(&Nodes, sizeof(Nodes));
    ok_dec(KsProperty(Filter, &Request, sizeof(Request), &Nodes, sizeof(Nodes), &Returned), ERROR_SUCCESS);
    for (i = 0; i < Nodes.Header.Count && i < _countof(Nodes.Types); i++)
    {
        if (IsEqualGUID(&Nodes.Types[i], &MuteType))
        {
            MuteNodes++;
            Mute = i;
        }
        if (IsEqualGUID(&Nodes.Types[i], &VolumeType))
        {
            VolumeNodes++;
            Volume = i;
        }
    }
    Request.Id = KSPROPERTY_TOPOLOGY_CONNECTIONS;
    ZeroMemory(&Links, sizeof(Links));
    ok_dec(KsProperty(Filter, &Request, sizeof(Request), &Links, sizeof(Links), &Returned), ERROR_SUCCESS);

    /* One way from pin to pin: the volume, if the codec has an amplifier, and then the mute, which is always there */
    trace("%ls: volume %lu, mute %lu\n", Path, VolumeNodes, MuteNodes);
    ok_dec(MuteNodes, 1UL);
    ok_dec(Nodes.Header.Count, VolumeNodes + MuteNodes);
    ok_dec(Links.Header.Count, Nodes.Header.Count + 1);
    for (i = 0; i < Links.Header.Count && i < _countof(Links.Connections); i++)
    {
        if (Links.Connections[i].FromNode == Mute)
            ok(Links.Connections[i].ToNode == KSFILTER_NODE, "Node %lu follows the mute\n", Links.Connections[i].ToNode);
    }
    if (MuteNodes != 0)
        TestNode(Filter, Mute, KSPROPERTY_AUDIO_MUTE, VT_BOOL, TRUE);
    if (VolumeNodes != 0)
        TestNode(Filter, Volume, KSPROPERTY_AUDIO_VOLUMELEVEL, VT_I4, -10 * 65536);
    CloseHandle(Filter);
}

START_TEST(VolumeNodes)
{
    BYTE Buffer[1024];
    PSP_DEVICE_INTERFACE_DETAIL_DATA_W Detail = (PSP_DEVICE_INTERFACE_DETAIL_DATA_W)Buffer;
    SP_DEVICE_INTERFACE_DATA Interface;
    ULONG Index, Count = 0;
    HDEVINFO Devices;

    Devices = SetupDiGetClassDevsW(&CategoryTopology, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    ok(Devices != INVALID_HANDLE_VALUE, "Error %lu\n", GetLastError());
    if (Devices == INVALID_HANDLE_VALUE)
        return;
    Interface.cbSize = sizeof(Interface);
    for (Index = 0; SetupDiEnumDeviceInterfaces(Devices, NULL, &CategoryTopology, Index, &Interface); Index++)
    {
        Detail->cbSize = sizeof(*Detail);
        if (!SetupDiGetDeviceInterfaceDetailW(Devices, &Interface, Detail, sizeof(Buffer), NULL, NULL) || _wcsnicmp(Detail->DevicePath + 4, L"hdaudio#", 8))
            continue;

        /* Drivers of other vendors have other names, and controls of their own */
        if (_wcsnicmp(wcsrchr(Detail->DevicePath, L'\\'), L"\\e", 2))
            continue;
        TestFilter(Detail->DevicePath);
        Count++;
    }
    SetupDiDestroyDeviceInfoList(Devices);
    if (Count == 0)
        skip("No HD Audio filter\n");
}
