/*
 * PROJECT:     LiberNT Kernel-Mode Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Contract of the port class library: helper objects, ports, and what they ask of a miniport driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "PcTest.hpp"

static const GUID GroupId = { STATICGUIDOF(KSPROPSETID_Connection) };

/* ---- Helper objects ---- */

class CTestSink : public IServiceSink, public CUnknown
{
public:
    LONG Calls;
    KIRQL Irql;
    KEVENT Event;

    DECLARE_STD_UNKNOWN();

    CTestSink() : CUnknown(NULL), Calls(0), Irql(0)
    {
        KeInitializeEvent(&Event, NotificationEvent, FALSE);
    }

    ~CTestSink()
    {
        KavLog(PctStreamGone, 1);
    }

    STDMETHODIMP_(void) RequestService()
    {
        Irql = KeGetCurrentIrql();
        InterlockedIncrement(&Calls);
        KeSetEvent(&Event, IO_NO_INCREMENT, FALSE);
    }
};

STDMETHODIMP_(NTSTATUS)
CTestSink::NonDelegatingQueryInterface(
    _In_ REFIID InterfaceId,
    _COM_Outptr_ PVOID *Interface)
{
    if (!IsEqualGUIDAligned(InterfaceId, IID_IServiceSink))
        return CUnknown::NonDelegatingQueryInterface(InterfaceId, Interface);
    *Interface = static_cast<IServiceSink *>(this);
    AddRef();
    return STATUS_SUCCESS;
}

START_TEST(PcServiceGroup)
{
    PSERVICEGROUP Group = NULL;
    PSERVICESINK AsSink = NULL;
    LARGE_INTEGER Limit;
    CTestSink *Sink;

    KavClear();
    Limit.QuadPart = -50000000LL;
    ok_eq_hex(PcNewServiceGroup(&Group, NULL), STATUS_SUCCESS);
    if (skip(Group != NULL, "No service group\n"))
        return;
    ok_eq_hex(Group->QueryInterface(IID_IServiceSink, reinterpret_cast<PVOID *>(&AsSink)), STATUS_SUCCESS);
    if (AsSink != NULL)
        AsSink->Release();
    Sink = new(NonPagedPoolNx, PCT_TAG) CTestSink();
    if (Sink == NULL)
        return;
    Sink->AddRef();

    /* The group keeps a reference, and calls its members at dispatch level */
    ok_eq_hex(Group->AddMember(Sink), STATUS_SUCCESS);
    Group->RequestService();
    ok_eq_hex(KeWaitForSingleObject(&Sink->Event, Executive, KernelMode, FALSE, &Limit), STATUS_SUCCESS);
    ok_eq_long(Sink->Calls, 1L);
    ok_eq_int(Sink->Irql, DISPATCH_LEVEL);
    Group->RemoveMember(Sink);
    KavExpectNothing();
    Group->RequestService();
    KeFlushQueuedDpcs();
    ok_eq_long(Sink->Calls, 1L);
    ok_eq_hex(Group->AddMember(Sink), STATUS_SUCCESS);
    Sink->Release();
    KavExpectNothing();
    ok_eq_ulong(Group->Release(), 0UL);
    KavExpect({ PctStreamGone, 1 });
}

START_TEST(PcTime)
{
    ULONGLONG First, Second;

    First = PcGetTimeInterval(0);
    ok(First != 0, "No time\n");
    Second = PcGetTimeInterval(0);
    ok(Second >= First, "The time went back\n");
    ok(PcGetTimeInterval(First) < GTI_SECONDS(10), "More than ten seconds have passed\n");
}

static struct
{
    CM_RESOURCE_LIST List;
    CM_PARTIAL_RESOURCE_DESCRIPTOR More[2];
} TestResources;

START_TEST(PcResources)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Partial = TestResources.List.List[0].PartialResourceList.PartialDescriptors;
    PRESOURCELIST List = NULL, Sub = NULL, Empty = NULL;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Found;

    RtlZeroMemory(&TestResources, sizeof(TestResources));
    TestResources.List.Count = 1;
    TestResources.List.List[0].InterfaceType = PCIBus;
    TestResources.List.List[0].PartialResourceList.Version = 1;
    TestResources.List.List[0].PartialResourceList.Revision = 1;
    TestResources.List.List[0].PartialResourceList.Count = 3;
    Partial[0].Type = CmResourceTypePort;
    Partial[0].u.Port.Start.LowPart = 0x300;
    Partial[0].u.Port.Length = 16;
    Partial[1].Type = CmResourceTypeInterrupt;
    Partial[1].u.Interrupt.Vector = 5;
    Partial[2].Type = CmResourceTypePort;
    Partial[2].u.Port.Start.LowPart = 0x400;
    Partial[2].u.Port.Length = 8;

    ok_eq_hex(PcNewResourceList(&List, NULL, PagedPool, &TestResources.List, &TestResources.List), STATUS_SUCCESS);
    if (skip(List != NULL, "No resource list\n"))
        return;
    ok_eq_ulong(List->NumberOfEntries(), 3UL);
    ok_eq_ulong(List->NumberOfPorts(), 2UL);
    ok_eq_ulong(List->NumberOfInterrupts(), 1UL);
    ok_eq_ulong(List->NumberOfEntriesOfType(CmResourceTypeDma), 0UL);
    Found = List->FindTranslatedPort(1);
    ok(Found != NULL && Found->u.Port.Start.LowPart == 0x400, "The second port\n");
    ok_eq_pointer(List->FindTranslatedPort(2), NULL);
    Found = List->FindUntranslatedInterrupt(0);
    ok(Found != NULL && Found->u.Interrupt.Vector == 5, "The interrupt\n");
    ok(List->TranslatedList() != &TestResources.List, "The list was not copied\n");

    /* A part of the list takes a window of a resource */
    ok_eq_hex(PcNewResourceSublist(&Sub, NULL, PagedPool, List, 2), STATUS_SUCCESS);
    if (Sub != NULL)
    {
        ok_eq_ulong(Sub->NumberOfEntries(), 0UL);
        ok_eq_hex(Sub->AddPortFromParent(List, 0), STATUS_SUCCESS);
        ok_eq_hex(Sub->AddEntryFromParent(List, CmResourceTypeInterrupt, 0), STATUS_SUCCESS);
        ok_eq_hex(Sub->AddPortFromParent(List, 1), STATUS_INSUFFICIENT_RESOURCES);
        ok_eq_ulong(Sub->NumberOfEntries(), 2UL);
        ok_eq_ulong(Sub->NumberOfPorts(), 1UL);
        ok_eq_ulong(List->NumberOfEntries(), 3UL);
        Sub->Release();
    }
    ok_eq_hex(PcNewResourceList(&Empty, NULL, PagedPool, NULL, NULL), STATUS_SUCCESS);
    if (Empty != NULL)
    {
        ok_eq_ulong(Empty->NumberOfEntries(), 0UL);
        Empty->Release();
    }
    ok_eq_ulong(List->Release(), 0UL);
}

static
VOID
CheckInterface(
    _In_ PUNKNOWN Object,
    _In_ REFIID InterfaceId,
    _In_ NTSTATUS Expected,
    _In_ ULONG Line)
{
    PUNKNOWN Interface = NULL;
    NTSTATUS Status;

    Status = Object->QueryInterface(InterfaceId, reinterpret_cast<PVOID *>(&Interface));
    ok(Status == Expected, "Line %lu: 0x%lx, expected 0x%lx\n", Line, Status, Expected);
    if (NT_SUCCESS(Status) && Interface != NULL)
        Interface->Release();
}

#define HAS(Object, Id) CheckInterface(Object, Id, STATUS_SUCCESS, __LINE__)

START_TEST(PcPorts)
{
    static const GUID EventPort = { 0xb7902fe9, 0xfb0a, 0x11d1, { 0x81, 0xb0, 0x00, 0x60, 0x08, 0x33, 0x16, 0xc1 } };
    static const GUID EventPortInterface = { 0xc096df9c, 0xfb09, 0x11d1, { 0x81, 0xb0, 0x00, 0x60, 0x08, 0x33, 0x16, 0xc1 } };
    const GUID *Classes[] = { &CLSID_PortTopology, &CLSID_PortWaveRT, &CLSID_PortWaveCyclic, &CLSID_PortWavePci, &CLSID_PortMidi, &EventPort };
    const GUID *Interfaces[] = { &IID_IPortTopology, &IID_IPortWaveRT, &IID_IPortWaveCyclic, &IID_IPortWavePci, &IID_IPortMidi, &EventPortInterface };
    PPORTCLSVERSION Version;
    PPORT Port;
    ULONG i, j;

    ok_eq_hex(PcNewPort(&Port, GroupId), STATUS_NOT_FOUND);
    for (i = 0; i < RTL_NUMBER_OF(Classes); i++)
    {
        Port = NULL;
        ok_eq_hex(PcNewPort(&Port, *Classes[i]), STATUS_SUCCESS);
        if (skip(Port != NULL, "No port %lu\n", i))
            continue;
        HAS(Port, IID_IUnknown);
        HAS(Port, IID_IPort);
        for (j = 0; j < RTL_NUMBER_OF(Interfaces); j++)
            CheckInterface(Port, *Interfaces[j], i == j || (i >= 4 && j >= 4) ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER, 10000 * (i + 1) + j);
        HAS(Port, IID_IPortEvents);
        HAS(Port, IID_IDrmPort);
        HAS(Port, IID_IDrmPort2);
        HAS(Port, IID_IUnregisterSubdevice);
        HAS(Port, IID_IUnregisterPhysicalConnection);
        HAS(Port, IID_IPortClsPower);

        /* Only streams that share their buffer take part in these */
        CheckInterface(Port, IID_IPortClsPnp, i == 1 ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER, __LINE__);
        CheckInterface(Port, IID_IPortClsRuntimePower, i == 1 ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER, __LINE__);
        CheckInterface(Port, IID_IPortClsEtwHelper, i == 1 ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER, __LINE__);
        CheckInterface(Port, IID_IPortClsStreamResourceManager, i == 1 ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER, __LINE__);
        CheckInterface(Port, IID_IPortClsStreamResourceManager2, i == 1 ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER, __LINE__);
        Version = NULL;
        ok_eq_hex(Port->QueryInterface(IID_IPortClsVersion, reinterpret_cast<PVOID *>(&Version)), STATUS_SUCCESS);
        if (Version != NULL)
        {
            ok_eq_ulong(Version->GetVersion(), static_cast<ULONG>(kVersionWindowsLonghorn));
            Version->Release();
        }
        Port->Release();
    }
}

/* ---- WaveRT ---- */

static KSAUDIO_POSITION StreamPosition;

class CTestStreamRT : public IMiniportWaveRTStreamNotification, public CUnknown
{
public:
    PPORTWAVERTSTREAM Port;

    DECLARE_STD_UNKNOWN();

    CTestStreamRT(_In_ PPORTWAVERTSTREAM PortStream) : CUnknown(NULL), Port(PortStream)
    {
        Port->AddRef();
    }

    ~CTestStreamRT()
    {
        KavLog(PctStreamGone, 0);
        Port->Release();
    }

    STDMETHODIMP_(NTSTATUS) SetFormat(_In_ PKSDATAFORMAT DataFormat)
    {
        KavLog(PctFormat, reinterpret_cast<PKSDATAFORMAT_WAVEFORMATEX>(DataFormat)->WaveFormatEx.nSamplesPerSec);
        return STATUS_SUCCESS;
    }

    STDMETHODIMP_(NTSTATUS) SetState(_In_ KSSTATE State)
    {
        KavLog(PctState, State);
        return STATUS_SUCCESS;
    }

    STDMETHODIMP_(NTSTATUS) GetPosition(_Out_ PKSAUDIO_POSITION Position)
    {
        KavLog(PctPosition, 0);
        *Position = StreamPosition;
        return STATUS_SUCCESS;
    }

    NTSTATUS Allocate(_In_ ULONG Size, _Out_ PMDL *Mdl, _Out_ PULONG Actual, _Out_ PULONG Offset, _Out_ MEMORY_CACHING_TYPE *CacheType)
    {
        PHYSICAL_ADDRESS Highest;

        Highest.QuadPart = MAXULONG;
        *Mdl = Port->AllocatePagesForMdl(Highest, Size);
        *Actual = Size;
        *Offset = 0;
        *CacheType = MmCached;
        return *Mdl != NULL ? STATUS_SUCCESS : STATUS_INSUFFICIENT_RESOURCES;
    }

    STDMETHODIMP_(NTSTATUS) AllocateAudioBuffer(_In_ ULONG RequestedSize, _Out_ PMDL *AudioBufferMdl, _Out_ ULONG *ActualSize, _Out_ ULONG *OffsetFromFirstPage,
                                                _Out_ MEMORY_CACHING_TYPE *CacheType)
    {
        KavLog(PctAllocate, 0);
        return Allocate(RequestedSize, AudioBufferMdl, ActualSize, OffsetFromFirstPage, CacheType);
    }

    STDMETHODIMP_(VOID) FreeAudioBuffer(_In_opt_ PMDL AudioBufferMdl, _In_ ULONG BufferSize)
    {
        KavLog(PctFree, BufferSize);
        Port->FreePagesFromMdl(AudioBufferMdl);
    }

    STDMETHODIMP_(VOID) GetHWLatency(_Out_ KSRTAUDIO_HWLATENCY *hwLatency)
    {
        hwLatency->FifoSize = 1;
        hwLatency->ChipsetDelay = 2;
        hwLatency->CodecDelay = 3;
    }

    STDMETHODIMP_(NTSTATUS) GetPositionRegister(_Out_ KSRTAUDIO_HWREGISTER *Register)
    {
        UNREFERENCED_PARAMETER(Register);
        return STATUS_NOT_IMPLEMENTED;
    }

    STDMETHODIMP_(NTSTATUS) GetClockRegister(_Out_ KSRTAUDIO_HWREGISTER *Register)
    {
        UNREFERENCED_PARAMETER(Register);
        return STATUS_NOT_IMPLEMENTED;
    }

    STDMETHODIMP_(NTSTATUS) AllocateBufferWithNotification(_In_ ULONG NotificationCount, _In_ ULONG RequestedSize, _Out_ PMDL *AudioBufferMdl, _Out_ ULONG *ActualSize,
                                                           _Out_ ULONG *OffsetFromFirstPage, _Out_ MEMORY_CACHING_TYPE *CacheType)
    {
        KavLog(PctAllocate, NotificationCount);
        return Allocate(RequestedSize, AudioBufferMdl, ActualSize, OffsetFromFirstPage, CacheType);
    }

    STDMETHODIMP_(VOID) FreeBufferWithNotification(_In_ PMDL AudioBufferMdl, _In_ ULONG BufferSize)
    {
        KavLog(PctFree, BufferSize);
        Port->FreePagesFromMdl(AudioBufferMdl);
    }

    STDMETHODIMP_(NTSTATUS) RegisterNotificationEvent(_In_ PKEVENT NotificationEvent)
    {
        KavLog(PctRegister, NotificationEvent != NULL);
        return STATUS_SUCCESS;
    }

    STDMETHODIMP_(NTSTATUS) UnregisterNotificationEvent(_In_ PKEVENT NotificationEvent)
    {
        KavLog(PctUnregister, NotificationEvent != NULL);
        return STATUS_SUCCESS;
    }
};

STDMETHODIMP_(NTSTATUS)
CTestStreamRT::NonDelegatingQueryInterface(
    _In_ REFIID InterfaceId,
    _COM_Outptr_ PVOID *Interface)
{
    if (!IsEqualGUIDAligned(InterfaceId, IID_IMiniportWaveRTStream) && !IsEqualGUIDAligned(InterfaceId, IID_IMiniportWaveRTStreamNotification))
        return CUnknown::NonDelegatingQueryInterface(InterfaceId, Interface);
    *Interface = static_cast<IMiniportWaveRTStreamNotification *>(this);
    AddRef();
    return STATUS_SUCCESS;
}

class CTestWaveRT : public IMiniportWaveRT, public CUnknown
{
public:
    DECLARE_STD_UNKNOWN();

    CTestWaveRT() : CUnknown(NULL)
    {
    }

    ~CTestWaveRT()
    {
    }

    TEST_MINIPORT_BASICS()

    STDMETHODIMP_(NTSTATUS) Init(_In_ PUNKNOWN UnknownAdapter, _In_ PRESOURCELIST ResourceList, _In_ PPORTWAVERT Port)
    {
        KavLog(PctInit, (UnknownAdapter == NULL) | (ResourceList != NULL) << 1 | (Port != NULL) << 2);
        return STATUS_SUCCESS;
    }

    STDMETHODIMP_(NTSTATUS) NewStream(_Out_ PMINIPORTWAVERTSTREAM *Stream, _In_ PPORTWAVERTSTREAM PortStream, _In_ ULONG Pin, _In_ BOOLEAN Capture, _In_ PKSDATAFORMAT DataFormat)
    {
        CTestStreamRT *Object = new(NonPagedPoolNx, PCT_TAG) CTestStreamRT(PortStream);

        KavLog(PctNewStream, Pin << 1 | Capture);
        *Stream = Object;
        if (Object == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;

        /* The port leaves it to the miniport driver to look at the format, whatever the data ranges say */
        if (reinterpret_cast<PKSDATAFORMAT_WAVEFORMATEX>(DataFormat)->WaveFormatEx.nSamplesPerSec != 48000)
        {
            delete Object;
            *Stream = NULL;
            return STATUS_NO_MATCH;
        }
        Object->AddRef();
        return STATUS_SUCCESS;
    }

    STDMETHODIMP_(NTSTATUS) GetDeviceDescription(_Out_ PDEVICE_DESCRIPTION DmaDeviceDescription)
    {
        RtlZeroMemory(DmaDeviceDescription, sizeof(*DmaDeviceDescription));
        DmaDeviceDescription->Version = DEVICE_DESCRIPTION_VERSION;
        DmaDeviceDescription->Master = TRUE;
        DmaDeviceDescription->ScatterGather = TRUE;
        DmaDeviceDescription->Dma32BitAddresses = TRUE;
        DmaDeviceDescription->InterfaceType = PCIBus;
        DmaDeviceDescription->MaximumLength = MAXULONG;
        return STATUS_SUCCESS;
    }
};

TEST_QUERY(CTestWaveRT, IMiniportWaveRT)

static
NTSTATUS
StartWaveRT(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PRESOURCELIST ResourceList)
{
    return InstallTest<CTestWaveRT, IMiniportWaveRT>(CLSID_PortWaveRT, DeviceObject, Irp, ResourceList);
}

START_TEST(PcWaveRT)
{
    static const ULONGLONG Positions[][2] = { { 0, 0 }, { 1, 4 }, { 128, 128 }, { 131, 132 }, { 4092, 4092 }, { 4093, 0 }, { 5000, 904 } };
    KSRTAUDIO_BUFFER_PROPERTY_WITH_NOTIFICATION Request;
    KSAUDIO_PRESENTATION_POSITION Presentation;
    KSRTAUDIO_SETWRITEPACKET_INFO Write = { 0 };
    KSRTAUDIO_GETREADPACKET_INFO Read;
    KSDATAFORMAT_WAVEFORMATEX Format;
    KSRTAUDIO_HWLATENCY Latency;
    KSAUDIO_POSITION Position;
    KSRTAUDIO_BUFFER Buffer;
    KAV_FILE Filter, Pin;
    ULONG Returned, i;
    KSSTATE State;
    BOOL Support;

    if (!AdapterBegin(StartWaveRT, &Filter))
    {
        AdapterEnd(&Filter);
        return;
    }
    KavExpect({ PctAdapterStart, 0 }, { PctInit, 7 });
    CheckFilter(&Filter, KSINTERFACE_STANDARD_LOOPED_STREAMING);
    KavExpectNothing();
    ok_eq_hex(WaveConnect(&Filter, PIN_STREAM, KSINTERFACE_STANDARD_STREAMING, 48000, &Pin), STATUS_NO_MATCH);
    KavExpectNothing();
    ok_eq_hex(WaveConnect(&Filter, PIN_STREAM, KSINTERFACE_STANDARD_LOOPED_STREAMING, 96000, &Pin), STATUS_NO_MATCH);
    KavExpect({ PctNewStream, PIN_STREAM << 1 }, { PctStreamGone, 0 });
    ok_eq_hex(WaveConnect(&Filter, PIN_STREAM, KSINTERFACE_STANDARD_LOOPED_STREAMING, 48000, &Pin), STATUS_SUCCESS);
    if (!skip(Pin.Object != NULL, "The pin does not open\n"))
    {
        KAV_FILE Second;

        KavExpect({ PctNewStream, PIN_STREAM << 1 });
        CheckAutomation(&Filter, &Pin);
        ok_eq_hex(WaveConnect(&Filter, PIN_STREAM, KSINTERFACE_STANDARD_LOOPED_STREAMING, 48000, &Second), STATUS_INSUFFICIENT_RESOURCES);
        KavExpectNothing();

        ok_eq_hex(KavProperty(&Pin, &RtAudioSetId, KSPROPERTY_RTAUDIO_QUERY_NOTIFICATION_SUPPORT, KSPROPERTY_TYPE_GET, 0, &Support, sizeof(Support), &Returned), STATUS_SUCCESS);
        ok_eq_int(Support, TRUE);
        ok_eq_hex(KavProperty(&Pin, &RtAudioSetId, KSPROPERTY_RTAUDIO_HWLATENCY, KSPROPERTY_TYPE_GET, 0, &Latency, sizeof(Latency), &Returned), STATUS_SUCCESS);
        ok_eq_ulong(Latency.FifoSize, 1UL);
        ok_eq_ulong(Latency.CodecDelay, 3UL);

        /* This stream has no packets */
        ok_eq_hex(KavProperty(&Pin, &RtAudioSetId, KSPROPERTY_RTAUDIO_PACKETCOUNT, KSPROPERTY_TYPE_GET, 0, &Returned, sizeof(Returned), NULL), STATUS_NOT_FOUND);
        ok_eq_hex(KavProperty(&Pin, &RtAudioSetId, KSPROPERTY_RTAUDIO_PRESENTATION_POSITION, KSPROPERTY_TYPE_GET, 0, &Presentation, sizeof(Presentation), NULL), STATUS_NOT_FOUND);
        ok_eq_hex(KavProperty(&Pin, &RtAudioSetId, KSPROPERTY_RTAUDIO_GETREADPACKET, KSPROPERTY_TYPE_GET, 0, &Read, sizeof(Read), NULL), STATUS_NOT_FOUND);
        ok_eq_hex(KavProperty(&Pin, &RtAudioSetId, KSPROPERTY_RTAUDIO_SETWRITEPACKET, KSPROPERTY_TYPE_SET, 0, &Write, sizeof(Write), NULL), STATUS_NOT_FOUND);

        /* Before there is a buffer the format can change */
        WaveFormat(&Format, 44100);
        ok_eq_hex(KavProperty(&Pin, &KSPROPSETID_Connection, KSPROPERTY_CONNECTION_DATAFORMAT, KSPROPERTY_TYPE_SET, 0, &Format, sizeof(Format), NULL), STATUS_SUCCESS);
        KavExpect({ PctFormat, 44100 });
        RtlZeroMemory(&Format, sizeof(Format));
        ok_eq_hex(KavProperty(&Pin, &KSPROPSETID_Connection, KSPROPERTY_CONNECTION_DATAFORMAT, KSPROPERTY_TYPE_GET, 0, &Format, sizeof(Format), &Returned), STATUS_SUCCESS);
        ok_eq_ulong(Format.WaveFormatEx.nSamplesPerSec, 44100UL);
        ok_eq_hex(KavProperty(&Pin, &AudioSetId, KSPROPERTY_AUDIO_POSITION, KSPROPERTY_TYPE_GET, 0, &Position, sizeof(Position), &Returned), STATUS_INVALID_DEVICE_REQUEST);
        KavExpectNothing();

        RtlZeroMemory(&Request, sizeof(Request));
        Request.Property.Set = RtAudioSetId;
        Request.Property.Id = KSPROPERTY_RTAUDIO_BUFFER_WITH_NOTIFICATION;
        Request.Property.Flags = KSPROPERTY_TYPE_GET;
        Request.RequestedBufferSize = 4096;
        Request.NotificationCount = 2;
        RtlZeroMemory(&Buffer, sizeof(Buffer));
        ok_eq_hex(KsSynchronousIoControlDevice(Pin.Object, KernelMode, IOCTL_KS_PROPERTY, &Request, sizeof(Request), &Buffer, sizeof(Buffer), &Returned), STATUS_SUCCESS);
        ok_eq_ulong(Returned, static_cast<ULONG>(sizeof(Buffer)));
        ok(Buffer.BufferAddress != NULL, "No address\n");
        ok_eq_ulong(Buffer.ActualBufferSize, 4096UL);
        KavExpect({ PctAllocate, 2 });
        ok_eq_hex(KsSynchronousIoControlDevice(Pin.Object, KernelMode, IOCTL_KS_PROPERTY, &Request, sizeof(Request), &Buffer, sizeof(Buffer), &Returned), STATUS_INVALID_PARAMETER);
        KavExpectNothing();
        ok_eq_hex(KavProperty(&Pin, &KSPROPSETID_Connection, KSPROPERTY_CONNECTION_DATAFORMAT, KSPROPERTY_TYPE_SET, 0, &Format, sizeof(Format), NULL), STATUS_INVALID_DEVICE_STATE);
        KavExpectNothing();

        /* The position is the next whole frame in the buffer, in every state */
        for (i = 0; i < RTL_NUMBER_OF(Positions); i++)
        {
            StreamPosition.PlayOffset = StreamPosition.WriteOffset = Positions[i][0];
            ok_eq_hex(KavProperty(&Pin, &AudioSetId, KSPROPERTY_AUDIO_POSITION, KSPROPERTY_TYPE_GET, 0, &Position, sizeof(Position), &Returned), STATUS_SUCCESS);
            ok(Position.PlayOffset == Positions[i][1] && Position.WriteOffset == Positions[i][1], "%I64u gives %I64u and %I64u\n", Positions[i][0], Position.PlayOffset, Position.WriteOffset);
        }
        StreamPosition.PlayOffset = 130;
        StreamPosition.WriteOffset = 258;
        KavClear();

        /* The miniport driver goes through every state */
        ok_eq_hex(KavSetState(&Pin, KSSTATE_RUN), STATUS_SUCCESS);
        KavExpect({ PctState, KSSTATE_ACQUIRE }, { PctState, KSSTATE_PAUSE }, { PctState, KSSTATE_RUN });
        ok_eq_hex(KavProperty(&Pin, &AudioSetId, KSPROPERTY_AUDIO_POSITION, KSPROPERTY_TYPE_GET, 0, &Position, sizeof(Position), &Returned), STATUS_SUCCESS);
        ok_eq_ulonglong(Position.PlayOffset, 132ULL);
        ok_eq_ulonglong(Position.WriteOffset, 260ULL);
        KavClear();
        State = KSSTATE_STOP;
        ok_eq_hex(KavProperty(&Pin, &KSPROPSETID_Connection, KSPROPERTY_CONNECTION_STATE, KSPROPERTY_TYPE_GET, 0, &State, sizeof(State), &Returned), STATUS_SUCCESS);
        ok_eq_int(State, KSSTATE_RUN);
        KavClose(&Pin);
        KavExpect({ PctState, KSSTATE_PAUSE }, { PctState, KSSTATE_ACQUIRE }, { PctState, KSSTATE_STOP }, { PctFree, 4096 }, { PctStreamGone, 0 });
    }
    AdapterEnd(&Filter);
}
