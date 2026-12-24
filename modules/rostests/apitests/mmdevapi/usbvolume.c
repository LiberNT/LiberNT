/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the volume and mute controls of a USB sound device
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <mmdeviceapi.h>
#include <endpointvolume.h>
#include <ks.h>
#include <ksmedia.h>
#include <setupapi.h>
#include <limits.h>

static const GUID AudioCategory = { STATIC_KSCATEGORY_AUDIO };
static const GUID TopologySet = { STATIC_KSPROPSETID_Topology };
static const GUID AudioSet = { STATIC_KSPROPSETID_Audio };
static const GUID VolumeType = { STATIC_KSNODETYPE_VOLUME };
static const GUID MuteType = { STATIC_KSNODETYPE_MUTE };

static HANDLE Filter = INVALID_HANDLE_VALUE;
static ULONG VolumeNode = ULONG_MAX;
static ULONG MuteNode = ULONG_MAX;

static BOOL
SendProperty(PVOID Request, ULONG RequestSize, PVOID Data, ULONG DataSize, ULONG *Returned)
{
    OVERLAPPED Overlapped = { 0 };
    DWORD Error;
    BOOL Success;

    Overlapped.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    Success = DeviceIoControl(Filter, IOCTL_KS_PROPERTY, Request, RequestSize, Data, DataSize, Returned, &Overlapped);
    if (!Success && GetLastError() == ERROR_IO_PENDING)
        Success = GetOverlappedResult(Filter, &Overlapped, Returned, TRUE);
    Error = GetLastError();
    CloseHandle(Overlapped.hEvent);
    SetLastError(Error);
    return Success;
}

static BOOL
NodeProperty(ULONG Node, ULONG Id, ULONG Flags, LONG Channel, PVOID Data, ULONG Size)
{
    KSNODEPROPERTY_AUDIO_CHANNEL Request;
    ULONG Returned;

    ZeroMemory(&Request, sizeof(Request));
    Request.NodeProperty.Property.Set = AudioSet;
    Request.NodeProperty.Property.Id = Id;
    Request.NodeProperty.Property.Flags = Flags | KSPROPERTY_TYPE_TOPOLOGY;
    Request.NodeProperty.NodeId = Node;
    Request.Channel = Channel;
    return SendProperty(&Request, sizeof(Request), Data, Size, &Returned);
}

static BOOL
FindNodes(VOID)
{
    KSPROPERTY Request = { { 0 } };
    BYTE Items[1024];
    const GUID *Types = (const GUID *)((KSMULTIPLE_ITEM *)Items + 1);
    ULONG Returned, Index;

    VolumeNode = MuteNode = ULONG_MAX;
    Request.Set = TopologySet;
    Request.Id = KSPROPERTY_TOPOLOGY_NODES;
    Request.Flags = KSPROPERTY_TYPE_GET;
    if (!SendProperty(&Request, sizeof(Request), Items, sizeof(Items), &Returned) || Returned < sizeof(KSMULTIPLE_ITEM))
        return FALSE;
    for (Index = 0; Index < ((KSMULTIPLE_ITEM *)Items)->Count; ++Index)
    {
        if (VolumeNode == ULONG_MAX && IsEqualGUID(&Types[Index], &VolumeType))
            VolumeNode = Index;
        if (MuteNode == ULONG_MAX && IsEqualGUID(&Types[Index], &MuteType))
            MuteNode = Index;
    }
    return VolumeNode != ULONG_MAX && MuteNode != ULONG_MAX;
}

static BOOL
OpenFilter(VOID)
{
    BYTE Buffer[2048];
    SP_DEVICE_INTERFACE_DETAIL_DATA_W *Detail = (SP_DEVICE_INTERFACE_DETAIL_DATA_W *)Buffer;
    SP_DEVICE_INTERFACE_DATA Interface = { sizeof(Interface) };
    HDEVINFO Devices;
    DWORD Index;
    BOOL Found = FALSE;

    Devices = SetupDiGetClassDevsW(&AudioCategory, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    for (Index = 0; !Found && SetupDiEnumDeviceInterfaces(Devices, NULL, &AudioCategory, Index, &Interface); ++Index)
    {
        Detail->cbSize = sizeof(*Detail);
        if (!SetupDiGetDeviceInterfaceDetailW(Devices, &Interface, Detail, sizeof(Buffer), NULL, NULL) ||
            _wcsnicmp(Detail->DevicePath, L"\\\\?\\usb#", 8))
            continue;
        Filter = CreateFileW(Detail->DevicePath, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
        if (Filter == INVALID_HANDLE_VALUE)
            continue;
        Found = FindNodes();
        if (!Found)
            CloseHandle(Filter);
    }
    SetupDiDestroyDeviceInfoList(Devices);
    return Found;
}

static LONG
GetNode(ULONG Node, ULONG Id, LONG Channel)
{
    LONG Value = 0x7fffffff;
    BOOL Success = NodeProperty(Node, Id, KSPROPERTY_TYPE_GET, Channel, &Value, sizeof(Value));

    ok(Success, "reading channel %ld of node %lu failed with %lu\n", Channel, Node, GetLastError());
    return Value;
}

static VOID
SetNode(ULONG Node, ULONG Id, LONG Channel, LONG Value)
{
    BOOL Success = NodeProperty(Node, Id, KSPROPERTY_TYPE_SET, Channel, &Value, sizeof(Value));

    ok(Success, "setting channel %ld of node %lu to %lx failed with %lu\n", Channel, Node, Value, GetLastError());
}

static VOID
RefuseNode(ULONG Node, ULONG Id, LONG Channel, LONG Value)
{
    BOOL Success;

    SetLastError(0xdeadbeef);
    Success = NodeProperty(Node, Id, KSPROPERTY_TYPE_SET, Channel, &Value, sizeof(Value));
    ok(!Success && GetLastError() == ERROR_INVALID_PARAMETER, "setting channel %ld of node %lu returned %d, error %lu\n",
       Channel, Node, Success, GetLastError());
}

static VOID
TestVolumeNode(VOID)
{
    struct
    {
        KSPROPERTY_DESCRIPTION Description;
        KSPROPERTY_MEMBERSHEADER Members;
        KSPROPERTY_STEPPING_LONG Ranges[8];
    } Support;
    LONG Minimum, Maximum, Step, Level, Other, Saved;

    ZeroMemory(&Support, sizeof(Support));
    ok(NodeProperty(VolumeNode, KSPROPERTY_AUDIO_VOLUMELEVEL, KSPROPERTY_TYPE_BASICSUPPORT, 0, &Support, sizeof(Support)),
       "reading the range failed with %lu\n", GetLastError());
    Minimum = Support.Ranges[0].Bounds.SignedMinimum;
    Maximum = Support.Ranges[0].Bounds.SignedMaximum;
    Step = Support.Ranges[0].SteppingDelta;
    ok(Step > 0 && Minimum < Maximum, "the range is %lx to %lx in steps of %lx\n", Minimum, Maximum, Step);
    if (Step <= 0 || Maximum - Minimum < 8 * Step)
        return;

    Saved = GetNode(VolumeNode, KSPROPERTY_AUDIO_VOLUMELEVEL, 0);
    Level = Minimum + 5 * Step + Step / 3;
    SetNode(VolumeNode, KSPROPERTY_AUDIO_VOLUMELEVEL, 0, Level);
    ok_eq_hex(GetNode(VolumeNode, KSPROPERTY_AUDIO_VOLUMELEVEL, 0), Level);
    if (Support.Members.MembersCount > 1)
    {
        Other = Minimum + 3 * Step + Step / 5;
        SetNode(VolumeNode, KSPROPERTY_AUDIO_VOLUMELEVEL, 1, Other);
        ok_eq_hex(GetNode(VolumeNode, KSPROPERTY_AUDIO_VOLUMELEVEL, 1), Other);
        SetNode(VolumeNode, KSPROPERTY_AUDIO_VOLUMELEVEL, 0, Level);
        ok_eq_hex(GetNode(VolumeNode, KSPROPERTY_AUDIO_VOLUMELEVEL, 0), Level);
    }
    RefuseNode(VolumeNode, KSPROPERTY_AUDIO_VOLUMELEVEL, -1, Minimum);
    RefuseNode(VolumeNode, KSPROPERTY_AUDIO_VOLUMELEVEL, Support.Members.MembersCount, Minimum);
    ok_eq_hex(GetNode(VolumeNode, KSPROPERTY_AUDIO_VOLUMELEVEL, 0), Level);
    SetNode(VolumeNode, KSPROPERTY_AUDIO_VOLUMELEVEL, 0, Maximum + 0x10000);
    ok_eq_hex(GetNode(VolumeNode, KSPROPERTY_AUDIO_VOLUMELEVEL, 0), Maximum);
    SetNode(VolumeNode, KSPROPERTY_AUDIO_VOLUMELEVEL, 0, MINLONG);
    ok_eq_hex(GetNode(VolumeNode, KSPROPERTY_AUDIO_VOLUMELEVEL, 0), Minimum);
    SetNode(VolumeNode, KSPROPERTY_AUDIO_VOLUMELEVEL, 0, Saved);
    if (Support.Members.MembersCount > 1)
        SetNode(VolumeNode, KSPROPERTY_AUDIO_VOLUMELEVEL, 1, Saved);
}

static VOID
TestMuteNode(VOID)
{
    LONG Saved = GetNode(MuteNode, KSPROPERTY_AUDIO_MUTE, 0);

    SetNode(MuteNode, KSPROPERTY_AUDIO_MUTE, 0, TRUE);
    ok_eq_long(GetNode(MuteNode, KSPROPERTY_AUDIO_MUTE, 0), TRUE);
    RefuseNode(MuteNode, KSPROPERTY_AUDIO_MUTE, -1, FALSE);
    ok_eq_long(GetNode(MuteNode, KSPROPERTY_AUDIO_MUTE, 0), TRUE);
    SetNode(MuteNode, KSPROPERTY_AUDIO_MUTE, 0, FALSE);
    ok_eq_long(GetNode(MuteNode, KSPROPERTY_AUDIO_MUTE, 0), FALSE);
    SetNode(MuteNode, KSPROPERTY_AUDIO_MUTE, 0, Saved);
}

static VOID
CheckEndpoint(IAudioEndpointVolume *First, IAudioEndpointVolume *Second, int Percent, BOOL Muted)
{
    float Volume = -1.0f;
    BOOL State = -1;
    HRESULT Result;

    Result = IAudioEndpointVolume_SetMasterVolumeLevelScalar(First, Percent / 100.0f, NULL);
    ok_hr(Result, S_OK);
    Result = IAudioEndpointVolume_SetMute(First, Muted, NULL);
    ok_hr(Result, S_OK);
    Result = IAudioEndpointVolume_SetMute(Second, Muted, NULL);
    ok_hr(Result, S_FALSE);
    Result = IAudioEndpointVolume_GetMute(Second, &State);
    ok_hr(Result, S_OK);
    ok(State == Muted, "the mute state is %d, not %d\n", State, Muted);
    Result = IAudioEndpointVolume_GetMasterVolumeLevelScalar(Second, &Volume);
    ok_hr(Result, S_OK);
    ok((int)(Volume * 100.0f + 0.5f) == Percent, "the volume is %f, not %d percent\n", Volume, Percent);
}

static VOID
TestEndpoint(VOID)
{
    IAudioEndpointVolume *First = NULL, *Second = NULL;
    IMMDeviceEnumerator *Enumerator = NULL;
    IMMDevice *Device = NULL;
    float SavedVolume = 1.0f;
    BOOL SavedMute = FALSE;
    HRESULT Result;
    int Percent;

    Result = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER, &IID_IMMDeviceEnumerator, (PVOID *)&Enumerator);
    if (SUCCEEDED(Result))
        Result = IMMDeviceEnumerator_GetDefaultAudioEndpoint(Enumerator, eRender, eConsole, &Device);
    if (SUCCEEDED(Result))
        Result = IMMDevice_Activate(Device, &IID_IAudioEndpointVolume, CLSCTX_INPROC_SERVER, NULL, (PVOID *)&First);
    if (SUCCEEDED(Result))
        Result = IMMDevice_Activate(Device, &IID_IAudioEndpointVolume, CLSCTX_INPROC_SERVER, NULL, (PVOID *)&Second);
    ok_hr(Result, S_OK);
    if (SUCCEEDED(Result))
    {
        IAudioEndpointVolume_GetMasterVolumeLevelScalar(First, &SavedVolume);
        IAudioEndpointVolume_GetMute(First, &SavedMute);
        IAudioEndpointVolume_SetMute(First, FALSE, NULL);
        for (Percent = 0; Percent <= 100; ++Percent)
            CheckEndpoint(First, Second, Percent, !(Percent & 1));
        IAudioEndpointVolume_SetMasterVolumeLevelScalar(First, SavedVolume, NULL);
        IAudioEndpointVolume_SetMute(First, SavedMute, NULL);
    }
    if (Second)
        IAudioEndpointVolume_Release(Second);
    if (First)
        IAudioEndpointVolume_Release(First);
    if (Device)
        IMMDevice_Release(Device);
    if (Enumerator)
        IMMDeviceEnumerator_Release(Enumerator);
}

START_TEST(usbvolume)
{
    if (!OpenFilter())
    {
        skip("There is no USB sound device\n");
        return;
    }
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    TestVolumeNode();
    TestMuteNode();
    CloseHandle(Filter);
    TestEndpoint();
    CoUninitialize();
}
