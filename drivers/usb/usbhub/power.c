/*
 * PROJECT:     ReactOS USB Hub Driver
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     USBHub power handling functions
 * COPYRIGHT:   Copyright 2017 Vadim Galyant <vgal@rambler.ru>
 */

#include "usbhub.h"

#define NDEBUG
#include <debug.h>

#define NDEBUG_USBHUB_POWER
#include "dbg_uhub.h"

VOID
NTAPI
USBH_CompletePowerIrp(IN PUSBHUB_FDO_EXTENSION HubExtension,
                      IN PIRP Irp,
                      IN NTSTATUS NtStatus)
{
    DPRINT("USBH_CompletePowerIrp: HubExtension - %p, Irp - %p, NtStatus - %lX\n",
           HubExtension,
           Irp,
           NtStatus);

    Irp->IoStatus.Status = NtStatus;

    PoStartNextPowerIrp(Irp);

    if (!InterlockedDecrement(&HubExtension->PendingRequestCount))
    {
        KeSetEvent(&HubExtension->PendingRequestEvent,
                   EVENT_INCREMENT,
                   FALSE);
    }

    IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

VOID
NTAPI
USBH_HubCancelWakeIrp(IN PUSBHUB_FDO_EXTENSION HubExtension,
                      IN PIRP Irp)
{
    DPRINT("USBH_HubCancelWakeIrp: HubExtension - %p, Irp - %p\n",
           HubExtension,
           Irp);

    IoCancelIrp(Irp);

    if (InterlockedExchange((PLONG)&HubExtension->FdoWaitWakeLock, 1))
    {
        PoStartNextPowerIrp(Irp);
        Irp->IoStatus.Status = STATUS_CANCELLED;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
    }
}

VOID
NTAPI
USBH_PdoWaitWakeCancelRoutine(IN PDEVICE_OBJECT DeviceObject,
                              IN PIRP Irp)
{
    PUSBHUB_PORT_PDO_EXTENSION PortExtension;
    PUSBHUB_FDO_EXTENSION HubExtension;
    BOOLEAN CompleteIrp = FALSE;

    PortExtension = DeviceObject->DeviceExtension;
    HubExtension = PortExtension->HubExtension;

    if (PortExtension->PdoWaitWakeIrp == Irp)
    {
        PortExtension->PdoWaitWakeIrp = NULL;
        PortExtension->PortPdoFlags &= ~USBHUB_PDO_FLAG_WAIT_WAKE;
        CompleteIrp = TRUE;
    }

    IoReleaseCancelSpinLock(Irp->CancelIrql);

    if (CompleteIrp)
    {
        if (HubExtension)
        {
            USBH_CompletePowerIrp(HubExtension, Irp, STATUS_CANCELLED);
        }
        else
        {
            PoStartNextPowerIrp(Irp);
            Irp->IoStatus.Status = STATUS_CANCELLED;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
        }
    }
}

VOID
NTAPI
USBH_HubESDRecoverySetD3Completion(IN PDEVICE_OBJECT DeviceObject,
                                   IN UCHAR MinorFunction,
                                   IN POWER_STATE PowerState,
                                   IN PVOID Context,
                                   IN PIO_STATUS_BLOCK IoStatus)
{
    DPRINT("USBH_HubESDRecoverySetD3Completion ... \n");

    KeSetEvent((PRKEVENT)Context,
               EVENT_INCREMENT,
               FALSE);
}

NTSTATUS
NTAPI
USBH_HubSetD0(IN PUSBHUB_FDO_EXTENSION HubExtension)
{
    PUSBHUB_FDO_EXTENSION RootHubDevExt;
    NTSTATUS Status;
    KEVENT Event;
    POWER_STATE PowerState;

    DPRINT("USBH_HubSetD0: HubExtension - %p\n", HubExtension);

    RootHubDevExt = USBH_GetRootHubExtension(HubExtension);

    if (RootHubDevExt->SystemPowerState.SystemState != PowerSystemWorking)
    {
        Status = STATUS_INVALID_DEVICE_STATE;
        return Status;
    }

    if (HubExtension->HubFlags & USBHUB_FDO_FLAG_WAIT_IDLE_REQUEST)
    {
        DPRINT("USBH_HubSetD0: HubFlags - %lX\n", HubExtension->HubFlags);

        KeWaitForSingleObject(&HubExtension->IdleEvent,
                              Suspended,
                              KernelMode,
                              FALSE,
                              NULL);
    }

    KeInitializeEvent(&Event, NotificationEvent, FALSE);

    PowerState.DeviceState = PowerDeviceD0;

    Status = PoRequestPowerIrp(HubExtension->LowerPDO,
                               IRP_MN_SET_POWER,
                               PowerState,
                               USBH_HubESDRecoverySetD3Completion,
                               &Event,
                               NULL);

    if (Status == STATUS_PENDING)
    {
       Status = KeWaitForSingleObject(&Event,
                                      Suspended,
                                      KernelMode,
                                      FALSE,
                                      NULL);
    }

    while (HubExtension->HubFlags & USBHUB_FDO_FLAG_WAKEUP_START)
    {
        USBH_Wait(10);
    }

    return Status;
}

VOID
NTAPI
USBH_IdleCancelPowerHubWorker(IN PUSBHUB_FDO_EXTENSION HubExtension,
                              IN PVOID Context)
{
    PUSBHUB_IDLE_PORT_CANCEL_CONTEXT WorkItemIdlePower;
    PIRP Irp;

    DPRINT("USBH_IdleCancelPowerHubWorker: ... \n");

    WorkItemIdlePower = Context;

    if (HubExtension &&
        HubExtension->CurrentPowerState.DeviceState != PowerDeviceD0 &&
        HubExtension->HubFlags & USBHUB_FDO_FLAG_DEVICE_STARTED)
    {
        USBH_HubSetD0(HubExtension);
    }

    Irp = WorkItemIdlePower->Irp;
    Irp->IoStatus.Status = STATUS_CANCELLED;

    IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

VOID
NTAPI
USBH_HubQueuePortWakeIrps(IN PUSBHUB_FDO_EXTENSION HubExtension,
                          IN PLIST_ENTRY ListIrps)
{
    PDEVICE_OBJECT PortDevice;
    PUSBHUB_PORT_PDO_EXTENSION PortExtension;
    USHORT NumPorts;
    USHORT Port;
    PIRP WakeIrp;
    KIRQL OldIrql;

    DPRINT("USBH_HubQueuePortWakeIrps ... \n");

    NumPorts = HubExtension->HubDescriptor->bNumberOfPorts;

    InitializeListHead(ListIrps);

    IoAcquireCancelSpinLock(&OldIrql);

    for (Port = 0; Port < NumPorts; ++Port)
    {
        PortDevice = HubExtension->PortData[Port].DeviceObject;

        if (PortDevice)
        {
            PortExtension = PortDevice->DeviceExtension;

            WakeIrp = PortExtension->PdoWaitWakeIrp;
            PortExtension->PdoWaitWakeIrp = NULL;

            if (WakeIrp)
            {
                PortExtension->PortPdoFlags &= ~USBHUB_PDO_FLAG_WAIT_WAKE;

                if (IoSetCancelRoutine(WakeIrp, NULL))
                {
                    InsertTailList(ListIrps, &WakeIrp->Tail.Overlay.ListEntry);
                }
                else if (!InterlockedDecrement(&HubExtension->PendingRequestCount))
                {
                    KeSetEvent(&HubExtension->PendingRequestEvent,
                               EVENT_INCREMENT,
                               FALSE);
                }
            }
        }
    }

    IoReleaseCancelSpinLock(OldIrql);
}

VOID
NTAPI
USBH_HubCompleteQueuedPortWakeIrps(IN PUSBHUB_FDO_EXTENSION HubExtension,
                                   IN PLIST_ENTRY ListIrps,
                                   IN NTSTATUS NtStatus)
{
    PLIST_ENTRY Entry;
    PIRP WakeIrp;

    DPRINT("USBH_HubCompleteQueuedPortWakeIrps ... \n");

    while (!IsListEmpty(ListIrps))
    {
        Entry = RemoveHeadList(ListIrps);
        WakeIrp = CONTAINING_RECORD(Entry, IRP, Tail.Overlay.ListEntry);

        USBH_CompletePowerIrp(HubExtension, WakeIrp, NtStatus);
    }
}

VOID
NTAPI
USBH_HubCompletePortWakeIrps(IN PUSBHUB_FDO_EXTENSION HubExtension,
                             IN NTSTATUS NtStatus)
{
    LIST_ENTRY ListIrps;

    DPRINT("USBH_HubCompletePortWakeIrps: NtStatus - %x\n", NtStatus);

    if (HubExtension->HubFlags & USBHUB_FDO_FLAG_DEVICE_STARTED)
    {
        USBH_HubQueuePortWakeIrps(HubExtension, &ListIrps);

        USBH_HubCompleteQueuedPortWakeIrps(HubExtension,
                                           &ListIrps,
                                           NtStatus);
    }
}

VOID
NTAPI
USBH_FdoPoRequestD0Completion(IN PDEVICE_OBJECT DeviceObject,
                              IN UCHAR MinorFunction,
                              IN POWER_STATE PowerState,
                              IN PVOID Context,
                              IN PIO_STATUS_BLOCK IoStatus)
{
    PUSBHUB_FDO_EXTENSION HubExtension;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(MinorFunction);
    UNREFERENCED_PARAMETER(PowerState);

    DPRINT("USBH_FdoPoRequestD0Completion ... \n");

    HubExtension = Context;
    Status = IoStatus ? IoStatus->Status : STATUS_UNSUCCESSFUL;

    if (!NT_SUCCESS(Status))
    {
        DPRINT1("USBH_FdoPoRequestD0Completion: D0 request failed - %lx\n",
                Status);
    }

    USBH_HubCompletePortWakeIrps(HubExtension, Status);

    HubExtension->HubFlags &= ~USBHUB_FDO_FLAG_WAKEUP_START;

    if (!InterlockedDecrement(&HubExtension->PendingRequestCount))
    {
        KeSetEvent(&HubExtension->PendingRequestEvent,
                   EVENT_INCREMENT,
                   FALSE);
    }
}

VOID
NTAPI
USBH_CompletePortWakeIrpsWorker(IN PUSBHUB_FDO_EXTENSION HubExtension,
                                IN PVOID Context)
{
    NTSTATUS Status;

    if (Context)
    {
        Status = *(PNTSTATUS)Context;
    }
    else
    {
        Status = STATUS_CANCELLED;
    }

    USBH_HubCompletePortWakeIrps(HubExtension, Status);
}

NTSTATUS
NTAPI
USBH_FdoWWIrpIoCompletion(IN PDEVICE_OBJECT DeviceObject,
                          IN PIRP Irp,
                          IN PVOID Context)
{
    PUSBHUB_FDO_EXTENSION HubExtension;
    NTSTATUS Status;
    KIRQL OldIrql;
    POWER_STATE PowerState;
    IO_STATUS_BLOCK IoStatus;
    PIRP WakeIrp;

    DPRINT("USBH_FdoWWIrpIoCompletion: DeviceObject - %p, Irp - %p\n",
            DeviceObject,
            Irp);

    HubExtension = Context;

    Status = Irp->IoStatus.Status;

    IoAcquireCancelSpinLock(&OldIrql);

    HubExtension->HubFlags &= ~USBHUB_FDO_FLAG_PENDING_WAKE_IRP;

    WakeIrp = InterlockedExchangePointer((PVOID *)&HubExtension->PendingWakeIrp,
                                         NULL);

    if (!InterlockedDecrement(&HubExtension->PendingRequestCount))
    {
        KeSetEvent(&HubExtension->PendingRequestEvent,
                   EVENT_INCREMENT,
                   FALSE);
    }

    IoReleaseCancelSpinLock(OldIrql);

    DPRINT("USBH_FdoWWIrpIoCompletion: Status - %lX\n", Status);

    if (!NT_SUCCESS(Status))
    {
        DPRINT1("USBH_FdoWWIrpIoCompletion: wait-wake failed - %lx\n",
                Status);
        USBH_HubCompletePortWakeIrps(HubExtension, Status);
    }
    else
    {
        PowerState.DeviceState = PowerDeviceD0;

        HubExtension->HubFlags |= USBHUB_FDO_FLAG_WAKEUP_START;
        InterlockedIncrement(&HubExtension->PendingRequestCount);

        Status = STATUS_SUCCESS;

        IoStatus.Information = 0;
        IoStatus.Status = PoRequestPowerIrp(HubExtension->LowerPDO,
                                            IRP_MN_SET_POWER,
                                            PowerState,
                                            USBH_FdoPoRequestD0Completion,
                                            (PVOID)HubExtension,
                                            NULL);

        /* Nobody else calls it for a request that was not sent */
        if (!NT_SUCCESS(IoStatus.Status))
        {
            USBH_FdoPoRequestD0Completion(HubExtension->LowerPDO,
                                          IRP_MN_SET_POWER,
                                          PowerState,
                                          HubExtension,
                                          &IoStatus);
        }
    }

    if (!WakeIrp)
    {
        if (!InterlockedExchange(&HubExtension->FdoWaitWakeLock, 1))
        {
            Status = STATUS_MORE_PROCESSING_REQUIRED;
        }
    }

    DPRINT("USBH_FdoWWIrpIoCompletion: Status - %lX\n", Status);

    if (Status != STATUS_MORE_PROCESSING_REQUIRED)
    {
        PoStartNextPowerIrp(Irp);
    }

    return Status;
}

NTSTATUS
NTAPI
USBH_PowerIrpCompletion(IN PDEVICE_OBJECT DeviceObject,
                        IN PIRP Irp,
                        IN PVOID Context)
{
    PUSBHUB_FDO_EXTENSION HubExtension;
    PIO_STACK_LOCATION IoStack;
    DEVICE_POWER_STATE OldDeviceState;
    NTSTATUS Status;
    POWER_STATE PowerState;

    DPRINT("USBH_PowerIrpCompletion: DeviceObject - %p, Irp - %p\n",
           DeviceObject,
           Irp);

    HubExtension = Context;

    IoStack = IoGetCurrentIrpStackLocation(Irp);
    PowerState = IoStack->Parameters.Power.State;

    Status = Irp->IoStatus.Status;
    DPRINT("USBH_PowerIrpCompletion: Status - %lX\n", Status);

    if (!NT_SUCCESS(Status))
    {
        if (PowerState.DeviceState == PowerDeviceD0)
        {
            PoStartNextPowerIrp(Irp);
            HubExtension->HubFlags &= ~USBHUB_FDO_FLAG_SET_D0_STATE;
        }
    }
    else if (PowerState.DeviceState == PowerDeviceD0)
    {
        HubExtension->HubFlags &= ~USBHUB_FDO_FLAG_SET_D0_STATE;

        OldDeviceState = HubExtension->CurrentPowerState.DeviceState;
        HubExtension->CurrentPowerState.DeviceState = PowerDeviceD0;

        DPRINT("USBH_PowerIrpCompletion: OldDeviceState - %x\n", OldDeviceState);

        HubExtension->HubFlags &= ~USBHUB_FDO_FLAG_HIBERNATE_STATE;

        if (!(HubExtension->HubFlags & USBHUB_FDO_FLAG_DEVICE_STOPPED) &&
            HubExtension->HubFlags & USBHUB_FDO_FLAG_DO_ENUMERATION)
        {
            USBH_SubmitStatusChangeTransfer(HubExtension);
        }

        DPRINT("USBH_PowerIrpCompletion: Status - %lX\n", Status);

        if (Status != STATUS_MORE_PROCESSING_REQUIRED)
        {
            PoStartNextPowerIrp(Irp);
            return Status;
        }
    }

    return Status;
}

#define USBH_RESTORE_RETRIES 10
#define USBH_RESTORE_RETRY_MS 10

/* Nothing else sets up the ports after a sleep, so a request that finds no memory is sent again */
static
BOOLEAN
USBH_RetryRestore(
    _In_ NTSTATUS Status,
    _Inout_ PULONG Retries)
{
    if (Status != STATUS_INSUFFICIENT_RESOURCES || *Retries == USBH_RESTORE_RETRIES)
        return FALSE;

    ++*Retries;
    USBH_Wait(USBH_RESTORE_RETRY_MS);
    return TRUE;
}

static
VOID
USBH_PowerOnPorts(
    _In_ PUSBHUB_FDO_EXTENSION HubExtension)
{
    USB_PORT_STATUS_AND_CHANGE PortStatus;
    PUSBHUB_PORT_DATA PortData;
    BOOLEAN PortPower;
    BOOLEAN IsWait = FALSE;
    ULONG Retries = 0;
    NTSTATUS Status;
    USHORT Port;

    for (Port = 1; Port <= HubExtension->HubDescriptor->bNumberOfPorts; Port++)
    {
        do
            Status = USBH_SyncGetPortStatus(HubExtension, Port, &PortStatus, sizeof(PortStatus));
        while (USBH_RetryRestore(Status, &Retries));
        if (!NT_SUCCESS(Status))
            continue;

        PortPower = USBH_IsSuperSpeedHub(HubExtension) ? PortStatus.PortStatus.Usb30PortStatus.PortPower :
                                                         PortStatus.PortStatus.Usb20PortStatus.PortPower;
        if (PortPower || USBH_PortStatusIsConnected(&PortStatus))
            continue;

        PortData = &HubExtension->PortData[Port - 1];
        PortData->PortStatus = PortStatus;
        do
            Status = USBH_SyncPowerOnPort(HubExtension, Port, FALSE);
        while (USBH_RetryRestore(Status, &Retries));
        if (NT_SUCCESS(Status))
            IsWait = TRUE;
    }

    if (IsWait)
        USBH_Wait(2 * HubExtension->HubDescriptor->bPowerOnToPowerGood);
}

static
NTSTATUS
USBH_RestorePort(
    _In_ PUSBHUB_FDO_EXTENSION HubExtension,
    _In_ USHORT Port)
{
    PUSBHUB_PORT_DATA PortData = &HubExtension->PortData[Port - 1];
    PUSBHUB_PORT_PDO_EXTENSION PortExtension;
    USB_PORT_STATUS_AND_CHANGE PortStatus;
    ULONG Retries = 0;
    NTSTATUS Status;

    if (!PortData->DeviceObject)
        return STATUS_SUCCESS;

    PortExtension = PortData->DeviceObject->DeviceExtension;
    ASSERT(PortExtension->PortNumber == Port);
    if (!PortExtension->DeviceHandle)
        return STATUS_SUCCESS;

    do
        Status = USBH_SyncGetPortStatus(HubExtension, Port, &PortStatus, sizeof(PortStatus));
    while (USBH_RetryRestore(Status, &Retries));
    if (Status == STATUS_INSUFFICIENT_RESOURCES)
        return Status;
    if (!NT_SUCCESS(Status) || USBH_PortStatusIsResetComplete(&PortStatus))
        return STATUS_SUCCESS;

    if (!USBH_PortStatusIsConnected(&PortStatus) && !USBH_WaitForPortReattach(HubExtension, PortExtension))
    {
        DPRINT1("USBH_RestorePort: the device of port %u is gone\n", Port);
        RtlZeroMemory(&PortStatus, sizeof(PortStatus));
        USBH_PortChangeMarkConnect(&PortStatus);
        USBH_ProcessPortStateChange(HubExtension, Port, &PortStatus);
        return STATUS_SUCCESS;
    }

    Status = USBH_ResetDevice(HubExtension, Port, TRUE, FALSE);
    DPRINT1("USBH_RestorePort: port %u lost its device state, reset it - %lX\n", Port, Status);
    if (NT_SUCCESS(Status))
        PortExtension->PortPdoFlags &= ~(USBHUB_PDO_FLAG_PORT_SUSPENDED | USBHUB_PDO_FLAG_WAKEUP_ENABLED);
    return Status;
}

static
VOID
USBH_PassSystemPower(
    _In_ PUSBHUB_FDO_EXTENSION HubExtension,
    _In_ PIRP Irp)
{
    if (IoGetCurrentIrpStackLocation(Irp)->Parameters.Power.State.SystemState == PowerSystemWorking &&
        HubExtension->LowerPDO == HubExtension->RootHubPdo)
    {
        USBH_CheckIdleDeferred(HubExtension);
    }

    IoCopyCurrentIrpStackLocationToNext(Irp);
    PoStartNextPowerIrp(Irp);
    PoCallDriver(HubExtension->LowerDevice, Irp);
}

/* The devices get the working state after their hub, so their ports are set up before it is passed on */
static
VOID
NTAPI
USBH_RestorePortsWorker(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PVOID Context)
{
    PUSBHUB_FDO_EXTENSION HubExtension = DeviceObject->DeviceExtension;
    NTSTATUS Status;
    USHORT Port;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(HubExtension->HubDescriptor != NULL);
    ASSERT(HubExtension->PortData != NULL);

    KeWaitForSingleObject(&HubExtension->HubSemaphore, Executive, KernelMode, FALSE, NULL);
    USBH_PowerOnPorts(HubExtension);
    KeReleaseSemaphore(&HubExtension->HubSemaphore, LOW_REALTIME_PRIORITY, 1, FALSE);

    for (Port = 1; Port <= HubExtension->HubDescriptor->bNumberOfPorts; Port++)
    {
        KeWaitForSingleObject(&HubExtension->HubSemaphore, Executive, KernelMode, FALSE, NULL);
        Status = USBH_RestorePort(HubExtension, Port);
        KeReleaseSemaphore(&HubExtension->HubSemaphore, LOW_REALTIME_PRIORITY, 1, FALSE);

        if (!NT_SUCCESS(Status))
            USBH_CyclePort(HubExtension, Port);
    }

    /* The next wake may use the work item again as soon as the request is passed on */
    USBH_PassSystemPower(HubExtension, Context);
    IoReleaseRemoveLock(&HubExtension->RestoreLock, Context);
}

VOID
NTAPI
USBH_FdoDeferPoRequestCompletion(IN PDEVICE_OBJECT DeviceObject,
                                 IN UCHAR MinorFunction,
                                 IN POWER_STATE PowerState,
                                 IN PVOID Context,
                                 IN PIO_STATUS_BLOCK IoStatus)
{
    PUSBHUB_FDO_EXTENSION HubExtension = Context;
    PIRP PowerIrp = HubExtension->PowerIrp;

    DPRINT("USBH_FdoDeferPoRequestCompletion ... \n");

    ASSERT(HubExtension->Common.ExtensionType == USBH_EXTENSION_TYPE_HUB);

    if (IoGetCurrentIrpStackLocation(PowerIrp)->Parameters.Power.State.SystemState == PowerSystemWorking)
    {
        if (HubExtension->LowerPDO == HubExtension->RootHubPdo)
            HubExtension->SystemPowerState.SystemState = PowerSystemWorking;

        if (NT_SUCCESS(IoStatus->Status) && HubExtension->PortData && HubExtension->HubDescriptor &&
            NT_SUCCESS(IoAcquireRemoveLock(&HubExtension->RestoreLock, PowerIrp)))
        {
            IoQueueWorkItem(HubExtension->RestoreWorkItem, USBH_RestorePortsWorker, DelayedWorkQueue, PowerIrp);
            return;
        }
    }

    USBH_PassSystemPower(HubExtension, PowerIrp);
}

NTSTATUS
NTAPI
USBH_FdoPower(IN PUSBHUB_FDO_EXTENSION HubExtension,
              IN PIRP Irp,
              IN UCHAR Minor)
{
    NTSTATUS Status;
    PIO_STACK_LOCATION IoStack;
    POWER_STATE PowerState;
    POWER_STATE DevicePwrState;
    BOOLEAN IsAllPortsD3;
    PUSBHUB_PORT_DATA PortData;
    PDEVICE_OBJECT PdoDevice;
    PUSBHUB_PORT_PDO_EXTENSION PortExtension;
    ULONG Port;

    DPRINT_PWR("USBH_FdoPower: HubExtension - %p, Irp - %p, Minor - %X\n",
               HubExtension,
               Irp,
               Minor);

    switch (Minor)
    {
        case IRP_MN_WAIT_WAKE:
            DPRINT_PWR("USBH_FdoPower: IRP_MN_WAIT_WAKE\n");

            IoCopyCurrentIrpStackLocationToNext(Irp);

            IoSetCompletionRoutine(Irp,
                                   USBH_FdoWWIrpIoCompletion,
                                   HubExtension,
                                   TRUE,
                                   TRUE,
                                   TRUE);

            PoStartNextPowerIrp(Irp);
            IoMarkIrpPending(Irp);
            PoCallDriver(HubExtension->LowerDevice, Irp);

            return STATUS_PENDING;

        case IRP_MN_POWER_SEQUENCE:
            DPRINT_PWR("USBH_FdoPower: IRP_MN_POWER_SEQUENCE\n");
            break;

        case IRP_MN_SET_POWER:
            DPRINT_PWR("USBH_FdoPower: IRP_MN_SET_POWER\n");

            IoStack = IoGetCurrentIrpStackLocation(Irp);
            DPRINT_PWR("USBH_FdoPower: IRP_MN_SET_POWER/DevicePowerState\n");
            PowerState = IoStack->Parameters.Power.State;

            if (IoStack->Parameters.Power.Type == DevicePowerState)
            {
                DPRINT_PWR("USBH_FdoPower: PowerState - %x\n",
                           PowerState.DeviceState);

                if (PowerState.DeviceState == PowerDeviceD3 &&
                    IoStack->Parameters.Power.ShutdownType == PowerActionHibernate &&
                    HubExtension->HibernationPathCount != 0)
                {
                    DPRINT1("USBH_FdoPower: hub stays powered for the hibernation file\n");
                    IoCopyCurrentIrpStackLocationToNext(Irp);
                    PoStartNextPowerIrp(Irp);
                    return PoCallDriver(HubExtension->LowerDevice, Irp);
                }

                if (HubExtension->CurrentPowerState.DeviceState == PowerState.DeviceState)
                {
                    IoCopyCurrentIrpStackLocationToNext(Irp);

                    PoStartNextPowerIrp(Irp);
                    IoMarkIrpPending(Irp);
                    PoCallDriver(HubExtension->LowerDevice, Irp);

                    return STATUS_PENDING;
                }

                switch (PowerState.DeviceState)
                {
                    case PowerDeviceD0:
                        if (!(HubExtension->HubFlags & USBHUB_FDO_FLAG_SET_D0_STATE))
                        {
                            HubExtension->HubFlags &= ~(USBHUB_FDO_FLAG_NOT_D0_STATE |
                                                        USBHUB_FDO_FLAG_DEVICE_STOPPING);

                            HubExtension->HubFlags |= USBHUB_FDO_FLAG_SET_D0_STATE;

                            IoCopyCurrentIrpStackLocationToNext(Irp);

                            IoSetCompletionRoutine(Irp,
                                                   USBH_PowerIrpCompletion,
                                                   HubExtension,
                                                   TRUE,
                                                   TRUE,
                                                   TRUE);
                        }
                        else
                        {
                            IoCopyCurrentIrpStackLocationToNext(Irp);
                            PoStartNextPowerIrp(Irp);
                        }

                        IoMarkIrpPending(Irp);
                        PoCallDriver(HubExtension->LowerDevice, Irp);
                        return STATUS_PENDING;

                    case PowerDeviceD1:
                    case PowerDeviceD2:
                    case PowerDeviceD3:
                        if (HubExtension->ResetRequestCount)
                        {
                            IoCancelIrp(HubExtension->ResetPortIrp);

                            KeWaitForSingleObject(&HubExtension->ResetEvent,
                                                  Executive,
                                                  KernelMode,
                                                  FALSE,
                                                  NULL);
                        }

                        if (!(HubExtension->HubFlags & USBHUB_FDO_FLAG_DEVICE_STOPPED))
                        {
                            HubExtension->HubFlags |= (USBHUB_FDO_FLAG_NOT_D0_STATE |
                                                       USBHUB_FDO_FLAG_DEVICE_STOPPING);

                            IoCancelIrp(HubExtension->SCEIrp);

                            KeWaitForSingleObject(&HubExtension->StatusChangeEvent,
                                                  Executive,
                                                  KernelMode,
                                                  FALSE,
                                                  NULL);
                        }

                        HubExtension->CurrentPowerState.DeviceState = PowerState.DeviceState;

                        if (HubExtension->HubFlags & USBHUB_FDO_FLAG_DO_SUSPENSE &&
                            USBH_CheckIdleAbort(HubExtension, TRUE, TRUE) == TRUE)
                        {
                            HubExtension->HubFlags &= ~(USBHUB_FDO_FLAG_NOT_D0_STATE |
                                                        USBHUB_FDO_FLAG_DEVICE_STOPPING);

                            HubExtension->CurrentPowerState.DeviceState = PowerDeviceD0;

                            USBH_SubmitStatusChangeTransfer(HubExtension);

                            PoStartNextPowerIrp(Irp);

                            Irp->IoStatus.Status = STATUS_UNSUCCESSFUL;
                            IoCompleteRequest(Irp, IO_NO_INCREMENT);

                            HubExtension->HubFlags &= ~USBHUB_FDO_FLAG_DO_SUSPENSE;

                            KeReleaseSemaphore(&HubExtension->IdleSemaphore,
                                               LOW_REALTIME_PRIORITY,
                                               1,
                                               FALSE);

                            return STATUS_UNSUCCESSFUL;
                        }

                        IoCopyCurrentIrpStackLocationToNext(Irp);

                        IoSetCompletionRoutine(Irp,
                                               USBH_PowerIrpCompletion,
                                               HubExtension,
                                               TRUE,
                                               TRUE,
                                               TRUE);

                        PoStartNextPowerIrp(Irp);
                        IoMarkIrpPending(Irp);
                        PoCallDriver(HubExtension->LowerDevice, Irp);

                        if (HubExtension->HubFlags & USBHUB_FDO_FLAG_DO_SUSPENSE)
                        {
                            HubExtension->HubFlags &= ~USBHUB_FDO_FLAG_DO_SUSPENSE;

                            KeReleaseSemaphore(&HubExtension->IdleSemaphore,
                                               LOW_REALTIME_PRIORITY,
                                               1,
                                               FALSE);
                        }

                        return STATUS_PENDING;

                    default:
                        DPRINT1("USBH_FdoPower: Unsupported PowerState.DeviceState\n");
                        PoStartNextPowerIrp(Irp);
                        Irp->IoStatus.Status = STATUS_INVALID_PARAMETER;
                        IoCompleteRequest(Irp, IO_NO_INCREMENT);
                        return STATUS_INVALID_PARAMETER;
                }
            }
            else
            {
                if (PowerState.SystemState != PowerSystemWorking)
                {
                    USBH_GetRootHubExtension(HubExtension)->SystemPowerState.SystemState =
                                                            PowerState.SystemState;
                }

                if (PowerState.SystemState == PowerSystemHibernate)
                {
                    HubExtension->HubFlags |= USBHUB_FDO_FLAG_HIBERNATE_STATE;
                }

                PortData = HubExtension->PortData;

                IsAllPortsD3 = TRUE;

                if (PortData && HubExtension->HubDescriptor)
                {
                    for (Port = 0;
                         Port < HubExtension->HubDescriptor->bNumberOfPorts;
                         Port++)
                    {
                        PdoDevice = PortData[Port].DeviceObject;

                        if (PdoDevice)
                        {
                            PortExtension = PdoDevice->DeviceExtension;

                            if (PortExtension->CurrentPowerState.DeviceState != PowerDeviceD3)
                            {
                                IsAllPortsD3 = FALSE;
                                break;
                            }
                        }
                    }
                }

                if (PowerState.SystemState == PowerSystemWorking)
                {
                    DevicePwrState.DeviceState = PowerDeviceD0;
                }
                else if (HubExtension->HubFlags & USBHUB_FDO_FLAG_PENDING_WAKE_IRP ||
                         !IsAllPortsD3)
                {
                    DevicePwrState.DeviceState = HubExtension->DeviceState[PowerState.SystemState];

                    if (DevicePwrState.DeviceState == PowerDeviceUnspecified)
                    {
                        goto Exit;
                    }
                }
                else
                {
                    DevicePwrState.DeviceState = PowerDeviceD3;
                }

                if (DevicePwrState.DeviceState != HubExtension->CurrentPowerState.DeviceState &&
                    HubExtension->HubFlags & USBHUB_FDO_FLAG_DEVICE_STARTED)
                {
                    HubExtension->PowerIrp = Irp;

                    IoMarkIrpPending(Irp);

                    if (PoRequestPowerIrp(HubExtension->LowerPDO,
                                          IRP_MN_SET_POWER,
                                          DevicePwrState,
                                          USBH_FdoDeferPoRequestCompletion,
                                          (PVOID)HubExtension,
                                          NULL) == STATUS_PENDING)
                    {
                        return STATUS_PENDING;
                    }

                    IoCopyCurrentIrpStackLocationToNext(Irp);
                    PoStartNextPowerIrp(Irp);
                    PoCallDriver(HubExtension->LowerDevice, Irp);

                    return STATUS_PENDING;
                }

            Exit:

                HubExtension->SystemPowerState.SystemState = PowerState.SystemState;

                if (PowerState.SystemState == PowerSystemWorking)
                {
                    USBH_CheckIdleDeferred(HubExtension);
                }

                IoCopyCurrentIrpStackLocationToNext(Irp);
                PoStartNextPowerIrp(Irp);

                return PoCallDriver(HubExtension->LowerDevice, Irp);
            }

            break;

        case IRP_MN_QUERY_POWER:
            DPRINT_PWR("USBH_FdoPower: IRP_MN_QUERY_POWER\n");
            break;

        default:
            DPRINT1("USBH_FdoPower: unknown IRP_MN_POWER!\n");
            break;
    }

    IoCopyCurrentIrpStackLocationToNext(Irp);
    PoStartNextPowerIrp(Irp);
    Status = PoCallDriver(HubExtension->LowerDevice, Irp);

    return Status;
}

static
NTSTATUS
USBH_PdoSetRemoteWakeup(IN PUSBHUB_PORT_PDO_EXTENSION PortExtension,
                        IN BOOLEAN Enable)
{
    struct _URB_CONTROL_FEATURE_REQUEST * Urb;
    NTSTATUS Status;

    Urb = ExAllocatePoolWithTag(NonPagedPool,
                                sizeof(struct _URB_CONTROL_FEATURE_REQUEST),
                                USB_HUB_TAG);

    if (!Urb)
    {
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    RtlZeroMemory(Urb, sizeof(struct _URB_CONTROL_FEATURE_REQUEST));

    Urb->Hdr.Length = sizeof(struct _URB_CONTROL_FEATURE_REQUEST);
    Urb->Hdr.Function = Enable ? URB_FUNCTION_SET_FEATURE_TO_DEVICE :
                                 URB_FUNCTION_CLEAR_FEATURE_TO_DEVICE;
    Urb->FeatureSelector = USB_FEATURE_REMOTE_WAKEUP;

    Status = USBH_SyncSubmitDeviceUrb(PortExtension->HubExtension->RootHubPdo2,
                                      (PURB)Urb,
                                      PortExtension->DeviceHandle);

    ExFreePoolWithTag(Urb, USB_HUB_TAG);

    return Status;
}

static
VOID
USBH_PdoCompletePowerRequests(IN PUSBHUB_PORT_PDO_EXTENSION PortExtension,
                              IN NTSTATUS IdleStatus,
                              IN BOOLEAN CompleteWake)
{
    PUSBHUB_FDO_EXTENSION HubExtension;
    PIRP IdleIrp;
    PIRP WakeIrp = NULL;
    KIRQL OldIrql;

    HubExtension = PortExtension->HubExtension;

    IoAcquireCancelSpinLock(&OldIrql);

    IdleIrp = PortExtension->IdleNotificationIrp;

    if (IdleIrp)
    {
        if (IoSetCancelRoutine(IdleIrp, NULL))
        {
            PortExtension->IdleNotificationIrp = NULL;
            PortExtension->PortPdoFlags &= ~USBHUB_PDO_FLAG_IDLE_NOTIFICATION;
        }
        else
        {
            IdleIrp = NULL;
        }
    }

    if (CompleteWake && PortExtension->PdoWaitWakeIrp)
    {
        WakeIrp = PortExtension->PdoWaitWakeIrp;

        if (IoSetCancelRoutine(WakeIrp, NULL))
        {
            PortExtension->PdoWaitWakeIrp = NULL;
            PortExtension->PortPdoFlags &= ~USBHUB_PDO_FLAG_WAIT_WAKE;
        }
        else
        {
            WakeIrp = NULL;
        }
    }

    IoReleaseCancelSpinLock(OldIrql);

    if (IdleIrp)
    {
        IdleIrp->IoStatus.Status = IdleStatus;
        IoCompleteRequest(IdleIrp, IO_NO_INCREMENT);
    }

    if (WakeIrp)
    {
        if (HubExtension)
        {
            USBH_CompletePowerIrp(HubExtension, WakeIrp, STATUS_POWER_STATE_INVALID);
        }
        else
        {
            PoStartNextPowerIrp(WakeIrp);
            WakeIrp->IoStatus.Status = STATUS_POWER_STATE_INVALID;
            IoCompleteRequest(WakeIrp, IO_NO_INCREMENT);
        }
    }
}

static
NTSTATUS
USBH_PdoSetDevicePowerState(IN PUSBHUB_PORT_PDO_EXTENSION PortExtension,
                            IN POWER_STATE PowerState)
{
    PUSBHUB_FDO_EXTENSION HubExtension;
    BOOLEAN PortAccessible;
    NTSTATUS Status;

    DPRINT_PWR("USBH_PdoSetDevicePowerState: PortExtension - %p, D%d -> D%d\n",
               PortExtension,
               PortExtension->CurrentPowerState.DeviceState - PowerDeviceD0,
               PowerState.DeviceState - PowerDeviceD0);

    if (PowerState.DeviceState < PowerDeviceD0 ||
        PowerState.DeviceState > PowerDeviceD3)
    {
        return STATUS_INVALID_PARAMETER;
    }

    if (PowerState.DeviceState == PortExtension->CurrentPowerState.DeviceState)
    {
        return STATUS_SUCCESS;
    }

    HubExtension = PortExtension->HubExtension;

    if (PowerState.DeviceState == PowerDeviceD0 &&
        (PortExtension->PortPdoFlags & USBHUB_PDO_FLAG_PORT_SUSPENDED) &&
        HubExtension &&
        (HubExtension->HubFlags & USBHUB_FDO_FLAG_DEVICE_STARTED) &&
        HubExtension->CurrentPowerState.DeviceState != PowerDeviceD0)
    {
        USBH_HubSetD0(HubExtension);
    }

    PortAccessible = HubExtension &&
                     PortExtension->DeviceHandle &&
                     (HubExtension->HubFlags & USBHUB_FDO_FLAG_DEVICE_STARTED) &&
                     HubExtension->CurrentPowerState.DeviceState == PowerDeviceD0 &&
                     !(PortExtension->PortPdoFlags & (USBHUB_PDO_FLAG_NOT_CONNECTED |
                                                      USBHUB_PDO_FLAG_DELETE_PENDING));

    if (PowerState.DeviceState == PowerDeviceD0)
    {
        if (PortExtension->PortPdoFlags & USBHUB_PDO_FLAG_PORT_SUSPENDED)
        {
            if (PortAccessible)
            {
                Status = USBH_SyncResumePort(HubExtension, PortExtension->PortNumber);

                if (!NT_SUCCESS(Status))
                {
                    DPRINT1("USBH_PdoSetDevicePowerState: port %u resume failed - %lX\n",
                            PortExtension->PortNumber,
                            Status);
                }
            }

            PortExtension->PortPdoFlags &= ~USBHUB_PDO_FLAG_PORT_SUSPENDED;
        }

        if ((PortExtension->PortPdoFlags & USBHUB_PDO_FLAG_WAKEUP_ENABLED) && PortAccessible)
        {
            USBH_PdoSetRemoteWakeup(PortExtension, FALSE);
        }

        PortExtension->PortPdoFlags &= ~(USBHUB_PDO_FLAG_WAKEUP_ENABLED |
                                         USBHUB_PDO_FLAG_POWER_D1_OR_D2);

        USBH_PdoCompletePowerRequests(PortExtension, STATUS_SUCCESS, FALSE);
    }
    else
    {
        if (PowerState.DeviceState != PowerDeviceD3 &&
            PortAccessible &&
            PortExtension->PdoWaitWakeIrp &&
            (PortExtension->PortPdoFlags & USBHUB_PDO_FLAG_REMOTE_WAKEUP) &&
            !(PortExtension->PortPdoFlags & USBHUB_PDO_FLAG_WAKEUP_ENABLED))
        {
            if (NT_SUCCESS(USBH_PdoSetRemoteWakeup(PortExtension, TRUE)))
            {
                PortExtension->PortPdoFlags |= USBHUB_PDO_FLAG_WAKEUP_ENABLED;
            }
        }

        if (PortAccessible &&
            !(PortExtension->PortPdoFlags & USBHUB_PDO_FLAG_PORT_SUSPENDED))
        {
            Status = USBH_SyncSuspendPort(HubExtension, PortExtension->PortNumber);

            if (NT_SUCCESS(Status))
            {
                PortExtension->PortPdoFlags |= USBHUB_PDO_FLAG_PORT_SUSPENDED;
            }
            else
            {
                DPRINT1("USBH_PdoSetDevicePowerState: port %u suspend failed - %lX\n",
                        PortExtension->PortNumber,
                        Status);
            }
        }

        if (PowerState.DeviceState == PowerDeviceD3)
        {
            PortExtension->PortPdoFlags &= ~USBHUB_PDO_FLAG_POWER_D1_OR_D2;
            USBH_PdoCompletePowerRequests(PortExtension, STATUS_POWER_STATE_INVALID, TRUE);
        }
        else
        {
            PortExtension->PortPdoFlags |= USBHUB_PDO_FLAG_POWER_D1_OR_D2;
        }
    }

    PortExtension->CurrentPowerState = PowerState;
    PoSetPowerState(PortExtension->Common.SelfDevice, DevicePowerState, PowerState);

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
USBH_PdoPower(IN PUSBHUB_PORT_PDO_EXTENSION PortExtension,
              IN PIRP Irp,
              IN UCHAR Minor)
{
    NTSTATUS Status = Irp->IoStatus.Status;
    PUSBHUB_FDO_EXTENSION HubExtension;
    PIO_STACK_LOCATION IoStack;
    BOOLEAN SubmitHubWake = FALSE;
    KIRQL OldIrql;

    DPRINT_PWR("USBH_FdoPower: PortExtension - %p, Irp - %p, Minor - %X\n",
               PortExtension,
               Irp,
               Minor);

    switch (Minor)
    {
      case IRP_MN_WAIT_WAKE:
          DPRINT_PWR("USBHUB_PdoPower: IRP_MN_WAIT_WAKE\n");

          HubExtension = PortExtension->HubExtension;
          if (!HubExtension ||
              !(HubExtension->HubFlags & USBHUB_FDO_FLAG_DEVICE_STARTED))
          {
              Status = STATUS_DELETE_PENDING;
              PoStartNextPowerIrp(Irp);
              break;
          }

          if (PortExtension->Capabilities.DeviceWake == PowerDeviceUnspecified)
          {
              Status = STATUS_NOT_SUPPORTED;
              PoStartNextPowerIrp(Irp);
              break;
          }

          IoAcquireCancelSpinLock(&OldIrql);

          if (PortExtension->PdoWaitWakeIrp)
          {
              Status = STATUS_DEVICE_BUSY;
              IoReleaseCancelSpinLock(OldIrql);
              PoStartNextPowerIrp(Irp);
              break;
          }

          if (Irp->Cancel)
          {
              Status = STATUS_CANCELLED;
              IoReleaseCancelSpinLock(OldIrql);
              PoStartNextPowerIrp(Irp);
              break;
          }

          IoMarkIrpPending(Irp);
          IoSetCancelRoutine(Irp, USBH_PdoWaitWakeCancelRoutine);

          PortExtension->PdoWaitWakeIrp = Irp;
          PortExtension->PortPdoFlags |= USBHUB_PDO_FLAG_WAIT_WAKE;
          InterlockedIncrement(&HubExtension->PendingRequestCount);

          if (!(HubExtension->HubFlags & USBHUB_FDO_FLAG_PENDING_WAKE_IRP))
              SubmitHubWake = TRUE;

          IoReleaseCancelSpinLock(OldIrql);

          if (SubmitHubWake)
          {
              Status = USBH_FdoSubmitWaitWakeIrp(HubExtension);
              if (!NT_SUCCESS(Status) && Status != STATUS_PENDING)
              {
                  USBH_HubCompletePortWakeIrps(HubExtension, Status);
                  return Status;
              }
          }

          return STATUS_PENDING;

      case IRP_MN_POWER_SEQUENCE:
          DPRINT_PWR("USBHUB_PdoPower: IRP_MN_POWER_SEQUENCE\n");
          PoStartNextPowerIrp(Irp);
          break;

      case IRP_MN_SET_POWER:
          DPRINT_PWR("USBHUB_PdoPower: IRP_MN_SET_POWER\n");

          IoStack = IoGetCurrentIrpStackLocation(Irp);

          if (IoStack->Parameters.Power.Type == DevicePowerState)
          {
              Status = USBH_PdoSetDevicePowerState(PortExtension,
                                                   IoStack->Parameters.Power.State);
          }
          else
          {
              Status = STATUS_SUCCESS;
          }

          PoStartNextPowerIrp(Irp);
          break;

      case IRP_MN_QUERY_POWER:
          DPRINT_PWR("USBHUB_PdoPower: IRP_MN_QUERY_POWER\n");
          Status = STATUS_SUCCESS;
          PoStartNextPowerIrp(Irp);
          break;

      default:
          DPRINT1("USBHUB_PdoPower: unknown IRP_MN_POWER!\n");
          PoStartNextPowerIrp(Irp);
          break;
    }

    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);

    return Status;
}
