/*
 * PROJECT:     LiberNT ACPI Devices Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Function driver of the ACPI Generic Event Device (ACPI0013)
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntddk.h>
#include <acpiioct.h>

NTHALAPI
VOID
NTAPI
HalDisableSystemInterrupt(
    _In_ ULONG Vector,
    _In_ KIRQL Irql);

NTHALAPI
BOOLEAN
NTAPI
HalEnableSystemInterrupt(
    _In_ ULONG Vector,
    _In_ KIRQL Irql,
    _In_ KINTERRUPT_MODE InterruptMode);

#define NDEBUG
#include <debug.h>

#define ACPIDEV_TAG 'vDcA'
#define ACPIDEV_MAX_EVENTS 32
#define ACPIDEV_METHOD(a, b, c, d) ((ULONG)(UCHAR)(a) | ((ULONG)(UCHAR)(b) << 8) | ((ULONG)(UCHAR)(c) << 16) | \
                                    ((ULONG)(UCHAR)(d) << 24))

typedef struct _ACPIDEV_DEVICE_EXTENSION ACPIDEV_DEVICE_EXTENSION, *PACPIDEV_DEVICE_EXTENSION;

typedef struct _ACPIDEV_EVENT
{
    PACPIDEV_DEVICE_EXTENSION DeviceExtension;
    ULONG Gsiv;
    ULONG Vector;
    KIRQL Irql;
    KINTERRUPT_MODE Mode;
    PKINTERRUPT Interrupt;
    KDPC Dpc;
    PIO_WORKITEM WorkItem;
    volatile LONG Pending;
} ACPIDEV_EVENT, *PACPIDEV_EVENT;

struct _ACPIDEV_DEVICE_EXTENSION
{
    PDEVICE_OBJECT DeviceObject;
    PDEVICE_OBJECT PhysicalDevice;
    PDEVICE_OBJECT LowerDevice;
    IO_REMOVE_LOCK RemoveLock;
    volatile LONG Stopping;
    ULONG EventCount;
    PACPIDEV_EVENT Events;
    volatile LONG WorkCount;
    KEVENT WorkIdleEvent;
};

static
NTSTATUS
AcpiDevEvaluate(
    _In_ PACPIDEV_DEVICE_EXTENSION DeviceExtension,
    _In_reads_bytes_(InputLength) PVOID InputBuffer,
    _In_ ULONG InputLength)
{
    IO_STATUS_BLOCK IoStatus;
    KEVENT Event;
    PIRP Irp;
    NTSTATUS Status;

    PAGED_CODE();
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildDeviceIoControlRequest(IOCTL_ACPI_EVAL_METHOD, DeviceExtension->LowerDevice, InputBuffer,
                                        InputLength, NULL, 0, FALSE, &Event, &IoStatus);
    if (!Irp)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = IoCallDriver(DeviceExtension->LowerDevice, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    return Status;
}

static
VOID
AcpiDevSignalEvent(
    _In_ PACPIDEV_EVENT AcpiEvent)
{
    static const char Hex[] = "0123456789ABCDEF";
    ACPI_EVAL_INPUT_BUFFER_SIMPLE_INTEGER Evt;
    ACPI_EVAL_INPUT_BUFFER Edge;
    NTSTATUS Status = STATUS_OBJECT_NAME_NOT_FOUND;

    PAGED_CODE();
    /* ACPI 6.5, 5.6.9: an interrupt numbered 255 or less runs its _Exx or _Lxx method when the GED has one */
    if (AcpiEvent->Gsiv <= 255)
    {
        RtlZeroMemory(&Edge, sizeof(Edge));
        Edge.Signature = ACPI_EVAL_INPUT_BUFFER_SIGNATURE;
        Edge.MethodNameAsUlong = ACPIDEV_METHOD('_', AcpiEvent->Mode == LevelSensitive ? 'L' : 'E',
                                                Hex[(AcpiEvent->Gsiv >> 4) & 0xF], Hex[AcpiEvent->Gsiv & 0xF]);
        Status = AcpiDevEvaluate(AcpiEvent->DeviceExtension, &Edge, sizeof(Edge));
    }
    if (Status == STATUS_OBJECT_NAME_NOT_FOUND)
    {
        RtlZeroMemory(&Evt, sizeof(Evt));
        Evt.Signature = ACPI_EVAL_INPUT_BUFFER_SIMPLE_INTEGER_SIGNATURE;
        Evt.MethodNameAsUlong = ACPIDEV_METHOD('_', 'E', 'V', 'T');
        Evt.IntegerArgument = AcpiEvent->Gsiv;
        Status = AcpiDevEvaluate(AcpiEvent->DeviceExtension, &Evt, sizeof(Evt));
    }
    if (!NT_SUCCESS(Status))
        DPRINT1("ACPIDEV: event of interrupt %lu was not handled (0x%08lx)\n", AcpiEvent->Gsiv, Status);
}

static
VOID
NTAPI
AcpiDevWorker(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_opt_ PVOID Context)
{
    PACPIDEV_EVENT AcpiEvent = Context;
    PACPIDEV_DEVICE_EXTENSION DeviceExtension;

    UNREFERENCED_PARAMETER(DeviceObject);
    ASSERT(AcpiEvent != NULL);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    DeviceExtension = AcpiEvent->DeviceExtension;

    for (;;)
    {
        ASSERT(AcpiEvent->Pending > 0);
        InterlockedExchange(&AcpiEvent->Pending, 1);
        AcpiDevSignalEvent(AcpiEvent);
        if (AcpiEvent->Mode == LevelSensitive)
            HalEnableSystemInterrupt(AcpiEvent->Vector, AcpiEvent->Irql, LevelSensitive);
        if (InterlockedCompareExchange(&AcpiEvent->Pending, 0, 1) == 1)
            break;
    }

    ASSERT(DeviceExtension->WorkCount > 0);
    if (InterlockedDecrement(&DeviceExtension->WorkCount) == 0)
        KeSetEvent(&DeviceExtension->WorkIdleEvent, IO_NO_INCREMENT, FALSE);
}

static
VOID
NTAPI
AcpiDevDpc(
    _In_ PKDPC Dpc,
    _In_opt_ PVOID Context,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    PACPIDEV_EVENT AcpiEvent = Context;
    PACPIDEV_DEVICE_EXTENSION DeviceExtension;

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);
    ASSERT(AcpiEvent != NULL);
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    DeviceExtension = AcpiEvent->DeviceExtension;
    /* a level-triggered line stays masked until it is disconnected */
    if (InterlockedCompareExchange(&DeviceExtension->Stopping, 0, 0))
        return;
    if (InterlockedIncrement(&DeviceExtension->WorkCount) == 1)
        KeClearEvent(&DeviceExtension->WorkIdleEvent);
    IoQueueWorkItem(AcpiEvent->WorkItem, AcpiDevWorker, DelayedWorkQueue, AcpiEvent);
}

static
BOOLEAN
NTAPI
AcpiDevInterruptService(
    _In_ PKINTERRUPT Interrupt,
    _In_ PVOID Context)
{
    PACPIDEV_EVENT AcpiEvent = Context;

    UNREFERENCED_PARAMETER(Interrupt);
    ASSERT(AcpiEvent != NULL);

    /* the event method quiets a level-triggered source: keep it masked until that method has run */
    if (AcpiEvent->Mode == LevelSensitive)
        HalDisableSystemInterrupt(AcpiEvent->Vector, AcpiEvent->Irql);
    if (InterlockedIncrement(&AcpiEvent->Pending) == 1)
        KeInsertQueueDpc(&AcpiEvent->Dpc, NULL, NULL);
    return TRUE;
}

static
VOID
AcpiDevDisconnect(
    _Inout_ PACPIDEV_DEVICE_EXTENSION DeviceExtension)
{
    IO_DISCONNECT_INTERRUPT_PARAMETERS Parameters;
    ULONG Index;

    PAGED_CODE();
    if (!DeviceExtension->Events)
        return;

    /* a worker re-enables its level-triggered line: let the running ones finish while the lines are connected */
    InterlockedExchange(&DeviceExtension->Stopping, 1);
    KeFlushQueuedDpcs();
    KeWaitForSingleObject(&DeviceExtension->WorkIdleEvent, Executive, KernelMode, FALSE, NULL);
    ASSERT(DeviceExtension->WorkCount == 0);

    for (Index = 0; Index < DeviceExtension->EventCount; Index++)
    {
        if (!DeviceExtension->Events[Index].Interrupt)
            continue;
        RtlZeroMemory(&Parameters, sizeof(Parameters));
        Parameters.Version = CONNECT_FULLY_SPECIFIED;
        Parameters.ConnectionContext.InterruptObject = DeviceExtension->Events[Index].Interrupt;
        IoDisconnectInterruptEx(&Parameters);
        DeviceExtension->Events[Index].Interrupt = NULL;
    }
    KeFlushQueuedDpcs();
    ASSERT(DeviceExtension->WorkCount == 0);

    for (Index = 0; Index < DeviceExtension->EventCount; Index++)
    {
        if (DeviceExtension->Events[Index].WorkItem)
            IoFreeWorkItem(DeviceExtension->Events[Index].WorkItem);
    }
    ExFreePoolWithTag(DeviceExtension->Events, ACPIDEV_TAG);
    DeviceExtension->Events = NULL;
    DeviceExtension->EventCount = 0;
}

static
NTSTATUS
AcpiDevStart(
    _Inout_ PACPIDEV_DEVICE_EXTENSION DeviceExtension,
    _In_opt_ PCM_RESOURCE_LIST Raw,
    _In_opt_ PCM_RESOURCE_LIST Translated)
{
    IO_CONNECT_INTERRUPT_PARAMETERS Parameters;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR RawDescriptor, Descriptor;
    PCM_PARTIAL_RESOURCE_LIST RawList, List;
    PACPIDEV_EVENT AcpiEvent;
    NTSTATUS Status;
    ULONG Index, Count = 0;

    PAGED_CODE();
    ASSERT(DeviceExtension->Events == NULL);
    if (!Raw || !Translated || Raw->Count != 1 || Translated->Count != 1)
        return STATUS_SUCCESS;
    RawList = &Raw->List[0].PartialResourceList;
    List = &Translated->List[0].PartialResourceList;
    if (RawList->Count != List->Count)
        return STATUS_DEVICE_CONFIGURATION_ERROR;

    for (Index = 0; Index < List->Count; Index++)
    {
        if (List->PartialDescriptors[Index].Type == CmResourceTypeInterrupt)
            Count++;
    }
    if (Count == 0)
        return STATUS_SUCCESS;
    if (Count > ACPIDEV_MAX_EVENTS)
        return STATUS_DEVICE_CONFIGURATION_ERROR;

    DeviceExtension->Events = ExAllocatePoolZero(NonPagedPoolNx, Count * sizeof(ACPIDEV_EVENT), ACPIDEV_TAG);
    if (!DeviceExtension->Events)
        return STATUS_INSUFFICIENT_RESOURCES;
    DeviceExtension->EventCount = Count;
    InterlockedExchange(&DeviceExtension->Stopping, 0);

    Count = 0;
    for (Index = 0; Index < List->Count; Index++)
    {
        RawDescriptor = &RawList->PartialDescriptors[Index];
        Descriptor = &List->PartialDescriptors[Index];
        if (Descriptor->Type != CmResourceTypeInterrupt)
            continue;
        ASSERT(RawDescriptor->Type == CmResourceTypeInterrupt);
        ASSERT(Count < DeviceExtension->EventCount);
        if (Descriptor->Flags & CM_RESOURCE_INTERRUPT_MESSAGE)
        {
            AcpiDevDisconnect(DeviceExtension);
            return STATUS_DEVICE_CONFIGURATION_ERROR;
        }

        AcpiEvent = &DeviceExtension->Events[Count++];
        AcpiEvent->DeviceExtension = DeviceExtension;
        AcpiEvent->Gsiv = RawDescriptor->u.Interrupt.Vector;
        AcpiEvent->Vector = Descriptor->u.Interrupt.Vector;
        AcpiEvent->Irql = (KIRQL)Descriptor->u.Interrupt.Level;
        AcpiEvent->Mode = (Descriptor->Flags & CM_RESOURCE_INTERRUPT_LATCHED) ? Latched : LevelSensitive;
        KeInitializeDpc(&AcpiEvent->Dpc, AcpiDevDpc, AcpiEvent);
        AcpiEvent->WorkItem = IoAllocateWorkItem(DeviceExtension->DeviceObject);
        if (!AcpiEvent->WorkItem)
        {
            AcpiDevDisconnect(DeviceExtension);
            return STATUS_INSUFFICIENT_RESOURCES;
        }

        RtlZeroMemory(&Parameters, sizeof(Parameters));
        Parameters.Version = CONNECT_FULLY_SPECIFIED;
        Parameters.FullySpecified.PhysicalDeviceObject = DeviceExtension->PhysicalDevice;
        Parameters.FullySpecified.InterruptObject = &AcpiEvent->Interrupt;
        Parameters.FullySpecified.ServiceRoutine = AcpiDevInterruptService;
        Parameters.FullySpecified.ServiceContext = AcpiEvent;
        Parameters.FullySpecified.Vector = AcpiEvent->Vector;
        Parameters.FullySpecified.Irql = AcpiEvent->Irql;
        Parameters.FullySpecified.SynchronizeIrql = AcpiEvent->Irql;
        Parameters.FullySpecified.InterruptMode = AcpiEvent->Mode;
        Parameters.FullySpecified.ShareVector = (Descriptor->ShareDisposition == CmResourceShareShared);
        Parameters.FullySpecified.ProcessorEnableMask = Descriptor->u.Interrupt.Affinity;
        Status = IoConnectInterruptEx(&Parameters);
        if (!NT_SUCCESS(Status))
        {
            DPRINT1("ACPIDEV: interrupt %lu could not be connected (0x%08lx)\n", AcpiEvent->Gsiv, Status);
            AcpiDevDisconnect(DeviceExtension);
            return Status;
        }
    }
    ASSERT(Count == DeviceExtension->EventCount);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
AcpiDevCompletion(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PVOID Context)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Irp);
    KeSetEvent((PKEVENT)Context, IO_NO_INCREMENT, FALSE);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static
NTSTATUS
AcpiDevForwardSynchronously(
    _In_ PACPIDEV_DEVICE_EXTENSION DeviceExtension,
    _In_ PIRP Irp)
{
    KEVENT Event;
    NTSTATUS Status;

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    IoCopyCurrentIrpStackLocationToNext(Irp);
    IoSetCompletionRoutine(Irp, AcpiDevCompletion, &Event, TRUE, TRUE, TRUE);
    Status = IoCallDriver(DeviceExtension->LowerDevice, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = Irp->IoStatus.Status;
    }
    return Status;
}

static
NTSTATUS
NTAPI
AcpiDevPnp(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PACPIDEV_DEVICE_EXTENSION DeviceExtension = DeviceObject->DeviceExtension;
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status;

    Status = IoAcquireRemoveLock(&DeviceExtension->RemoveLock, Irp);
    if (!NT_SUCCESS(Status))
    {
        Irp->IoStatus.Status = Status;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return Status;
    }

    switch (Stack->MinorFunction)
    {
        case IRP_MN_START_DEVICE:
            Status = AcpiDevForwardSynchronously(DeviceExtension, Irp);
            if (NT_SUCCESS(Status))
            {
                Status = AcpiDevStart(DeviceExtension, Stack->Parameters.StartDevice.AllocatedResources,
                                      Stack->Parameters.StartDevice.AllocatedResourcesTranslated);
            }
            Irp->IoStatus.Status = Status;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            IoReleaseRemoveLock(&DeviceExtension->RemoveLock, Irp);
            return Status;

        case IRP_MN_STOP_DEVICE:
        case IRP_MN_SURPRISE_REMOVAL:
            AcpiDevDisconnect(DeviceExtension);
            Irp->IoStatus.Status = STATUS_SUCCESS;
            break;

        case IRP_MN_QUERY_STOP_DEVICE:
        case IRP_MN_QUERY_REMOVE_DEVICE:
        case IRP_MN_CANCEL_STOP_DEVICE:
        case IRP_MN_CANCEL_REMOVE_DEVICE:
            Irp->IoStatus.Status = STATUS_SUCCESS;
            break;

        case IRP_MN_REMOVE_DEVICE:
            AcpiDevDisconnect(DeviceExtension);
            IoReleaseRemoveLockAndWait(&DeviceExtension->RemoveLock, Irp);
            Irp->IoStatus.Status = STATUS_SUCCESS;
            IoSkipCurrentIrpStackLocation(Irp);
            Status = IoCallDriver(DeviceExtension->LowerDevice, Irp);
            IoDetachDevice(DeviceExtension->LowerDevice);
            IoDeleteDevice(DeviceObject);
            return Status;

        default:
            break;
    }

    IoSkipCurrentIrpStackLocation(Irp);
    Status = IoCallDriver(DeviceExtension->LowerDevice, Irp);
    IoReleaseRemoveLock(&DeviceExtension->RemoveLock, Irp);
    return Status;
}

static
NTSTATUS
NTAPI
AcpiDevPower(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PACPIDEV_DEVICE_EXTENSION DeviceExtension = DeviceObject->DeviceExtension;

    PoStartNextPowerIrp(Irp);
    IoSkipCurrentIrpStackLocation(Irp);
    return PoCallDriver(DeviceExtension->LowerDevice, Irp);
}

static
NTSTATUS
NTAPI
AcpiDevPassThrough(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PACPIDEV_DEVICE_EXTENSION DeviceExtension = DeviceObject->DeviceExtension;

    IoSkipCurrentIrpStackLocation(Irp);
    return IoCallDriver(DeviceExtension->LowerDevice, Irp);
}

static
NTSTATUS
NTAPI
AcpiDevAddDevice(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PDEVICE_OBJECT PhysicalDeviceObject)
{
    PACPIDEV_DEVICE_EXTENSION DeviceExtension;
    PDEVICE_OBJECT DeviceObject;
    NTSTATUS Status;

    PAGED_CODE();
    Status = IoCreateDevice(DriverObject, sizeof(*DeviceExtension), NULL, FILE_DEVICE_UNKNOWN,
                            FILE_DEVICE_SECURE_OPEN, FALSE, &DeviceObject);
    if (!NT_SUCCESS(Status))
        return Status;
    DeviceExtension = DeviceObject->DeviceExtension;
    RtlZeroMemory(DeviceExtension, sizeof(*DeviceExtension));
    DeviceExtension->DeviceObject = DeviceObject;
    DeviceExtension->PhysicalDevice = PhysicalDeviceObject;
    IoInitializeRemoveLock(&DeviceExtension->RemoveLock, ACPIDEV_TAG, 0, 0);
    KeInitializeEvent(&DeviceExtension->WorkIdleEvent, NotificationEvent, TRUE);
    Status = IoAttachDeviceToDeviceStackSafe(DeviceObject, PhysicalDeviceObject, &DeviceExtension->LowerDevice);
    if (!NT_SUCCESS(Status))
    {
        IoDeleteDevice(DeviceObject);
        return Status;
    }
    DeviceObject->Flags |= DO_POWER_PAGABLE;
    DeviceObject->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}

static
VOID
NTAPI
AcpiDevUnload(
    _In_ PDRIVER_OBJECT DriverObject)
{
    UNREFERENCED_PARAMETER(DriverObject);
}

NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    ULONG Index;

    UNREFERENCED_PARAMETER(RegistryPath);
    for (Index = 0; Index <= IRP_MJ_MAXIMUM_FUNCTION; Index++)
        DriverObject->MajorFunction[Index] = AcpiDevPassThrough;
    DriverObject->MajorFunction[IRP_MJ_PNP] = AcpiDevPnp;
    DriverObject->MajorFunction[IRP_MJ_POWER] = AcpiDevPower;
    DriverObject->DriverExtension->AddDevice = AcpiDevAddDevice;
    DriverObject->DriverUnload = AcpiDevUnload;
    return STATUS_SUCCESS;
}
