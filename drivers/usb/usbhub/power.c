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
            (HubExtension->ListensAfterWake || HubExtension->HubFlags & USBHUB_FDO_FLAG_DO_ENUMERATION))
        {
            HubExtension->ListensAfterWake = FALSE;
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

/* A wake waits for a few quick rounds; a timer goes on with growing pauses, 102.3 s in all */
#define USBH_RESTORE_ROUNDS         10
#define USBH_RESTORE_ROUND_MS       10
#define USBH_RESTORE_TIMER_RETRIES  10
#define USBH_RESTORE_TIMER_FIRST_MS 100
/* A port that takes this many requests without a result is broken */
#define USBH_RESTORE_ATTEMPTS       5

static
BOOLEAN
USBH_PortHasPower(
    _In_ PUSBHUB_FDO_EXTENSION HubExtension,
    _In_ PUSB_PORT_STATUS_AND_CHANGE PortStatus)
{
    return USBH_PortStatusIsConnected(PortStatus) ||
           (USBH_IsSuperSpeedHub(HubExtension) ? PortStatus->PortStatus.Usb30PortStatus.PortPower :
                                                 PortStatus->PortStatus.Usb20PortStatus.PortPower);
}

/* A worker asks before each port. The one of a wake takes over from a retry, which stops for it */
static
BOOLEAN
USBH_IsRestoreOver(
    _In_ PUSBHUB_FDO_EXTENSION HubExtension,
    _In_ BOOLEAN IsRetry)
{
    BOOLEAN IsOver;
    KIRQL Irql;

    KeAcquireSpinLock(&HubExtension->RestoreRetryLock, &Irql);
    IsOver = HubExtension->RestoreBlocks || (IsRetry && HubExtension->RestoreWaking);
    KeReleaseSpinLock(&HubExtension->RestoreRetryLock, Irql);
    return IsOver;
}

/* Of the failures, a shortage of memory is returned first, because another round can help then */
static
NTSTATUS
USBH_PowerOnPorts(
    _In_ PUSBHUB_FDO_EXTENSION HubExtension,
    _In_ BOOLEAN IsRetry)
{
    USB_PORT_STATUS_AND_CHANGE PortStatus;
    NTSTATUS Status, Failure = STATUS_SUCCESS;
    PUSBHUB_PORT_DATA PortData;
    BOOLEAN IsWait = FALSE;
    USHORT Port;

    for (Port = 1; Port <= HubExtension->HubDescriptor->bNumberOfPorts; Port++)
    {
        PortData = &HubExtension->PortData[Port - 1];
        if (!PortData->NeedsRestore)
            continue;
        if (USBH_IsRestoreOver(HubExtension, IsRetry))
            return STATUS_CANCELLED;

        Status = USBH_SyncGetPortStatus(HubExtension, Port, &PortStatus, sizeof(PortStatus));
        if (NT_SUCCESS(Status) && !USBH_PortHasPower(HubExtension, &PortStatus) &&
            !PortStatus.PortStatus.Usb20PortStatus.OverCurrent && PortData->RestoreAttempts < USBH_RESTORE_ATTEMPTS)
        {
            PortData->PortStatus = PortStatus;
            Status = USBH_SyncPowerOnPort(HubExtension, Port, FALSE);
            if (NT_SUCCESS(Status))
            {
                PortData->RestoreAttempts++;
                IsWait = TRUE;
            }
        }
        if (Status == STATUS_INSUFFICIENT_RESOURCES || NT_SUCCESS(Failure))
            Failure = Status;
    }

    if (IsWait)
        USBH_Wait(2 * HubExtension->HubDescriptor->bPowerOnToPowerGood);
    return Failure;
}

/* The hub has just answered; requests that failed around the sleep made the driver give it up */
static
VOID
USBH_ResumeFailedHub(
    _In_ PUSBHUB_FDO_EXTENSION HubExtension)
{
    if (!(HubExtension->HubFlags & USBHUB_FDO_FLAG_DEVICE_FAILED))
        return;

    HubExtension->HubFlags &= ~USBHUB_FDO_FLAG_DEVICE_FAILED;
    HubExtension->RequestErrors = 0;
    if (KeReadStateEvent(&HubExtension->StatusChangeEvent) && !HubExtension->ResetRequestCount)
        USBH_SubmitStatusChangeTransfer(HubExtension);
}

/* The device was given up, so it has to be created again; the enumeration does not tell when it fails */
static
NTSTATUS
USBH_EnumeratePortAgain(
    _In_ PUSBHUB_FDO_EXTENSION HubExtension,
    _In_ PUSBHUB_PORT_DATA PortData)
{
    if (InterlockedCompareExchange(&HubExtension->EnumWorkerQueued, 0, 0))
        return STATUS_DEVICE_NOT_READY;

    if (PortData->ConnectionStatus != DeviceConnected)
    {
        if (PortData->RestoreAttempts >= USBH_RESTORE_ATTEMPTS)
            return STATUS_SUCCESS;
        PortData->RestoreAttempts++;
        PortData->ConnectionStatus = DeviceConnected;
    }

    USBH_ResumeFailedHub(HubExtension);
    HubExtension->HubFlags |= USBHUB_FDO_FLAG_DO_ENUMERATION;
    IoInvalidateDeviceRelations(HubExtension->LowerPDO, BusRelations);
    return STATUS_DEVICE_NOT_READY;
}

/* The bus compares only the device descriptors, which two devices of one model share. The PDO is still in D3 and refuses requests */
static
NTSTATUS
USBH_CheckSerialNumber(
    _In_ PUSBHUB_FDO_EXTENSION HubExtension,
    _In_ PUSBHUB_PORT_PDO_EXTENSION PortExtension)
{
    struct _URB_CONTROL_DESCRIPTOR_REQUEST Urb;
    PUSB_STRING_DESCRIPTOR Descriptor;
    ULONG Length;
    NTSTATUS Status;

    if (!PortExtension->SerialNumber)
        return STATUS_SUCCESS;

    ASSERT(PortExtension->DeviceHandle != NULL);
    ASSERT(PortExtension->LanguageIdCached);
    ASSERT(PortExtension->SN_DescriptorLength >= sizeof(UNICODE_NULL));
    Length = PortExtension->SN_DescriptorLength - sizeof(UNICODE_NULL);

    Descriptor = ExAllocatePoolZero(NonPagedPool, FIELD_OFFSET(USB_STRING_DESCRIPTOR, bString) + Length + 1, USB_HUB_TAG);
    if (!Descriptor)
        return STATUS_INSUFFICIENT_RESOURCES;

    RtlZeroMemory(&Urb, sizeof(Urb));
    Urb.Hdr.Function = URB_FUNCTION_GET_DESCRIPTOR_FROM_DEVICE;
    Urb.Hdr.Length = sizeof(Urb);
    Urb.TransferBuffer = Descriptor;
    Urb.TransferBufferLength = FIELD_OFFSET(USB_STRING_DESCRIPTOR, bString) + Length;
    Urb.Index = PortExtension->DeviceDescriptor.iSerialNumber;
    Urb.DescriptorType = USB_STRING_DESCRIPTOR_TYPE;
    Urb.LanguageId = PortExtension->SelectedLanguageId;

    /* An odd length ends with half a character, which the stored string left out */
    Status = USBH_SyncSubmitDeviceUrb(HubExtension->RootHubPdo2, (PURB)&Urb, PortExtension->DeviceHandle);
    if (NT_SUCCESS(Status) &&
        (Urb.TransferBufferLength != FIELD_OFFSET(USB_STRING_DESCRIPTOR, bString) + Length ||
         Descriptor->bDescriptorType != USB_STRING_DESCRIPTOR_TYPE ||
         (Descriptor->bLength & ~1) != FIELD_OFFSET(USB_STRING_DESCRIPTOR, bString) + Length ||
         RtlCompareMemory(Descriptor->bString, PortExtension->SerialNumber, Length) != Length))
    {
        Status = STATUS_NO_SUCH_DEVICE;
    }

    ExFreePoolWithTag(Descriptor, USB_HUB_TAG);
    return Status;
}

/* Success means that the state of the port is known and nothing is left to do for it */
static
NTSTATUS
USBH_RestorePort(
    _In_ PUSBHUB_FDO_EXTENSION HubExtension,
    _In_ USHORT Port,
    _In_ BOOLEAN IsRetry,
    _Out_ PBOOLEAN IsCycle)
{
    PUSBHUB_PORT_DATA PortData = &HubExtension->PortData[Port - 1];
    PUSBHUB_PORT_PDO_EXTENSION PortExtension;
    USB_PORT_STATUS_AND_CHANGE PortStatus;
    NTSTATUS Status;

    *IsCycle = FALSE;
    Status = USBH_SyncGetPortStatus(HubExtension, Port, &PortStatus, sizeof(PortStatus));
    if (!NT_SUCCESS(Status))
        return Status;

    /* ProcessPortStateChange gives the port power again when the overcurrent is over */
    if (PortStatus.PortStatus.Usb20PortStatus.OverCurrent)
        return STATUS_SUCCESS;

    if (!USBH_PortHasPower(HubExtension, &PortStatus) && PortData->RestoreAttempts < USBH_RESTORE_ATTEMPTS)
        return STATUS_DEVICE_NOT_READY;

    if (!PortData->DeviceObject)
    {
        if (!USBH_PortStatusIsConnected(&PortStatus))
            return STATUS_SUCCESS;
        if (IsRetry)
            return USBH_EnumeratePortAgain(HubExtension, PortData);
        return PortData->ConnectionStatus == DeviceConnected ? STATUS_DEVICE_NOT_READY : STATUS_SUCCESS;
    }

    PortExtension = PortData->DeviceObject->DeviceExtension;
    ASSERT(PortExtension->PortNumber == Port);

    /* A SuperSpeed port enables itself for a device that attaches, which then has lost its state (xHCI 4.3) */
    if (!PortExtension->DeviceHandle ||
        (USBH_PortStatusIsResetComplete(&PortStatus) && !USBH_PortChangeHasConnect(&PortStatus) && !PortExtension->ConnectChanged))
    {
        return STATUS_SUCCESS;
    }

    if (!USBH_PortStatusIsConnected(&PortStatus) && !USBH_WaitForPortReattach(HubExtension, PortExtension))
    {
        if (USBH_IsRestoreOver(HubExtension, IsRetry))
            return STATUS_CANCELLED;

        /* The wait also ends when the hub never answered */
        Status = USBH_SyncGetPortStatus(HubExtension, Port, &PortStatus, sizeof(PortStatus));
        if (!NT_SUCCESS(Status))
            return Status;
        if (!USBH_PortHasPower(HubExtension, &PortStatus) && PortData->RestoreAttempts < USBH_RESTORE_ATTEMPTS)
            return STATUS_DEVICE_NOT_READY;
        if (!USBH_PortStatusIsConnected(&PortStatus))
        {
            DPRINT1("USBH_RestorePort: the device of port %u is gone\n", Port);
            PortData->NeedsRestore = FALSE;
            PortData->ConnectionStatus = NoDeviceConnected;
            RtlZeroMemory(&PortStatus, sizeof(PortStatus));
            USBH_PortChangeMarkConnect(&PortStatus);
            USBH_ProcessPortStateChange(HubExtension, Port, &PortStatus);
            return STATUS_SUCCESS;
        }
    }

    /* The driver of the device was told to wake long ago and starts over with a new device, but the system needs its own */
    if (IsRetry && InterlockedCompareExchange(&PortExtension->SystemPathCount, 0, 0) == 0)
    {
        *IsCycle = TRUE;
        return STATUS_DEVICE_NOT_READY;
    }

    PortExtension->ConnectChanged = TRUE;
    Status = USBH_ResetDevice(HubExtension, Port, TRUE, FALSE);
    DPRINT1("USBH_RestorePort: port %u lost its device state, reset it - %lX\n", Port, Status);
    if (NT_SUCCESS(Status))
        Status = USBH_CheckSerialNumber(HubExtension, PortExtension);
    if (Status == STATUS_INSUFFICIENT_RESOURCES)
        return Status;
    if (!NT_SUCCESS(Status))
    {
        *IsCycle = TRUE;
        return STATUS_DEVICE_NOT_READY;
    }

    PortExtension->ConnectChanged = FALSE;
    PortExtension->PortPdoFlags &= ~(USBHUB_PDO_FLAG_PORT_SUSPENDED | USBHUB_PDO_FLAG_WAKEUP_ENABLED);
    return STATUS_SUCCESS;
}

static
NTSTATUS
USBH_RestorePorts(
    _In_ PUSBHUB_FDO_EXTENSION HubExtension,
    _In_ BOOLEAN IsRetry)
{
    NTSTATUS Status, Failure;
    BOOLEAN IsCycle;
    USHORT Port;
    KIRQL Irql;

    ASSERT(KeReadStateSemaphore(&HubExtension->RestoreSemaphore) == 0);

    KeAcquireSpinLock(&HubExtension->RestoreRetryLock, &Irql);
    if (HubExtension->RestoreBlocks || (IsRetry && HubExtension->RestoreWaking))
    {
        KeReleaseSpinLock(&HubExtension->RestoreRetryLock, Irql);
        return STATUS_CANCELLED;
    }
    ASSERT(HubExtension->HubDescriptor != NULL);
    ASSERT(HubExtension->PortData != NULL);
    for (Port = 0; HubExtension->RestoreAll && Port < HubExtension->HubDescriptor->bNumberOfPorts; Port++)
    {
        HubExtension->PortData[Port].NeedsRestore = TRUE;
        HubExtension->PortData[Port].RestoreAttempts = 0;
    }
    HubExtension->RestoreAll = FALSE;
    KeReleaseSpinLock(&HubExtension->RestoreRetryLock, Irql);

    KeWaitForSingleObject(&HubExtension->HubSemaphore, Executive, KernelMode, FALSE, NULL);
    Failure = USBH_PowerOnPorts(HubExtension, IsRetry);
    KeReleaseSemaphore(&HubExtension->HubSemaphore, LOW_REALTIME_PRIORITY, 1, FALSE);

    for (Port = 1; Port <= HubExtension->HubDescriptor->bNumberOfPorts; Port++)
    {
        KeWaitForSingleObject(&HubExtension->HubSemaphore, Executive, KernelMode, FALSE, NULL);
        IsCycle = FALSE;
        Status = STATUS_SUCCESS;
        if (USBH_IsRestoreOver(HubExtension, IsRetry))
        {
            Status = STATUS_CANCELLED;
        }
        else if (HubExtension->PortData[Port - 1].NeedsRestore)
        {
            Status = USBH_RestorePort(HubExtension, Port, IsRetry, &IsCycle);
            if (NT_SUCCESS(Status))
                HubExtension->PortData[Port - 1].NeedsRestore = FALSE;
        }
        KeReleaseSemaphore(&HubExtension->HubSemaphore, LOW_REALTIME_PRIORITY, 1, FALSE);

        ASSERT(!IsCycle || !NT_SUCCESS(Status));
        if (IsCycle)
            USBH_CyclePort(HubExtension, Port);
        if (Status == STATUS_CANCELLED)
            return Status;
        if (Status == STATUS_INSUFFICIENT_RESOURCES || NT_SUCCESS(Failure))
            Failure = Status;
    }
    if (NT_SUCCESS(Failure))
        USBH_ResumeFailedHub(HubExtension);
    return Failure;
}

static
BOOLEAN
USBH_NeedsPortRestore(
    _In_ PUSBHUB_FDO_EXTENSION HubExtension)
{
    USHORT Port;

    ASSERT(!HubExtension->RestoreBlocks);
    ASSERT(HubExtension->HubDescriptor != NULL);
    ASSERT(HubExtension->PortData != NULL);

    if (HubExtension->RestoreAll)
        return TRUE;
    for (Port = 0; Port < HubExtension->HubDescriptor->bNumberOfPorts; Port++)
    {
        if (HubExtension->PortData[Port].NeedsRestore)
            return TRUE;
    }
    return FALSE;
}

/* RestoreRetryLock is held */
static
VOID
USBH_SetRestoreTimer(
    _Inout_ PUSBHUB_FDO_EXTENSION HubExtension)
{
    LARGE_INTEGER DueTime;

    ASSERT(!HubExtension->RestoreBlocks);
    ASSERT(!HubExtension->RestoreWaking);
    ASSERT(!HubExtension->RestoreRetryActive);
    ASSERT(HubExtension->RestoreRetries < USBH_RESTORE_TIMER_RETRIES);

    if (!NT_SUCCESS(IoAcquireRemoveLock(&HubExtension->RestoreLock, &HubExtension->RestoreRetryTimer)))
        return;

    HubExtension->RestoreRetryActive = TRUE;
    DueTime.QuadPart = -10000LL * ((LONGLONG)USBH_RESTORE_TIMER_FIRST_MS << HubExtension->RestoreRetries);
    KeSetTimer(&HubExtension->RestoreRetryTimer, DueTime, &HubExtension->RestoreRetryDpc);
}

static
VOID
NTAPI
USBH_RetryRestoreWorker(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PVOID Context)
{
    PUSBHUB_FDO_EXTENSION HubExtension = DeviceObject->DeviceExtension;
    KIRQL Irql;

    UNREFERENCED_PARAMETER(Context);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(HubExtension->RestoreRetryActive);

    KeWaitForSingleObject(&HubExtension->RestoreSemaphore, Executive, KernelMode, FALSE, NULL);
    if (!USBH_IsRestoreOver(HubExtension, TRUE))
    {
        if (HubExtension->CurrentPowerState.DeviceState != PowerDeviceD0)
            USBH_HubSetD0(HubExtension);
        if (HubExtension->CurrentPowerState.DeviceState == PowerDeviceD0)
            USBH_RestorePorts(HubExtension, TRUE);
    }

    KeAcquireSpinLock(&HubExtension->RestoreRetryLock, &Irql);
    HubExtension->RestoreRetryActive = FALSE;
    if (!HubExtension->RestoreBlocks && !HubExtension->RestoreWaking && USBH_NeedsPortRestore(HubExtension))
    {
        if (++HubExtension->RestoreRetries < USBH_RESTORE_TIMER_RETRIES)
            USBH_SetRestoreTimer(HubExtension);
        else
            DPRINT1("USBH_RetryRestoreWorker: a port is still not set up, the next change on the hub or wake tries again\n");
    }
    KeReleaseSpinLock(&HubExtension->RestoreRetryLock, Irql);
    KeReleaseSemaphore(&HubExtension->RestoreSemaphore, LOW_REALTIME_PRIORITY, 1, FALSE);
    IoReleaseRemoveLock(&HubExtension->RestoreLock, &HubExtension->RestoreRetryTimer);
}

static
VOID
NTAPI
USBH_RestoreRetryDpcRoutine(
    _In_ PKDPC Dpc,
    _In_opt_ PVOID Context,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    PUSBHUB_FDO_EXTENSION HubExtension = Context;

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);
    ASSERT(HubExtension->RestoreRetryActive);
    IoQueueWorkItem(HubExtension->RestoreRetryWorkItem, USBH_RetryRestoreWorker, DelayedWorkQueue, NULL);
}

VOID
USBH_InitializePortRestore(
    _Inout_ PUSBHUB_FDO_EXTENSION HubExtension)
{
    HubExtension->RestoreBlocks = USBH_RESTORE_STOPPED;
    KeInitializeSemaphore(&HubExtension->RestoreSemaphore, 1, 1);
    KeInitializeSpinLock(&HubExtension->RestoreRetryLock);
    KeInitializeTimer(&HubExtension->RestoreRetryTimer);
    KeInitializeDpc(&HubExtension->RestoreRetryDpc, USBH_RestoreRetryDpcRoutine, HubExtension);
}

/* Every end of the restore comes through here; stopping and removing also wait for the port that is being restored */
VOID
USBH_BlockPortRestore(
    _Inout_ PUSBHUB_FDO_EXTENSION HubExtension,
    _In_ ULONG Reason)
{
    BOOLEAN IsCancelled;
    KIRQL Irql;

    ASSERT(Reason == USBH_RESTORE_SLEEPING || Reason == USBH_RESTORE_STOPPED || Reason == USBH_RESTORE_REMOVED);

    KeAcquireSpinLock(&HubExtension->RestoreRetryLock, &Irql);
    WriteULongRelease(&HubExtension->RestoreBlocks, HubExtension->RestoreBlocks | Reason);
    IsCancelled = KeCancelTimer(&HubExtension->RestoreRetryTimer);
    ASSERT(!IsCancelled || HubExtension->RestoreRetryActive);
    if (IsCancelled)
        HubExtension->RestoreRetryActive = FALSE;
    KeReleaseSpinLock(&HubExtension->RestoreRetryLock, Irql);

    if (IsCancelled)
        IoReleaseRemoveLock(&HubExtension->RestoreLock, &HubExtension->RestoreRetryTimer);

    if (Reason == USBH_RESTORE_SLEEPING)
        return;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    KeWaitForSingleObject(&HubExtension->RestoreSemaphore, Executive, KernelMode, FALSE, NULL);
    KeReleaseSemaphore(&HubExtension->RestoreSemaphore, LOW_REALTIME_PRIORITY, 1, FALSE);
}

static
VOID
USBH_ForgetConnectChanges(
    _In_ PUSBHUB_FDO_EXTENSION HubExtension)
{
    PDEVICE_OBJECT PortDevice;
    USHORT Port;

    if (!HubExtension->PortData || !HubExtension->HubDescriptor)
        return;

    for (Port = 0; Port < HubExtension->HubDescriptor->bNumberOfPorts; Port++)
    {
        PortDevice = HubExtension->PortData[Port].DeviceObject;
        if (PortDevice && !HubExtension->RestoreAll && !HubExtension->PortData[Port].NeedsRestore)
            ((PUSBHUB_PORT_PDO_EXTENSION)PortDevice->DeviceExtension)->ConnectChanged = FALSE;
    }
}

/* The hub has started, which is the only way back from a stop; nothing leads back from a removal */
VOID
USBH_AllowPortRestore(
    _Inout_ PUSBHUB_FDO_EXTENSION HubExtension)
{
    KIRQL Irql;

    ASSERT(HubExtension->HubDescriptor != NULL);
    ASSERT(HubExtension->PortData != NULL);

    KeAcquireSpinLock(&HubExtension->RestoreRetryLock, &Irql);
    WriteULongRelease(&HubExtension->RestoreBlocks, HubExtension->RestoreBlocks & ~USBH_RESTORE_STOPPED);
    KeReleaseSpinLock(&HubExtension->RestoreRetryLock, Irql);

    USBH_ResumePortRestore(HubExtension);
}

/* A change on the hub is a new chance for a port that the timer gave up */
VOID
USBH_ResumePortRestore(
    _Inout_ PUSBHUB_FDO_EXTENSION HubExtension)
{
    KIRQL Irql;

    KeAcquireSpinLock(&HubExtension->RestoreRetryLock, &Irql);
    if (!HubExtension->RestoreBlocks && !HubExtension->RestoreWaking && !HubExtension->RestoreRetryActive &&
        USBH_NeedsPortRestore(HubExtension))
    {
        HubExtension->RestoreRetries = 0;
        USBH_SetRestoreTimer(HubExtension);
    }
    KeReleaseSpinLock(&HubExtension->RestoreRetryLock, Irql);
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
    ULONG Round = 0;
    KIRQL Irql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(HubExtension->RestoreWaking);

    KeWaitForSingleObject(&HubExtension->RestoreSemaphore, Executive, KernelMode, FALSE, NULL);
    while (USBH_RestorePorts(HubExtension, FALSE) == STATUS_INSUFFICIENT_RESOURCES && ++Round <= USBH_RESTORE_ROUNDS)
        USBH_Wait(USBH_RESTORE_ROUND_MS);

    KeAcquireSpinLock(&HubExtension->RestoreRetryLock, &Irql);
    HubExtension->RestoreWaking = FALSE;
    if (!HubExtension->RestoreBlocks && !HubExtension->RestoreRetryActive && USBH_NeedsPortRestore(HubExtension))
        USBH_SetRestoreTimer(HubExtension);
    KeReleaseSpinLock(&HubExtension->RestoreRetryLock, Irql);
    KeReleaseSemaphore(&HubExtension->RestoreSemaphore, LOW_REALTIME_PRIORITY, 1, FALSE);

    /* The next wake may use the work item again as soon as the request is passed on */
    USBH_PassSystemPower(HubExtension, Context);
    IoReleaseRemoveLock(&HubExtension->RestoreLock, Context);
}

/* The only end of a sleep. A hub without power comes back later, before its ports. Returns TRUE when a worker passes the request on */
static
BOOLEAN
USBH_WakePortRestore(
    _Inout_ PUSBHUB_FDO_EXTENSION HubExtension,
    _In_ PIRP Irp,
    _In_ BOOLEAN HasPower)
{
    BOOLEAN IsDeferred = FALSE;
    KIRQL Irql;

    KeAcquireSpinLock(&HubExtension->RestoreRetryLock, &Irql);
    ASSERT(!HubExtension->RestoreWaking);
    WriteULongRelease(&HubExtension->RestoreBlocks, HubExtension->RestoreBlocks & ~USBH_RESTORE_SLEEPING);
    HubExtension->RestoreAll = TRUE;
    HubExtension->RestoreRetries = 0;
    if (!HubExtension->RestoreBlocks)
    {
        IsDeferred = HasPower && NT_SUCCESS(IoAcquireRemoveLock(&HubExtension->RestoreLock, Irp));
        HubExtension->RestoreWaking = IsDeferred;
        if (!HasPower && !HubExtension->RestoreRetryActive)
            USBH_SetRestoreTimer(HubExtension);
    }
    KeReleaseSpinLock(&HubExtension->RestoreRetryLock, Irql);

    if (IsDeferred)
        IoQueueWorkItem(HubExtension->RestoreWorkItem, USBH_RestorePortsWorker, DelayedWorkQueue, Irp);
    return IsDeferred;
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

        if (USBH_WakePortRestore(HubExtension, PowerIrp, NT_SUCCESS(IoStatus->Status)))
            return;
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

                            /* A hub that has not begun to wait for changes, or was given up, has the event set */
                            if (!KeReadStateEvent(&HubExtension->StatusChangeEvent))
                                HubExtension->ListensAfterWake = TRUE;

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
                    USBH_BlockPortRestore(HubExtension, USBH_RESTORE_SLEEPING);
                    USBH_ForgetConnectChanges(HubExtension);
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

                    /* The system changes its state whether or not the hub can follow */
                    if (PowerState.SystemState == PowerSystemWorking)
                    {
                        if (HubExtension->LowerPDO == HubExtension->RootHubPdo)
                            HubExtension->SystemPowerState.SystemState = PowerSystemWorking;
                        USBH_WakePortRestore(HubExtension, Irp, FALSE);
                    }
                    USBH_PassSystemPower(HubExtension, Irp);

                    return STATUS_PENDING;
                }

            Exit:

                HubExtension->SystemPowerState.SystemState = PowerState.SystemState;

                /* A hub that could not follow into the sleep lost its ports all the same */
                if (PowerState.SystemState == PowerSystemWorking)
                {
                    IoMarkIrpPending(Irp);
                    if (!USBH_WakePortRestore(HubExtension, Irp, TRUE))
                        USBH_PassSystemPower(HubExtension, Irp);
                    return STATUS_PENDING;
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
