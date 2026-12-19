/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Interfaces, mediums, pin creation, stream position and notification events of WaveRT audio filters
 * COPYRIGHT:   Copyright 2026 Ostap Brehin <osbre@protonmail.com>
 */

#include <apitest.h>
#include <windows.h>
#include <setupapi.h>
#include <mmreg.h>
#include <ks.h>
#include <ksmedia.h>

static const GUID CategoryAudio = { STATIC_KSCATEGORY_AUDIO };
static const GUID CategoryRealtime = { 0xeb115ffc, 0x10c8, 0x4964, { 0x83, 0x1d, 0x6d, 0xcb, 0x02, 0xe6, 0xf2, 0x3f } };
static const GUID PropsetPin = { STATIC_KSPROPSETID_Pin };
static const GUID InterfaceSetStandard = { STATIC_KSINTERFACESETID_Standard };
static const GUID MediumSetStandard = { STATIC_KSMEDIUMSETID_Standard };
static const GUID FormatTypeAudio = { STATIC_KSDATAFORMAT_TYPE_AUDIO };
static const GUID FormatSubtypePcm = { STATIC_KSDATAFORMAT_SUBTYPE_PCM };
static const GUID FormatSpecifierWfx = { STATIC_KSDATAFORMAT_SPECIFIER_WAVEFORMATEX };
static const GUID PropsetRtAudio = { STATIC_KSPROPSETID_RtAudio };
static const GUID PropsetAudio = { STATIC_KSPROPSETID_Audio };
static const GUID PropsetConnection = { STATIC_KSPROPSETID_Connection };

static DWORD (WINAPI *pKsCreatePin)(HANDLE, PKSPIN_CONNECT, ACCESS_MASK, PHANDLE);

static BOOL GetPinProperty(HANDLE Filter, ULONG PinId, ULONG Id, PVOID Data, ULONG Size, PULONG Returned)
{
    KSP_PIN Property;
    ULONG Bytes = 0;
    BOOL Ret;

    Property.Property.Set = PropsetPin;
    Property.Property.Id = Id;
    Property.Property.Flags = KSPROPERTY_TYPE_GET;
    Property.PinId = PinId;
    Property.Reserved = 0;
    Ret = DeviceIoControl(Filter, IOCTL_KS_PROPERTY, &Property, sizeof(Property), Data, Size, &Bytes, NULL);
    if (Returned)
        *Returned = Bytes;
    return Ret;
}

static void CheckIdentifierList(HANDLE Filter, ULONG PinId, ULONG Id, const GUID *Set, ULONG Expected, const char *What)
{
    BYTE Buffer[sizeof(KSMULTIPLE_ITEM) + 8 * sizeof(KSIDENTIFIER)];
    PKSMULTIPLE_ITEM Item = (PKSMULTIPLE_ITEM)Buffer;
    PKSIDENTIFIER Identifier = (PKSIDENTIFIER)(Item + 1);
    ULONG Returned = 0;

    ZeroMemory(Buffer, sizeof(Buffer));
    ok(GetPinProperty(Filter, PinId, Id, Buffer, sizeof(Buffer), &Returned), "pin %lu %s error %lu\n", PinId, What, GetLastError());
    ok(Returned == sizeof(KSMULTIPLE_ITEM) + sizeof(KSIDENTIFIER), "pin %lu %s returned %lu\n", PinId, What, Returned);
    ok(Item->Count == 1 && Item->Size == sizeof(KSMULTIPLE_ITEM) + sizeof(KSIDENTIFIER),
       "pin %lu %s count %lu size %lu\n", PinId, What, Item->Count, Item->Size);
    if (Item->Count < 1 || Returned < sizeof(KSMULTIPLE_ITEM) + sizeof(KSIDENTIFIER))
        return;
    ok(IsEqualGUID(&Identifier->Set, Set) && Identifier->Id == Expected && !Identifier->Flags,
       "pin %lu %s id %lu flags 0x%lx\n", PinId, What, Identifier->Id, Identifier->Flags);
}

static BOOL PinIoctl(HANDLE Pin, PVOID In, ULONG InSize, PVOID Out, ULONG OutSize, PULONG Returned)
{
    OVERLAPPED Overlapped;
    ULONG Bytes = 0;
    BOOL Ret;

    ZeroMemory(&Overlapped, sizeof(Overlapped));
    Overlapped.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    Ret = DeviceIoControl(Pin, IOCTL_KS_PROPERTY, In, InSize, Out, OutSize, &Bytes, &Overlapped);
    if (!Ret && GetLastError() == ERROR_IO_PENDING)
        Ret = GetOverlappedResult(Pin, &Overlapped, &Bytes, TRUE);
    CloseHandle(Overlapped.hEvent);
    if (Returned)
        *Returned = Bytes;
    return Ret;
}

static BOOL GetPosition(HANDLE Pin, PKSAUDIO_POSITION Position)
{
    KSPROPERTY Property;
    ULONG Returned = 0;
    BOOL Ret;

    Property.Set = PropsetAudio;
    Property.Id = KSPROPERTY_AUDIO_POSITION;
    Property.Flags = KSPROPERTY_TYPE_GET;
    Position->PlayOffset = Position->WriteOffset = 0xdeadbeef;
    Ret = PinIoctl(Pin, &Property, sizeof(Property), Position, sizeof(*Position), &Returned);
    if (Ret)
        ok(Returned == sizeof(*Position), "AUDIO_POSITION returned %lu\n", Returned);
    return Ret;
}

static void CheckStoppedPosition(HANDLE Pin, const char *When)
{
    KSAUDIO_POSITION Position;

    ok(GetPosition(Pin, &Position), "AUDIO_POSITION %s error %lu\n", When, GetLastError());
    ok(Position.PlayOffset == 0 && Position.WriteOffset == 0, "AUDIO_POSITION %s play %I64u write %I64u\n",
       When, Position.PlayOffset, Position.WriteOffset);
}

static BOOL SetPinState(HANDLE Pin, KSSTATE State)
{
    KSPROPERTY Property;

    Property.Set = PropsetConnection;
    Property.Id = KSPROPERTY_CONNECTION_STATE;
    Property.Flags = KSPROPERTY_TYPE_SET;
    return PinIoctl(Pin, &Property, sizeof(Property), &State, sizeof(State), NULL);
}

static ULONG GetFifoSize(HANDLE Pin)
{
    KSPROPERTY Property;
    KSRTAUDIO_HWLATENCY Latency;
    ULONG Returned = 0;

    Property.Set = PropsetRtAudio;
    Property.Id = KSPROPERTY_RTAUDIO_HWLATENCY;
    Property.Flags = KSPROPERTY_TYPE_GET;
    ZeroMemory(&Latency, sizeof(Latency));
    ok(PinIoctl(Pin, &Property, sizeof(Property), &Latency, sizeof(Latency), &Returned), "HWLATENCY error %lu\n", GetLastError());
    ok(Returned == sizeof(Latency), "HWLATENCY returned %lu\n", Returned);
    ok(Latency.FifoSize != 0, "a stream with a buffer has no FIFO\n");
    trace("FIFO %lu chipset %lu codec %lu\n", Latency.FifoSize, Latency.ChipsetDelay, Latency.CodecDelay);
    return Latency.FifoSize;
}

static void TestStatesWithoutBuffer(HANDLE Pin)
{
    static const KSSTATE States[] = { KSSTATE_ACQUIRE, KSSTATE_PAUSE, KSSTATE_RUN };
    ULONG Index;

    for (Index = 0; Index < ARRAY_SIZE(States); Index++)
    {
        SetLastError(0xdeadbeef);
        ok(!SetPinState(Pin, States[Index]), "state %d without a buffer succeeded\n", States[Index]);
        ok(GetLastError() == ERROR_BAD_COMMAND, "state %d without a buffer error %lu\n", States[Index], GetLastError());
    }
    ok(SetPinState(Pin, KSSTATE_STOP), "STOP without a buffer error %lu\n", GetLastError());
}

static void TestPosition(HANDLE Pin, KSPIN_DATAFLOW DataFlow, PKSDATAFORMAT_WAVEFORMATEX Format)
{
    const ULONG Frame = Format->WaveFormatEx.nBlockAlign;
    KSRTAUDIO_BUFFER_PROPERTY_WITH_NOTIFICATION BufferProperty;
    KSRTAUDIO_HWREGISTER_PROPERTY RegisterProperty;
    KSRTAUDIO_HWREGISTER Register;
    KSRTAUDIO_BUFFER Buffer;
    KSAUDIO_POSITION Position;
    ULONG Returned = 0, FifoSize;
    ULONGLONG Reserved;

    SetLastError(0xdeadbeef);
    ok(!GetPosition(Pin, &Position), "AUDIO_POSITION without a buffer succeeded\n");
    ok(GetLastError() == ERROR_INVALID_FUNCTION, "AUDIO_POSITION without a buffer error %lu\n", GetLastError());

    ZeroMemory(&BufferProperty, sizeof(BufferProperty));
    BufferProperty.Property.Set = PropsetRtAudio;
    BufferProperty.Property.Id = KSPROPERTY_RTAUDIO_BUFFER_WITH_NOTIFICATION;
    BufferProperty.Property.Flags = KSPROPERTY_TYPE_GET;
    BufferProperty.RequestedBufferSize = 2 * 480 * 4;
    BufferProperty.NotificationCount = 2;
    ZeroMemory(&Buffer, sizeof(Buffer));
    ok(PinIoctl(Pin, &BufferProperty, sizeof(BufferProperty), &Buffer, sizeof(Buffer), &Returned),
       "BUFFER_WITH_NOTIFICATION error %lu\n", GetLastError());
    ok(Returned == sizeof(Buffer) && Buffer.BufferAddress && Buffer.ActualBufferSize,
       "BUFFER_WITH_NOTIFICATION returned %lu address %p size %lu\n", Returned, Buffer.BufferAddress, Buffer.ActualBufferSize);
    if (!Buffer.ActualBufferSize)
        return;
    CheckStoppedPosition(Pin, "after buffer");
    FifoSize = GetFifoSize(Pin);

    ZeroMemory(&RegisterProperty, sizeof(RegisterProperty));
    RegisterProperty.Property.Set = PropsetRtAudio;
    RegisterProperty.Property.Id = KSPROPERTY_RTAUDIO_POSITIONREGISTER;
    RegisterProperty.Property.Flags = KSPROPERTY_TYPE_SET;
    SetLastError(0xdeadbeef);
    ok(!PinIoctl(Pin, &RegisterProperty, sizeof(RegisterProperty), &Register, sizeof(Register), NULL),
       "POSITIONREGISTER set succeeded\n");
    ok(GetLastError() == ERROR_NOT_FOUND, "POSITIONREGISTER set error %lu\n", GetLastError());

    ok(SetPinState(Pin, KSSTATE_ACQUIRE), "ACQUIRE error %lu\n", GetLastError());
    CheckStoppedPosition(Pin, "in ACQUIRE");
    ok(SetPinState(Pin, KSSTATE_PAUSE), "PAUSE error %lu\n", GetLastError());
    CheckStoppedPosition(Pin, "in PAUSE");
    ok(SetPinState(Pin, KSSTATE_RUN), "RUN error %lu\n", GetLastError());
    Sleep(50);
    ok(GetPosition(Pin, &Position), "AUDIO_POSITION in RUN error %lu\n", GetLastError());
    ok(Position.PlayOffset < Buffer.ActualBufferSize && Position.WriteOffset < Buffer.ActualBufferSize,
       "AUDIO_POSITION in RUN play %I64u write %I64u of %lu\n", Position.PlayOffset, Position.WriteOffset, Buffer.ActualBufferSize);
    trace("RUN flow %d play %I64u write %I64u of %lu\n", DataFlow, Position.PlayOffset, Position.WriteOffset, Buffer.ActualBufferSize);
    if (DataFlow == KSPIN_DATAFLOW_IN)
        Reserved = Position.WriteOffset + Buffer.ActualBufferSize - Position.PlayOffset;
    else
        Reserved = Position.PlayOffset + Buffer.ActualBufferSize - Position.WriteOffset;
    Reserved %= Buffer.ActualBufferSize;
    ok(Position.PlayOffset % Frame == 0 && Position.WriteOffset % Frame == 0, "flow %d: play %I64u write %I64u split a frame\n",
       DataFlow, Position.PlayOffset, Position.WriteOffset);
    /* A capture reports nothing to read until the link has passed the FIFO */
    ok((Reserved + Frame > FifoSize && Reserved < FifoSize + Frame) ||
       (DataFlow == KSPIN_DATAFLOW_OUT && Position.WriteOffset == 0 && Position.PlayOffset <= FifoSize),
       "flow %d: %I64u bytes between the offsets, the FIFO has %lu\n", DataFlow, Reserved, FifoSize);
    ok(SetPinState(Pin, KSSTATE_PAUSE), "PAUSE after RUN error %lu\n", GetLastError());
    CheckStoppedPosition(Pin, "in PAUSE after RUN");
    ok(SetPinState(Pin, KSSTATE_ACQUIRE), "ACQUIRE after RUN error %lu\n", GetLastError());
    CheckStoppedPosition(Pin, "in ACQUIRE after RUN");
    ok(SetPinState(Pin, KSSTATE_PAUSE), "PAUSE again error %lu\n", GetLastError());
    CheckStoppedPosition(Pin, "in PAUSE again");
    ok(SetPinState(Pin, KSSTATE_ACQUIRE), "ACQUIRE again error %lu\n", GetLastError());
    ok(SetPinState(Pin, KSSTATE_STOP), "STOP error %lu\n", GetLastError());
    CheckStoppedPosition(Pin, "after STOP");
}

static void SetShortFormat(HANDLE Pin, ULONG Length)
{
    KSPROPERTY Property;
    SYSTEM_INFO System;
    PKSDATAFORMAT Format;
    DWORD Old;
    BYTE *Pages;

    GetSystemInfo(&System);
    Pages = VirtualAlloc(NULL, 2 * System.dwPageSize, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    ok(Pages != NULL, "VirtualAlloc error %lu\n", GetLastError());
    if (!Pages)
        return;
    VirtualProtect(Pages + System.dwPageSize, System.dwPageSize, PAGE_NOACCESS, &Old);
    Format = (PKSDATAFORMAT)(Pages + System.dwPageSize - Length);
    Format->FormatSize = sizeof(KSDATAFORMAT_WAVEFORMATEX);

    Property.Set = PropsetConnection;
    Property.Id = KSPROPERTY_CONNECTION_DATAFORMAT;
    Property.Flags = KSPROPERTY_TYPE_SET;
    ok(!PinIoctl(Pin, &Property, sizeof(Property), Format, Length, NULL),
       "DATAFORMAT set with a %lu byte buffer for a %lu byte format succeeded\n", Length, Format->FormatSize);
    VirtualFree(Pages, 0, MEM_RELEASE);
}

static BOOL NotificationEvent(HANDLE Pin, ULONG Id, HANDLE Event)
{
    KSRTAUDIO_NOTIFICATION_EVENT_PROPERTY Property;

    ZeroMemory(&Property, sizeof(Property));
    Property.Property.Set = PropsetRtAudio;
    Property.Property.Id = Id;
    Property.Property.Flags = KSPROPERTY_TYPE_GET;
    Property.NotificationEvent = Event;
    return PinIoctl(Pin, &Property, sizeof(Property), NULL, 0, NULL);
}

static BOOL StartWithEvent(HANDLE Pin, HANDLE Event)
{
    KSRTAUDIO_BUFFER_PROPERTY_WITH_NOTIFICATION Property;
    KSRTAUDIO_BUFFER Buffer = { 0 };
    ULONG i;

    ZeroMemory(&Property, sizeof(Property));
    Property.Property.Set = PropsetRtAudio;
    Property.Property.Id = KSPROPERTY_RTAUDIO_BUFFER_WITH_NOTIFICATION;
    Property.Property.Flags = KSPROPERTY_TYPE_GET;
    Property.RequestedBufferSize = 2 * 480 * 4;
    Property.NotificationCount = 2;
    ok(PinIoctl(Pin, &Property, sizeof(Property), &Buffer, sizeof(Buffer), NULL), "buffer error %lu\n", GetLastError());
    /* Something faint that a recording can tell from silence */
    for (i = 0; i < Buffer.ActualBufferSize / sizeof(SHORT); i++)
        ((SHORT *)Buffer.BufferAddress)[i] = i & 64 ? 64 : -64;
    ok(NotificationEvent(Pin, KSPROPERTY_RTAUDIO_REGISTER_NOTIFICATION_EVENT, Event), "register error %lu\n", GetLastError());
    ok(SetPinState(Pin, KSSTATE_ACQUIRE), "ACQUIRE error %lu\n", GetLastError());
    ok(SetPinState(Pin, KSSTATE_PAUSE), "PAUSE error %lu\n", GetLastError());
    ok(SetPinState(Pin, KSSTATE_RUN), "RUN error %lu\n", GetLastError());
    return WaitForSingleObject(Event, 2000) == WAIT_OBJECT_0;
}

static void StopPin(HANDLE Pin)
{
    ok(SetPinState(Pin, KSSTATE_PAUSE), "PAUSE error %lu\n", GetLastError());
    ok(SetPinState(Pin, KSSTATE_ACQUIRE), "ACQUIRE error %lu\n", GetLastError());
    ok(SetPinState(Pin, KSSTATE_STOP), "STOP error %lu\n", GetLastError());
}

static DWORD CreatePin(HANDLE Filter, ULONG PinId, ULONG InterfaceId, KSPIN_DATAFLOW DataFlow, BOOL Position, HANDLE *Opened)
{
    struct
    {
        KSPIN_CONNECT Connect;
        KSDATAFORMAT_WAVEFORMATEX Format;
    } Request;
    HANDLE Pin = NULL;
    DWORD Error;

    ZeroMemory(&Request, sizeof(Request));
    Request.Connect.Interface.Set = InterfaceSetStandard;
    Request.Connect.Interface.Id = InterfaceId;
    Request.Connect.Medium.Set = MediumSetStandard;
    Request.Connect.Medium.Id = KSMEDIUM_TYPE_ANYINSTANCE;
    Request.Connect.PinId = PinId;
    Request.Connect.Priority.PriorityClass = KSPRIORITY_NORMAL;
    Request.Connect.Priority.PrioritySubClass = 1;
    Request.Format.DataFormat.FormatSize = sizeof(Request.Format);
    Request.Format.DataFormat.SampleSize = 4;
    Request.Format.DataFormat.MajorFormat = FormatTypeAudio;
    Request.Format.DataFormat.SubFormat = FormatSubtypePcm;
    Request.Format.DataFormat.Specifier = FormatSpecifierWfx;
    Request.Format.WaveFormatEx.wFormatTag = WAVE_FORMAT_PCM;
    Request.Format.WaveFormatEx.nChannels = 2;
    Request.Format.WaveFormatEx.nSamplesPerSec = 48000;
    Request.Format.WaveFormatEx.wBitsPerSample = 16;
    Request.Format.WaveFormatEx.nBlockAlign = 4;
    Request.Format.WaveFormatEx.nAvgBytesPerSec = 192000;
    Error = pKsCreatePin(Filter, &Request.Connect, GENERIC_READ | GENERIC_WRITE, &Pin);
    if (!Error)
    {
        ok(Pin != NULL && Pin != INVALID_HANDLE_VALUE, "pin handle %p\n", Pin);
        if (Position)
        {
            SetShortFormat(Pin, 2 * sizeof(ULONG));
            SetShortFormat(Pin, sizeof(KSDATAFORMAT));
            TestStatesWithoutBuffer(Pin);
            TestPosition(Pin, DataFlow, &Request.Format);
        }
        if (Opened)
            *Opened = Pin;
        else
            CloseHandle(Pin);
    }
    return Error;
}

/* A program that ends while it plays closes its pin with the event still registered */
static void TestEventOfClosedPin(HANDLE Filter, ULONG PinId, KSPIN_DATAFLOW DataFlow)
{
    HANDLE Closed, Event, Pin = NULL;

    Closed = CreateEventW(NULL, TRUE, FALSE, NULL);
    Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(CreatePin(Filter, PinId, KSINTERFACE_STANDARD_LOOPED_STREAMING, DataFlow, FALSE, &Pin) == ERROR_SUCCESS, "no first pin\n");
    if (Pin)
    {
        ok(StartWithEvent(Pin, Closed), "the first pin's event is not signaled\n");
        StopPin(Pin);
        CloseHandle(Pin);
    }
    ResetEvent(Closed);

    Pin = NULL;
    ok(CreatePin(Filter, PinId, KSINTERFACE_STANDARD_LOOPED_STREAMING, DataFlow, FALSE, &Pin) == ERROR_SUCCESS, "no second pin\n");
    if (Pin)
    {
        ok(StartWithEvent(Pin, Event), "the second pin's event is not signaled\n");
        ok(WaitForSingleObject(Closed, 200) == WAIT_TIMEOUT, "the second pin signals the closed pin's event\n");
        StopPin(Pin);
        ok(NotificationEvent(Pin, KSPROPERTY_RTAUDIO_UNREGISTER_NOTIFICATION_EVENT, Event), "unregister error %lu\n", GetLastError());
        CloseHandle(Pin);
    }
    CloseHandle(Event);
    CloseHandle(Closed);
}

/* The topology filter behind the bridge pin, and its mute node */
static HANDLE OpenMute(HANDLE Filter, ULONG BridgeId, PULONG Node)
{
    static const GUID PropsetTopology = { STATIC_KSPROPSETID_Topology }, MuteType = { STATIC_KSNODETYPE_MUTE };
    BYTE Buffer[sizeof(KSPIN_PHYSICALCONNECTION) + 512 * sizeof(WCHAR)];
    PKSPIN_PHYSICALCONNECTION Connection = (PKSPIN_PHYSICALCONNECTION)Buffer;
    struct { KSMULTIPLE_ITEM Header; GUID Types[16]; } Nodes;
    KSPROPERTY Property = { 0 };
    HANDLE Topology;

    ZeroMemory(Buffer, sizeof(Buffer));
    if (!GetPinProperty(Filter, BridgeId, KSPROPERTY_PIN_PHYSICALCONNECTION, Buffer, sizeof(Buffer) - sizeof(WCHAR), NULL))
        return NULL;
    Connection->SymbolicLinkName[1] = L'\\';
    Topology = CreateFileW(Connection->SymbolicLinkName, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
    ok(Topology != INVALID_HANDLE_VALUE, "open %ls error %lu\n", Connection->SymbolicLinkName, GetLastError());
    if (Topology == INVALID_HANDLE_VALUE)
        return NULL;
    Property.Set = PropsetTopology;
    Property.Id = KSPROPERTY_TOPOLOGY_NODES;
    Property.Flags = KSPROPERTY_TYPE_GET;
    ZeroMemory(&Nodes, sizeof(Nodes));
    ok(PinIoctl(Topology, &Property, sizeof(Property), &Nodes, sizeof(Nodes), NULL), "TOPOLOGY_NODES error %lu\n", GetLastError());
    for (*Node = 0; *Node < Nodes.Header.Count && *Node < _countof(Nodes.Types); ++*Node)
    {
        if (IsEqualGUID(&Nodes.Types[*Node], &MuteType))
            return Topology;
    }
    CloseHandle(Topology);
    return NULL;
}

static void SetMute(HANDLE Topology, ULONG Node, BOOL Mute)
{
    KSNODEPROPERTY_AUDIO_CHANNEL Property;

    ZeroMemory(&Property, sizeof(Property));
    Property.NodeProperty.Property.Set = PropsetAudio;
    Property.NodeProperty.Property.Id = KSPROPERTY_AUDIO_MUTE;
    Property.NodeProperty.Property.Flags = KSPROPERTY_TYPE_SET | KSPROPERTY_TYPE_TOPOLOGY;
    Property.NodeProperty.NodeId = Node;
    for (Property.Channel = 0; Property.Channel < 2; Property.Channel++)
        ok(PinIoctl(Topology, &Property, sizeof(Property), &Mute, sizeof(Mute), NULL), "mute %d of channel %ld error %lu\n", Mute, Property.Channel, GetLastError());
}

/* A muted device goes on with its buffer, else whoever plays would wait for ever */
static void TestMutedStream(HANDLE Filter, ULONG PinId, KSPIN_DATAFLOW DataFlow)
{
    static const BOOL Phases[] = { TRUE, FALSE, TRUE, FALSE };
    HANDLE Event, Pin = NULL, Topology;
    ULONG Node, Phase, Period;

    Topology = OpenMute(Filter, !PinId, &Node);
    if (!Topology)
    {
        skip("no mute node\n");
        return;
    }
    Event = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(CreatePin(Filter, PinId, KSINTERFACE_STANDARD_LOOPED_STREAMING, DataFlow, FALSE, &Pin) == ERROR_SUCCESS, "no pin\n");
    if (Pin)
    {
        SetMute(Topology, Node, Phases[0]);
        ok(StartWithEvent(Pin, Event), "flow %d: a muted stream does not start\n", DataFlow);
        for (Phase = 0; Phase < _countof(Phases); Phase++)
        {
            SetMute(Topology, Node, Phases[Phase]);
            for (Period = 0; Period < 10 && WaitForSingleObject(Event, 2000) == WAIT_OBJECT_0; Period++)
                ;
            ok(Period == 10, "flow %d: the stream stops after %lu periods with mute %d\n", DataFlow, Period, Phases[Phase]);
        }
        StopPin(Pin);
        ok(NotificationEvent(Pin, KSPROPERTY_RTAUDIO_UNREGISTER_NOTIFICATION_EVENT, Event), "unregister error %lu\n", GetLastError());
        CloseHandle(Pin);
    }
    CloseHandle(Event);
    CloseHandle(Topology);
}

static void TestFilter(const WCHAR *Path)
{
    HANDLE Filter;
    ULONG Pins = 0, PinId, Sinks = 0;

    Filter = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
                         FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OVERLAPPED, NULL);
    ok(Filter != INVALID_HANDLE_VALUE, "open %ls error %lu\n", Path, GetLastError());
    if (Filter == INVALID_HANDLE_VALUE)
        return;

    ok(GetPinProperty(Filter, 0, KSPROPERTY_PIN_CTYPES, &Pins, sizeof(Pins), NULL), "CTYPES error %lu\n", GetLastError());
    for (PinId = 0; PinId < Pins; PinId++)
    {
        KSPIN_COMMUNICATION Communication = KSPIN_COMMUNICATION_NONE;
        KSPIN_DATAFLOW DataFlow = 0;
        BOOL Streaming;

        ok(GetPinProperty(Filter, PinId, KSPROPERTY_PIN_COMMUNICATION, &Communication, sizeof(Communication), NULL),
           "pin %lu COMMUNICATION error %lu\n", PinId, GetLastError());
        Streaming = Communication == KSPIN_COMMUNICATION_SINK || Communication == KSPIN_COMMUNICATION_BOTH;
        CheckIdentifierList(Filter, PinId, KSPROPERTY_PIN_INTERFACES, &InterfaceSetStandard,
                            Streaming ? KSINTERFACE_STANDARD_LOOPED_STREAMING : KSINTERFACE_STANDARD_STREAMING, "interfaces");
        CheckIdentifierList(Filter, PinId, KSPROPERTY_PIN_MEDIUMS, &MediumSetStandard, KSMEDIUM_TYPE_ANYINSTANCE, "mediums");
        if (!Streaming)
            continue;
        Sinks++;
        ok(GetPinProperty(Filter, PinId, KSPROPERTY_PIN_DATAFLOW, &DataFlow, sizeof(DataFlow), NULL), "pin %lu DATAFLOW error %lu\n",
           PinId, GetLastError());
        ok(CreatePin(Filter, PinId, KSINTERFACE_STANDARD_STREAMING, DataFlow, FALSE, NULL) == ERROR_NO_MATCH,
           "pin %lu standard streaming did not fail with ERROR_NO_MATCH\n", PinId);
        ok(CreatePin(Filter, PinId, KSINTERFACE_STANDARD_LOOPED_STREAMING, DataFlow, TRUE, NULL) == ERROR_SUCCESS,
           "pin %lu looped streaming failed\n", PinId);
        TestEventOfClosedPin(Filter, PinId, DataFlow);
        TestMutedStream(Filter, PinId, DataFlow);
    }
    ok(Sinks == 1, "%ls has %lu streaming pins\n", Path, Sinks);
    CloseHandle(Filter);
}

START_TEST(WaveRTPin)
{
    SP_DEVICE_INTERFACE_DATA Interface, Alias;
    BYTE Buffer[sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W) + 1024 * sizeof(WCHAR)];
    PSP_DEVICE_INTERFACE_DETAIL_DATA_W Detail = (PSP_DEVICE_INTERFACE_DETAIL_DATA_W)Buffer;
    HMODULE KsUser;
    HDEVINFO Set;
    DWORD Index, Filters = 0;

    KsUser = LoadLibraryW(L"ksuser.dll");
    ok(KsUser != NULL, "ksuser.dll error %lu\n", GetLastError());
    if (!KsUser)
        return;
    pKsCreatePin = (void *)GetProcAddress(KsUser, "KsCreatePin");
    ok(pKsCreatePin != NULL, "KsCreatePin missing\n");
    if (!pKsCreatePin)
        return;

    Set = SetupDiGetClassDevsW(&CategoryAudio, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    ok(Set != INVALID_HANDLE_VALUE, "SetupDiGetClassDevs error %lu\n", GetLastError());
    if (Set == INVALID_HANDLE_VALUE)
        return;
    Interface.cbSize = sizeof(Interface);
    for (Index = 0; SetupDiEnumDeviceInterfaces(Set, NULL, &CategoryAudio, Index, &Interface); Index++)
    {
        Alias.cbSize = sizeof(Alias);
        if (!SetupDiGetDeviceInterfaceAlias(Set, &Interface, &CategoryRealtime, &Alias) || !(Alias.Flags & SPINT_ACTIVE))
            continue;
        Detail->cbSize = sizeof(*Detail);
        if (!SetupDiGetDeviceInterfaceDetailW(Set, &Interface, Detail, sizeof(Buffer), NULL, NULL))
            continue;
        trace("%ls\n", Detail->DevicePath);
        TestFilter(Detail->DevicePath);
        Filters++;
    }
    SetupDiDestroyDeviceInfoList(Set);
    if (!Filters)
        skip("no WaveRT audio filter\n");
    FreeLibrary(KsUser);
}
