/*
 * PROJECT:     LiberNT Kernel-Mode Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An adapter device for the tests of the port drivers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "PcTest.hpp"

const GUID AudioSetId = { STATICGUIDOF(KSPROPSETID_Audio) };
const GUID RtAudioSetId = { STATICGUIDOF(KSPROPSETID_RtAudio) };
static const GUID UnknownSetId = { 0x8c2f6e4d, 0xa075, 0x414c, { 0xad, 0x93, 0x4f, 0x50, 0x61, 0x72, 0x83, 0x51 } };

static PCT_START *OnStart;
static PPORTEVENTS PortEvents;

static
NTSTATUS
NTAPI
AdapterStart(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PRESOURCELIST ResourceList)
{
    KavLog(PctAdapterStart, ResourceList != NULL ? ResourceList->NumberOfEntries() : MAXULONG);
    return OnStart(DeviceObject, Irp, ResourceList);
}

static
NTSTATUS
NTAPI
AdapterAdd(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PDEVICE_OBJECT PhysicalDeviceObject)
{
    PVOID *Extension;
    NTSTATUS Status;
    ULONG i;

    Status = PcAddAdapterDevice(DriverObject, PhysicalDeviceObject, AdapterStart, 2, 0);
    if (!NT_SUCCESS(Status))
        return Status;

    /* Adapter drivers look the device and the routine up here, and keep pointers of their own behind them */
    Extension = static_cast<PVOID *>(DriverObject->DeviceObject->DeviceExtension);
    ok_eq_pointer(Extension[2], PhysicalDeviceObject);
    ok_eq_pointer(Extension[3], reinterpret_cast<PVOID>(AdapterStart));
    for (i = 4; i < 8; i++)
        ok_eq_pointer(Extension[i], NULL);
    return Status;
}

static
NTSTATUS
NTAPI
AdapterEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    UNICODE_STRING Path = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services\\Kmtest");

    UNREFERENCED_PARAMETER(RegistryPath);
    Kav.Object = DriverObject;
    return PcInitializeAdapterDriver(DriverObject, &Path, AdapterAdd);
}

static WCHAR SubdeviceName[] = L"Wave";

START_TEST(PcAdapter)
{
    PDEVICE_OBJECT Device = NULL;

    if (KavCreateDriver(AdapterEntry))
    {
        ok_eq_hex(PcGetPhysicalDeviceObject(Kav.Object->DeviceObject, &Device), STATUS_SUCCESS);
        ok_eq_pointer(Device, Kav.Pdo);
    }
    KavDelete();
}

static
VOID
AskInterface(
    _Out_ PIO_STACK_LOCATION IoStack,
    _In_ USHORT Version)
{
    IoStack->MajorFunction = IRP_MJ_PNP;
    IoStack->MinorFunction = IRP_MN_QUERY_INTERFACE;
    IoStack->Parameters.QueryInterface.InterfaceType = &AudioSetId;
    IoStack->Parameters.QueryInterface.Version = Version;
}

/* Sends a request that is written in the next stack location, and in the current one if it has one; returns the version that arrives */
static
USHORT
Forward(
    _In_ BOOLEAN Current,
    _In_ KSSTACK_USE StackUse)
{
    PDEVICE_OBJECT Device = Kav.Object->DeviceObject;
    NTSTATUS Status;
    CHAR Location;
    PIRP Irp;

    Irp = IoAllocateIrp(static_cast<CCHAR>(Device->StackSize + (Current ? 1 : 0)), FALSE);
    if (skip(Irp != NULL, "There is no memory\n"))
        return 0;
    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    if (Current)
    {
        IoSetNextIrpStackLocation(Irp);
        AskInterface(IoGetCurrentIrpStackLocation(Irp), 1);
    }
    AskInterface(IoGetNextIrpStackLocation(Irp), 2);
    Location = Irp->CurrentLocation;
    RtlZeroMemory(&Kav.Asked, sizeof(Kav.Asked));
    if (StackUse == KsStackReuseCurrentLocation)
        Status = PcForwardIrpSynchronous(Device, Irp);
    else
        Status = KsForwardAndCatchIrp(Kav.LowerDevice, Irp, NULL, StackUse);
    ok_eq_hex(Status, STATUS_NOT_SUPPORTED);
    ok_eq_hex(Irp->IoStatus.Status, STATUS_NOT_SUPPORTED);
    ok_eq_int(Irp->CurrentLocation, Location);
    IoFreeIrp(Irp);
    ok_eq_uint(Kav.Asked.MajorFunction, IRP_MJ_PNP);
    ok_eq_uint(Kav.Asked.MinorFunction, IRP_MN_QUERY_INTERFACE);
    return Kav.Asked.Parameters.QueryInterface.Version;
}

/* A driver may forward a request of its own, which has no current stack location yet */
START_TEST(PcForward)
{
    if (KavCreateDriver(AdapterEntry))
    {
        ok_eq_uint(Forward(TRUE, KsStackReuseCurrentLocation), 1);
        ok_eq_uint(Forward(FALSE, KsStackReuseCurrentLocation), 2);
        ok_eq_uint(Forward(TRUE, KsStackCopyToNewLocation), 1);
        ok_eq_uint(Forward(TRUE, KsStackUseNewLocation), 2);
        ok_eq_uint(Forward(FALSE, KsStackUseNewLocation), 2);
    }
    KavDelete();
}

static struct
{
    PKTHREAD Sender;
    PKTHREAD Starter;
    KIRQL Irql;
    NTSTATUS Sent;
    NTSTATUS Result;
    ULONG Starts;
    KEVENT Returned;
} Queued;

static
NTSTATUS
NTAPI
QueuedDispatch(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    NTSTATUS Status;

    if (IoGetCurrentIrpStackLocation(Irp)->MinorFunction != IRP_MN_START_DEVICE)
        return PcDispatchIrp(DeviceObject, Irp);
    Queued.Sender = KeGetCurrentThread();
    Status = PcDispatchIrp(DeviceObject, Irp);
    Queued.Sent = Status;
    KeSetEvent(&Queued.Returned, IO_NO_INCREMENT, FALSE);
    return Status;
}

/* The start of a thread of its own goes on once the request has been sent */
static
NTSTATUS
QueuedStart(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PRESOURCELIST ResourceList)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Irp);
    UNREFERENCED_PARAMETER(ResourceList);

    Queued.Starts++;
    Queued.Starter = KeGetCurrentThread();
    Queued.Irql = KeGetCurrentIrql();
    if (Queued.Starter != Queued.Sender)
        KeWaitForSingleObject(&Queued.Returned, Executive, KernelMode, FALSE, NULL);
    return Queued.Result;
}

static
NTSTATUS
NTAPI
QueuedEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    NTSTATUS Status = AdapterEntry(DriverObject, RegistryPath);

    DriverObject->MajorFunction[IRP_MJ_PNP] = QueuedDispatch;
    return Status;
}

static
VOID
CheckQueuedStart(
    _In_ NTSTATUS Result)
{
    RtlZeroMemory(&Queued, sizeof(Queued));
    KeInitializeEvent(&Queued.Returned, NotificationEvent, FALSE);
    Queued.Result = Result;
    OnStart = QueuedStart;
    KavUseBus = TRUE;
    if (KavCreateDriver(QueuedEntry))
    {
        KavExpectNothing();
        ok_eq_hex(KavStartDevice(), Result);
        ok_eq_uint(Queued.Starts, 1);
        ok_eq_hex(Queued.Sent, STATUS_PENDING);
        ok(Queued.Starter != Queued.Sender, "The start routine runs in the thread that sent the request\n");
        ok_eq_uint(Queued.Irql, PASSIVE_LEVEL);
    }
    KavDelete();
}

/* The start routine of an adapter driver does not hold up the sender of the request */
START_TEST(PcStart)
{
    CheckQueuedStart(STATUS_SUCCESS);
    CheckQueuedStart(STATUS_DEVICE_CONFIGURATION_ERROR);
}

BOOLEAN
AdapterRun(
    _In_ PCT_START *Start)
{
    NTSTATUS Status;

    OnStart = Start;
    KavUseBus = TRUE;
    if (!KavCreateDriver(AdapterEntry))
        return FALSE;
    KavExpectNothing();
    Status = KavStartDevice();
    ok_eq_hex(Status, STATUS_SUCCESS);
    return !skip(NT_SUCCESS(Status), "The device does not start\n");
}

BOOLEAN
AdapterBegin(
    _In_ PCT_START *Start,
    _Out_ PKAV_FILE Filter)
{
    UNICODE_STRING Name;

    RtlZeroMemory(Filter, sizeof(*Filter));
    if (!AdapterRun(Start))
        return FALSE;
    RtlInitUnicodeString(&Name, SubdeviceName);
    ok_eq_hex(KavOpenName(&Name, Filter), STATUS_SUCCESS);
    return !skip(Filter->Object != NULL, "The filter does not open\n");
}

VOID
AdapterEnd(
    _Inout_ PKAV_FILE Filter)
{
    KavClose(Filter);
    KavDelete();
}

NTSTATUS
AdapterInstall(
    _In_ REFCLSID ClassId,
    _In_ PUNKNOWN Miniport,
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PRESOURCELIST ResourceList)
{
    PPORT Port = NULL;
    NTSTATUS Status;

    Status = PcNewPort(&Port, ClassId);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = Port->Init(DeviceObject, Irp, Miniport, NULL, ResourceList);
    ok_eq_hex(Status, STATUS_SUCCESS);
    PortEvents = NULL;
    if (NT_SUCCESS(Status) && NT_SUCCESS(Port->QueryInterface(IID_IPortEvents, reinterpret_cast<PVOID *>(&PortEvents))))
        PortEvents->Release();
    if (NT_SUCCESS(Status))
    {
        Status = PcRegisterSubdevice(DeviceObject, SubdeviceName, Port);
        ok_eq_hex(Status, STATUS_SUCCESS);
    }
    Port->Release();
    return Status;
}

typedef struct _WAVE_CONNECT
{
    KSPIN_CONNECT Connect;
    KSDATAFORMAT_WAVEFORMATEX Format;
} WAVE_CONNECT, *PWAVE_CONNECT;

VOID
WaveFormat(
    _Out_ PKSDATAFORMAT_WAVEFORMATEX Format,
    _In_ ULONG Rate)
{
    static const GUID TypeAudio = { STATICGUIDOF(KSDATAFORMAT_TYPE_AUDIO) };
    static const GUID SubtypePcm = { STATICGUIDOF(KSDATAFORMAT_SUBTYPE_PCM) };
    static const GUID SpecifierWave = { STATICGUIDOF(KSDATAFORMAT_SPECIFIER_WAVEFORMATEX) };

    RtlZeroMemory(Format, sizeof(*Format));
    Format->DataFormat.FormatSize = sizeof(*Format);
    Format->DataFormat.SampleSize = 4;
    Format->DataFormat.MajorFormat = TypeAudio;
    Format->DataFormat.SubFormat = SubtypePcm;
    Format->DataFormat.Specifier = SpecifierWave;
    Format->WaveFormatEx.wFormatTag = WAVE_FORMAT_PCM;
    Format->WaveFormatEx.nChannels = 2;
    Format->WaveFormatEx.nSamplesPerSec = Rate;
    Format->WaveFormatEx.nAvgBytesPerSec = Rate * 4;
    Format->WaveFormatEx.nBlockAlign = 4;
    Format->WaveFormatEx.wBitsPerSample = 16;
}

NTSTATUS
WaveConnect(
    _In_ const KAV_FILE *Filter,
    _In_ ULONG PinId,
    _In_ ULONG Interface,
    _In_ ULONG Rate,
    _Out_ PKAV_FILE File)
{
    WAVE_CONNECT Request;
    NTSTATUS Status;

    RtlZeroMemory(File, sizeof(*File));
    RtlZeroMemory(&Request, sizeof(Request));
    Request.Connect.Interface.Set = KSINTERFACESETID_Standard;
    Request.Connect.Interface.Id = Interface;
    Request.Connect.Medium.Set = KSMEDIUMSETID_Standard;
    Request.Connect.PinId = PinId;
    Request.Connect.Priority.PriorityClass = KSPRIORITY_NORMAL;
    Request.Connect.Priority.PrioritySubClass = 1;
    WaveFormat(&Request.Format, Rate);
    Status = KsCreatePin(Filter->Handle, &Request.Connect, GENERIC_READ | GENERIC_WRITE, &File->Handle);
    if (!NT_SUCCESS(Status))
    {
        File->Handle = NULL;
        return Status;
    }
    return ObReferenceObjectByHandle(File->Handle, 0, *IoFileObjectType, KernelMode, reinterpret_cast<PVOID *>(&File->Object), NULL);
}

static KSDATARANGE_AUDIO WaveRange =
{
    {
        {
            sizeof(KSDATARANGE_AUDIO), 0, 0, 0, { STATICGUIDOF(KSDATAFORMAT_TYPE_AUDIO) }, { STATICGUIDOF(KSDATAFORMAT_SUBTYPE_PCM) },
            { STATICGUIDOF(KSDATAFORMAT_SPECIFIER_WAVEFORMATEX) }
        }
    },
    2, 16, 16, 44100, 48000
};
static KSDATARANGE BridgeRange =
{
    {
        sizeof(KSDATARANGE), 0, 0, 0, { STATICGUIDOF(KSDATAFORMAT_TYPE_AUDIO) }, { STATICGUIDOF(KSDATAFORMAT_SUBTYPE_ANALOG) },
        { STATICGUIDOF(KSDATAFORMAT_SPECIFIER_NONE) }
    }
};
static PKSDATARANGE WaveRanges[] = { &WaveRange.DataRange };
static PKSDATARANGE BridgeRanges[] = { &BridgeRange };

/* Properties of the miniport driver: one of the filter and one of each pin */
#define PROPERTY_OF_FILTER 1
#define PROPERTY_OF_STREAM 2
#define PROPERTY_OF_BRIDGE 3
static const GUID OwnSetId = { 0x8c2f6e4d, 0xa075, 0x414c, { 0xad, 0x93, 0x4f, 0x50, 0x61, 0x72, 0x83, 0x52 } };

static
NTSTATUS
NTAPI
OwnProperty(
    _In_ PPCPROPERTY_REQUEST Request)
{
    const BOOLEAN OfPin = Request->PropertyItem->Id != PROPERTY_OF_FILTER;

    ok_eq_hex(Request->Verb, static_cast<ULONG>(KSPROPERTY_TYPE_GET));
    ok_eq_hex(Request->Node, MAXULONG);
    ok_eq_ulong(Request->InstanceSize, static_cast<ULONG>(sizeof(KSP_PIN) - sizeof(KSPROPERTY)));
    ok_bool_true(Request->MajorTarget != NULL, "The miniport driver");
    ok_eq_bool(Request->MinorTarget != NULL, OfPin);
    if (Request->ValueSize < sizeof(ULONG))
        return STATUS_BUFFER_TOO_SMALL;
    *static_cast<PULONG>(Request->Value) = *static_cast<PULONG>(Request->Instance) << 8 | Request->PropertyItem->Id;
    Request->ValueSize = sizeof(ULONG);
    return STATUS_SUCCESS;
}

static PCPROPERTY_ITEM FilterProperties[] = { { &OwnSetId, PROPERTY_OF_FILTER, PCPROPERTY_ITEM_FLAG_GET, OwnProperty } };
static PCPROPERTY_ITEM StreamProperties[] = { { &OwnSetId, PROPERTY_OF_STREAM, PCPROPERTY_ITEM_FLAG_GET, OwnProperty } };
static PCPROPERTY_ITEM BridgeProperties[] = { { &OwnSetId, PROPERTY_OF_BRIDGE, PCPROPERTY_ITEM_FLAG_GET, OwnProperty } };

static ULONG EventPin;

static
NTSTATUS
NTAPI
OwnEvent(
    _In_ PPCEVENT_REQUEST Request)
{
    ok_bool_true(Request->MajorTarget != NULL, "The miniport driver");
    ok_bool_true(Request->MinorTarget == NULL, "No stream");
    ok_bool_true(Request->EventEntry != NULL, "The entry");
    ok_eq_hex(Request->Node, Request->Verb == PCEVENT_VERB_ADD ? EventPin : MAXULONG);
    if (Request->Verb == PCEVENT_VERB_ADD)
        PortEvents->AddEventToEventList(Request->EventEntry);
    return STATUS_SUCCESS;
}

static PCEVENT_ITEM FilterEvents[] = { { &OwnSetId, PROPERTY_OF_FILTER, KSEVENT_TYPE_ENABLE | KSEVENT_TYPE_BASICSUPPORT, OwnEvent } };
DEFINE_PCAUTOMATION_TABLE_PROP_EVENT(FilterAutomation, FilterProperties, FilterEvents);
DEFINE_PCAUTOMATION_TABLE_PROP(StreamAutomation, StreamProperties);
DEFINE_PCAUTOMATION_TABLE_PROP(BridgeAutomation, BridgeProperties);

static PCPIN_DESCRIPTOR WavePins[] =
{
    { 1, 1, 0, &StreamAutomation, { 0, NULL, 0, NULL, 1, WaveRanges, KSPIN_DATAFLOW_IN, KSPIN_COMMUNICATION_SINK, NULL, NULL, { 0 } } },
    { 0, 0, 0, &BridgeAutomation, { 0, NULL, 0, NULL, 1, BridgeRanges, KSPIN_DATAFLOW_OUT, KSPIN_COMMUNICATION_NONE, NULL, NULL, { 0 } } }
};
static PCCONNECTION_DESCRIPTOR WaveConnections[] = { { PCFILTER_NODE, PIN_STREAM, PCFILTER_NODE, PIN_BRIDGE } };
PCFILTER_DESCRIPTOR WaveFilter =
{
    0, &FilterAutomation, sizeof(PCPIN_DESCRIPTOR), RTL_NUMBER_OF(WavePins), WavePins, sizeof(PCNODE_DESCRIPTOR), 0, NULL, RTL_NUMBER_OF(WaveConnections), WaveConnections, 0, NULL
};

VOID
CheckFilter(
    _In_ const KAV_FILE *Filter,
    _In_ ULONG Interface)
{
    DECLSPEC_ALIGN(8) UCHAR Buffer[512];
    PKSMULTIPLE_ITEM List = reinterpret_cast<PKSMULTIPLE_ITEM>(Buffer);
    PKSIDENTIFIER Identifier = reinterpret_cast<PKSIDENTIFIER>(List + 1);
    PKSDATAFORMAT_WAVEFORMATEX Wave = reinterpret_cast<PKSDATAFORMAT_WAVEFORMATEX>(Buffer);
    KSPIN_CINSTANCES Instances;
    ULONG Value, Returned;

    ok_eq_hex(KavProperty(Filter, &KSPROPSETID_Pin, KSPROPERTY_PIN_CTYPES, KSPROPERTY_TYPE_GET, 0, &Value, sizeof(Value), &Returned), STATUS_SUCCESS);
    ok_eq_ulong(Value, 2UL);
    ok_eq_hex(KavProperty(Filter, &KSPROPSETID_Pin, KSPROPERTY_PIN_CINSTANCES, KSPROPERTY_TYPE_GET, PIN_STREAM, &Instances, sizeof(Instances), &Returned), STATUS_SUCCESS);
    ok_eq_ulong(Instances.PossibleCount, 1UL);
    ok_eq_ulong(Instances.CurrentCount, 0UL);
    ok_eq_hex(KavProperty(Filter, &KSPROPSETID_Pin, KSPROPERTY_PIN_GLOBALCINSTANCES, KSPROPERTY_TYPE_GET, PIN_STREAM, &Instances, sizeof(Instances), &Returned), STATUS_SUCCESS);
    ok_eq_ulong(Instances.PossibleCount, 1UL);
    ok_eq_hex(KavProperty(Filter, &KSPROPSETID_Pin, KSPROPERTY_PIN_NECESSARYINSTANCES, KSPROPERTY_TYPE_GET, PIN_STREAM, &Value, sizeof(Value), &Returned), STATUS_SUCCESS);
    ok_eq_ulong(Value, 0UL);
    ok_eq_hex(KavProperty(Filter, &KSPROPSETID_Pin, KSPROPERTY_PIN_CTYPES + 99, KSPROPERTY_TYPE_GET, 0, &Value, sizeof(Value), &Returned), STATUS_NOT_FOUND);
    ok_eq_hex(KavProperty(Filter, &UnknownSetId, 0, KSPROPERTY_TYPE_GET, 0, &Value, sizeof(Value), &Returned), STATUS_PROPSET_NOT_FOUND);

    RtlZeroMemory(Buffer, sizeof(Buffer));
    ok_eq_hex(KavProperty(Filter, &KSPROPSETID_Pin, KSPROPERTY_PIN_INTERFACES, KSPROPERTY_TYPE_GET, PIN_STREAM, Buffer, sizeof(Buffer), &Returned), STATUS_SUCCESS);
    trace("Interfaces of the stream pin: %lu, the first is %lu\n", List->Count, Identifier->Id);
    if (Interface != MAXULONG)
    {
        ok_eq_ulong(List->Count, 1UL);
        ok_eq_ulong(Identifier->Id, Interface);
    }
    RtlZeroMemory(Buffer, sizeof(Buffer));
    ok_eq_hex(KavProperty(Filter, &KSPROPSETID_Topology, KSPROPERTY_TOPOLOGY_CATEGORIES, KSPROPERTY_TYPE_GET, 0, Buffer, sizeof(Buffer), &Returned), STATUS_SUCCESS);

    /* A filter without categories gets those of its port */
    ok_eq_ulong(List->Count, Interface == KSINTERFACE_STANDARD_LOOPED_STREAMING ? 4UL : 3UL);
    ok(IsEqualGUIDAligned(reinterpret_cast<const GUID *>(List + 1)[0], KSCATEGORY_AUDIO), "The first category\n");
    ok(IsEqualGUIDAligned(reinterpret_cast<const GUID *>(List + 1)[1], KSCATEGORY_RENDER), "The second category\n");
    ok(IsEqualGUIDAligned(reinterpret_cast<const GUID *>(List + 1)[2], KSCATEGORY_CAPTURE), "The third category\n");
    if (List->Count == 4)
        ok(IsEqualGUIDAligned(reinterpret_cast<const GUID *>(List + 1)[3], KSCATEGORY_REALTIME), "The fourth category\n");
    RtlZeroMemory(Buffer, sizeof(Buffer));
    ok_eq_hex(KavProperty(Filter, &KSPROPSETID_Topology, KSPROPERTY_TOPOLOGY_CONNECTIONS, KSPROPERTY_TYPE_GET, 0, Buffer, sizeof(Buffer), &Returned), STATUS_SUCCESS);
    ok_eq_ulong(List->Count, 1UL);

    /* The format is looked for by the port when the miniport driver does not do it */
    {
        struct
        {
            KSP_PIN Pin;
            KSMULTIPLE_ITEM List;
            KSDATARANGE_AUDIO Range;
        } Request;
        ULONG Bytes = 0;

        RtlZeroMemory(&Request, sizeof(Request));
        Request.Pin.Property.Set = KSPROPSETID_Pin;
        Request.Pin.Property.Id = KSPROPERTY_PIN_DATAINTERSECTION;
        Request.Pin.Property.Flags = KSPROPERTY_TYPE_GET;
        Request.Pin.PinId = PIN_STREAM;
        Request.List.Size = sizeof(Request.List) + sizeof(Request.Range);
        Request.List.Count = 1;
        Request.Range = WaveRange;
        Request.Range.MinimumSampleFrequency = 8000;
        Request.Range.MaximumSampleFrequency = 46000;
        RtlZeroMemory(Buffer, sizeof(Buffer));
        ok_eq_hex(KsSynchronousIoControlDevice(Filter->Object, KernelMode, IOCTL_KS_PROPERTY, &Request, sizeof(Request), Buffer, sizeof(Buffer), &Bytes), STATUS_SUCCESS);
        trace("The port chooses %lu bytes: tag %u, %u channels, %lu Hz, %u bits\n", Bytes, Wave->WaveFormatEx.wFormatTag, Wave->WaveFormatEx.nChannels,
              Wave->WaveFormatEx.nSamplesPerSec, Wave->WaveFormatEx.wBitsPerSample);
        ok_eq_ulong(Bytes, static_cast<ULONG>(sizeof(KSDATAFORMAT_WAVEFORMATEX)));
        ok_eq_ulong(Wave->WaveFormatEx.nSamplesPerSec, 46000UL);
    }
}

static
VOID
CheckEvent(
    _In_ const KAV_FILE *Filter,
    _In_ ULONG PinId);

/* The filter has the properties of its own table only, whatever pin a request names; those of a pin are for who has opened it */
VOID
CheckAutomation(
    _In_ const KAV_FILE *Filter,
    _In_ const KAV_FILE *Pin)
{
    ULONG Id, PinId, Value, Returned;

    for (Id = PROPERTY_OF_FILTER; Id <= PROPERTY_OF_BRIDGE; Id++)
    {
        for (PinId = 0; PinId < 3; PinId++)
        {
            Value = 0;
            ok_eq_hex(KavProperty(Filter, &OwnSetId, Id, KSPROPERTY_TYPE_GET, PinId, &Value, sizeof(Value), &Returned), Id == PROPERTY_OF_FILTER ? STATUS_SUCCESS : STATUS_NOT_FOUND);
            ok_eq_hex(Value, Id == PROPERTY_OF_FILTER ? PinId << 8 | Id : 0);
        }
        Value = 0;
        ok_eq_hex(KavProperty(Pin, &OwnSetId, Id, KSPROPERTY_TYPE_GET, PIN_STREAM, &Value, sizeof(Value), &Returned), Id == PROPERTY_OF_STREAM ? STATUS_SUCCESS : STATUS_NOT_FOUND);
        ok_eq_hex(Value, Id == PROPERTY_OF_STREAM ? Id : 0);
    }
    if (skip(PortEvents != NULL, "No events\n"))
        return;
    CheckEvent(Filter, PIN_STREAM);
    CheckEvent(Filter, PIN_BRIDGE);
}

/* An event of the filter belongs to the pin that the request names. The miniport driver gets the number in the place of the node */
static
VOID
CheckEvent(
    _In_ const KAV_FILE *Filter,
    _In_ ULONG PinId)
{
    static const struct
    {
        BOOLEAN AnySet;
        BOOLEAN PinEvent;
        ULONG PinId;
        BOOLEAN NodeEvent;
    } Signals[] = { { FALSE, FALSE, 0, FALSE }, { TRUE, FALSE, 0, FALSE }, { FALSE, TRUE, PIN_STREAM, FALSE }, { FALSE, TRUE, PIN_BRIDGE, FALSE }, { FALSE, FALSE, 0, TRUE } };
    GUID Set = OwnSetId;
    KSEVENTDATA Data;
    KSE_PIN Request;
    ULONG Returned, i;
    KEVENT Event;

    RtlZeroMemory(&Request, sizeof(Request));
    Request.Event.Set = OwnSetId;
    Request.Event.Id = PROPERTY_OF_FILTER;
    Request.Event.Flags = KSEVENT_TYPE_ENABLE;
    Request.PinId = EventPin = PinId;
    KeInitializeEvent(&Event, SynchronizationEvent, FALSE);
    RtlZeroMemory(&Data, sizeof(Data));
    Data.NotificationType = KSEVENTF_EVENT_OBJECT;
    Data.EventObject.Event = &Event;
    ok_eq_hex(KsSynchronousIoControlDevice(Filter->Object, KernelMode, IOCTL_KS_ENABLE_EVENT, &Request, sizeof(Request), &Data, sizeof(Data), &Returned), STATUS_SUCCESS);
    for (i = 0; i < RTL_NUMBER_OF(Signals); i++)
    {
        KeClearEvent(&Event);
        PortEvents->GenerateEventList(Signals[i].AnySet ? NULL : &Set, PROPERTY_OF_FILTER, Signals[i].PinEvent, Signals[i].PinId, Signals[i].NodeEvent, 0);
        KeFlushQueuedDpcs();
        ok((KeReadStateEvent(&Event) != 0) == (!Signals[i].NodeEvent && (!Signals[i].PinEvent || Signals[i].PinId == PinId)), "Pin %lu, signal %lu\n", PinId, i);
    }
    ok_eq_hex(KsSynchronousIoControlDevice(Filter->Object, KernelMode, IOCTL_KS_DISABLE_EVENT, &Data, sizeof(Data), NULL, 0, &Returned), STATUS_SUCCESS);
}
