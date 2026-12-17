/*
 * PROJECT:     LiberNT Kernel-Mode Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An AVStream device that the tests of ks.sys drive
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "KsAv.h"

#define KAV_RECORDS 64

NTKERNELAPI
NTSTATUS
NTAPI
IoCreateDriver(
    _In_opt_ PUNICODE_STRING DriverName,
    _In_ PDRIVER_INITIALIZE InitializationFunction);

NTKERNELAPI
VOID
NTAPI
IoDeleteDriver(
    _In_ PDRIVER_OBJECT DriverObject);

const GUID KSPROPSETID_Connection = { STATIC_KSPROPSETID_Connection };
const GUID KSPROPSETID_General = { STATIC_KSPROPSETID_General };
const GUID KavReference = { 0x5C0A36E1, 0x7F42, 0x4B8D, { 0x91, 0x0E, 0x2D, 0x6B, 0x83, 0xF4, 0xA7, 0x15 } };
const GUID KavMajor = { 0x73647561, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 } };
const GUID KavSub = { 0x11111111 };
const GUID KavSpecifier = { 0x22222222 };
const KSDATARANGE KavRange =
{
    { sizeof(KSDATARANGE), 0, 64, 0, { 0x73647561, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 } }, { 0x11111111 }, { 0x22222222 } }
};
const PKSDATARANGE KavRanges[1] = { (PKSDATARANGE)&KavRange };

KAV_DRIVER Kav;
VOID (*KavOnAdd)(_In_ PKSDEVICE Device);
NTSTATUS KavPinProcessStatus;
NTSTATUS KavPinStateStatus;
NTSTATUS KavPinFormatStatus;
PKSFILTER KavFilter;
PKSPIN KavPins[8];
ULONG KavPinsCount;

static KAV_RECORD Records[KAV_RECORDS];
static LONG RecordsCount;
static const KSDEVICE_DESCRIPTOR *Descriptor;

VOID
KavClear(VOID)
{
    InterlockedExchange(&RecordsCount, 0);
}

VOID
KavLog(
    _In_ KAV_EVENT Event,
    _In_ ULONG Argument)
{
    LONG Index = InterlockedIncrement(&RecordsCount) - 1;

    if (Index >= KAV_RECORDS)
        return;
    Records[Index].Event = Event;
    Records[Index].Argument = Argument;
}

VOID
KavExpect_(
    _In_ ULONG Line,
    _In_ ULONG Count,
    _In_reads_(Count) const KAV_RECORD *Expected)
{
    ULONG Found = min(RecordsCount, KAV_RECORDS), i;

    ok(Found == Count, "Line %lu: %lu calls, expected %lu\n", Line, Found, Count);
    for (i = 0; i < max(Found, Count); i++)
    {
        if (i >= Found)
            ok(FALSE, "Line %lu: call %lu is missing: %lu (0x%lx)\n", Line, i, (ULONG)Expected[i].Event, Expected[i].Argument);
        else if (i >= Count)
            ok(FALSE, "Line %lu: call %lu was not expected: %lu (0x%lx)\n", Line, i, (ULONG)Records[i].Event, Records[i].Argument);
        else
            ok(Records[i].Event == Expected[i].Event && Records[i].Argument == Expected[i].Argument, "Line %lu: call %lu is %lu (0x%lx), expected %lu (0x%lx)\n",
               Line, i, (ULONG)Records[i].Event, Records[i].Argument, (ULONG)Expected[i].Event, Expected[i].Argument);
    }
    KavClear();
}

static
NTSTATUS
NTAPI
DeviceAdd(
    _In_ PKSDEVICE Device)
{
    Kav.Device = Device;
    KavLog(KavAdd, 0);
    if (KavOnAdd != NULL)
        KavOnAdd(Device);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
DeviceStart(
    _In_ PKSDEVICE Device,
    _In_ PIRP Irp,
    _In_opt_ PCM_RESOURCE_LIST Translated,
    _In_opt_ PCM_RESOURCE_LIST Untranslated)
{
    UNREFERENCED_PARAMETER(Irp);
    UNREFERENCED_PARAMETER(Translated);
    UNREFERENCED_PARAMETER(Untranslated);

    KavLog(KavStart, Device->Started);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
DevicePostStart(
    _In_ PKSDEVICE Device)
{
    KavLog(KavPostStart, Device->Started);
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI DeviceQueryStop(_In_ PKSDEVICE Device, _In_ PIRP Irp) { KavLog(KavQueryStop, 0); return STATUS_SUCCESS; }
static VOID NTAPI DeviceCancelStop(_In_ PKSDEVICE Device, _In_ PIRP Irp) { KavLog(KavCancelStop, 0); }
static VOID NTAPI DeviceStop(_In_ PKSDEVICE Device, _In_ PIRP Irp) { KavLog(KavStop, 0); }
static NTSTATUS NTAPI DeviceQueryRemove(_In_ PKSDEVICE Device, _In_ PIRP Irp) { KavLog(KavQueryRemove, 0); return STATUS_SUCCESS; }
static VOID NTAPI DeviceCancelRemove(_In_ PKSDEVICE Device, _In_ PIRP Irp) { KavLog(KavCancelRemove, 0); }
static VOID NTAPI DeviceRemove(_In_ PKSDEVICE Device, _In_ PIRP Irp) { KavLog(KavRemove, 0); }
static VOID NTAPI DeviceSurprise(_In_ PKSDEVICE Device, _In_ PIRP Irp) { KavLog(KavSurprise, 0); }

const KSDEVICE_DISPATCH KavDeviceDispatch =
{
    DeviceAdd, DeviceStart, DevicePostStart, DeviceQueryStop, DeviceCancelStop, DeviceStop,
    DeviceQueryRemove, DeviceCancelRemove, DeviceRemove, NULL, DeviceSurprise, NULL, NULL, NULL
};

static
NTSTATUS
NTAPI
FilterCreate(
    _In_ PKSFILTER Filter,
    _In_ PIRP Irp)
{
    UNREFERENCED_PARAMETER(Irp);
    KavFilter = Filter;
    KavLog(KavFilterCreate, 0);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
FilterClose(
    _In_ PKSFILTER Filter,
    _In_ PIRP Irp)
{
    UNREFERENCED_PARAMETER(Filter);
    UNREFERENCED_PARAMETER(Irp);
    KavLog(KavFilterClose, 0);
    return STATUS_SUCCESS;
}

const KSFILTER_DISPATCH KavPlainFilter = { FilterCreate, FilterClose, NULL, NULL };

static
NTSTATUS
NTAPI
PinCreate(
    _In_ PKSPIN Pin,
    _In_ PIRP Irp)
{
    UNREFERENCED_PARAMETER(Irp);
    KavLog(KavPinCreate, Pin->Id);
    if (KavPinsCount < RTL_NUMBER_OF(KavPins))
        KavPins[KavPinsCount++] = Pin;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
PinClose(
    _In_ PKSPIN Pin,
    _In_ PIRP Irp)
{
    UNREFERENCED_PARAMETER(Irp);
    KavLog(KavPinClose, Pin->Id);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
PinProcess(
    _In_ PKSPIN Pin)
{
    KavLog(KavPinProcess, Pin->Id);
    return KavPinProcessStatus;
}

static
VOID
NTAPI
PinReset(
    _In_ PKSPIN Pin)
{
    KavLog(KavPinReset, Pin->ResetState);
}

static
NTSTATUS
NTAPI
PinSetFormat(
    _In_ PKSPIN Pin,
    _In_opt_ PKSDATAFORMAT OldFormat,
    _In_opt_ PKSMULTIPLE_ITEM OldAttributeList,
    _In_ const KSDATARANGE *DataRange,
    _In_opt_ const KSATTRIBUTE_LIST *AttributeRange)
{
    UNREFERENCED_PARAMETER(Pin);
    UNREFERENCED_PARAMETER(OldAttributeList);
    UNREFERENCED_PARAMETER(DataRange);
    UNREFERENCED_PARAMETER(AttributeRange);
    KavLog(KavPinFormat, OldFormat != NULL);
    return KavPinFormatStatus;
}

static
NTSTATUS
NTAPI
PinSetState(
    _In_ PKSPIN Pin,
    _In_ KSSTATE ToState,
    _In_ KSSTATE FromState)
{
    UNREFERENCED_PARAMETER(Pin);
    KavLog(KavPinState, KAV_STATES(FromState, ToState));
    return KavPinStateStatus;
}

static NTSTATUS NTAPI PinConnect(_In_ PKSPIN Pin) { KavLog(KavPinConnect, Pin->Id); return STATUS_SUCCESS; }
static VOID NTAPI PinDisconnect(_In_ PKSPIN Pin) { KavLog(KavPinDisconnect, Pin->Id); }

const KSPIN_DISPATCH KavPinDispatch =
{
    PinCreate, PinClose, PinProcess, PinReset, PinSetFormat, PinSetState, PinConnect, PinDisconnect, NULL, NULL
};

static UCHAR Asked[32];
static ULONG AskedCount;

/* Between the device under test and the system there is a device that agrees to everything */
static
NTSTATUS
NTAPI
LowerDispatch(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status = Irp->IoStatus.Status;

    UNREFERENCED_PARAMETER(DeviceObject);
    if (AskedCount < RTL_NUMBER_OF(Asked))
        Asked[AskedCount++] = IoStack->MajorFunction == IRP_MJ_PNP ? IoStack->MinorFunction : (UCHAR)(0x80 | IoStack->MajorFunction);
    if (IoStack->MajorFunction == IRP_MJ_POWER)
        PoStartNextPowerIrp(Irp);
    switch (IoStack->MajorFunction == IRP_MJ_PNP ? IoStack->MinorFunction : IRP_MN_START_DEVICE)
    {
        case IRP_MN_START_DEVICE:
        case IRP_MN_QUERY_STOP_DEVICE:
        case IRP_MN_CANCEL_STOP_DEVICE:
        case IRP_MN_STOP_DEVICE:
        case IRP_MN_QUERY_REMOVE_DEVICE:
        case IRP_MN_CANCEL_REMOVE_DEVICE:
        case IRP_MN_REMOVE_DEVICE:
        case IRP_MN_SURPRISE_REMOVAL:
            Status = STATUS_SUCCESS;
            break;
    }
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static
NTSTATUS
NTAPI
LowerEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    UNREFERENCED_PARAMETER(RegistryPath);
    Kav.Lower = DriverObject;
    DriverObject->MajorFunction[IRP_MJ_PNP] = LowerDispatch;
    DriverObject->MajorFunction[IRP_MJ_POWER] = LowerDispatch;
    DriverObject->MajorFunction[IRP_MJ_SYSTEM_CONTROL] = LowerDispatch;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
DriverEntry_(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    UNICODE_STRING Path = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services\\Kmtest");

    UNREFERENCED_PARAMETER(RegistryPath);
    Kav.Object = DriverObject;
    return KsInitializeDriver(DriverObject, &Path, Descriptor);
}

NTSTATUS
KavSendPnp(
    _In_ UCHAR MinorFunction)
{
    static CM_RESOURCE_LIST NoResources;
    PIO_STACK_LOCATION IoStack;
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;
    KEVENT Event;
    PIRP Irp;

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildSynchronousFsdRequest(IRP_MJ_PNP, Kav.Top, NULL, 0, NULL, &Event, &IoStatus);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    IoStack = IoGetNextIrpStackLocation(Irp);
    IoStack->MinorFunction = MinorFunction;
    if (MinorFunction == IRP_MN_START_DEVICE)
    {
        /* The device uses nothing */
        RtlZeroMemory(&NoResources, sizeof(NoResources));
        NoResources.Count = 1;
        NoResources.List[0].InterfaceType = InterfaceTypeUndefined;
        NoResources.List[0].PartialResourceList.Version = 1;
        NoResources.List[0].PartialResourceList.Revision = 1;
        IoStack->Parameters.StartDevice.AllocatedResources = &NoResources;
        IoStack->Parameters.StartDevice.AllocatedResourcesTranslated = &NoResources;
    }
    Status = IoCallDriver(Kav.Top, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    return Status;
}

BOOLEAN
KavCreateDriver(
    _In_ PDRIVER_INITIALIZE Entry)
{
    static PDEVICE_OBJECT Pdo;
    NTSTATUS Status;

    RtlZeroMemory(&Kav, sizeof(Kav));
    KavClear();
    if (Pdo == NULL)
    {
        Status = IoReportDetectedDevice(KmtDriverObject, InterfaceTypeUndefined, (ULONG)-1, (ULONG)-1, NULL, NULL, FALSE, &Pdo);
        if (skip(NT_SUCCESS(Status) && Pdo != NULL, "There is no plug and play device: 0x%lx\n", Status))
            return FALSE;
    }
    Kav.Pdo = Pdo;
    Status = IoCreateDriver(NULL, LowerEntry);
    if (skip(NT_SUCCESS(Status), "There is no lower driver: 0x%lx\n", Status))
        return FALSE;
    Status = IoCreateDevice(Kav.Lower, 0, NULL, FILE_DEVICE_UNKNOWN, 0, FALSE, &Kav.LowerDevice);
    if (skip(NT_SUCCESS(Status), "There is no lower device: 0x%lx\n", Status))
        return FALSE;
    if (skip(IoAttachDeviceToDeviceStack(Kav.LowerDevice, Pdo) != NULL, "The lower device is not attached\n"))
        return FALSE;
    Kav.LowerDevice->Flags |= DO_POWER_PAGABLE;
    Kav.LowerDevice->Flags &= ~DO_DEVICE_INITIALIZING;

    Status = IoCreateDriver(NULL, Entry);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (skip(NT_SUCCESS(Status), "There is no driver\n"))
        return FALSE;
    Kav.AddStatus = Kav.Object->DriverExtension->AddDevice(Kav.Object, Pdo);
    Kav.Top = IoGetAttachedDevice(Pdo);
    ok_eq_hex(Kav.AddStatus, STATUS_SUCCESS);
    return !skip(NT_SUCCESS(Kav.AddStatus) && Kav.Top != Kav.LowerDevice, "There is no device\n");
}

BOOLEAN
KavCreate(
    _In_ ULONG FactoriesCount,
    _In_reads_(FactoriesCount) const KSFILTER_DESCRIPTOR *const *Factories)
{
    static KSDEVICE_DESCRIPTOR Device;

    KavFilter = NULL;
    KavPinsCount = 0;
    KavPinProcessStatus = STATUS_PENDING;
    KavPinStateStatus = STATUS_SUCCESS;
    KavPinFormatStatus = STATUS_SUCCESS;
    RtlZeroMemory(&Device, sizeof(Device));
    Device.Dispatch = &KavDeviceDispatch;
    Device.FilterDescriptorsCount = FactoriesCount;
    Device.FilterDescriptors = Factories;
    Device.Version = KSDEVICE_DESCRIPTOR_VERSION;
    Descriptor = &Device;
    return KavCreateDriver(DriverEntry_);
}

/* The last part of the start runs in a thread of the system; nothing can be opened before its end */
NTSTATUS
KavStartDevice(VOID)
{
    NTSTATUS Status;
    ULONG i;

    AskedCount = 0;
    Status = KavSendPnp(IRP_MN_START_DEVICE);
    Kav.Started = NT_SUCCESS(Status);
    for (i = 0; i < AskedCount && !NT_SUCCESS(Status); i++)
        trace("The device below was asked 0x%02x\n", Asked[i]);
    return Status;
}

VOID
KavDelete(VOID)
{
    if (Kav.Top != NULL && Kav.Top != Kav.LowerDevice)
    {
        ok_eq_hex(KavSendPnp(IRP_MN_REMOVE_DEVICE), STATUS_SUCCESS);
        ok_eq_pointer(IoGetAttachedDevice(Kav.Pdo), Kav.LowerDevice);
    }
    if (Kav.Object != NULL)
        IoDeleteDriver(Kav.Object);
    if (Kav.LowerDevice != NULL)
    {
        IoDetachDevice(Kav.Pdo);
        IoDeleteDevice(Kav.LowerDevice);
    }
    if (Kav.Lower != NULL)
        IoDeleteDriver(Kav.Lower);
    KavOnAdd = NULL;
}

BOOLEAN
KavBegin(
    _In_ const KSFILTER_DESCRIPTOR *Filter)
{
    const KSFILTER_DESCRIPTOR *Factories[1];
    KAV_FILE File;
    NTSTATUS Status;

    Factories[0] = Filter;
    if (!KavCreate(1, Factories))
    {
        KavDelete();
        return FALSE;
    }
    Status = KavStartDevice();
    ok_eq_hex(Status, STATUS_SUCCESS);

    /* An open waits until the device has been started completely */
    if (NT_SUCCESS(Status))
    {
        Status = KavOpenFilter(Filter->ReferenceGuid, &File);
        ok_eq_hex(Status, STATUS_SUCCESS);
        KavClose(&File);
    }
    KavClear();
    KavPinsCount = 0;
    if (!skip(NT_SUCCESS(Status), "The device does not work\n"))
        return TRUE;
    KavDelete();
    return FALSE;
}

static
NTSTATUS
KavReference_(
    _Inout_ PKAV_FILE File)
{
    NTSTATUS Status;

    Status = ObReferenceObjectByHandle(File->Handle, 0, *IoFileObjectType, KernelMode, (PVOID *)&File->Object, NULL);
    if (!NT_SUCCESS(Status))
    {
        ObCloseHandle(File->Handle, KernelMode);
        RtlZeroMemory(File, sizeof(*File));
    }
    return Status;
}

NTSTATUS
KavOpenName(
    _In_ PCUNICODE_STRING Reference,
    _Out_ PKAV_FILE File)
{
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    UNICODE_STRING Name;
    WCHAR Buffer[128];
    NTSTATUS Status;
    ULONG Length;

    RtlZeroMemory(File, sizeof(*File));
    Status = IoGetDeviceProperty(Kav.Pdo, DevicePropertyPhysicalDeviceObjectName, sizeof(Buffer), Buffer, &Length);
    if (!NT_SUCCESS(Status))
        return Status;
    RtlInitUnicodeString(&Name, Buffer);
    Name.MaximumLength = sizeof(Buffer);
    RtlAppendUnicodeToString(&Name, L"\\");
    RtlAppendUnicodeStringToString(&Name, Reference);
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwCreateFile(&File->Handle, GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE, &Attributes, &IoStatus, NULL, 0, 0, FILE_OPEN, 0, NULL, 0);
    return NT_SUCCESS(Status) ? KavReference_(File) : Status;
}

NTSTATUS
KavOpenFilter(
    _In_ const GUID *Reference,
    _Out_ PKAV_FILE File)
{
    UNICODE_STRING Name;
    NTSTATUS Status;

    RtlZeroMemory(File, sizeof(*File));
    Status = RtlStringFromGUID(Reference, &Name);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = KavOpenName(&Name, File);
    RtlFreeUnicodeString(&Name);
    return Status;
}

NTSTATUS
KavConnect(
    _In_ const KAV_FILE *Filter,
    _In_ ULONG PinId,
    _In_opt_ HANDLE PinToHandle,
    _Out_ PKAV_FILE File)
{
    struct
    {
        KSPIN_CONNECT Connect;
        KSDATAFORMAT Format;
    } Request;
    NTSTATUS Status;

    RtlZeroMemory(File, sizeof(*File));
    RtlZeroMemory(&Request, sizeof(Request));
    Request.Connect.Interface.Set = KSINTERFACESETID_Standard;
    Request.Connect.Interface.Id = KSINTERFACE_STANDARD_STREAMING;
    Request.Connect.Medium.Set = KSMEDIUMSETID_Standard;
    Request.Connect.PinId = PinId;
    Request.Connect.PinToHandle = PinToHandle;
    Request.Connect.Priority.PriorityClass = KSPRIORITY_NORMAL;
    Request.Connect.Priority.PrioritySubClass = 1;
    Request.Format.FormatSize = sizeof(Request.Format);
    Request.Format.SampleSize = 64;
    Request.Format.MajorFormat = KavMajor;
    Request.Format.SubFormat = KavSub;
    Request.Format.Specifier = KavSpecifier;
    Status = KsCreatePin(Filter->Handle, &Request.Connect, GENERIC_READ | GENERIC_WRITE, &File->Handle);
    return NT_SUCCESS(Status) ? KavReference_(File) : Status;
}

VOID
KavClose(
    _Inout_ PKAV_FILE File)
{
    if (File->Object != NULL)
        ObDereferenceObject(File->Object);
    if (File->Handle != NULL)
        ObCloseHandle(File->Handle, KernelMode);
    RtlZeroMemory(File, sizeof(*File));
}

NTSTATUS
KavProperty(
    _In_ const KAV_FILE *File,
    _In_ const GUID *Set,
    _In_ ULONG Id,
    _In_ ULONG Flags,
    _In_ ULONG PinId,
    _Inout_updates_bytes_opt_(Length) PVOID Data,
    _In_ ULONG Length,
    _Out_opt_ PULONG Returned)
{
    ULONG Bytes = 0;
    NTSTATUS Status;
    KSP_PIN Request;

    RtlZeroMemory(&Request, sizeof(Request));
    Request.Property.Set = *Set;
    Request.Property.Id = Id;
    Request.Property.Flags = Flags;
    Request.PinId = PinId;
    Status = KsSynchronousIoControlDevice(File->Object, KernelMode, IOCTL_KS_PROPERTY, &Request, sizeof(Request), Data, Length, &Bytes);
    if (Returned != NULL)
        *Returned = Bytes;
    return Status;
}

NTSTATUS
KavSetState(
    _In_ const KAV_FILE *File,
    _In_ KSSTATE State)
{
    return KavProperty(File, &KSPROPSETID_Connection, KSPROPERTY_CONNECTION_STATE, KSPROPERTY_TYPE_SET, 0, &State, sizeof(State), NULL);
}

VOID
KavStream(
    _Out_ PKAV_STREAM Stream,
    _In_ const KAV_FILE *File,
    _In_ BOOLEAN Write,
    _In_ ULONG Frames,
    _In_ ULONG Used)
{
    PDEVICE_OBJECT DeviceObject = IoGetRelatedDeviceObject(File->Object);
    ULONG i;

    RtlZeroMemory(Stream, sizeof(*Stream));
    KeInitializeEvent(&Stream->Event, NotificationEvent, FALSE);
    for (i = 0; i < Frames; i++)
    {
        Stream->Headers[i].Size = sizeof(Stream->Headers[i]);
        Stream->Headers[i].Data = Stream->Data[i];
        Stream->Headers[i].FrameExtent = sizeof(Stream->Data[i]);
        Stream->Headers[i].DataUsed = Write ? Used : 0;
        Stream->Data[i][0] = (UCHAR)(0x10 + i);
    }
    Stream->Status = STATUS_INSUFFICIENT_RESOURCES;
    Stream->Irp = IoBuildDeviceIoControlRequest(Write ? IOCTL_KS_WRITE_STREAM : IOCTL_KS_READ_STREAM, DeviceObject, NULL, 0, Stream->Headers,
                                                Frames * sizeof(Stream->Headers[0]), FALSE, &Stream->Event, &Stream->IoStatus);
    if (Stream->Irp == NULL)
        return;
    IoGetNextIrpStackLocation(Stream->Irp)->FileObject = File->Object;
    Stream->Status = IoCallDriver(DeviceObject, Stream->Irp);
}

BOOLEAN
KavIsDone(
    _In_ PKAV_STREAM Stream)
{
    return KeReadStateEvent(&Stream->Event) != 0;
}
