/*
 * PROJECT:     LiberNT Port Class Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Power management of adapter devices
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "portcls.hpp"

static REQUEST_POWER_COMPLETE PcpSystemPowerDone;
static REQUEST_POWER_COMPLETE PcpRequestedPowerDone;
static IO_COMPLETION_ROUTINE PcpSystemPowerPassed;
static IO_COMPLETION_ROUTINE PcpPoweredUp;
static IO_COMPLETION_ROUTINE PcpPowerPassed;
static WORKER_THREAD_ROUTINE PcpFinishPowerUp;
static WORKER_THREAD_ROUTINE PcpFinishPowerDown;

PORTCLASSAPI
NTSTATUS
NTAPI
PcRegisterAdapterPowerManagement(
    _In_ PUNKNOWN pUnknown,
    _In_ PVOID pvContext1)
{
    PPCP_DEVICE Device = PcpDevice(static_cast<PDEVICE_OBJECT>(pvContext1));
    CReference<IAdapterPowerManagement> Power;
    CReference<IAdapterPowerManagement2> Power2;
    CReference<IAdapterPowerManagement3> Power3;
    NTSTATUS Status;

    PAGED_CODE();
    Status = Power.Query(pUnknown, IID_IAdapterPowerManagement);
    if (!NT_SUCCESS(Status))
        return Status;
    if (!NT_SUCCESS(Power2.Query(pUnknown, IID_IAdapterPowerManagement2)))
        (VOID)Power2.Detach();
    if (!NT_SUCCESS(Power3.Query(pUnknown, IID_IAdapterPowerManagement3)))
        (VOID)Power3.Detach();

    PcpAcquireDevice(Device);
    Status = Device->Power == NULL ? STATUS_SUCCESS : STATUS_INVALID_DEVICE_STATE;
    if (NT_SUCCESS(Status))
    {
        Device->Power = Power.Detach();
        Device->Power2 = Power2.Detach();
        Device->Power3 = Power3.Detach();
    }
    PcpReleaseDevice(Device);
    return Status;
}

PORTCLASSAPI
NTSTATUS
NTAPI
PcUnregisterAdapterPowerManagement(
    _In_ PDEVICE_OBJECT DeviceObject)
{
    PPCP_DEVICE Device = PcpDevice(DeviceObject);
    IAdapterPowerManagement3 *Power3;
    IAdapterPowerManagement2 *Power2;
    PADAPTERPOWERMANAGEMENT Power;

    PAGED_CODE();
    PcpAcquireDevice(Device);
    Power = Device->Power;
    Power2 = Device->Power2;
    Power3 = Device->Power3;
    Device->Power = NULL;
    Device->Power2 = NULL;
    Device->Power3 = NULL;
    PcpReleaseDevice(Device);
    if (Power3 != NULL)
        Power3->Release();
    if (Power2 != NULL)
        Power2->Release();
    if (Power != NULL)
        Power->Release();
    return STATUS_SUCCESS;
}

/* The defaults are in the structure when the adapter driver sees it, and it can only choose deeper states */
NTSTATUS
PcpQueryCapabilities(
    _In_ PPCP_DEVICE Device,
    _In_ PIRP Irp)
{
    PDEVICE_CAPABILITIES Capabilities = IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceCapabilities.Capabilities;
    NTSTATUS Status;

    PAGED_CODE();
    Status = PcForwardIrpSynchronous(Device->DeviceObject, Irp);
    if (!NT_SUCCESS(Status))
        return Status;
    PcpAcquireDevice(Device);
    if (Device->Power != NULL)
        Device->Power->QueryDeviceCapabilities(Capabilities);
    PcpReleaseDevice(Device);
    RtlCopyMemory(Device->PowerMap, Capabilities->DeviceState, sizeof(Device->PowerMap));
    return STATUS_SUCCESS;
}

static
VOID
PcpChangeSubdevices(
    _In_ PPCP_DEVICE Device,
    _In_ DEVICE_POWER_STATE State)
{
    PLIST_ENTRY Current;
    POWER_STATE Power;

    Power.DeviceState = State;
    PcpAcquireDevice(Device);
    for (Current = Device->Subdevices.Flink; Current != &Device->Subdevices; Current = Current->Flink)
        CONTAINING_RECORD(Current, PCP_SUBDEVICE, ListEntry)->Port->PowerChange(Power);
    PcpReleaseDevice(Device);
}

static
VOID
PcpChangeAdapter(
    _In_ PPCP_DEVICE Device,
    _In_ DEVICE_POWER_STATE State)
{
    POWER_STATE Power;

    Power.DeviceState = State;
    PcpAcquireDevice(Device);
    if (Device->Power3 != NULL)
        Device->Power3->PowerChangeState3(State, Device->SystemState, PcExitLatencyInstant);
    else if (Device->Power2 != NULL)
        Device->Power2->PowerChangeState2(State, Device->SystemState);
    else if (Device->Power != NULL)
        Device->Power->PowerChangeState(Power);
    PcpReleaseDevice(Device);
}

/* Streams stop before the hardware does, and go on after it */
static
VOID
PcpSetDeviceState(
    _Inout_ PPCP_DEVICE Device,
    _In_ DEVICE_POWER_STATE State)
{
    POWER_STATE Power;

    PAGED_CODE();
    if (State == Device->PowerState)
        return;
    Power.DeviceState = State;
    if (State > Device->PowerState)
    {
        PcpChangeSubdevices(Device, State);
        PcpChangeAdapter(Device, State);
    }
    else
    {
        PcpChangeAdapter(Device, State);
        PcpChangeSubdevices(Device, State);
    }
    Device->PowerState = State;
    PoSetPowerState(Device->DeviceObject, DevicePowerState, Power);
}

static
VOID
PcpEndPowerIrp(
    _In_ PPCP_DEVICE Device,
    _In_ PIRP Irp)
{
    PoStartNextPowerIrp(Irp);
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    IoReleaseRemoveLock(&Device->RemoveLock, Irp);
}

static
VOID
NTAPI
PcpFinishPowerUp(
    _In_ PVOID Context)
{
    PPCP_DEVICE Device = static_cast<PPCP_DEVICE>(Context);
    PIRP Irp = Device->PowerIrp;

    Device->PowerIrp = NULL;
    PcpSetDeviceState(Device, IoGetCurrentIrpStackLocation(Irp)->Parameters.Power.State.DeviceState);
    PcpEndPowerIrp(Device, Irp);
}

static
NTSTATUS
NTAPI
PcpPoweredUp(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_opt_ PVOID Context)
{
    PPCP_DEVICE Device = static_cast<PPCP_DEVICE>(Context);

    UNREFERENCED_PARAMETER(DeviceObject);
    if (!NT_SUCCESS(Irp->IoStatus.Status))
    {
        PoStartNextPowerIrp(Irp);
        IoReleaseRemoveLock(&Device->RemoveLock, Irp);
        return STATUS_CONTINUE_COMPLETION;
    }
    ASSERT(Device->PowerIrp == NULL);
    Device->PowerIrp = Irp;
    ExInitializeWorkItem(&Device->PowerItem, PcpFinishPowerUp, Device);
    ExQueueWorkItem(&Device->PowerItem, CriticalWorkQueue);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static
NTSTATUS
NTAPI
PcpPowerPassed(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_opt_ PVOID Context)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    if (Irp->PendingReturned)
        IoMarkIrpPending(Irp);
    IoReleaseRemoveLock(&static_cast<PPCP_DEVICE>(Context)->RemoveLock, Irp);
    return STATUS_CONTINUE_COMPLETION;
}

static
NTSTATUS
PcpPassPowerIrp(
    _In_ PPCP_DEVICE Device,
    _In_ PIRP Irp)
{
    PoStartNextPowerIrp(Irp);
    IoCopyCurrentIrpStackLocationToNext(Irp);
    IoSetCompletionRoutine(Irp, PcpPowerPassed, Device, TRUE, TRUE, TRUE);
    return PoCallDriver(Device->LowerDevice, Irp);
}

static
DEVICE_POWER_STATE
PcpStateForSystem(
    _In_ const PCP_DEVICE *Device,
    _In_ SYSTEM_POWER_STATE SystemState)
{
    if (SystemState == PowerSystemWorking)
        return PowerDeviceD0;
    if (SystemState > PowerSystemWorking && SystemState < PowerSystemMaximum && Device->PowerMap[SystemState] > PowerDeviceD0)
        return Device->PowerMap[SystemState];
    return PowerDeviceD3;
}

static
VOID
NTAPI
PcpSystemPowerDone(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ UCHAR MinorFunction,
    _In_ POWER_STATE PowerState,
    _In_opt_ PVOID Context,
    _In_ PIO_STATUS_BLOCK IoStatus)
{
    PIRP Irp = static_cast<PIRP>(Context);
    PPCP_DEVICE Device = PcpDevice(IoGetCurrentIrpStackLocation(Irp)->DeviceObject);

    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(MinorFunction);
    UNREFERENCED_PARAMETER(PowerState);
    UNREFERENCED_PARAMETER(IoStatus);
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    ASSERT(IoGetCurrentIrpStackLocation(Irp)->Parameters.Power.Type == SystemPowerState);
    Irp->IoStatus.Status = STATUS_SUCCESS;
    PcpEndPowerIrp(Device, Irp);
}

static IO_WORKITEM_ROUTINE_EX PcpRetryWake;

static
VOID
NTAPI
PcpRetryWake(
    _In_ PVOID IoObject,
    _In_opt_ PVOID Context,
    _In_ PIO_WORKITEM WorkItem)
{
    PDEVICE_OBJECT Object = static_cast<PDEVICE_OBJECT>(IoObject);
    PPCP_DEVICE Device = PcpDevice(Object);
    PIRP Irp = static_cast<PIRP>(Context);
    POWER_STATE Power;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Device->WakeWork == WorkItem);
    ASSERT(Device->SystemState == PowerSystemWorking);
    UNREFERENCED_PARAMETER(WorkItem);
    Power.DeviceState = PowerDeviceD0;
    if (ReadBooleanAcquire(&Device->Started) && PoRequestPowerIrp(Object, IRP_MN_SET_POWER, Power, PcpSystemPowerDone, Irp, NULL) == STATUS_PENDING)
        return;

    Irp->IoStatus.Status = STATUS_SUCCESS;
    PcpEndPowerIrp(Device, Irp);
}

static
NTSTATUS
NTAPI
PcpSystemPowerPassed(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_opt_ PVOID Context)
{
    PPCP_DEVICE Device = static_cast<PPCP_DEVICE>(Context);
    POWER_STATE Power;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    ASSERT(Device == PcpDevice(DeviceObject));
    Device->SystemState = IoGetCurrentIrpStackLocation(Irp)->Parameters.Power.State.SystemState;
    Power.DeviceState = PcpStateForSystem(Device, Device->SystemState);
    Status = PoRequestPowerIrp(DeviceObject, IRP_MN_SET_POWER, Power, PcpSystemPowerDone, Irp, NULL);
    if (Status == STATUS_INSUFFICIENT_RESOURCES && Power.DeviceState == PowerDeviceD0)
    {
        IoQueueWorkItemEx(Device->WakeWork, PcpRetryWake, DelayedWorkQueue, Irp);
    }
    else if (Status != STATUS_PENDING)
    {
        Irp->IoStatus.Status = STATUS_SUCCESS;
        PcpEndPowerIrp(Device, Irp);
    }
    return STATUS_MORE_PROCESSING_REQUIRED;
}

/* The power request of the system is kept until the device has followed it */
static
NTSTATUS
PcpSetSystemPower(
    _In_ PPCP_DEVICE Device,
    _In_ PIRP Irp)
{
    IoMarkIrpPending(Irp);
    IoCopyCurrentIrpStackLocationToNext(Irp);
    IoSetCompletionRoutine(Irp, PcpSystemPowerPassed, Device, TRUE, TRUE, TRUE);
    PoCallDriver(Device->LowerDevice, Irp);
    return STATUS_PENDING;
}

static
NTSTATUS
PcpQueryPower(
    _In_ PPCP_DEVICE Device,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    POWER_STATE Power = IoStack->Parameters.Power.State;
    NTSTATUS Status = STATUS_SUCCESS;

    if (IoStack->Parameters.Power.Type == SystemPowerState)
        Power.DeviceState = PcpStateForSystem(Device, Power.SystemState);
    PcpAcquireDevice(Device);
    if (Device->Power != NULL)
        Status = Device->Power->QueryPowerChangeState(Power);
    PcpReleaseDevice(Device);
    if (NT_SUCCESS(Status))
    {
        Irp->IoStatus.Status = STATUS_SUCCESS;
        return PcpPassPowerIrp(Device, Irp);
    }
    Irp->IoStatus.Status = Status;
    PcpEndPowerIrp(Device, Irp);
    return Status;
}

static
VOID
NTAPI
PcpFinishPowerDown(
    _In_ PVOID Context)
{
    PPCP_DEVICE Device = static_cast<PPCP_DEVICE>(Context);
    PIRP Irp = Device->PowerIrp;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Irp != NULL);
    Device->PowerIrp = NULL;
    PcpSetDeviceState(Device, IoGetCurrentIrpStackLocation(Irp)->Parameters.Power.State.DeviceState);
    PcpPassPowerIrp(Device, Irp);
}

NTSTATUS
PcpDispatchPower(
    _In_ PPCP_DEVICE Device,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);

    if (IoStack->MinorFunction == IRP_MN_QUERY_POWER && KeGetCurrentIrql() == PASSIVE_LEVEL)
        return PcpQueryPower(Device, Irp);
    if (IoStack->MinorFunction != IRP_MN_SET_POWER)
        return PcpPassPowerIrp(Device, Irp);
    if (IoStack->Parameters.Power.Type == SystemPowerState)
        return PcpSetSystemPower(Device, Irp);

    Irp->IoStatus.Status = STATUS_SUCCESS;
    if (IoStack->Parameters.Power.State.DeviceState >= Device->PowerState)
    {
        if (KeGetCurrentIrql() != PASSIVE_LEVEL)
        {
            ASSERT(Device->PowerIrp == NULL);
            IoMarkIrpPending(Irp);
            Device->PowerIrp = Irp;
            ExInitializeWorkItem(&Device->PowerItem, PcpFinishPowerDown, Device);
            ExQueueWorkItem(&Device->PowerItem, CriticalWorkQueue);
            return STATUS_PENDING;
        }
        PcpSetDeviceState(Device, IoStack->Parameters.Power.State.DeviceState);
        return PcpPassPowerIrp(Device, Irp);
    }
    IoMarkIrpPending(Irp);
    IoCopyCurrentIrpStackLocationToNext(Irp);
    IoSetCompletionRoutine(Irp, PcpPoweredUp, Device, TRUE, TRUE, TRUE);
    PoCallDriver(Device->LowerDevice, Irp);
    return STATUS_PENDING;
}

typedef struct _PCP_POWER_REQUEST
{
    KEVENT Event;
    NTSTATUS Status;
} PCP_POWER_REQUEST, *PPCP_POWER_REQUEST;

static
VOID
NTAPI
PcpRequestedPowerDone(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ UCHAR MinorFunction,
    _In_ POWER_STATE PowerState,
    _In_opt_ PVOID Context,
    _In_ PIO_STATUS_BLOCK IoStatus)
{
    PPCP_POWER_REQUEST Request = static_cast<PPCP_POWER_REQUEST>(Context);

    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(MinorFunction);
    UNREFERENCED_PARAMETER(PowerState);
    Request->Status = IoStatus->Status;
    KeSetEvent(&Request->Event, IO_NO_INCREMENT, FALSE);
}

PORTCLASSAPI
NTSTATUS
NTAPI
PcRequestNewPowerState(
    _In_ PDEVICE_OBJECT pDeviceObject,
    _In_ DEVICE_POWER_STATE RequestedNewState)
{
    PCP_POWER_REQUEST Request;
    POWER_STATE Power;
    NTSTATUS Status;

    PAGED_CODE();
    if (pDeviceObject == NULL || RequestedNewState < PowerDeviceD0 || RequestedNewState > PowerDeviceD3)
        return STATUS_INVALID_PARAMETER;
    if (PcpDevice(pDeviceObject)->PowerState == RequestedNewState)
        return STATUS_SUCCESS;
    KeInitializeEvent(&Request.Event, NotificationEvent, FALSE);
    Power.DeviceState = RequestedNewState;
    Status = PoRequestPowerIrp(pDeviceObject, IRP_MN_SET_POWER, Power, PcpRequestedPowerDone, &Request, NULL);
    if (Status != STATUS_PENDING)
        return Status;
    KeWaitForSingleObject(&Request.Event, Executive, KernelMode, FALSE, NULL);
    return Request.Status;
}
