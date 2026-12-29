/*
 * PROJECT:     LiberNT Intel Overclocking Watchdog Driver
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Safe ownership of the Alder Lake INTC1099 watchdog
 */

#include <ntddk.h>

#define NDEBUG
#include <debug.h>

#define INTELWDT_TAG 'dWtI'
#define INTELWDT_TOV 0x000003FF
#define INTELWDT_CTL_LCK 0x00001000
#define INTELWDT_EN 0x00004000
#define INTELWDT_NO_ICCSURV_STS 0x01000000
#define INTELWDT_ICCSURV_STS 0x02000000
#define INTELWDT_RLD 0x80000000

typedef struct _INTELWDT_DEVICE_EXTENSION
{
    PDEVICE_OBJECT LowerDevice;
    IO_REMOVE_LOCK RemoveLock;
    PIO_WORKITEM PowerWork;
    PIO_WORKITEM WakeWork;
    KMUTEX HardwareMutex;
    BOOLEAN Suspended;
    volatile LONG RecheckOnWake;
    PULONG ControlPort;
    ULONG TimeoutSeconds;
    BOOLEAN Started;
    BOOLEAN Locked;
    BOOLEAN HardwareRunning;
    volatile LONG TimerArmed;
    KTIMER KeepaliveTimer;
    KDPC KeepaliveDpc;
} INTELWDT_DEVICE_EXTENSION, *PINTELWDT_DEVICE_EXTENSION;

static
NTSTATUS
NTAPI
IntelWdtCompletion(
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
IntelWdtForwardSynchronously(
    _In_ PINTELWDT_DEVICE_EXTENSION DeviceExtension,
    _In_ PIRP Irp)
{
    KEVENT Event;
    NTSTATUS Status;

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    IoCopyCurrentIrpStackLocationToNext(Irp);
    IoSetCompletionRoutine(Irp, IntelWdtCompletion, &Event, TRUE, TRUE, TRUE);
    Status = IoCallDriver(DeviceExtension->LowerDevice, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = Irp->IoStatus.Status;
    }
    return Status;
}

static
VOID
IntelWdtPing(
    _In_ PINTELWDT_DEVICE_EXTENSION DeviceExtension)
{
    ULONG Control;

    Control = READ_PORT_ULONG(DeviceExtension->ControlPort);
    WRITE_PORT_ULONG(DeviceExtension->ControlPort, Control | INTELWDT_RLD);
}

static
VOID
NTAPI
IntelWdtKeepaliveDpc(
    _In_ PKDPC Dpc,
    _In_opt_ PVOID DeferredContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    PINTELWDT_DEVICE_EXTENSION DeviceExtension = DeferredContext;

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    if (InterlockedCompareExchange(&DeviceExtension->TimerArmed, 1, 1))
        IntelWdtPing(DeviceExtension);
}

static
VOID
IntelWdtStopKeepalive(
    _Inout_ PINTELWDT_DEVICE_EXTENSION DeviceExtension)
{
    InterlockedExchange(&DeviceExtension->TimerArmed, 0);
    KeCancelTimer(&DeviceExtension->KeepaliveTimer);
    KeRemoveQueueDpc(&DeviceExtension->KeepaliveDpc);
    KeFlushQueuedDpcs();
}

static
VOID
IntelWdtConfigure(
    _Inout_ PINTELWDT_DEVICE_EXTENSION DeviceExtension)
{
    LARGE_INTEGER DueTime;
    ULONG Control;
    LONG Period;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(DeviceExtension->ControlPort != NULL);
    Control = READ_PORT_ULONG(DeviceExtension->ControlPort);
    DeviceExtension->TimeoutSeconds = (Control & INTELWDT_TOV) + 1;
    DeviceExtension->Locked = (Control & INTELWDT_CTL_LCK) != 0;
    DeviceExtension->HardwareRunning = (Control & INTELWDT_EN) != 0;
    if (Control & (INTELWDT_NO_ICCSURV_STS | INTELWDT_ICCSURV_STS))
        DPRINT1("INTELOCWDT: watchdog reset status is set, control=0x%08lx\n", Control);

    if (DeviceExtension->HardwareRunning && !DeviceExtension->Locked)
    {
        WRITE_PORT_ULONG(DeviceExtension->ControlPort, Control & ~INTELWDT_EN);
        Control = READ_PORT_ULONG(DeviceExtension->ControlPort);
        DeviceExtension->HardwareRunning = (Control & INTELWDT_EN) != 0;
    }
    if (DeviceExtension->HardwareRunning)
    {
        IntelWdtPing(DeviceExtension);
        /* TOV is zero-based. Even the one-second timeout needs a half-period margin. */
        Period = (LONG)DeviceExtension->TimeoutSeconds * 500L;
        ASSERT(Period > 0 && (ULONG)Period < DeviceExtension->TimeoutSeconds * 1000UL);
        DueTime.QuadPart = -(LONGLONG)Period * 10000;
        InterlockedExchange(&DeviceExtension->TimerArmed, 1);
        KeSetTimerEx(&DeviceExtension->KeepaliveTimer, DueTime, Period, &DeviceExtension->KeepaliveDpc);
    }
}

static
NTSTATUS
IntelWdtStartHardware(
    _Inout_ PINTELWDT_DEVICE_EXTENSION DeviceExtension,
    _In_ PCM_RESOURCE_LIST Resources)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor;
    PCM_PARTIAL_RESOURCE_LIST PartialList;
    ULONG Index;

    if (!Resources || Resources->Count == 0)
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    PartialList = &Resources->List[0].PartialResourceList;
    for (Index = 0; Index < PartialList->Count; Index++)
    {
        Descriptor = &PartialList->PartialDescriptors[Index];
        if (Descriptor->Type == CmResourceTypePort && Descriptor->u.Port.Length >= sizeof(ULONG))
        {
            DeviceExtension->ControlPort = (PULONG)(ULONG_PTR)Descriptor->u.Port.Start.QuadPart;
            break;
        }
    }
    if (!DeviceExtension->ControlPort)
        return STATUS_DEVICE_CONFIGURATION_ERROR;

    IntelWdtConfigure(DeviceExtension);
    DeviceExtension->Started = TRUE;
    DPRINT1("INTELOCWDT: port=%p running=%u locked=%u timeout=%lu seconds\n", DeviceExtension->ControlPort, DeviceExtension->HardwareRunning, DeviceExtension->Locked, DeviceExtension->TimeoutSeconds);
    return STATUS_SUCCESS;
}

static
VOID
IntelWdtStopHardware(
    _Inout_ PINTELWDT_DEVICE_EXTENSION DeviceExtension)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    KeWaitForSingleObject(&DeviceExtension->HardwareMutex, Executive, KernelMode, FALSE, NULL);
    DeviceExtension->Started = FALSE;
    IntelWdtStopKeepalive(DeviceExtension);
    DeviceExtension->ControlPort = NULL;
    KeReleaseMutex(&DeviceExtension->HardwareMutex, FALSE);
}

static
NTSTATUS
NTAPI
IntelWdtPnp(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PINTELWDT_DEVICE_EXTENSION DeviceExtension = DeviceObject->DeviceExtension;
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status;

    switch (Stack->MinorFunction)
    {
        case IRP_MN_START_DEVICE:
            Status = IntelWdtForwardSynchronously(DeviceExtension, Irp);
            if (NT_SUCCESS(Status))
            {
                KeWaitForSingleObject(&DeviceExtension->HardwareMutex, Executive, KernelMode, FALSE, NULL);
                Status = IntelWdtStartHardware(DeviceExtension, Stack->Parameters.StartDevice.AllocatedResourcesTranslated);
                KeReleaseMutex(&DeviceExtension->HardwareMutex, FALSE);
            }
            Irp->IoStatus.Status = Status;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            return Status;

        case IRP_MN_STOP_DEVICE:
        case IRP_MN_SURPRISE_REMOVAL:
            IntelWdtStopHardware(DeviceExtension);
            break;

        case IRP_MN_REMOVE_DEVICE:
            Status = IoAcquireRemoveLock(&DeviceExtension->RemoveLock, Irp);
            if (!NT_SUCCESS(Status))
            {
                Irp->IoStatus.Status = Status;
                IoCompleteRequest(Irp, IO_NO_INCREMENT);
                return Status;
            }
            IntelWdtStopHardware(DeviceExtension);
            IoReleaseRemoveLockAndWait(&DeviceExtension->RemoveLock, Irp);
            Status = IntelWdtForwardSynchronously(DeviceExtension, Irp);
            IoDetachDevice(DeviceExtension->LowerDevice);
            Irp->IoStatus.Status = Status;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            IoFreeWorkItem(DeviceExtension->WakeWork);
            IoFreeWorkItem(DeviceExtension->PowerWork);
            IoDeleteDevice(DeviceObject);
            return Status;

        default:
            break;
    }
    IoSkipCurrentIrpStackLocation(Irp);
    return IoCallDriver(DeviceExtension->LowerDevice, Irp);
}

static
VOID
NTAPI
IntelWdtSystemDone(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ UCHAR MinorFunction,
    _In_ POWER_STATE State,
    _In_opt_ PVOID Context,
    _In_ PIO_STATUS_BLOCK Result)
{
    PINTELWDT_DEVICE_EXTENSION Device = DeviceObject->DeviceExtension;
    PIRP Irp = Context;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    ASSERT(MinorFunction == IRP_MN_SET_POWER);
    Irp->IoStatus.Status = STATUS_SUCCESS;
    PoStartNextPowerIrp(Irp);
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    IoReleaseRemoveLock(&Device->RemoveLock, Irp);
}

/* The system IRP keeps the remove lock until the retry or its completion. */
static
VOID
NTAPI
IntelWdtRetryWake(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_opt_ PVOID Context)
{
    PINTELWDT_DEVICE_EXTENSION Device = DeviceObject->DeviceExtension;
    PIRP Irp = Context;
    POWER_STATE State;
    BOOLEAN Retry;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(IoGetCurrentIrpStackLocation(Irp)->Parameters.Power.Type == SystemPowerState);
    ASSERT(IoGetCurrentIrpStackLocation(Irp)->Parameters.Power.State.SystemState == PowerSystemWorking);
    KeWaitForSingleObject(&Device->HardwareMutex, Executive, KernelMode, FALSE, NULL);
    Retry = Device->Started && Device->ControlPort != NULL;
    KeReleaseMutex(&Device->HardwareMutex, FALSE);

    State.DeviceState = PowerDeviceD0;
    if (Retry && PoRequestPowerIrp(DeviceObject, IRP_MN_SET_POWER, State, IntelWdtSystemDone, Irp, NULL) == STATUS_PENDING)
        return;
    IntelWdtSystemDone(DeviceObject, IRP_MN_SET_POWER, State, Irp, &Irp->IoStatus);
}

static
NTSTATUS
NTAPI
IntelWdtSystemPassed(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp,
    _In_opt_ PVOID Context)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    POWER_STATE State;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    ASSERT(Stack->Parameters.Power.Type == SystemPowerState);
    State.DeviceState = Stack->Parameters.Power.State.SystemState == PowerSystemWorking ? PowerDeviceD0 : PowerDeviceD3;
    Status = PoRequestPowerIrp(DeviceObject, IRP_MN_SET_POWER, State, IntelWdtSystemDone, Irp, NULL);
    if (Status == STATUS_INSUFFICIENT_RESOURCES && State.DeviceState == PowerDeviceD0)
    {
        PINTELWDT_DEVICE_EXTENSION Device = DeviceObject->DeviceExtension;

        ASSERT(Device->WakeWork != NULL);
        IoQueueWorkItem(Device->WakeWork, IntelWdtRetryWake, DelayedWorkQueue, Irp);
        return STATUS_MORE_PROCESSING_REQUIRED;
    }
    if (Status != STATUS_PENDING)
    {
        PINTELWDT_DEVICE_EXTENSION Device = DeviceObject->DeviceExtension;

        if (State.DeviceState == PowerDeviceD3)
            InterlockedExchange(&Device->RecheckOnWake, 1);
        IntelWdtSystemDone(DeviceObject, IRP_MN_SET_POWER, State, Irp, &Irp->IoStatus);
    }
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static IO_WORKITEM_ROUTINE IntelWdtChangePower;

static
NTSTATUS
NTAPI
IntelWdtDevicePassed(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp,
    _In_opt_ PVOID Context)
{
    PINTELWDT_DEVICE_EXTENSION Device = DeviceObject->DeviceExtension;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    if (IoGetCurrentIrpStackLocation(Irp)->Parameters.Power.State.DeviceState == PowerDeviceD0)
    {
        IoQueueWorkItem(Device->PowerWork, IntelWdtChangePower, CriticalWorkQueue, Irp);
        return STATUS_MORE_PROCESSING_REQUIRED;
    }
    PoStartNextPowerIrp(Irp);
    IoReleaseRemoveLock(&Device->RemoveLock, Irp);
    return STATUS_CONTINUE_COMPLETION;
}

static
VOID
NTAPI
IntelWdtChangePower(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_opt_ PVOID Context)
{
    PINTELWDT_DEVICE_EXTENSION Device = DeviceObject->DeviceExtension;
    PIRP Irp = Context;
    POWER_STATE State = IoGetCurrentIrpStackLocation(Irp)->Parameters.Power.State;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (State.DeviceState != PowerDeviceD0)
    {
        KeWaitForSingleObject(&Device->HardwareMutex, Executive, KernelMode, FALSE, NULL);
        IntelWdtStopKeepalive(Device);
        if (!Device->Suspended && Device->Started && Device->HardwareRunning)
            IntelWdtPing(Device);
        Device->Suspended = TRUE;
        KeReleaseMutex(&Device->HardwareMutex, FALSE);
        PoSetPowerState(DeviceObject, DevicePowerState, State);
        PoCallDriver(Device->LowerDevice, Irp);
        return;
    }
    if (NT_SUCCESS(Irp->IoStatus.Status))
    {
        LONG Recheck;

        KeWaitForSingleObject(&Device->HardwareMutex, Executive, KernelMode, FALSE, NULL);
        Recheck = InterlockedExchange(&Device->RecheckOnWake, 0);

        ASSERT(Recheck == 0 || Recheck == 1);
        if (Recheck)
            IntelWdtStopKeepalive(Device);
        if ((Device->Suspended || Recheck) && Device->Started)
            IntelWdtConfigure(Device);
        Device->Suspended = FALSE;
        KeReleaseMutex(&Device->HardwareMutex, FALSE);
        PoSetPowerState(DeviceObject, DevicePowerState, State);
    }
    PoStartNextPowerIrp(Irp);
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    IoReleaseRemoveLock(&Device->RemoveLock, Irp);
}

static
NTSTATUS
NTAPI
IntelWdtPower(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PINTELWDT_DEVICE_EXTENSION Device = DeviceObject->DeviceExtension;
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);

    if (Stack->MinorFunction != IRP_MN_SET_POWER)
    {
        PoStartNextPowerIrp(Irp);
        IoSkipCurrentIrpStackLocation(Irp);
        return PoCallDriver(Device->LowerDevice, Irp);
    }
    Irp->IoStatus.Status = STATUS_SUCCESS;
    if (!NT_SUCCESS(IoAcquireRemoveLock(&Device->RemoveLock, Irp)))
    {
        PoStartNextPowerIrp(Irp);
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_SUCCESS;
    }
    IoMarkIrpPending(Irp);
    IoCopyCurrentIrpStackLocationToNext(Irp);
    if (Stack->Parameters.Power.Type == SystemPowerState)
        IoSetCompletionRoutine(Irp, IntelWdtSystemPassed, NULL, TRUE, TRUE, TRUE);
    else
    {
        IoSetCompletionRoutine(Irp, IntelWdtDevicePassed, NULL, TRUE, TRUE, TRUE);
        if (Stack->Parameters.Power.State.DeviceState != PowerDeviceD0)
        {
            IoQueueWorkItem(Device->PowerWork, IntelWdtChangePower, CriticalWorkQueue, Irp);
            return STATUS_PENDING;
        }
    }
    PoCallDriver(Device->LowerDevice, Irp);
    return STATUS_PENDING;
}

static
NTSTATUS
NTAPI
IntelWdtAddDevice(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PDEVICE_OBJECT PhysicalDeviceObject)
{
    PINTELWDT_DEVICE_EXTENSION DeviceExtension;
    PDEVICE_OBJECT DeviceObject;
    NTSTATUS Status;

    Status = IoCreateDevice(DriverObject, sizeof(*DeviceExtension), NULL, FILE_DEVICE_UNKNOWN, FILE_DEVICE_SECURE_OPEN, FALSE, &DeviceObject);
    if (!NT_SUCCESS(Status))
        return Status;
    DeviceExtension = DeviceObject->DeviceExtension;
    RtlZeroMemory(DeviceExtension, sizeof(*DeviceExtension));
    IoInitializeRemoveLock(&DeviceExtension->RemoveLock, INTELWDT_TAG, 0, 0);
    KeInitializeMutex(&DeviceExtension->HardwareMutex, 0);
    KeInitializeTimerEx(&DeviceExtension->KeepaliveTimer, NotificationTimer);
    KeInitializeDpc(&DeviceExtension->KeepaliveDpc, IntelWdtKeepaliveDpc, DeviceExtension);
    Status = IoAttachDeviceToDeviceStackSafe(DeviceObject, PhysicalDeviceObject, &DeviceExtension->LowerDevice);
    if (!NT_SUCCESS(Status))
    {
        IoDeleteDevice(DeviceObject);
        return Status;
    }
    DeviceExtension->PowerWork = IoAllocateWorkItem(DeviceObject);
    if (DeviceExtension->PowerWork)
        DeviceExtension->WakeWork = IoAllocateWorkItem(DeviceObject);
    if (!DeviceExtension->WakeWork)
    {
        if (DeviceExtension->PowerWork)
            IoFreeWorkItem(DeviceExtension->PowerWork);
        IoDetachDevice(DeviceExtension->LowerDevice);
        IoDeleteDevice(DeviceObject);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    DeviceObject->Flags |= (DeviceExtension->LowerDevice->Flags & DO_POWER_PAGABLE);
    DeviceObject->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}

static
VOID
NTAPI
IntelWdtUnload(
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
    UNREFERENCED_PARAMETER(RegistryPath);
    DriverObject->MajorFunction[IRP_MJ_PNP] = IntelWdtPnp;
    DriverObject->MajorFunction[IRP_MJ_POWER] = IntelWdtPower;
    DriverObject->DriverExtension->AddDevice = IntelWdtAddDevice;
    DriverObject->DriverUnload = IntelWdtUnload;
    return STATUS_SUCCESS;
}
