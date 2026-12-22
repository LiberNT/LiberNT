/*
 * PROJECT:     LiberNT Kernel Streaming
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     AVStream devices
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "avstream.h"
#include <wdmguid.h>

typedef struct _KSAV_DRIVER
{
    const KSDEVICE_DESCRIPTOR *Descriptor;
} KSAV_DRIVER, *PKSAV_DRIVER;

static WORKER_THREAD_ROUTINE KspFinishStart;
static WORKER_THREAD_ROUTINE KspFinishPowerUp;

static
const KSDEVICE_DISPATCH *
KspDeviceDispatch(
    _In_ PKSAV_DEVICE Device)
{
    static const KSDEVICE_DISPATCH Nothing;

    if (Device->Public.Descriptor == NULL || Device->Public.Descriptor->Dispatch == NULL)
        return &Nothing;
    return Device->Public.Descriptor->Dispatch;
}

NTSTATUS
NTAPI
KsInitializeDriver(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath,
    _In_opt_ const KSDEVICE_DESCRIPTOR *Descriptor)
{
    static const ULONG Requests[] = { IRP_MJ_CREATE, IRP_MJ_CLOSE, IRP_MJ_DEVICE_CONTROL };
    PKSAV_DRIVER Driver;
    NTSTATUS Status;
    ULONG i;

    PAGED_CODE();
    UNREFERENCED_PARAMETER(RegistryPath);

    if (Descriptor != NULL)
    {
        Status = IoAllocateDriverObjectExtension(DriverObject, (PVOID)KsInitializeDriver, sizeof(*Driver), (PVOID *)&Driver);
        if (!NT_SUCCESS(Status))
            return Status;
        Driver->Descriptor = Descriptor;
    }

    for (i = 0; i < SIZEOF_ARRAY(Requests); i++)
    {
        Status = KsSetMajorFunctionHandler(DriverObject, Requests[i]);
        ASSERT(NT_SUCCESS(Status));
    }
    DriverObject->MajorFunction[IRP_MJ_PNP] = KsDefaultDispatchPnp;
    DriverObject->MajorFunction[IRP_MJ_POWER] = KsDefaultDispatchPower;
    DriverObject->MajorFunction[IRP_MJ_SYSTEM_CONTROL] = KsDefaultForwardIrp;
    DriverObject->DriverExtension->AddDevice = KsAddDevice;
    DriverObject->DriverUnload = KsNullDriverUnload;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
KsAddDevice(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PDEVICE_OBJECT PhysicalDeviceObject)
{
    PKSAV_DRIVER Driver = IoGetDriverObjectExtension(DriverObject, (PVOID)KsInitializeDriver);

    PAGED_CODE();
    return KsCreateDevice(DriverObject, PhysicalDeviceObject, Driver != NULL ? Driver->Descriptor : NULL, 0, NULL);
}

NTSTATUS
NTAPI
KsCreateDevice(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PDEVICE_OBJECT PhysicalDeviceObject,
    _In_opt_ const KSDEVICE_DESCRIPTOR *Descriptor,
    _In_ ULONG ExtensionSize,
    _Out_opt_ PKSDEVICE *Device)
{
    PDEVICE_OBJECT DeviceObject, Next;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(ExtensionSize == 0 || ExtensionSize >= sizeof(KSDEVICE_HEADER));
    if (ExtensionSize == 0)
        ExtensionSize = sizeof(KSDEVICE_HEADER);

    Status = IoCreateDevice(DriverObject, ExtensionSize, NULL, FILE_DEVICE_KS, FILE_DEVICE_SECURE_OPEN, FALSE, &DeviceObject);
    if (!NT_SUCCESS(Status))
        return Status;

    Next = IoAttachDeviceToDeviceStack(DeviceObject, PhysicalDeviceObject);
    if (Next == NULL)
    {
        IoDeleteDevice(DeviceObject);
        return STATUS_DEVICE_REMOVED;
    }

    Status = KsInitializeDevice(DeviceObject, PhysicalDeviceObject, Next, Descriptor);
    if (!NT_SUCCESS(Status))
    {
        IoDetachDevice(Next);
        IoDeleteDevice(DeviceObject);
        return Status;
    }

    if (Device != NULL)
        *Device = KsGetDeviceForDeviceObject(DeviceObject);
    DeviceObject->Flags |= DO_POWER_PAGABLE;
    DeviceObject->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
KsInitializeDevice(
    _In_ PDEVICE_OBJECT FunctionalDeviceObject,
    _In_ PDEVICE_OBJECT PhysicalDeviceObject,
    _In_ PDEVICE_OBJECT NextDeviceObject,
    _In_opt_ const KSDEVICE_DESCRIPTOR *Descriptor)
{
    KSDEVICE_HEADER Header;
    PKSAV_DEVICE Device;
    NTSTATUS Status;
    ULONG i;

    PAGED_CODE();
    Status = KsAllocateDeviceHeader(&Header, 0, NULL);
    if (!NT_SUCCESS(Status))
        return Status;

    Device = CONTAINING_RECORD(KspCreateAvObject(KsObjectTypeDevice, sizeof(*Device), NULL, NULL), KSAV_DEVICE, Object);
    if (Device == NULL)
    {
        KsFreeDeviceHeader(Header);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    ExInitializeFastMutex(&Device->Mutex);
    KeInitializeSpinLock(&Device->CreatesLock);
    InitializeListHead(&Device->Creates);
    KeInitializeEvent(&Device->StartDone, NotificationEvent, TRUE);
    Device->Starting = TRUE;
    ExInitializeWorkItem(&Device->StartItem, KspFinishStart, Device);
    ExInitializeWorkItem(&Device->PowerItem, KspFinishPowerUp, Device);
    Device->Header = Header;
    Device->PowerMap[PowerSystemUnspecified] = PowerDeviceUnspecified;
    Device->PowerMap[PowerSystemWorking] = PowerDeviceD0;
    for (i = PowerSystemSleeping1; i < PowerSystemMaximum; i++)
        Device->PowerMap[i] = PowerDeviceD3;

    Device->Public.Descriptor = Descriptor;
    Device->Public.Bag = &Device->Object.Bag;
    Device->Public.FunctionalDeviceObject = FunctionalDeviceObject;
    Device->Public.PhysicalDeviceObject = PhysicalDeviceObject;
    Device->Public.NextDeviceObject = NextDeviceObject;
    Device->Public.SystemPowerState = PowerSystemWorking;
    Device->Public.DevicePowerState = PowerDeviceD0;

    Device->Header->AvDevice = Device;
    KsSetDevicePnpAndBaseObject(Header, NextDeviceObject, FunctionalDeviceObject);
    *(KSDEVICE_HEADER *)FunctionalDeviceObject->DeviceExtension = Header;

    KspAcquireMutex(&Device->Mutex);
    for (i = 0; Descriptor != NULL && i < Descriptor->FilterDescriptorsCount && NT_SUCCESS(Status); i++)
        Status = KsCreateFilterFactory(FunctionalDeviceObject, Descriptor->FilterDescriptors[i], NULL, NULL, 0, NULL, NULL, NULL);
    if (NT_SUCCESS(Status) && KspDeviceDispatch(Device)->Add != NULL)
        Status = KspDeviceDispatch(Device)->Add(&Device->Public);
    KspReleaseMutex(&Device->Mutex);

    ASSERT(Status != STATUS_PENDING);
    if (!NT_SUCCESS(Status))
        KsTerminateDevice(FunctionalDeviceObject);
    return Status;
}

VOID
NTAPI
KsTerminateDevice(
    _In_ PDEVICE_OBJECT DeviceObject)
{
    PKSAV_DEVICE Device = KspDeviceFromObject(DeviceObject);
    PLIST_ENTRY Children = &Device->Object.Children;
    KSDEVICE_HEADER Header = Device->Header;
    PKSAV_FACTORY Factory;

    PAGED_CODE();
    KeWaitForSingleObject(&Device->StartDone, Executive, KernelMode, FALSE, NULL);
    ASSERT(IsListEmpty(&Device->Creates));

    KspAcquireMutex(&Device->Mutex);
    while (!IsListEmpty(Children))
    {
        Factory = CONTAINING_RECORD(Children->Flink, KSAV_FACTORY, Object.SiblingEntry);
        ASSERT(IsListEmpty(&Factory->Object.Children));
        KspDeleteFactory(Factory);
    }
    KspReleaseMutex(&Device->Mutex);

    if (Device->BusInterface.InterfaceDereference != NULL)
        Device->BusInterface.InterfaceDereference(Device->BusInterface.Context);
    Device->Header->AvDevice = NULL;
    *(KSDEVICE_HEADER *)DeviceObject->DeviceExtension = NULL;
    KspDeleteAvObject(&Device->Object);
    KsFreeDeviceHeader(Header);
}

VOID
NTAPI
KsAcquireDevice(
    _In_ PKSDEVICE Device)
{
    KspAcquireMutex(&KspDevice(Device)->Mutex);
}

VOID
NTAPI
KsReleaseDevice(
    _In_ PKSDEVICE Device)
{
    KspReleaseMutex(&KspDevice(Device)->Mutex);
}

PKSDEVICE
NTAPI
KsGetDeviceForDeviceObject(
    _In_ PDEVICE_OBJECT FunctionalDeviceObject)
{
    PKSAV_DEVICE Device = KspDeviceFromObject(FunctionalDeviceObject);

    return Device != NULL ? &Device->Public : NULL;
}

VOID
NTAPI
KsDeviceRegisterAdapterObject(
    _In_ PKSDEVICE Device,
    _In_ PADAPTER_OBJECT AdapterObject,
    _In_ ULONG MaxMappingByteCount,
    _In_ ULONG MappingTableStride)
{
    PKSAV_DEVICE Target = KspDevice(Device);

    PAGED_CODE();
    ASSERT(AdapterObject != NULL);
    ASSERT(MappingTableStride >= sizeof(KSMAPPING));
    ASSERT(MappingTableStride % sizeof(ULONGLONG) == 0);
    Target->Adapter = AdapterObject;
    Target->MaximumMapping = MaxMappingByteCount;
    Target->MappingStride = MappingTableStride;
}

NTSTATUS
KspSendPnp(
    _In_ PDEVICE_OBJECT Target,
    _In_ const IO_STACK_LOCATION *Request,
    _Out_opt_ PULONG_PTR Information)
{
    PIO_STACK_LOCATION IoStack;
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;
    KEVENT Event;
    PIRP Irp;

    PAGED_CODE();
    if (Information != NULL)
        *Information = 0;
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildSynchronousFsdRequest(IRP_MJ_PNP, Target, NULL, 0, NULL, &Event, &IoStatus);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    IoStack = IoGetNextIrpStackLocation(Irp);
    IoStack->MinorFunction = Request->MinorFunction;
    IoStack->Parameters = Request->Parameters;
    Status = IoCallDriver(Target, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    if (Information != NULL && NT_SUCCESS(Status))
        *Information = IoStatus.Information;
    return Status;
}

static
VOID
KspQueryBusInterface(
    _In_ PKSAV_DEVICE Device)
{
    IO_STACK_LOCATION Request;

    if (Device->BusInterface.GetBusData != NULL)
        return;
    RtlZeroMemory(&Request, sizeof(Request));
    Request.MinorFunction = IRP_MN_QUERY_INTERFACE;
    Request.Parameters.QueryInterface.InterfaceType = &GUID_BUS_INTERFACE_STANDARD;
    Request.Parameters.QueryInterface.Size = sizeof(Device->BusInterface);
    Request.Parameters.QueryInterface.Version = 1;
    Request.Parameters.QueryInterface.Interface = (PINTERFACE)&Device->BusInterface;
    if (!NT_SUCCESS(KspSendPnp(Device->Public.NextDeviceObject, &Request, NULL)))
        RtlZeroMemory(&Device->BusInterface, sizeof(Device->BusInterface));
}

static
ULONG
KspAccessBusData(
    _In_ PKSDEVICE Device,
    _In_ UCHAR MinorFunction,
    _In_ ULONG DataType,
    _Inout_updates_bytes_(Length) PVOID Buffer,
    _In_ ULONG Offset,
    _In_ ULONG Length)
{
    PKSAV_DEVICE Target = KspDevice(Device);
    IO_STACK_LOCATION Request;
    ULONG_PTR Information;

    if (Target->BusInterface.GetBusData != NULL && MinorFunction == IRP_MN_READ_CONFIG)
        return Target->BusInterface.GetBusData(Target->BusInterface.Context, DataType, Buffer, Offset, Length);
    if (Target->BusInterface.SetBusData != NULL && MinorFunction == IRP_MN_WRITE_CONFIG)
        return Target->BusInterface.SetBusData(Target->BusInterface.Context, DataType, Buffer, Offset, Length);

    PAGED_CODE();
    RtlZeroMemory(&Request, sizeof(Request));
    Request.MinorFunction = MinorFunction;
    Request.Parameters.ReadWriteConfig.WhichSpace = DataType;
    Request.Parameters.ReadWriteConfig.Buffer = Buffer;
    Request.Parameters.ReadWriteConfig.Offset = Offset;
    Request.Parameters.ReadWriteConfig.Length = Length;
    KspSendPnp(Target->Public.NextDeviceObject, &Request, &Information);
    ASSERT(Information <= Length);
    return (ULONG)Information;
}

ULONG
NTAPI
KsDeviceGetBusData(
    _In_ PKSDEVICE Device,
    _In_ ULONG DataType,
    _In_reads_bytes_(Length) PVOID Buffer,
    _In_ ULONG Offset,
    _In_ ULONG Length)
{
    return KspAccessBusData(Device, IRP_MN_READ_CONFIG, DataType, Buffer, Offset, Length);
}

ULONG
NTAPI
KsDeviceSetBusData(
    _In_ PKSDEVICE Device,
    _In_ ULONG DataType,
    _In_reads_bytes_(Length) PVOID Buffer,
    _In_ ULONG Offset,
    _In_ ULONG Length)
{
    return KspAccessBusData(Device, IRP_MN_WRITE_CONFIG, DataType, Buffer, Offset, Length);
}

/* A create request gets through, waits for the end of the start, or is refused */
NTSTATUS
KspHoldCreate(
    _In_ PKSAV_DEVICE Device,
    _In_ PIRP Irp)
{
    NTSTATUS Status = STATUS_DEVICE_NOT_READY;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Device->CreatesLock, &OldIrql);
    if (Device->Starting)
    {
        IoMarkIrpPending(Irp);
        InsertTailList(&Device->Creates, &Irp->Tail.Overlay.ListEntry);
        Status = STATUS_PENDING;
    }
    else if (Device->Accepting)
    {
        Status = STATUS_SUCCESS;
    }
    KeReleaseSpinLock(&Device->CreatesLock, OldIrql);
    return Status;
}

static
VOID
KspSetInterfacesOfDevice(
    _In_ PKSAV_DEVICE Device,
    _In_ BOOLEAN Enable)
{
    PLIST_ENTRY Current;

    ASSERT(KspOwnsMutex(&Device->Mutex));
    for (Current = Device->Object.Children.Flink; Current != &Device->Object.Children; Current = Current->Flink)
        KspSetInterfaces(CONTAINING_RECORD(Current, KSAV_FACTORY, Object.SiblingEntry), Enable);
}

static
VOID
KspOpenDevice(
    _In_ PKSAV_DEVICE Device,
    _In_ BOOLEAN Open)
{
    LIST_ENTRY Creates;
    KIRQL OldIrql;
    PIRP Irp;

    InitializeListHead(&Creates);
    KeAcquireSpinLock(&Device->CreatesLock, &OldIrql);
    Device->Starting = FALSE;
    Device->Accepting = Open;
    while (!IsListEmpty(&Device->Creates))
        InsertTailList(&Creates, RemoveHeadList(&Device->Creates));
    KeReleaseSpinLock(&Device->CreatesLock, OldIrql);

    while (!IsListEmpty(&Creates))
    {
        Irp = CONTAINING_RECORD(RemoveHeadList(&Creates), IRP, Tail.Overlay.ListEntry);
        KspCreateFilter(Device->Public.FunctionalDeviceObject, Irp);
    }
}

static
VOID
NTAPI
KspFinishStart(
    _In_ PVOID Context)
{
    PKSAV_DEVICE Device = Context;
    NTSTATUS Status;

    KspAcquireMutex(&Device->Mutex);
    Status = KspDeviceDispatch(Device)->PostStart(&Device->Public);
    ASSERT(Status != STATUS_PENDING);
    if (NT_SUCCESS(Status))
    {
        Device->Public.Started = TRUE;
        KspSetInterfacesOfDevice(Device, TRUE);
    }
    KspReleaseMutex(&Device->Mutex);

    KspOpenDevice(Device, NT_SUCCESS(Status));
    KeSetEvent(&Device->StartDone, IO_NO_INCREMENT, FALSE);
}

static
NTSTATUS
KspStartDevice(
    _In_ PKSAV_DEVICE Device,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    const KSDEVICE_DISPATCH *Dispatch = KspDeviceDispatch(Device);
    PCM_RESOURCE_LIST Translated, Untranslated;
    NTSTATUS Status = STATUS_SUCCESS;
    KIRQL OldIrql;

    KspQueryBusInterface(Device);
    Translated = IoStack->Parameters.StartDevice.AllocatedResourcesTranslated;
    Untranslated = IoStack->Parameters.StartDevice.AllocatedResources;

    KspAcquireMutex(&Device->Mutex);
    if (Dispatch->Start != NULL)
        Status = Dispatch->Start(&Device->Public, Irp, Translated, Untranslated);
    ASSERT(Status != STATUS_PENDING);
    if (NT_SUCCESS(Status) && Dispatch->PostStart == NULL)
    {
        Device->Public.Started = TRUE;
        KspSetInterfacesOfDevice(Device, TRUE);
    }
    KspReleaseMutex(&Device->Mutex);

    if (!NT_SUCCESS(Status) || Dispatch->PostStart == NULL)
    {
        KspOpenDevice(Device, NT_SUCCESS(Status));
        return Status;
    }
    KeAcquireSpinLock(&Device->CreatesLock, &OldIrql);
    Device->Starting = TRUE;
    Device->Accepting = FALSE;
    KeReleaseSpinLock(&Device->CreatesLock, OldIrql);
    KeClearEvent(&Device->StartDone);
    ExQueueWorkItem(&Device->StartItem, DelayedWorkQueue);
    return Status;
}

static
VOID
KspStopDevice(
    _In_ PKSAV_DEVICE Device,
    _In_ PIRP Irp,
    _In_opt_ PFNKSDEVICEIRPVOID Routine)
{
    PLIST_ENTRY Current, Next;
    PKSAV_FACTORY Factory;

    KeWaitForSingleObject(&Device->StartDone, Executive, KernelMode, FALSE, NULL);
    KspOpenDevice(Device, FALSE);

    KspAcquireMutex(&Device->Mutex);
    KspSetInterfacesOfDevice(Device, FALSE);
    if (Routine != NULL)
        Routine(&Device->Public, Irp);
    Device->Public.Started = FALSE;
    for (Current = Device->Object.Children.Flink; Current != &Device->Object.Children; Current = Next)
    {
        Next = Current->Flink;
        Factory = CONTAINING_RECORD(Current, KSAV_FACTORY, Object.SiblingEntry);
        if (Factory->FreeOnStop)
            KspDeleteFactory(Factory);
    }
    KspReleaseMutex(&Device->Mutex);
}

static
NTSTATUS
KspAskDevice(
    _In_ PKSAV_DEVICE Device,
    _In_ PIRP Irp,
    _In_opt_ PFNKSDEVICEIRP Routine)
{
    NTSTATUS Status;

    if (Routine == NULL)
        return STATUS_SUCCESS;
    KspAcquireMutex(&Device->Mutex);
    Status = Routine(&Device->Public, Irp);
    KspReleaseMutex(&Device->Mutex);
    ASSERT(Status != STATUS_PENDING);
    return Status;
}

static
VOID
KspTellDevice(
    _In_ PKSAV_DEVICE Device,
    _In_ PIRP Irp,
    _In_opt_ PFNKSDEVICEIRPVOID Routine)
{
    if (Routine == NULL)
        return;
    KspAcquireMutex(&Device->Mutex);
    Routine(&Device->Public, Irp);
    KspReleaseMutex(&Device->Mutex);
}

static
NTSTATUS
KspForwardAndWait(
    _In_ PKSAV_DEVICE Device,
    _In_ PIRP Irp)
{
    if (!IoForwardIrpSynchronously(Device->Public.NextDeviceObject, Irp))
        return STATUS_UNSUCCESSFUL;
    return Irp->IoStatus.Status;
}

static
NTSTATUS
KspForward(
    _In_ PKSAV_DEVICE Device,
    _In_ PIRP Irp)
{
    IoSkipCurrentIrpStackLocation(Irp);
    return IoCallDriver(Device->Public.NextDeviceObject, Irp);
}

static
NTSTATUS
KspQueryCapabilities(
    _In_ PKSAV_DEVICE Device,
    _In_ PIRP Irp)
{
    PDEVICE_CAPABILITIES Capabilities = IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceCapabilities.Capabilities;
    const KSDEVICE_DISPATCH *Dispatch = KspDeviceDispatch(Device);
    NTSTATUS Status;
    ULONG i;

    Status = KspForwardAndWait(Device, Irp);
    if (NT_SUCCESS(Status) && Dispatch->QueryCapabilities != NULL)
        Status = Dispatch->QueryCapabilities(&Device->Public, Irp, Capabilities);
    if (!NT_SUCCESS(Status))
        return Status;

    for (i = PowerSystemSleeping1; i < PowerSystemMaximum; i++)
    {
        if (Capabilities->DeviceState[i] != PowerDeviceUnspecified)
            Device->PowerMap[i] = Capabilities->DeviceState[i];
    }
    return Status;
}

static
NTSTATUS
KspRemoveDevice(
    _In_ PKSAV_DEVICE Device,
    _In_ PIRP Irp)
{
    PDEVICE_OBJECT DeviceObject = Device->Public.FunctionalDeviceObject;
    PDEVICE_OBJECT Next = Device->Public.NextDeviceObject;
    NTSTATUS Status;

    KspStopDevice(Device, Irp, KspDeviceDispatch(Device)->Remove);
    KsTerminateDevice(DeviceObject);

    Irp->IoStatus.Status = STATUS_SUCCESS;
    IoSkipCurrentIrpStackLocation(Irp);
    Status = IoCallDriver(Next, Irp);
    IoDetachDevice(Next);
    IoDeleteDevice(DeviceObject);
    return Status;
}

NTSTATUS
KspDispatchDevicePnp(
    _In_ PKSAV_DEVICE Device,
    _In_ PIRP Irp)
{
    const KSDEVICE_DISPATCH *Dispatch = KspDeviceDispatch(Device);
    NTSTATUS Status;

    PAGED_CODE();
    switch (IoGetCurrentIrpStackLocation(Irp)->MinorFunction)
    {
        case IRP_MN_START_DEVICE:
            Status = KspForwardAndWait(Device, Irp);
            if (NT_SUCCESS(Status))
                Status = KspStartDevice(Device, Irp);
            return KspCompleteIrp(Irp, Status);

        case IRP_MN_QUERY_STOP_DEVICE:
        case IRP_MN_QUERY_REMOVE_DEVICE:
            if (IoGetCurrentIrpStackLocation(Irp)->MinorFunction == IRP_MN_QUERY_STOP_DEVICE)
                Status = KspAskDevice(Device, Irp, Dispatch->QueryStop);
            else
                Status = KspAskDevice(Device, Irp, Dispatch->QueryRemove);
            if (!NT_SUCCESS(Status))
                return KspCompleteIrp(Irp, Status);
            break;

        case IRP_MN_CANCEL_STOP_DEVICE:
        case IRP_MN_CANCEL_REMOVE_DEVICE:
            Status = KspForwardAndWait(Device, Irp);
            if (IoGetCurrentIrpStackLocation(Irp)->MinorFunction == IRP_MN_CANCEL_STOP_DEVICE)
                KspTellDevice(Device, Irp, Dispatch->CancelStop);
            else
                KspTellDevice(Device, Irp, Dispatch->CancelRemove);
            return KspCompleteIrp(Irp, Status);

        case IRP_MN_STOP_DEVICE:
            KspStopDevice(Device, Irp, Dispatch->Stop);
            break;

        case IRP_MN_SURPRISE_REMOVAL:
            KspStopDevice(Device, Irp, Dispatch->SurpriseRemoval);
            break;

        case IRP_MN_REMOVE_DEVICE:
            return KspRemoveDevice(Device, Irp);

        case IRP_MN_QUERY_CAPABILITIES:
            return KspCompleteIrp(Irp, KspQueryCapabilities(Device, Irp));

        case IRP_MN_QUERY_INTERFACE:
            if (Dispatch->QueryInterface == NULL)
                return KspForward(Device, Irp);
            Status = KspAskDevice(Device, Irp, Dispatch->QueryInterface);
            if (Status == STATUS_NOT_SUPPORTED)
                return KspForward(Device, Irp);
            if (!NT_SUCCESS(Status))
                return KspCompleteIrp(Irp, Status);
            break;

        default:
            return KspForward(Device, Irp);
    }

    Irp->IoStatus.Status = STATUS_SUCCESS;
    return KspForward(Device, Irp);
}

/* Pins sleep before their filter and wake after it */
static
VOID
KspPowerObjects(
    _In_ PKSAV_DEVICE Device,
    _In_ DEVICE_POWER_STATE State,
    _In_ BOOLEAN Wake)
{
    PLIST_ENTRY FactoryEntry, FilterEntry;
    PFNKSFILTERFACTORYPOWER Routine;
    PKSAV_FACTORY Factory;

    ASSERT(KspOwnsMutex(&Device->Mutex));
    for (FactoryEntry = Device->Object.Children.Flink; FactoryEntry != &Device->Object.Children; FactoryEntry = FactoryEntry->Flink)
    {
        Factory = CONTAINING_RECORD(FactoryEntry, KSAV_FACTORY, Object.SiblingEntry);
        Routine = Wake ? Factory->Wake : Factory->Sleep;
        if (Wake && Routine != NULL)
            Routine(&Factory->Public, State);
        for (FilterEntry = Factory->Object.Children.Flink; FilterEntry != &Factory->Object.Children; FilterEntry = FilterEntry->Flink)
            KspPowerFilter(CONTAINING_RECORD(FilterEntry, KSAV_FILTER, Object.SiblingEntry), State, Wake);
        if (!Wake && Routine != NULL)
            Routine(&Factory->Public, State);
    }
}

static
VOID
KspSetDevicePower(
    _In_ PKSAV_DEVICE Device,
    _In_ PIRP Irp,
    _In_ DEVICE_POWER_STATE To)
{
    const KSDEVICE_DISPATCH *Dispatch = KspDeviceDispatch(Device);
    DEVICE_POWER_STATE From = Device->Public.DevicePowerState;

    if (To == From)
        return;
    KspAcquireMutex(&Device->Mutex);
    if (To > From)
        KspPowerObjects(Device, To, FALSE);
    if (Dispatch->SetPower != NULL)
        Dispatch->SetPower(&Device->Public, Irp, To, From);
    Device->Public.DevicePowerState = To;
    if (To < From)
        KspPowerObjects(Device, To, TRUE);
    KspReleaseMutex(&Device->Mutex);
}

/* The hardware answers only after the drivers below have powered it */
static
VOID
NTAPI
KspFinishPowerUp(
    _In_ PVOID Context)
{
    PKSAV_DEVICE Device = Context;
    PIRP Irp = Device->PowerIrp;

    Device->PowerIrp = NULL;
    if (NT_SUCCESS(Irp->IoStatus.Status))
        KspSetDevicePower(Device, Irp, IoGetCurrentIrpStackLocation(Irp)->Parameters.Power.State.DeviceState);
    PoStartNextPowerIrp(Irp);
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

static
NTSTATUS
NTAPI
KspPowerUpBelow(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PVOID Context)
{
    PKSAV_DEVICE Device = Context;
    PIRP Other;

    UNREFERENCED_PARAMETER(DeviceObject);
    Other = InterlockedExchangePointer((PVOID *)&Device->PowerIrp, Irp);
    ASSERT(Other == NULL);
    DBG_UNREFERENCED_LOCAL_VARIABLE(Other);
    ExQueueWorkItem(&Device->PowerItem, CriticalWorkQueue);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static
VOID
NTAPI
KspDevicePowerDone(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ UCHAR MinorFunction,
    _In_ POWER_STATE PowerState,
    _In_opt_ PVOID Context,
    _In_ PIO_STATUS_BLOCK IoStatus)
{
    PIRP Irp = Context;

    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(PowerState);

    if (MinorFunction == IRP_MN_QUERY_POWER || !NT_SUCCESS(IoStatus->Status))
        Irp->IoStatus.Status = IoStatus->Status;
    PoStartNextPowerIrp(Irp);
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

/* The device follows the system: the system request is finished when the device request it causes is */
static
NTSTATUS
NTAPI
KspSystemPowerBelow(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PVOID Context)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    PKSAV_DEVICE Device = Context;
    POWER_STATE State;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(DeviceObject);
    if (!NT_SUCCESS(Irp->IoStatus.Status))
    {
        PoStartNextPowerIrp(Irp);
        return STATUS_CONTINUE_COMPLETION;
    }

    if (IoStack->MinorFunction == IRP_MN_SET_POWER)
        Device->Public.SystemPowerState = IoStack->Parameters.Power.State.SystemState;
    State.DeviceState = Device->PowerMap[IoStack->Parameters.Power.State.SystemState];
    Status = PoRequestPowerIrp(Device->Public.PhysicalDeviceObject, IoStack->MinorFunction, State, KspDevicePowerDone, Irp, NULL);
    if (NT_SUCCESS(Status))
        return STATUS_MORE_PROCESSING_REQUIRED;

    Irp->IoStatus.Status = Status;
    PoStartNextPowerIrp(Irp);
    return STATUS_CONTINUE_COMPLETION;
}

static
NTSTATUS
KspQueryPower(
    _In_ PKSAV_DEVICE Device,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    const KSDEVICE_DISPATCH *Dispatch = KspDeviceDispatch(Device);
    SYSTEM_POWER_STATE SystemTo = Device->Public.SystemPowerState;
    DEVICE_POWER_STATE DeviceTo;
    NTSTATUS Status;

    if (Dispatch->QueryPower == NULL)
        return STATUS_SUCCESS;
    if (IoStack->Parameters.Power.Type == SystemPowerState)
    {
        SystemTo = IoStack->Parameters.Power.State.SystemState;
        DeviceTo = Device->PowerMap[SystemTo];
    }
    else
    {
        DeviceTo = IoStack->Parameters.Power.State.DeviceState;
    }

    KspAcquireMutex(&Device->Mutex);
    Status = Dispatch->QueryPower(&Device->Public, Irp, DeviceTo, Device->Public.DevicePowerState, SystemTo,
                                  Device->Public.SystemPowerState, IoStack->Parameters.Power.ShutdownType);
    KspReleaseMutex(&Device->Mutex);
    ASSERT(Status != STATUS_PENDING);
    return Status;
}

NTSTATUS
KspDispatchDevicePower(
    _In_ PKSAV_DEVICE Device,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    PDEVICE_OBJECT Next = Device->Public.NextDeviceObject;
    PIO_COMPLETION_ROUTINE Completion = NULL;
    NTSTATUS Status;

    PAGED_CODE();
    if (IoStack->MinorFunction == IRP_MN_QUERY_POWER)
    {
        Status = KspQueryPower(Device, Irp);
        if (!NT_SUCCESS(Status))
        {
            PoStartNextPowerIrp(Irp);
            return KspCompleteIrp(Irp, Status);
        }
    }

    if (IoStack->MinorFunction == IRP_MN_QUERY_POWER || IoStack->MinorFunction == IRP_MN_SET_POWER)
    {
        Irp->IoStatus.Status = STATUS_SUCCESS;
        if (IoStack->Parameters.Power.Type == SystemPowerState)
            Completion = KspSystemPowerBelow;
        else if (IoStack->MinorFunction == IRP_MN_SET_POWER && IoStack->Parameters.Power.State.DeviceState < Device->Public.DevicePowerState)
            Completion = KspPowerUpBelow;
        else if (IoStack->MinorFunction == IRP_MN_SET_POWER)
            KspSetDevicePower(Device, Irp, IoStack->Parameters.Power.State.DeviceState);
    }

    if (Completion == NULL)
    {
        PoStartNextPowerIrp(Irp);
        IoSkipCurrentIrpStackLocation(Irp);
        return PoCallDriver(Next, Irp);
    }
    IoMarkIrpPending(Irp);
    IoCopyCurrentIrpStackLocationToNext(Irp);
    IoSetCompletionRoutine(Irp, Completion, Device, TRUE, TRUE, TRUE);
    PoCallDriver(Next, Irp);
    return STATUS_PENDING;
}
