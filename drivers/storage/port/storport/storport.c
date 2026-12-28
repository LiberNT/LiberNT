/*
 * PROJECT:     ReactOS Storport Driver
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     Storport driver main file
 * COPYRIGHT:   Copyright 2017 Eric Kohl (eric.kohl@reactos.org)
 */

/* INCLUDES *******************************************************************/

#include "precomp.h"

#include <sptilib.h>

#define NDEBUG
#include <debug.h>


/* GLOBALS ********************************************************************/

ULONG PortNumber = 0;

#ifdef _WIN64
C_ASSERT(sizeof(HW_INITIALIZATION_DATA) == 208);
#endif


/* FUNCTIONS ******************************************************************/

static
NTSTATUS
PortAddDriverInitData(
    PDRIVER_OBJECT_EXTENSION DriverExtension,
    PHW_INITIALIZATION_DATA HwInitializationData)
{
    PDRIVER_INIT_DATA InitData;
    ULONG CopyLength;

    DPRINT("PortAddDriverInitData()\n");

    InitData = ExAllocatePoolWithTag(NonPagedPool,
                                     sizeof(DRIVER_INIT_DATA),
                                     TAG_INIT_DATA);
    if (InitData == NULL)
        return STATUS_NO_MEMORY;

    RtlZeroMemory(&InitData->HwInitData, sizeof(InitData->HwInitData));
    CopyLength = min(HwInitializationData->HwInitializationDataSize, sizeof(InitData->HwInitData));
    RtlCopyMemory(&InitData->HwInitData, HwInitializationData, CopyLength);

    InsertHeadList(&DriverExtension->InitDataListHead,
                   &InitData->Entry);

    return STATUS_SUCCESS;
}


static
VOID
PortDeleteDriverInitData(
    PDRIVER_OBJECT_EXTENSION DriverExtension)
{
    PDRIVER_INIT_DATA InitData;
    PLIST_ENTRY ListEntry;

    DPRINT1("PortDeleteDriverInitData()\n");

    ListEntry = DriverExtension->InitDataListHead.Flink;
    while (ListEntry != &DriverExtension->InitDataListHead)
    {
        InitData = CONTAINING_RECORD(ListEntry,
                                     DRIVER_INIT_DATA,
                                     Entry);

        RemoveEntryList(&InitData->Entry);

        ExFreePoolWithTag(InitData,
                          TAG_INIT_DATA);

        ListEntry = DriverExtension->InitDataListHead.Flink;
    }
}


PHW_INITIALIZATION_DATA
PortGetDriverInitData(
    PDRIVER_OBJECT_EXTENSION DriverExtension,
    INTERFACE_TYPE InterfaceType)
{
    PDRIVER_INIT_DATA InitData;
    PLIST_ENTRY ListEntry;

    DPRINT("PortGetDriverInitData()\n");

    ListEntry = DriverExtension->InitDataListHead.Flink;
    while (ListEntry != &DriverExtension->InitDataListHead)
    {
        InitData = CONTAINING_RECORD(ListEntry,
                                     DRIVER_INIT_DATA,
                                     Entry);
        if (InitData->HwInitData.AdapterInterfaceType == InterfaceType)
            return &InitData->HwInitData;

        ListEntry = ListEntry->Flink;
    }

    return NULL;
}


PHW_INITIALIZATION_DATA
PortGetVirtualDriverInitData(
    PDRIVER_OBJECT_EXTENSION DriverExtension)
{
    PDRIVER_INIT_DATA InitData;
    PLIST_ENTRY ListEntry;

    for (ListEntry = DriverExtension->InitDataListHead.Flink;
         ListEntry != &DriverExtension->InitDataListHead;
         ListEntry = ListEntry->Flink)
    {
        InitData = CONTAINING_RECORD(ListEntry, DRIVER_INIT_DATA, Entry);
        if (InitData->HwInitData.FeatureSupport & STOR_FEATURE_VIRTUAL_MINIPORT)
            return &InitData->HwInitData;
    }

    return NULL;
}


static
ULONG
PortMessageLockCount(
    PFDO_DEVICE_EXTENSION DeviceExtension)
{
    if ((DeviceExtension->MessageInfo == NULL) || (DeviceExtension->MessageInfo->MessageCount == 0))
        return 0;
    if (DeviceExtension->Miniport.PortConfig.InterruptSynchronizationMode != InterruptSynchronizePerMessage)
        return 1;
    return DeviceExtension->MessageInfo->MessageCount;
}

/* The message of the redirection range that interrupts the processor starting the request */
static
ULONG
PortStartIoMessage(
    PFDO_DEVICE_EXTENSION DeviceExtension,
    PPROCESSOR_NUMBER ProcessorNumber,
    ULONG ProcessorIndex)
{
    PIO_INTERRUPT_MESSAGE_INFO Info = DeviceExtension->MessageInfo;
    ULONG First = DeviceExtension->PerfFirstMessage;
    ULONG Last = DeviceExtension->PerfLastMessage;
    ULONG Message;

    if (!DeviceExtension->PerfConfigured || !(DeviceExtension->PerfFlags & STOR_PERF_INTERRUPT_MESSAGE_RANGES) ||
        Info == NULL || First > Last || First >= Info->MessageCount)
    {
        return 0;
    }
    if (Last >= Info->MessageCount)
        Last = Info->MessageCount - 1;

    if (ProcessorNumber->Group == 0 && ProcessorNumber->Number < sizeof(KAFFINITY) * 8)
    {
        for (Message = First; Message <= Last; Message++)
        {
            if (Info->MessageInfo[Message].TargetProcessorSet & ((KAFFINITY)1 << ProcessorNumber->Number))
                return Message;
        }
    }

    /* TODO: message targets past processor group 0; those processors take a message of the range in turn */
    return First + ProcessorIndex % (Last - First + 1);
}

static
KIRQL
PortAcquireMessageLocks(
    PFDO_DEVICE_EXTENSION DeviceExtension,
    ULONG Count)
{
    PIO_INTERRUPT_MESSAGE_INFO Info = DeviceExtension->MessageInfo;
    PULONG Order = DeviceExtension->MessageLockOrder;
    KIRQL OldIrql;
    ULONG Index;

    ASSERT(Order != NULL);
    ASSERT(Count != 0 && Count <= Info->MessageCount);
    OldIrql = KeAcquireInterruptSpinLock(Info->MessageInfo[Order[0]].InterruptObject);
    for (Index = 1; Index < Count; Index++)
    {
        ASSERT(Info->MessageInfo[Order[Index]].Irql >= Info->MessageInfo[Order[Index - 1]].Irql);
        KeAcquireInterruptSpinLock(Info->MessageInfo[Order[Index]].InterruptObject);
    }
    return OldIrql;
}

static
VOID
PortReleaseMessageLocks(
    PFDO_DEVICE_EXTENSION DeviceExtension,
    ULONG Count,
    KIRQL OldIrql)
{
    PIO_INTERRUPT_MESSAGE_INFO Info = DeviceExtension->MessageInfo;
    PULONG Order = DeviceExtension->MessageLockOrder;
    ULONG Index;

    ASSERT(Order != NULL);
    ASSERT(Count != 0 && Count <= Info->MessageCount);
    for (Index = Count - 1; Index > 0; Index--)
        KeReleaseInterruptSpinLock(Info->MessageInfo[Order[Index]].InterruptObject,
                                   (KIRQL)Info->MessageInfo[Order[Index - 1]].Irql);
    KeReleaseInterruptSpinLock(Info->MessageInfo[Order[0]].InterruptObject, OldIrql);
}

C_ASSERT(RTL_FIELD_SIZE(STOR_LOCK_HANDLE, Context) == sizeof(KLOCK_QUEUE_HANDLE));
C_ASSERT(FIELD_OFFSET(STOR_LOCK_HANDLE, Context.OldIrql) - FIELD_OFFSET(STOR_LOCK_HANDLE, Context) ==
         FIELD_OFFSET(KLOCK_QUEUE_HANDLE, OldIrql));
C_ASSERT(RTL_FIELD_SIZE(STOR_DPC, Lock) == sizeof(KSPIN_LOCK));

ULONG
PortAcquireSpinLock(
    PFDO_DEVICE_EXTENSION DeviceExtension,
    STOR_SPINLOCK SpinLock,
    PVOID LockContext,
    PSTOR_LOCK_HANDLE LockHandle)
{
    PKLOCK_QUEUE_HANDLE QueueHandle = (PKLOCK_QUEUE_HANDLE)&LockHandle->Context;
    PSTOR_DPC Dpc = (PSTOR_DPC)LockContext;

    DPRINT("PortAcquireSpinLock(%p %lu %p %p)\n",
           DeviceExtension, SpinLock, LockContext, LockHandle);

    if (SpinLock != DpcLock && SpinLock != StartIoLock && SpinLock != InterruptLock &&
        SpinLock != ThreadedDpcLock && SpinLock != DpcLevelLock)
    {
        LockHandle->Lock = InvalidLock;
        return STOR_STATUS_INVALID_PARAMETER;
    }

    LockHandle->Lock = InvalidLock;
    if ((SpinLock == DpcLevelLock) && (KeGetCurrentIrql() < DISPATCH_LEVEL))
        return STOR_STATUS_INVALID_IRQL;
    if ((Dpc == NULL) && (SpinLock != StartIoLock) && (SpinLock != InterruptLock))
        return STOR_STATUS_INVALID_PARAMETER;

    if (DeviceExtension->DumpMode)
    {
        LockHandle->Context.OldIrql = KeGetCurrentIrql();
        return STOR_STATUS_SUCCESS;
    }

    LockHandle->Lock = SpinLock;
    switch (SpinLock)
    {
        case DpcLock: /* 1, */
            KeAcquireInStackQueuedSpinLock((PKSPIN_LOCK)&Dpc->Lock, QueueHandle);
            break;

        case StartIoLock: /* 2 */
            KeAcquireSpinLock(&DeviceExtension->MiniportExLock, &LockHandle->Context.OldIrql);
            DeviceExtension->StartIoOwner = KeGetCurrentProcessorNumberEx(NULL);
            break;

        case InterruptLock: /* 3 */
            DPRINT("InterruptLock\n");
            if (DeviceExtension->Interrupt != NULL)
                LockHandle->Context.OldIrql = KeAcquireInterruptSpinLock(DeviceExtension->Interrupt);
            else if (PortMessageLockCount(DeviceExtension) != 0)
                LockHandle->Context.OldIrql = PortAcquireMessageLocks(DeviceExtension, PortMessageLockCount(DeviceExtension));
            else
                KeAcquireSpinLock(&DeviceExtension->NoInterruptLock, &LockHandle->Context.OldIrql);
            break;

        case ThreadedDpcLock:
            KeAcquireInStackQueuedSpinLockForDpc((PKSPIN_LOCK)&Dpc->Lock, QueueHandle);
            break;

        case DpcLevelLock:
            KeAcquireInStackQueuedSpinLockAtDpcLevel((PKSPIN_LOCK)&Dpc->Lock, QueueHandle);
            break;

        case InvalidLock:
            break;
    }

    return STOR_STATUS_SUCCESS;
}


VOID
PortReleaseSpinLock(
    PFDO_DEVICE_EXTENSION DeviceExtension,
    PSTOR_LOCK_HANDLE LockHandle)
{
    DPRINT("PortReleaseSpinLock(%p %p)\n",
           DeviceExtension, LockHandle);

    switch (LockHandle->Lock)
    {
        case DpcLock: /* 1, */
            KeReleaseInStackQueuedSpinLock((PKLOCK_QUEUE_HANDLE)&LockHandle->Context);
            break;

        case StartIoLock: /* 2 */
            DeviceExtension->StartIoOwner = MAXULONG;
            KeReleaseSpinLock(&DeviceExtension->MiniportExLock, LockHandle->Context.OldIrql);
            break;

        case InterruptLock: /* 3 */
            DPRINT("InterruptLock\n");
            if (DeviceExtension->Interrupt != NULL)
                KeReleaseInterruptSpinLock(DeviceExtension->Interrupt,
                                           LockHandle->Context.OldIrql);
            else if (PortMessageLockCount(DeviceExtension) != 0)
                PortReleaseMessageLocks(DeviceExtension, PortMessageLockCount(DeviceExtension),
                                        LockHandle->Context.OldIrql);
            else
                KeReleaseSpinLock(&DeviceExtension->NoInterruptLock, LockHandle->Context.OldIrql);
            break;

        case ThreadedDpcLock:
            KeReleaseInStackQueuedSpinLockForDpc((PKLOCK_QUEUE_HANDLE)&LockHandle->Context);
            break;

        case DpcLevelLock:
            KeReleaseInStackQueuedSpinLockFromDpcLevel((PKLOCK_QUEUE_HANDLE)&LockHandle->Context);
            break;

        case InvalidLock:
            break;
    }
}

static
KIRQL
PortAcquireTimerLock(
    _In_ PFDO_DEVICE_EXTENSION DeviceExtension)
{
    KIRQL CurrentIrql, OldIrql, TargetIrql;

    CurrentIrql = KeGetCurrentIrql();
    TargetIrql = DISPATCH_LEVEL;

    /*
     * RequestTimerCall is valid from a miniport interrupt callback. Raise the
     * timer DPC to the adapter interrupt IRQL before taking this lock so an
     * interrupt on the same CPU cannot preempt the lock owner and deadlock.
     */
    if (DeviceExtension->InterruptIrql > TargetIrql)
    {
        TargetIrql = (KIRQL)DeviceExtension->InterruptIrql;
    }

    OldIrql = CurrentIrql;
    if (CurrentIrql < TargetIrql)
    {
        KeRaiseIrql(TargetIrql, &OldIrql);
    }

    KeAcquireSpinLockAtDpcLevel(&DeviceExtension->MiniportTimerLock);
    return OldIrql;
}

static
VOID
PortReleaseTimerLock(
    _In_ PFDO_DEVICE_EXTENSION DeviceExtension,
    _In_ KIRQL OldIrql)
{
    KIRQL CurrentIrql;

    KeReleaseSpinLockFromDpcLevel(&DeviceExtension->MiniportTimerLock);

    CurrentIrql = KeGetCurrentIrql();
    if (CurrentIrql != OldIrql)
    {
        KeLowerIrql(OldIrql);
    }
}

static
VOID
NTAPI
PortMiniportTimerDpc(
    _In_ PKDPC Dpc,
    _In_opt_ PVOID DeferredContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    PFDO_DEVICE_EXTENSION DeviceExtension;
    PHW_TIMER TimerRoutine;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);

    DeviceExtension = (PFDO_DEVICE_EXTENSION)DeferredContext;
    TimerRoutine = NULL;

    OldIrql = PortAcquireTimerLock(DeviceExtension);

    ASSERT(OldIrql == DISPATCH_LEVEL);
    ASSERT(KeGetCurrentIrql() == max((KIRQL)DISPATCH_LEVEL, (KIRQL)DeviceExtension->InterruptIrql));

    if (DeviceExtension->MiniportTimerArmed)
    {
        DeviceExtension->MiniportTimerArmed = FALSE;
        TimerRoutine = DeviceExtension->MiniportTimerRoutine;
    }
    PortReleaseTimerLock(DeviceExtension, OldIrql);

    if ((TimerRoutine != NULL) &&
        (DeviceExtension->Miniport.MiniportExtension != NULL))
    {
        TimerRoutine(&DeviceExtension->Miniport.MiniportExtension->HwDeviceExtension);
    }
}

static
BOOLEAN
PortGetSrbSenseBuffer(
    _In_ PVOID Srb,
    _Out_ PVOID *SenseBuffer,
    _Out_ PULONG SenseLength)
{
    PSTORAGE_REQUEST_BLOCK ExtendedSrb;
    PSRBEX_DATA_SCSI_CDB16 ScsiData;

    *SenseBuffer = NULL;
    *SenseLength = 0;
    if (!PortIsExtendedSrb(Srb))
    {
        *SenseBuffer = ((PSCSI_REQUEST_BLOCK)Srb)->SenseInfoBuffer;
        *SenseLength = ((PSCSI_REQUEST_BLOCK)Srb)->SenseInfoBufferLength;
    }
    else
    {
        ExtendedSrb = (PSTORAGE_REQUEST_BLOCK)Srb;
        if (ExtendedSrb->NumSrbExData == 0 ||
            ExtendedSrb->SrbExDataOffset[0] < sizeof(*ExtendedSrb) ||
            ExtendedSrb->SrbExDataOffset[0] + sizeof(*ScsiData) > ExtendedSrb->SrbLength)
        {
            return FALSE;
        }
        ScsiData = (PSRBEX_DATA_SCSI_CDB16)((PUCHAR)ExtendedSrb + ExtendedSrb->SrbExDataOffset[0]);
        if (ScsiData->Type != SrbExDataTypeScsiCdb16)
            return FALSE;
        *SenseBuffer = ScsiData->SenseInfoBuffer;
        *SenseLength = ScsiData->SenseInfoBufferLength;
    }
    return (*SenseBuffer != NULL && *SenseLength != 0);
}

static
PFDO_DEVICE_EXTENSION
PortMiniportFdo(
    _In_opt_ PVOID HwDeviceExtension)
{
    PMINIPORT_DEVICE_EXTENSION MiniportExtension;

    if (HwDeviceExtension == NULL)
        return NULL;
    MiniportExtension = CONTAINING_RECORD(HwDeviceExtension, MINIPORT_DEVICE_EXTENSION, HwDeviceExtension);
    return MiniportExtension->Miniport->DeviceExtension;
}

static
BOOLEAN
PortClaimCompletion(
    _In_opt_ PFDO_DEVICE_EXTENSION DeviceExtension,
    _In_ PVOID Srb,
    _In_ PIRP Irp)
{
    PSTOR_SRB_CONTEXT SrbContext;

    if ((Irp->Tail.Overlay.DriverContext[3] == PORT_DUMP_IRP_MARKER) ||
        ((DeviceExtension != NULL) && DeviceExtension->DumpMode))
    {
        return TRUE;
    }

    SrbContext = PortGetSrbContext(Irp);
    ASSERT(SrbContext != NULL);
    if ((SrbContext != NULL) && PortFdoClaimRequest(SrbContext, FALSE))
        return TRUE;

    DPRINT1("Storport: the miniport completed request %p twice or before starting it\n", Srb);
    ASSERT(FALSE);
    return FALSE;
}

static
VOID
PortCompleteRequest(
    _In_opt_ PFDO_DEVICE_EXTENSION DeviceExtension,
    _In_ PVOID Srb,
    _In_ PIRP Irp)
{
    PSTORAGE_REQUEST_BLOCK ExtendedSrb;
    PSRBEX_DATA_SCSI_CDB16 ScsiData;
    PSTOR_SRB_CONTEXT SrbContext;
    PSCSI_REQUEST_BLOCK LegacySrb;
    UCHAR SrbStatus;

    LegacySrb = Srb;
    SrbContext = PortGetSrbContext(Irp);
    SrbStatus = PortIsExtendedSrb(Srb) ? ((PSTORAGE_REQUEST_BLOCK)Srb)->SrbStatus : LegacySrb->SrbStatus;
    if ((DeviceExtension != NULL) && !DeviceExtension->DumpMode &&
        (Irp->Tail.Overlay.DriverContext[3] != PORT_DUMP_IRP_MARKER) && (SrbContext != NULL) &&
        (SrbContext->LegacySrb != NULL) &&
        ((SrbContext->LegacySrb->Function == SRB_FUNCTION_EXECUTE_SCSI) ||
         (SrbContext->LegacySrb->Function == SRB_FUNCTION_FLUSH) ||
         (SrbContext->LegacySrb->Function == SRB_FUNCTION_SHUTDOWN)) &&
        (SRB_STATUS(SrbStatus) == SRB_STATUS_BUSY))
    {
        ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
        LegacySrb = SrbContext->LegacySrb;
        LegacySrb->SrbStatus = SRB_STATUS_PENDING;
        LegacySrb->SrbExtension = NULL;
        PortFreeSrbContext(Irp);
        PortFdoRetryBusyRequest(DeviceExtension, Irp);
        return;
    }

    if (PortIsExtendedSrb(Srb))
    {
        ExtendedSrb = (PSTORAGE_REQUEST_BLOCK)Srb;
        SrbContext = PortGetSrbContext(Irp);
        if (SrbContext == NULL || SrbContext->LegacySrb == NULL)
            return;

        LegacySrb = SrbContext->LegacySrb;
        LegacySrb->SrbStatus = ExtendedSrb->SrbStatus;
        LegacySrb->DataTransferLength = ExtendedSrb->DataTransferLength;
        if (ExtendedSrb->SrbFunction == SRB_FUNCTION_EXECUTE_SCSI && ExtendedSrb->NumSrbExData != 0 && ExtendedSrb->SrbExDataOffset[0] >= sizeof(*ExtendedSrb) && ExtendedSrb->SrbExDataOffset[0] + sizeof(*ScsiData) <= ExtendedSrb->SrbLength)
        {
            ScsiData = (PSRBEX_DATA_SCSI_CDB16)((PUCHAR)ExtendedSrb + ExtendedSrb->SrbExDataOffset[0]);
            if (ScsiData->Type == SrbExDataTypeScsiCdb16)
            {
                LegacySrb->ScsiStatus = ScsiData->ScsiStatus;
                LegacySrb->SenseInfoBufferLength = ScsiData->SenseInfoBufferLength;
            }
        }
    }

    if (Irp->Tail.Overlay.DriverContext[3] == PORT_DUMP_IRP_MARKER)
    {
        PPORT_DUMP_CONTEXT DumpContext = Irp->Tail.Overlay.DriverContext[2];

        DumpContext->Status = PortSrbStatusToNtStatus(LegacySrb->SrbStatus);
        KeMemoryBarrier();
        InterlockedExchange(&DumpContext->Completed, 1);
        return;
    }

    if ((DeviceExtension != NULL) && DeviceExtension->DumpMode)
    {
        return;
    }

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    ASSERT((PortGetSrbContext(Irp) != NULL) && (PortGetSrbContext(Irp)->State == PORT_SRB_COMPLETED));

    /*
     * The miniport is done with this request. Translate the SRB
     * status, release the per-request state the port driver
     * allocated in PortPdoScsi and complete the IRP.
     */
    Irp->IoStatus.Status = PortSrbStatusToNtStatus(LegacySrb->SrbStatus);
    Irp->IoStatus.Information = NT_SUCCESS(Irp->IoStatus.Status) ? LegacySrb->DataTransferLength : 0;

    LegacySrb->SrbExtension = NULL;

    PortFreeSrbContext(Irp);

    IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

static
VOID
NTAPI
PortRequestCompletionDpc(
    _In_ PKDPC Dpc,
    _In_opt_ PVOID DeferredContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    PFDO_DEVICE_EXTENSION DeviceExtension = DeferredContext;
    PLIST_ENTRY Entry;
    PIRP Irp;

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    while ((Entry = ExInterlockedRemoveHeadList(&DeviceExtension->CompletionListHead,
                                                &DeviceExtension->CompletionLock)) != NULL)
    {
        Irp = CONTAINING_RECORD(Entry, IRP, Tail.Overlay.ListEntry);
        PortCompleteRequest(DeviceExtension, Irp->Tail.Overlay.DriverContext[1], Irp);
    }
}

static
VOID
NTAPI
PortMiniportTimerRequestDpc(
    _In_ PKDPC Dpc,
    _In_opt_ PVOID DeferredContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    LARGE_INTEGER DueTime;
    PFDO_DEVICE_EXTENSION DeviceExtension;
    PHW_TIMER TimerRoutine;
    ULONG TimerValue;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);

    DeviceExtension = (PFDO_DEVICE_EXTENSION)DeferredContext;

    /*
     * KeSetTimer is only valid through DISPATCH_LEVEL, whereas a miniport may
     * request its timer while running at the adapter interrupt IRQL. Keep the
     * request fields synchronized at that IRQL, but apply each request from
     * this DPC after dropping the lock.
     */

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    for (;;)
    {
        OldIrql = PortAcquireTimerLock(DeviceExtension);
        if (!DeviceExtension->MiniportTimerRequestPending)
        {
            DeviceExtension->MiniportTimerRequestDpcActive = FALSE;
            PortReleaseTimerLock(DeviceExtension, OldIrql);
            break;
        }

        TimerRoutine = DeviceExtension->MiniportTimerRequestedRoutine;
        TimerValue = DeviceExtension->MiniportTimerRequestedValue;
        DeviceExtension->MiniportTimerRequestPending = FALSE;

        if ((TimerValue == 0) || (TimerRoutine == NULL))
        {
            DeviceExtension->MiniportTimerArmed = FALSE;
            DeviceExtension->MiniportTimerRoutine = NULL;
        }
        else
        {
            DeviceExtension->MiniportTimerRoutine = TimerRoutine;
            DeviceExtension->MiniportTimerArmed = TRUE;
        }
        PortReleaseTimerLock(DeviceExtension, OldIrql);

        if ((TimerValue == 0) || (TimerRoutine == NULL))
        {
            KeCancelTimer(&DeviceExtension->MiniportTimer);
        }
        else
        {
            DueTime.QuadPart = -((LONGLONG)TimerValue * 10);
            KeSetTimer(&DeviceExtension->MiniportTimer,
                       DueTime,
                       &DeviceExtension->MiniportTimerDpc);
        }
    }
}


static
NTSTATUS
NTAPI
PortAddDevice(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PDEVICE_OBJECT PhysicalDeviceObject)
{
    PDRIVER_OBJECT_EXTENSION DriverObjectExtension;
    PFDO_DEVICE_EXTENSION DeviceExtension = NULL;
    WCHAR NameBuffer[80];
    UNICODE_STRING DeviceName;
    PDEVICE_OBJECT Fdo = NULL;
    KLOCK_QUEUE_HANDLE LockHandle;
    ULONG Number;
    NTSTATUS Status;

    DPRINT("PortAddDevice(%p %p)\n",
            DriverObject, PhysicalDeviceObject);

    ASSERT(DriverObject);
    ASSERT(PhysicalDeviceObject);

    Number = (ULONG)InterlockedIncrement((PLONG)&PortNumber) - 1;
    _swprintf(NameBuffer,
              L"\\Device\\RaidPort%lu",
              Number);
    RtlInitUnicodeString(&DeviceName, NameBuffer);

    DPRINT("Creating device: %wZ\n", &DeviceName);

    /* Create the port device */
    Status = IoCreateDevice(DriverObject,
                            sizeof(FDO_DEVICE_EXTENSION),
                            &DeviceName,
                            FILE_DEVICE_CONTROLLER,
                            FILE_DEVICE_SECURE_OPEN,
                            FALSE,
                            &Fdo);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("IoCreateDevice() failed (Status 0x%08lx)\n", Status);
        return Status;
    }

    DPRINT("Created device: %wZ (%p)\n", &DeviceName, Fdo);

    /* Initialize the device */
    Fdo->Flags |= DO_DIRECT_IO;
    Fdo->Flags |= DO_POWER_PAGABLE;

    /* Initialize the device extension */
    DeviceExtension = (PFDO_DEVICE_EXTENSION)Fdo->DeviceExtension;
    RtlZeroMemory(DeviceExtension, sizeof(FDO_DEVICE_EXTENSION));

    DeviceExtension->ExtensionType = FdoExtension;

    DeviceExtension->Device = Fdo;
    DeviceExtension->PhysicalDevice = PhysicalDeviceObject;
    DeviceExtension->PortNumber = Number;
    DeviceExtension->RaidPortNumber = Number;
    PortCreateScsiPortLinks(DeviceExtension);

    DeviceExtension->PnpState = dsStopped;

    KeInitializeTimer(&DeviceExtension->MiniportTimer);
    KeInitializeDpc(&DeviceExtension->MiniportTimerDpc,
                    PortMiniportTimerDpc,
                    DeviceExtension);
    KeInitializeDpc(&DeviceExtension->MiniportTimerRequestDpc,
                    PortMiniportTimerRequestDpc,
                    DeviceExtension);
    KeInitializeSpinLock(&DeviceExtension->MiniportTimerLock);
    KeInitializeSpinLock(&DeviceExtension->MiniportExLock);
    KeInitializeSpinLock(&DeviceExtension->MessageInterruptLock);
    KeInitializeSpinLock(&DeviceExtension->NoInterruptLock);
    KeInitializeSpinLock(&DeviceExtension->MiniportTimerListLock);
    InitializeListHead(&DeviceExtension->MiniportTimerList);
    DeviceExtension->StartIoOwner = MAXULONG;
    KeInitializeSpinLock(&DeviceExtension->CompletionLock);
    InitializeListHead(&DeviceExtension->CompletionListHead);
    KeInitializeDpc(&DeviceExtension->CompletionDpc,
                    PortRequestCompletionDpc,
                    DeviceExtension);

    KeInitializeSpinLock(&DeviceExtension->PdoListLock);
    InitializeListHead(&DeviceExtension->PdoListHead);
    KeInitializeSpinLock(&DeviceExtension->RequestHoldLock);
    InitializeListHead(&DeviceExtension->HeldRequests);
    KeInitializeDpc(&DeviceExtension->RequestRestartDpc,
                    PortFdoRestartRequestsDpc,
                    DeviceExtension);
    KeInitializeDpc(&DeviceExtension->BusChangeDpc,
                    PortFdoBusChangeDpc,
                    DeviceExtension);
    KeInitializeEvent(&DeviceExtension->RequestsDrained, NotificationEvent, TRUE);
    KeInitializeSpinLock(&DeviceExtension->ActiveLock);
    InitializeListHead(&DeviceExtension->ActiveRequests);
    KeInitializeTimer(&DeviceExtension->TimeoutTimer);
    KeInitializeDpc(&DeviceExtension->TimeoutDpc,
                    PortFdoTimeoutDpc,
                    DeviceExtension);
    KeInitializeEvent(&DeviceExtension->ResetIdle, NotificationEvent, TRUE);
    DeviceExtension->TimeoutsStopped = TRUE;
    KeInitializeEvent(&DeviceExtension->TimeoutsStopEvent, NotificationEvent, TRUE);
    KeInitializeEvent(&DeviceExtension->Recovered, NotificationEvent, TRUE);
    DeviceExtension->ChannelLock = 0;
    KeInitializeDpc(&DeviceExtension->CompleteRequestsDpc, PortFdoCompleteRequestsDpc, DeviceExtension);
    KeInitializeTimer(&DeviceExtension->BusyRetryTimer);
    KeInitializeDpc(&DeviceExtension->BusyRetryDpc, PortFdoBusyRetryDpc, DeviceExtension);
    InitializeSListHead(&DeviceExtension->CompleteRequestsFree);
    InitializeSListHead(&DeviceExtension->CompleteRequestsPending);
    DeviceExtension->CompleteRequestsPool = ExAllocatePoolWithTag(NonPagedPool,
                                                                  PORT_COMPLETE_REQUESTS_DEFERRED *
                                                                      sizeof(PORT_COMPLETE_REQUESTS),
                                                                  TAG_RESET_REQUEST);
    if (DeviceExtension->CompleteRequestsPool != NULL)
    {
        ULONG Index;

        for (Index = 0; Index < PORT_COMPLETE_REQUESTS_DEFERRED; Index++)
        {
            InterlockedPushEntrySList(&DeviceExtension->CompleteRequestsFree,
                                      &((PPORT_COMPLETE_REQUESTS)DeviceExtension->CompleteRequestsPool)[Index].Entry);
        }
    }
    DeviceExtension->ResetWorkItem = IoAllocateWorkItem(Fdo);
    if ((DeviceExtension->ResetWorkItem == NULL) || (DeviceExtension->CompleteRequestsPool == NULL))
    {
        if (DeviceExtension->ResetWorkItem != NULL)
            IoFreeWorkItem(DeviceExtension->ResetWorkItem);
        if (DeviceExtension->CompleteRequestsPool != NULL)
            ExFreePoolWithTag(DeviceExtension->CompleteRequestsPool, TAG_RESET_REQUEST);
        PortDeleteScsiPortLinks(DeviceExtension);
        IoDeleteDevice(Fdo);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    /* Attach the FDO to the device stack */
    Status = IoAttachDeviceToDeviceStackSafe(Fdo,
                                             PhysicalDeviceObject,
                                             &DeviceExtension->LowerDevice);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("IoAttachDeviceToDeviceStackSafe() failed (Status 0x%08lx)\n", Status);
        IoFreeWorkItem(DeviceExtension->ResetWorkItem);
        ExFreePoolWithTag(DeviceExtension->CompleteRequestsPool, TAG_RESET_REQUEST);
        PortDeleteScsiPortLinks(DeviceExtension);
        IoDeleteDevice(Fdo);
        return Status;
    }

    /* Insert the FDO to the drivers FDO list */
    DriverObjectExtension = IoGetDriverObjectExtension(DriverObject,
                                                       (PVOID)DriverEntry);
    ASSERT(DriverObjectExtension->ExtensionType == DriverExtension);

    DeviceExtension->DriverExtension = DriverObjectExtension;

    KeAcquireInStackQueuedSpinLock(&DriverObjectExtension->AdapterListLock,
                                   &LockHandle);

    InsertHeadList(&DriverObjectExtension->AdapterListHead,
                   &DeviceExtension->AdapterListEntry);
    DriverObjectExtension->AdapterCount++;

    KeReleaseInStackQueuedSpinLock(&LockHandle);

    /* The device has been initialized */
    Fdo->Flags &= ~DO_DEVICE_INITIALIZING;

    DPRINT("PortAddDevice() done (Status 0x%08lx)\n", Status);

    return Status;
}


static
VOID
NTAPI
PortUnload(
    _In_ PDRIVER_OBJECT DriverObject)
{
    PDRIVER_OBJECT_EXTENSION DriverExtension;

    DPRINT1("PortUnload(%p)\n",
            DriverObject);

    DriverExtension = IoGetDriverObjectExtension(DriverObject,
                                                 (PVOID)DriverEntry);
    if (DriverExtension != NULL)
    {
        PortDeleteDriverInitData(DriverExtension);
    }
}


static
NTSTATUS
NTAPI
PortDispatchCreate(
    IN PDEVICE_OBJECT DeviceObject,
    IN PIRP Irp)
{
    DPRINT("PortDispatchCreate(%p %p)\n", DeviceObject, Irp);

    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = FILE_OPENED;

    IoCompleteRequest(Irp, IO_NO_INCREMENT);

    return STATUS_SUCCESS;
}


static
NTSTATUS
NTAPI
PortDispatchClose(
    IN PDEVICE_OBJECT DeviceObject,
    IN PIRP Irp)
{
    DPRINT("PortDispatchClose(%p %p)\n", DeviceObject, Irp);

    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = 0;

    IoCompleteRequest(Irp, IO_NO_INCREMENT);

    return STATUS_SUCCESS;
}


STORAGE_BUS_TYPE
PortStorageBusType(
    _In_ PFDO_DEVICE_EXTENSION FdoExtension)
{
    PHW_INITIALIZATION_DATA InitData = FdoExtension->Miniport.InitData;

    if (FdoExtension->AdapterBusType != BusTypeUnknown)
        return (STORAGE_BUS_TYPE)FdoExtension->AdapterBusType;

    if (FdoExtension->DriverExtension != NULL &&
        FdoExtension->DriverExtension->BusType != BusTypeUnknown)
    {
        return (STORAGE_BUS_TYPE)FdoExtension->DriverExtension->BusType;
    }

    /* The init data copy is zero-filled past the size the miniport passed */
    if (InitData != NULL &&
        (InitData->FeatureSupport & STOR_FEATURE_SUPPORTS_NVME_ADAPTER))
    {
        return BusTypeNvme;
    }

    return BusTypeSata;
}


static
NTSTATUS
PortQueryDeviceProperty(
    _In_ PPDO_DEVICE_EXTENSION PdoExtension,
    _Inout_ PIRP Irp,
    _In_ PSTORAGE_PROPERTY_QUERY Query,
    _In_ ULONG OutputLength)
{
    PINQUIRYDATA InquiryData;
    PSTORAGE_DEVICE_DESCRIPTOR Descriptor;
    PUCHAR Buffer;
    ULONG DescriptorLength;

    if ((Query->PropertyId != StorageDeviceProperty) ||
        (PdoExtension->InquiryBuffer == NULL))
    {
        return STATUS_INVALID_DEVICE_REQUEST;
    }

    if (Query->QueryType == PropertyExistsQuery)
    {
        return STATUS_SUCCESS;
    }

    if (Query->QueryType != PropertyStandardQuery)
    {
        return STATUS_INVALID_PARAMETER;
    }

    DescriptorLength = FIELD_OFFSET(STORAGE_DEVICE_DESCRIPTOR, RawDeviceProperties) +
                       8 + 1 + 16 + 1 + 4 + 1;
    if (PdoExtension->SerialNumber[0])
        DescriptorLength += strlen(PdoExtension->SerialNumber) + 1;

    if (OutputLength < sizeof(STORAGE_DESCRIPTOR_HEADER))
    {
        return STATUS_BUFFER_TOO_SMALL;
    }

    Descriptor = ExAllocatePoolWithTag(NonPagedPool, DescriptorLength, TAG_INQUIRY_DATA);
    if (Descriptor == NULL)
    {
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    InquiryData = PdoExtension->InquiryBuffer;
    RtlZeroMemory(Descriptor, DescriptorLength);

    Descriptor->Version = sizeof(STORAGE_DEVICE_DESCRIPTOR);
    Descriptor->Size = DescriptorLength;
    Descriptor->DeviceType = InquiryData->DeviceType;
    Descriptor->DeviceTypeModifier = InquiryData->DeviceTypeModifier;
    Descriptor->RemovableMedia = InquiryData->RemovableMedia;
    Descriptor->CommandQueueing = InquiryData->CommandQueue;
    Descriptor->BusType = PortStorageBusType(PdoExtension->FdoExtension);

    Buffer = Descriptor->RawDeviceProperties;
    Descriptor->VendorIdOffset = (ULONG)(Buffer - (PUCHAR)Descriptor);
    RtlCopyMemory(Buffer, InquiryData->VendorId, 8);
    Buffer += 8 + 1;

    Descriptor->ProductIdOffset = (ULONG)(Buffer - (PUCHAR)Descriptor);
    RtlCopyMemory(Buffer, InquiryData->ProductId, 16);
    Buffer += 16 + 1;

    Descriptor->ProductRevisionOffset = (ULONG)(Buffer - (PUCHAR)Descriptor);
    RtlCopyMemory(Buffer, InquiryData->ProductRevisionLevel, 4);
    Buffer += 4 + 1;
    if (PdoExtension->SerialNumber[0])
    {
        Descriptor->SerialNumberOffset = (ULONG)(Buffer - (PUCHAR)Descriptor);
        RtlCopyMemory(Buffer, PdoExtension->SerialNumber, strlen(PdoExtension->SerialNumber) + 1);
    }
    Descriptor->RawPropertiesLength = 0;

    Irp->IoStatus.Information = min(OutputLength, DescriptorLength);
    RtlCopyMemory(Irp->AssociatedIrp.SystemBuffer, Descriptor, Irp->IoStatus.Information);
    ExFreePoolWithTag(Descriptor, TAG_INQUIRY_DATA);
    return STATUS_SUCCESS;
}


static
ULONG
PortMaximumPhysicalPages(
    _In_ PFDO_DEVICE_EXTENSION FdoExtension)
{
    ULONG Breaks = FdoExtension->Miniport.PortConfig.NumberOfPhysicalBreaks;

    return (Breaks == SP_UNINITIALIZED_VALUE) ? SP_UNINITIALIZED_VALUE : Breaks + 1;
}


static
NTSTATUS
PortQueryAdapterProperty(
    _In_ PFDO_DEVICE_EXTENSION FdoExtension,
    _Inout_ PIRP Irp,
    _In_ PSTORAGE_PROPERTY_QUERY Query,
    _In_ ULONG OutputLength)
{
    PSTORAGE_ADAPTER_DESCRIPTOR Descriptor;
    PSTORAGE_DESCRIPTOR_HEADER Header;

    if (Query->PropertyId != StorageAdapterProperty)
    {
        return STATUS_INVALID_DEVICE_REQUEST;
    }

    if (Query->QueryType == PropertyExistsQuery)
    {
        return STATUS_SUCCESS;
    }

    if (Query->QueryType != PropertyStandardQuery)
    {
        return STATUS_INVALID_PARAMETER;
    }

    if (OutputLength < sizeof(STORAGE_DESCRIPTOR_HEADER))
    {
        return STATUS_BUFFER_TOO_SMALL;
    }

    Header = Irp->AssociatedIrp.SystemBuffer;
    Header->Version = sizeof(STORAGE_ADAPTER_DESCRIPTOR);
    Header->Size = sizeof(STORAGE_ADAPTER_DESCRIPTOR);
    Irp->IoStatus.Information = sizeof(STORAGE_DESCRIPTOR_HEADER);

    if (OutputLength < sizeof(STORAGE_ADAPTER_DESCRIPTOR))
    {
        return STATUS_SUCCESS;
    }

    Descriptor = Irp->AssociatedIrp.SystemBuffer;
    RtlZeroMemory(Descriptor, sizeof(*Descriptor));
    Descriptor->Version = sizeof(*Descriptor);
    Descriptor->Size = sizeof(*Descriptor);
    Descriptor->MaximumTransferLength = FdoExtension->Miniport.PortConfig.MaximumTransferLength;
    Descriptor->MaximumPhysicalPages = PortMaximumPhysicalPages(FdoExtension);
    Descriptor->AlignmentMask = FdoExtension->Miniport.PortConfig.AlignmentMask;
    Descriptor->AdapterUsesPio = FdoExtension->Miniport.PortConfig.VirtualDevice;
    Descriptor->AdapterScansDown = FALSE;
    Descriptor->CommandQueueing = FdoExtension->Miniport.PortConfig.TaggedQueuing;
    Descriptor->AcceleratedTransfer = TRUE;
    Descriptor->BusType = PortStorageBusType(FdoExtension);
    Descriptor->BusMajorVersion = 2;
    Descriptor->BusMinorVersion = 0;

    Irp->IoStatus.Information = sizeof(*Descriptor);
    return STATUS_SUCCESS;
}


static
NTSTATUS
NTAPI
PortDispatchDeviceControl(
    IN PDEVICE_OBJECT DeviceObject,
    IN PIRP Irp)
{
    PFDO_DEVICE_EXTENSION FdoDeviceExtension;
    PPDO_DEVICE_EXTENSION PdoDeviceExtension;
    PIO_STACK_LOCATION Stack;
    PSTORAGE_PROPERTY_QUERY Query;
    PROS_STORAGE_DUMP_INTERFACE DumpInterface;
    PSCSI_ADDRESS Address;
    EXTENSION_TYPE ExtensionType;
    ULONG IoControlCode;
    NTSTATUS Status;

    Stack = IoGetCurrentIrpStackLocation(Irp);
    IoControlCode = Stack->Parameters.DeviceIoControl.IoControlCode;
    ExtensionType = *(EXTENSION_TYPE *)DeviceObject->DeviceExtension;

    DPRINT("PortDispatchDeviceControl(%p %p) ioctl 0x%08lx extension %u\n",
           DeviceObject, Irp, IoControlCode, ExtensionType);

    Irp->IoStatus.Information = 0;

    switch (IoControlCode)
    {
        case IOCTL_STORAGE_QUERY_PROPERTY:
            if ((Irp->AssociatedIrp.SystemBuffer == NULL) ||
                (Stack->Parameters.DeviceIoControl.InputBufferLength <
                 sizeof(STORAGE_PROPERTY_QUERY)))
            {
                Status = STATUS_BUFFER_TOO_SMALL;
                break;
            }

            Query = Irp->AssociatedIrp.SystemBuffer;
            if (ExtensionType == PdoExtension)
            {
                PdoDeviceExtension = DeviceObject->DeviceExtension;
                if (Query->PropertyId == StorageAdapterProperty)
                {
                    Status = PortQueryAdapterProperty(PdoDeviceExtension->FdoExtension,
                                                      Irp,
                                                      Query,
                                                      Stack->Parameters.DeviceIoControl.OutputBufferLength);
                }
                else
                {
                    Status = PortQueryDeviceProperty(PdoDeviceExtension,
                                                     Irp,
                                                     Query,
                                                     Stack->Parameters.DeviceIoControl.OutputBufferLength);
                }
            }
            else if (ExtensionType == FdoExtension)
            {
                FdoDeviceExtension = DeviceObject->DeviceExtension;
                Status = PortQueryAdapterProperty(FdoDeviceExtension,
                                                  Irp,
                                                  Query,
                                                  Stack->Parameters.DeviceIoControl.OutputBufferLength);
            }
            else
            {
                Status = STATUS_INVALID_DEVICE_REQUEST;
            }
            break;

        case IOCTL_SCSI_PASS_THROUGH:
        case IOCTL_SCSI_PASS_THROUGH_DIRECT:
            if (ExtensionType != PdoExtension)
            {
                Status = STATUS_INVALID_DEVICE_REQUEST;
                break;
            }

            PdoDeviceExtension = DeviceObject->DeviceExtension;
            if ((Stack->MinorFunction == 0) && PdoDeviceExtension->DeviceClaimed)
            {
                Status = STATUS_INVALID_DEVICE_REQUEST;
                break;
            }

            ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
            Status = SptiHandleScsiPassthru(DeviceObject,
                                            Irp,
                                            PdoDeviceExtension->FdoExtension->Miniport.PortConfig.MaximumTransferLength,
                                            PortMaximumPhysicalPages(PdoDeviceExtension->FdoExtension));
            break;

        case IOCTL_SCSI_GET_ADDRESS:
            if (ExtensionType != PdoExtension)
            {
                Status = STATUS_INVALID_DEVICE_REQUEST;
                break;
            }

            if ((Irp->AssociatedIrp.SystemBuffer == NULL) ||
                (Stack->Parameters.DeviceIoControl.OutputBufferLength <
                 sizeof(SCSI_ADDRESS)))
            {
                Status = STATUS_BUFFER_TOO_SMALL;
                break;
            }

            PdoDeviceExtension = DeviceObject->DeviceExtension;
            Address = Irp->AssociatedIrp.SystemBuffer;
            Address->Length = sizeof(*Address);
            Address->PortNumber = PdoDeviceExtension->FdoExtension->PortNumber;
            Address->PathId = (UCHAR)PdoDeviceExtension->Bus;
            Address->TargetId = (UCHAR)PdoDeviceExtension->Target;
            Address->Lun = (UCHAR)PdoDeviceExtension->Lun;
            Irp->IoStatus.Information = sizeof(*Address);
            Status = STATUS_SUCCESS;
            break;

        case IOCTL_REACTOS_STORAGE_GET_DUMP_INTERFACE:
            if (ExtensionType != PdoExtension || Irp->RequestorMode != KernelMode)
            {
                Status = STATUS_INVALID_DEVICE_REQUEST;
                break;
            }

            if ((Irp->AssociatedIrp.SystemBuffer == NULL) || (Stack->Parameters.DeviceIoControl.OutputBufferLength < sizeof(ROS_STORAGE_DUMP_INTERFACE)))
            {
                Status = STATUS_BUFFER_TOO_SMALL;
                break;
            }

            PdoDeviceExtension = DeviceObject->DeviceExtension;
            DumpInterface = Irp->AssociatedIrp.SystemBuffer;
            Status = PortGetDumpInterface(PdoDeviceExtension, DumpInterface);
            if (NT_SUCCESS(Status))
                Irp->IoStatus.Information = sizeof(*DumpInterface);
            break;

        default:
            if (ExtensionType == FdoExtension)
            {
                FdoDeviceExtension = DeviceObject->DeviceExtension;
                Status = PortAdapterDeviceControl(FdoDeviceExtension, Irp, PortMaximumPhysicalPages(FdoDeviceExtension));
            }
            else
            {
                Status = STATUS_NOT_SUPPORTED;
            }
            break;
    }

    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);

    return Status;
}


static
NTSTATUS
NTAPI
PortDispatchScsi(
    IN PDEVICE_OBJECT DeviceObject,
    IN PIRP Irp)
{
    PFDO_DEVICE_EXTENSION DeviceExtension;

    DPRINT("PortDispatchScsi(%p %p)\n", DeviceObject, Irp);

    DeviceExtension = (PFDO_DEVICE_EXTENSION)DeviceObject->DeviceExtension;
    DPRINT("ExtensionType: %u\n", DeviceExtension->ExtensionType);

    switch (DeviceExtension->ExtensionType)
    {
        case FdoExtension:
            return PortFdoScsi(DeviceObject,
                               Irp);

        case PdoExtension:
            return PortPdoScsi(DeviceObject,
                               Irp);

        default:
            Irp->IoStatus.Status = STATUS_UNSUCCESSFUL;
            Irp->IoStatus.Information = 0;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            return STATUS_UNSUCCESSFUL;
    }

    return STATUS_SUCCESS;
}


static
NTSTATUS
NTAPI
PortDispatchSystemControl(
    IN PDEVICE_OBJECT DeviceObject,
    IN PIRP Irp)
{
    DPRINT1("PortDispatchSystemControl(%p %p)\n",
            DeviceObject, Irp);

    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = 0;

    IoCompleteRequest(Irp, IO_NO_INCREMENT);

    return STATUS_SUCCESS;
}


static
NTSTATUS
NTAPI
PortDispatchPnp(
    IN PDEVICE_OBJECT DeviceObject,
    IN PIRP Irp)
{
    PFDO_DEVICE_EXTENSION DeviceExtension;

    DPRINT("PortDispatchPnp(%p %p)\n", DeviceObject, Irp);

    DeviceExtension = (PFDO_DEVICE_EXTENSION)DeviceObject->DeviceExtension;
    DPRINT("ExtensionType: %u\n", DeviceExtension->ExtensionType);

    switch (DeviceExtension->ExtensionType)
    {
        case FdoExtension:
            return PortFdoPnp(DeviceObject,
                              Irp);

        case PdoExtension:
            return PortPdoPnp(DeviceObject,
                              Irp);

        default:
            Irp->IoStatus.Status = STATUS_UNSUCCESSFUL;
            Irp->IoStatus.Information = 0;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            return STATUS_UNSUCCESSFUL;
    }
}


static
NTSTATUS
NTAPI
PortDispatchPower(
    IN PDEVICE_OBJECT DeviceObject,
    IN PIRP Irp)
{
    PFDO_DEVICE_EXTENSION DeviceExtension;
    PIO_STACK_LOCATION Stack;
    NTSTATUS Status;

    DPRINT("PortDispatchPower(%p %p)\n",
           DeviceObject, Irp);

    DeviceExtension = (PFDO_DEVICE_EXTENSION)DeviceObject->DeviceExtension;

    if (DeviceExtension->ExtensionType == FdoExtension)
        return PortFdoPower(DeviceObject, Irp);

    Stack = IoGetCurrentIrpStackLocation(Irp);

    switch (Stack->MinorFunction)
    {
        case IRP_MN_SET_POWER:
            if (Stack->Parameters.Power.Type == DevicePowerState)
            {
                PoSetPowerState(DeviceObject,
                                DevicePowerState,
                                Stack->Parameters.Power.State);
            }
            Status = STATUS_SUCCESS;
            break;

        case IRP_MN_QUERY_POWER:
            Status = STATUS_SUCCESS;
            break;

        default:
            Status = Irp->IoStatus.Status;
            break;
    }

    PoStartNextPowerIrp(Irp);
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);

    return Status;
}


/* PUBLIC FUNCTIONS ***********************************************************/

/*
 * @implemented
 */
NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    DPRINT("DriverEntry(%p %p)\n", DriverObject, RegistryPath);
    return STATUS_SUCCESS;
}


static
BOOLEAN
PortRegistryStringType(
    _In_ ULONG Type)
{
    return (Type == REG_SZ) || (Type == REG_EXPAND_SZ) || (Type == REG_MULTI_SZ);
}


static
VOID
NTAPI
PortPoFxComponentActiveCondition(
    _In_ PVOID Context,
    _In_ ULONG Component)
{
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(Component);
}

static
VOID
NTAPI
PortPoFxComponentIdleCondition(
    _In_ PVOID Context,
    _In_ ULONG Component)
{
    PFDO_DEVICE_EXTENSION DeviceExtension = Context;

    if (DeviceExtension->PoFxHandle != NULL)
        PoFxCompleteIdleCondition(DeviceExtension->PoFxHandle, Component);
}

static
VOID
NTAPI
PortPoFxComponentIdleState(
    _In_ PVOID Context,
    _In_ ULONG Component,
    _In_ ULONG State)
{
    PFDO_DEVICE_EXTENSION DeviceExtension = Context;

    UNREFERENCED_PARAMETER(State);
    if (DeviceExtension->PoFxHandle != NULL)
        PoFxCompleteIdleState(DeviceExtension->PoFxHandle, Component);
}

static
ULONG
PortInitializePoFxPower(
    _In_ PVOID HwDeviceExtension,
    _In_opt_ PSTOR_ADDRESS Address,
    _In_ PSTOR_POFX_DEVICE Device,
    _Inout_opt_ PBOOLEAN D3ColdEnabled)
{
    PFDO_DEVICE_EXTENSION DeviceExtension;
    PPO_FX_DEVICE_V2 PoFxDevice;
    PPO_FX_COMPONENT_IDLE_STATE IdleStates;
    POHANDLE PoFxHandle = NULL;
    ULONG HeaderSize;
    ULONG Offset;
    ULONG Index;
    ULONG StateIndex;
    ULONG TotalStates = 0;
    SIZE_T DeviceBytes;
    SIZE_T StateBytes;
    NTSTATUS RegStatus;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL)
        return STOR_STATUS_INVALID_IRQL;

    if (!HwDeviceExtension || !Device)
        return STOR_STATUS_INVALID_PARAMETER;

    /* TODO: support unit-level PoFx registration when Address is non-NULL */
    if (Address != NULL)
        return STOR_STATUS_NOT_IMPLEMENTED;

    DeviceExtension = PortMiniportFdo(HwDeviceExtension);
    if (!DeviceExtension || !DeviceExtension->PhysicalDevice)
        return STOR_STATUS_UNSUCCESSFUL;

    if (DeviceExtension->PoFxHandle != NULL)
        return STOR_STATUS_UNSUCCESSFUL;

    switch (Device->Version)
    {
        case STOR_POFX_DEVICE_VERSION_V1:
            HeaderSize = FIELD_OFFSET(STOR_POFX_DEVICE, Components);
            break;
        case STOR_POFX_DEVICE_VERSION_V2:
            HeaderSize = STOR_POFX_DEVICE_V2_SIZE;
            break;
        case STOR_POFX_DEVICE_VERSION_V3:
            HeaderSize = STOR_POFX_DEVICE_V3_SIZE;
            break;
        default:
            return STOR_STATUS_INVALID_PARAMETER;
    }

    if (Device->Size < HeaderSize || Device->ComponentCount == 0)
        return STOR_STATUS_INVALID_PARAMETER;

    Offset = HeaderSize;
    for (Index = 0; Index < Device->ComponentCount; Index++)
    {
        const STOR_POFX_COMPONENT *Component;
        ULONG CompHeaderSize;

        if (Device->Size - Offset < sizeof(ULONG) * 2)
            return STOR_STATUS_INVALID_PARAMETER;
        Component = (const STOR_POFX_COMPONENT *)((const UCHAR *)Device + Offset);
        switch (Component->Version)
        {
            case STOR_POFX_COMPONENT_VERSION_V1:
                CompHeaderSize = STOR_POFX_COMPONENT_SIZE;
                break;
            case STOR_POFX_COMPONENT_VERSION_V2:
                CompHeaderSize = STOR_POFX_COMPONENT_V2_SIZE;
                break;
            default:
                return STOR_STATUS_INVALID_PARAMETER;
        }
        if (Component->Size < CompHeaderSize || Device->Size - Offset < Component->Size)
            return STOR_STATUS_INVALID_PARAMETER;
        if (Component->FStateCount == 0 || Component->DeepestWakeableFState >= Component->FStateCount)
            return STOR_STATUS_INVALID_PARAMETER;
        if (Component->FStateCount > (Component->Size - CompHeaderSize) / sizeof(STOR_POFX_COMPONENT_IDLE_STATE))
            return STOR_STATUS_INVALID_PARAMETER;
        if (Component->FStateCount > MAXULONG - TotalStates)
            return STOR_STATUS_INVALID_PARAMETER;
        TotalStates += Component->FStateCount;
        Offset += Component->Size;
    }

    DeviceBytes = FIELD_OFFSET(PO_FX_DEVICE_V2, Components);
    if (Device->ComponentCount > (MAXSIZE_T - DeviceBytes) / sizeof(PO_FX_COMPONENT_V2))
        return STOR_STATUS_INSUFFICIENT_RESOURCES;
    DeviceBytes += Device->ComponentCount * sizeof(PO_FX_COMPONENT_V2);

    if (TotalStates > (MAXSIZE_T - DeviceBytes) / sizeof(PO_FX_COMPONENT_IDLE_STATE))
        return STOR_STATUS_INSUFFICIENT_RESOURCES;
    StateBytes = TotalStates * sizeof(PO_FX_COMPONENT_IDLE_STATE);

    PoFxDevice = ExAllocatePoolZero(NonPagedPool, DeviceBytes + StateBytes, TAG_POFX);
    if (PoFxDevice == NULL)
        return STOR_STATUS_INSUFFICIENT_RESOURCES;

    PoFxDevice->Version = PO_FX_VERSION_V2;
    PoFxDevice->ComponentActiveConditionCallback = PortPoFxComponentActiveCondition;
    PoFxDevice->ComponentIdleConditionCallback = PortPoFxComponentIdleCondition;
    PoFxDevice->ComponentIdleStateCallback = PortPoFxComponentIdleState;
    PoFxDevice->DeviceContext = DeviceExtension;
    PoFxDevice->ComponentCount = Device->ComponentCount;

    IdleStates = (PPO_FX_COMPONENT_IDLE_STATE)((PUCHAR)PoFxDevice + DeviceBytes);
    Offset = HeaderSize;
    for (Index = 0; Index < Device->ComponentCount; Index++)
    {
        const STOR_POFX_COMPONENT *Component = (const STOR_POFX_COMPONENT *)((const UCHAR *)Device + Offset);
        ULONG CompHeaderSize = (Component->Version == STOR_POFX_COMPONENT_VERSION_V2)
                                   ? STOR_POFX_COMPONENT_V2_SIZE
                                   : STOR_POFX_COMPONENT_SIZE;
        const STOR_POFX_COMPONENT_IDLE_STATE *SrcStates =
            (const STOR_POFX_COMPONENT_IDLE_STATE *)((const UCHAR *)Component + CompHeaderSize);
        PPO_FX_COMPONENT_V2 Dst = &PoFxDevice->Components[Index];

        Dst->Id = Component->Id;
        Dst->DeepestWakeableIdleState = Component->DeepestWakeableFState;
        Dst->IdleStateCount = Component->FStateCount;
        Dst->IdleStates = IdleStates;
        for (StateIndex = 0; StateIndex < Component->FStateCount; StateIndex++)
        {
            IdleStates[StateIndex].TransitionLatency = SrcStates[StateIndex].TransitionLatency;
            IdleStates[StateIndex].ResidencyRequirement = SrcStates[StateIndex].ResidencyRequirement;
            IdleStates[StateIndex].NominalPower = SrcStates[StateIndex].NominalPower;
        }
        IdleStates += Component->FStateCount;
        Offset += Component->Size;
    }

    RegStatus = PoFxRegisterDevice(DeviceExtension->PhysicalDevice, (PPO_FX_DEVICE)PoFxDevice, &PoFxHandle);
    ExFreePoolWithTag(PoFxDevice, TAG_POFX);
    if (!NT_SUCCESS(RegStatus) || PoFxHandle == NULL)
        return STOR_STATUS_UNSUCCESSFUL;

    DeviceExtension->PoFxHandle = PoFxHandle;
    PoFxStartDevicePowerManagement(PoFxHandle);
    if (D3ColdEnabled != NULL)
        *D3ColdEnabled = FALSE;
    return STOR_STATUS_SUCCESS;
}

static
NTSTATUS
PortRegistryValueName(
    _In_ PUCHAR ValueName,
    _Out_ PUNICODE_STRING Name)
{
    ANSI_STRING AnsiName;
    NTSTATUS Status;

    Status = RtlInitAnsiStringEx(&AnsiName, (PCSZ)ValueName);
    if (!NT_SUCCESS(Status))
        return Status;
    return RtlAnsiStringToUnicodeString(Name, &AnsiName, TRUE);
}


static
NTSTATUS
PortOpenMiniportRegistryKey(
    _In_ PFDO_DEVICE_EXTENSION DeviceExtension,
    _In_ BOOLEAN Global,
    _In_ BOOLEAN Create,
    _Out_ PHANDLE Key)
{
    WCHAR NameBuffer[RTL_NUMBER_OF(L"Device") + 10];
    WCHAR NumberBuffer[11];
    UNICODE_STRING Name, Number;
    OBJECT_ATTRIBUTES ObjectAttributes;
    HANDLE ParametersKey;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    *Key = NULL;
    RtlInitEmptyUnicodeString(&Name, NameBuffer, sizeof(NameBuffer));
    Status = RtlAppendUnicodeToString(&Name, L"Device");
    if (NT_SUCCESS(Status) && !Global)
    {
        RtlInitEmptyUnicodeString(&Number, NumberBuffer, sizeof(NumberBuffer));
        Status = RtlIntegerToUnicodeString(DeviceExtension->PortNumber, 10, &Number);
        if (NT_SUCCESS(Status))
            Status = RtlAppendUnicodeStringToString(&Name, &Number);
    }
    if (!NT_SUCCESS(Status))
        return Status;

    Status = IoOpenDriverRegistryKey(DeviceExtension->Device->DriverObject, DriverRegKeyParameters,
                                     Create ? (KEY_READ | KEY_WRITE) : KEY_READ, 0, &ParametersKey);
    if (!NT_SUCCESS(Status))
        return Status;
    InitializeObjectAttributes(&ObjectAttributes, &Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, ParametersKey, NULL);
    if (Create)
        Status = ZwCreateKey(Key, KEY_READ | KEY_WRITE, &ObjectAttributes, 0, NULL, REG_OPTION_NON_VOLATILE, NULL);
    else
        Status = ZwOpenKey(Key, KEY_READ, &ObjectAttributes);
    ZwClose(ParametersKey);
    return Status;
}


/*
 * @implemented
 */
STORPORT_API
PUCHAR
NTAPI
StorPortAllocateRegistryBuffer(
    _In_ PVOID HwDeviceExtension,
    _In_ PULONG Length)
{
    PFDO_DEVICE_EXTENSION DeviceExtension = PortMiniportFdo(HwDeviceExtension);
    PVOID Buffer;

    if ((DeviceExtension == NULL) || (Length == NULL) || (*Length == 0) || (KeGetCurrentIrql() > DISPATCH_LEVEL))
        return NULL;
    Buffer = ExAllocatePoolZero(NonPagedPoolNx, *Length, TAG_REGISTRY_BUFFER);
    if (Buffer == NULL)
        return NULL;
    if (InterlockedCompareExchangePointer(&DeviceExtension->RegistryBuffer, Buffer, NULL) != NULL)
    {
        ExFreePoolWithTag(Buffer, TAG_REGISTRY_BUFFER);
        return NULL;
    }
    return Buffer;
}


/*
 * @implemented
 */
STORPORT_API
BOOLEAN
NTAPI
StorPortBusy(
    _In_ PVOID HwDeviceExtension,
    _In_ ULONG RequestsToComplete)
{
    PFDO_DEVICE_EXTENSION DeviceExtension = PortMiniportFdo(HwDeviceExtension);

    if ((DeviceExtension == NULL) || DeviceExtension->DumpMode || (KeGetCurrentIrql() > DISPATCH_LEVEL))
    {
        /* TODO: defer busy notifications made above DISPATCH_LEVEL */
        return FALSE;
    }
    return PortFdoSetBusy(DeviceExtension, FALSE, 0, 0, 0, RequestsToComplete);
}


/*
 * @implemented
 */
STORPORT_API
VOID
NTAPI
StorPortCompleteRequest(
    _In_ PVOID HwDeviceExtension,
    _In_ UCHAR PathId,
    _In_ UCHAR TargetId,
    _In_ UCHAR Lun,
    _In_ UCHAR SrbStatus)
{
    PMINIPORT_DEVICE_EXTENSION MiniportExtension;
    PFDO_DEVICE_EXTENSION DeviceExtension;
    PPORT_COMPLETE_REQUESTS Request;
    PSLIST_ENTRY Entry;

    ASSERT(HwDeviceExtension != NULL);

    MiniportExtension = CONTAINING_RECORD(HwDeviceExtension, MINIPORT_DEVICE_EXTENSION, HwDeviceExtension);
    DeviceExtension = MiniportExtension->Miniport->DeviceExtension;
    ASSERT(DeviceExtension != NULL);
    if (DeviceExtension->DumpMode)
    {
        /* TODO: complete the outstanding dump request in dump mode */
        return;
    }

    if (KeGetCurrentIrql() <= DISPATCH_LEVEL)
    {
        PortFdoCompleteRequests(DeviceExtension, PathId, TargetId, Lun, SrbStatus, MAXLONG64);
        return;
    }

    Entry = InterlockedPopEntrySList(&DeviceExtension->CompleteRequestsFree);
    ASSERT(Entry != NULL);
    if (Entry == NULL)
    {
        DPRINT1("Storport: more than %u deferred StorPortCompleteRequest calls, dropping %u:%u:%u\n",
                PORT_COMPLETE_REQUESTS_DEFERRED, PathId, TargetId, Lun);
        return;
    }
    Request = CONTAINING_RECORD(Entry, PORT_COMPLETE_REQUESTS, Entry);
    Request->LastStarted = InterlockedCompareExchange64(&DeviceExtension->StartSequence, 0, 0);
    Request->PathId = PathId;
    Request->TargetId = TargetId;
    Request->Lun = Lun;
    Request->SrbStatus = SrbStatus;
    InterlockedPushEntrySList(&DeviceExtension->CompleteRequestsPending, &Request->Entry);
    KeInsertQueueDpc(&DeviceExtension->CompleteRequestsDpc, NULL, NULL);
}


/*
 * @implemented
 */
#undef StorPortConvertPhysicalAddressToUlong
STORPORT_API
ULONG
NTAPI
StorPortConvertPhysicalAddressToUlong(
    _In_ STOR_PHYSICAL_ADDRESS Address)
{
    DPRINT1("StorPortConvertPhysicalAddressToUlong()\n");

    return Address.u.LowPart;
}


/*
 * @implemented
 */
STORPORT_API
STOR_PHYSICAL_ADDRESS
NTAPI
StorPortConvertUlongToPhysicalAddress(
    _In_ ULONG_PTR UlongAddress)
{
    STOR_PHYSICAL_ADDRESS Address;

    DPRINT1("StorPortConvertUlongToPhysicalAddress()\n");

    Address.QuadPart = UlongAddress;
    return Address;
}


/*
 * @implemented
 */
STORPORT_API
VOID
StorPortDebugPrint(
    _In_ ULONG DebugPrintLevel,
    _In_ PCHAR DebugMessage,
    ...)
{
    va_list ap;

    va_start(ap, DebugMessage);
    vDbgPrintExWithPrefix("STORMINI: ", 0x58, DebugPrintLevel, DebugMessage, ap);
    va_end(ap);
}


/*
 * @implemented
 */
STORPORT_API
BOOLEAN
NTAPI
StorPortDeviceBusy(
    _In_ PVOID HwDeviceExtension,
    _In_ UCHAR PathId,
    _In_ UCHAR TargetId,
    _In_ UCHAR Lun,
    _In_ ULONG RequestsToComplete)
{
    PFDO_DEVICE_EXTENSION DeviceExtension = PortMiniportFdo(HwDeviceExtension);

    if ((DeviceExtension == NULL) || DeviceExtension->DumpMode || (KeGetCurrentIrql() > DISPATCH_LEVEL))
    {
        /* TODO: defer busy notifications made above DISPATCH_LEVEL */
        return FALSE;
    }
    return PortFdoSetBusy(DeviceExtension, TRUE, PathId, TargetId, Lun, RequestsToComplete);
}


/*
 * @implemented
 */
STORPORT_API
BOOLEAN
NTAPI
StorPortDeviceReady(
    _In_ PVOID HwDeviceExtension,
    _In_ UCHAR PathId,
    _In_ UCHAR TargetId,
    _In_ UCHAR Lun)
{
    PFDO_DEVICE_EXTENSION DeviceExtension = PortMiniportFdo(HwDeviceExtension);

    if ((DeviceExtension == NULL) || DeviceExtension->DumpMode || (KeGetCurrentIrql() > DISPATCH_LEVEL))
    {
        /* TODO: defer ready notifications made above DISPATCH_LEVEL */
        return FALSE;
    }
    return PortFdoSetBusy(DeviceExtension, TRUE, PathId, TargetId, Lun, 0);
}


typedef struct _STORPORT_MINIPORT_TIMER
{
    LIST_ENTRY ListEntry;
    PFDO_DEVICE_EXTENSION DeviceExtension;
    KTIMER Timer;
    KDPC Dpc;
    PHW_TIMER_EX Callback;
    PVOID HwDeviceExtension;
    PVOID CallbackContext;
    BOOLEAN Retired;
} STORPORT_MINIPORT_TIMER, *PSTORPORT_MINIPORT_TIMER;

typedef struct _STORPORT_STARTIO_PERFORMANCE_PARAMETERS_V2
{
    STARTIO_PERFORMANCE_PARAMETERS Parameters;
    PROCESSOR_NUMBER ProcessorNumber;
} STORPORT_STARTIO_PERFORMANCE_PARAMETERS_V2, *PSTORPORT_STARTIO_PERFORMANCE_PARAMETERS_V2;

#define STORPORT_PERF_SUPPORTED_FLAGS (STOR_PERF_DPC_REDIRECTION | \
                                       STOR_PERF_CONCURRENT_CHANNELS | \
                                       STOR_PERF_INTERRUPT_MESSAGE_RANGES | \
                                       STOR_PERF_ADV_CONFIG_LOCALITY | \
                                       STOR_PERF_OPTIMIZE_FOR_COMPLETION_DURING_STARTIO | \
                                       STOR_PERF_DPC_REDIRECTION_CURRENT_CPU | \
                                       STOR_PERF_NO_SGL | \
                                       STOR_PERF_SOFT_NUMA | \
                                       STOR_PERF_HETEROGENEOUS_CPU)

C_ASSERT(sizeof(STORPORT_STARTIO_PERFORMANCE_PARAMETERS_V2) == 20);
C_ASSERT(sizeof(STOR_EVENT) == sizeof(KEVENT));
C_ASSERT(FIELD_OFFSET(STOR_EVENT, Header.SignalState) == FIELD_OFFSET(KEVENT, Header.SignalState));
C_ASSERT(FIELD_OFFSET(STOR_EVENT, Header.WaitListHead) == FIELD_OFFSET(KEVENT, Header.WaitListHead));

VOID
PortFreeMiniportTimers(
    _In_ PFDO_DEVICE_EXTENSION DeviceExtension)
{
    PSTORPORT_MINIPORT_TIMER MiniportTimer;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    KeAcquireSpinLock(&DeviceExtension->MiniportTimerListLock, &OldIrql);
    for (Entry = DeviceExtension->MiniportTimerList.Flink;
         Entry != &DeviceExtension->MiniportTimerList;
         Entry = Entry->Flink)
    {
        MiniportTimer = CONTAINING_RECORD(Entry, STORPORT_MINIPORT_TIMER, ListEntry);
        KeCancelTimer(&MiniportTimer->Timer);
    }
    KeReleaseSpinLock(&DeviceExtension->MiniportTimerListLock, OldIrql);

    KeFlushQueuedDpcs();

    while (!IsListEmpty(&DeviceExtension->MiniportTimerList))
    {
        MiniportTimer = CONTAINING_RECORD(RemoveHeadList(&DeviceExtension->MiniportTimerList),
                                          STORPORT_MINIPORT_TIMER, ListEntry);
        KeCancelTimer(&MiniportTimer->Timer);
        ExFreePoolWithTag(MiniportTimer, TAG_MINIPORT_DATA);
    }
}

static
VOID
PortFreeMiniportTimer(
    _In_ PSTORPORT_MINIPORT_TIMER MiniportTimer)
{
    PFDO_DEVICE_EXTENSION DeviceExtension = MiniportTimer->DeviceExtension;
    PSTORPORT_MINIPORT_TIMER Retired;
    PLIST_ENTRY Entry, Next;
    LIST_ENTRY Waited;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);

    KeCancelTimer(&MiniportTimer->Timer);
    KeRemoveQueueDpc(&MiniportTimer->Dpc);

    InitializeListHead(&Waited);
    KeAcquireSpinLock(&DeviceExtension->MiniportTimerListLock, &OldIrql);
    ASSERT(!MiniportTimer->Retired);
    MiniportTimer->Retired = TRUE;
    if (OldIrql <= APC_LEVEL)
    {
        for (Entry = DeviceExtension->MiniportTimerList.Flink;
             Entry != &DeviceExtension->MiniportTimerList;
             Entry = Next)
        {
            Next = Entry->Flink;
            Retired = CONTAINING_RECORD(Entry, STORPORT_MINIPORT_TIMER, ListEntry);
            if (Retired->Retired)
            {
                RemoveEntryList(Entry);
                InsertTailList(&Waited, Entry);
            }
        }
    }
    KeReleaseSpinLock(&DeviceExtension->MiniportTimerListLock, OldIrql);

    /* FIXME: a timer freed at DISPATCH_LEVEL stays allocated until a later free below it or the adapter's teardown */
    if (IsListEmpty(&Waited))
        return;

    /* The DPC of a timer that already fired may be running on another processor, and it reads the timer */
    KeFlushQueuedDpcs();
    while (!IsListEmpty(&Waited))
    {
        Retired = CONTAINING_RECORD(RemoveHeadList(&Waited), STORPORT_MINIPORT_TIMER, ListEntry);
        ExFreePoolWithTag(Retired, TAG_MINIPORT_DATA);
    }
}

static
VOID
NTAPI
PortMiniportTimerExDpc(
    _In_ PKDPC Dpc,
    _In_opt_ PVOID DeferredContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    PSTORPORT_MINIPORT_TIMER MiniportTimer = DeferredContext;

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    if (MiniportTimer && MiniportTimer->Callback)
        MiniportTimer->Callback(MiniportTimer->HwDeviceExtension, MiniportTimer->CallbackContext);
}

static
ULONG
PortGetRequestInfo(
    _In_opt_ PVOID Srb,
    _Inout_opt_ PSTOR_REQUEST_INFO RequestInfo)
{
    PIRP Irp;
    PFILE_OBJECT FileObject = NULL;
    ULONG SrbFlags;
    ULONG Length;
    ULONG Flags = 0;
    STOR_IO_PRIORITY_HINT PriorityHint = StorIoPriorityNormal;

    if (!Srb || !RequestInfo)
        return STOR_STATUS_INVALID_PARAMETER;
    if (RequestInfo->Version != STOR_REQUEST_INFO_VER_1 && RequestInfo->Version != STOR_REQUEST_INFO_VER_2)
        return STOR_STATUS_UNSUPPORTED_VERSION;
    if (RequestInfo->Size < (RequestInfo->Version == STOR_REQUEST_INFO_VER_1 ? sizeof(STOR_REQUEST_INFO_V1)
                                                                             : sizeof(STOR_REQUEST_INFO_V2)))
        return STOR_STATUS_INVALID_PARAMETER;

    if (PortIsExtendedSrb(Srb))
    {
        SrbFlags = ((PSTORAGE_REQUEST_BLOCK)Srb)->SrbFlags;
        Length = ((PSTORAGE_REQUEST_BLOCK)Srb)->DataTransferLength;
    }
    else
    {
        SrbFlags = ((PSCSI_REQUEST_BLOCK)Srb)->SrbFlags;
        Length = ((PSCSI_REQUEST_BLOCK)Srb)->DataTransferLength;
    }

    Irp = PortGetOriginalRequestFromSrb(Srb);
    ASSERT(Irp == NULL || Irp->Type == IO_TYPE_IRP);
    if (Irp)
    {
        if (Irp->Flags & IRP_NOCACHE)
            Flags |= REQUEST_INFO_NO_CACHE_FLAG;
        if (Irp->Flags & IRP_PAGING_IO)
            Flags |= REQUEST_INFO_PAGING_IO_FLAG;
        FileObject = Irp->Tail.Overlay.OriginalFileObject;
        PriorityHint = (STOR_IO_PRIORITY_HINT)IoGetIoPriorityHint(Irp);
    }
    if (FileObject)
    {
        if (FileObject->Flags & FO_SEQUENTIAL_ONLY)
            Flags |= REQUEST_INFO_SEQUENTIAL_IO_FLAG;
        if (FileObject->Flags & FO_TEMPORARY_FILE)
            Flags |= REQUEST_INFO_TEMPORARY_FLAG;
        if (FileObject->Flags & FO_WRITE_THROUGH)
            Flags |= REQUEST_INFO_WRITE_THROUGH_FLAG;
    }
    else
    {
        Flags |= REQUEST_INFO_NO_FILE_OBJECT_FLAG;
    }

    /* FIXME: Key, FileName and the file object come from the IRP storport received, not the class driver's original request */
    RequestInfo->PriorityHint = PriorityHint;
    RequestInfo->Flags = Flags;
    RequestInfo->Key = 0;
    RequestInfo->Length = Length;
    RequestInfo->IsWriteRequest = (SrbFlags & SRB_FLAGS_UNSPECIFIED_DIRECTION) == SRB_FLAGS_DATA_OUT;
    RtlZeroMemory(RequestInfo->Reserved, sizeof(RequestInfo->Reserved));
    if (RequestInfo->Version == STOR_REQUEST_INFO_VER_2)
    {
        RequestInfo->FileName = NULL;
        if (KeGetCurrentIrql() > DISPATCH_LEVEL)
            RequestInfo->ProcessId = MAXULONG;
        else if (Irp && Irp->Tail.Overlay.Thread)
            RequestInfo->ProcessId = HandleToUlong(PsGetThreadProcessId(Irp->Tail.Overlay.Thread));
        else
            RequestInfo->ProcessId = 0;
    }
    return STOR_STATUS_SUCCESS;
}

/*
 * @implemented
 */
STORPORT_API
ULONG
StorPortExtendedFunction(
    _In_ STORPORT_FUNCTION_CODE FunctionCode,
    _In_ PVOID HwDeviceExtension,
    ...)
{
    ULONG Status;
    va_list Args;

    DPRINT("StorPortExtendedFunction(%d)\n", FunctionCode);
    va_start(Args, HwDeviceExtension);
    switch (FunctionCode)
    {
        case ExtFunctionGetDeviceObjects:
        {
            PVOID *AdapterDeviceObject = va_arg(Args, PVOID *);
            PVOID *PhysicalDeviceObject = va_arg(Args, PVOID *);
            PVOID *LowerDeviceObject = va_arg(Args, PVOID *);
            PMINIPORT_DEVICE_EXTENSION MiniportExtension;
            PFDO_DEVICE_EXTENSION DeviceExtension;

            if (!HwDeviceExtension || !AdapterDeviceObject || !PhysicalDeviceObject || !LowerDeviceObject)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }
            MiniportExtension = CONTAINING_RECORD(HwDeviceExtension, MINIPORT_DEVICE_EXTENSION, HwDeviceExtension);
            DeviceExtension = MiniportExtension->Miniport->DeviceExtension;
            *AdapterDeviceObject = DeviceExtension->Device;
            *PhysicalDeviceObject = DeviceExtension->PhysicalDevice;
            *LowerDeviceObject = DeviceExtension->LowerDevice;
            Status = STOR_STATUS_SUCCESS;
            break;
        }

        case ExtFunctionAllocatePool:
        {
            ULONG NumberOfBytes = va_arg(Args, ULONG);
            ULONG Tag = va_arg(Args, ULONG);
            PVOID *BufferPointer = va_arg(Args, PVOID *);

            if (!BufferPointer || !NumberOfBytes)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }
            *BufferPointer = ExAllocatePoolWithTag(NonPagedPool, NumberOfBytes, Tag);
            Status = *BufferPointer ? STOR_STATUS_SUCCESS
                                    : STOR_STATUS_INSUFFICIENT_RESOURCES;
            break;
        }

        case ExtFunctionFreePool:
        {
            PVOID Buffer = va_arg(Args, PVOID);

            if (!Buffer)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }
            ExFreePool(Buffer);
            Status = STOR_STATUS_SUCCESS;
            break;
        }

        case ExtFunctionGetSystemAddress:
        {
            PVOID Srb = va_arg(Args, PVOID);
            PVOID *SystemAddress = va_arg(Args, PVOID *);
            PIRP Irp;

            if (!Srb || !SystemAddress)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }
            Irp = PortGetOriginalRequestFromSrb(Srb);
            if (Irp && Irp->MdlAddress)
                *SystemAddress = MmGetSystemAddressForMdlSafe(Irp->MdlAddress, NormalPagePriority);
            else if (PortIsExtendedSrb(Srb))
                *SystemAddress = ((PSTORAGE_REQUEST_BLOCK)Srb)->DataBuffer;
            else
                *SystemAddress = ((PSCSI_REQUEST_BLOCK)Srb)->DataBuffer;
            Status = *SystemAddress ? STOR_STATUS_SUCCESS : STOR_STATUS_INVALID_PARAMETER;
            break;
        }

        case ExtFunctionGetOriginalMdl:
        {
            PVOID Srb = va_arg(Args, PVOID);
            PMDL *Mdl = va_arg(Args, PMDL *);
            PIRP Irp;

            if (!Srb || !Mdl)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }
            Irp = PortGetOriginalRequestFromSrb(Srb);
            *Mdl = Irp ? Irp->MdlAddress : NULL;
            Status = *Mdl ? STOR_STATUS_SUCCESS : STOR_STATUS_INVALID_PARAMETER;
            break;
        }

        case ExtFunctionQueryPerformanceCounter:
        {
            PLARGE_INTEGER PerformanceFrequency = va_arg(Args, PLARGE_INTEGER);
            PLARGE_INTEGER PerformanceCounter = va_arg(Args, PLARGE_INTEGER);

            if (!PerformanceCounter)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }
            *PerformanceCounter = KeQueryPerformanceCounter(PerformanceFrequency);
            Status = STOR_STATUS_SUCCESS;
            break;
        }

        case ExtFunctionLogSystemEvent:
        {
            PSTOR_LOG_EVENT_DETAILS LogDetails = va_arg(Args, PSTOR_LOG_EVENT_DETAILS);

            /* No storage event-log channel yet, so report on the debugger */
            if (LogDetails)
            {
                DPRINT1("StorPort: miniport event 0x%08lx (unique 0x%08lx, dump %lu bytes)\n",
                        LogDetails->ErrorCode, LogDetails->UniqueId, LogDetails->DumpDataSize);
                if (LogDetails->DumpData && LogDetails->DumpDataSize >= sizeof(ULONG))
                {
                    PULONG Dump = LogDetails->DumpData;
                    DPRINT1("StorPort: event data[0] %08lx\n", Dump[0]);
                }
            }
            Status = STOR_STATUS_SUCCESS;
            break;
        }

        case ExtFunctionInitializePerformanceOptimizations:
        {
            BOOLEAN Query = (BOOLEAN)va_arg(Args, ULONG);
            PPERF_CONFIGURATION_DATA PerfConfig = va_arg(Args, PPERF_CONFIGURATION_DATA);
            PMINIPORT_DEVICE_EXTENSION MiniportExtension;
            PFDO_DEVICE_EXTENSION DeviceExtension;

            if (!HwDeviceExtension || !PerfConfig)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }
            if (PerfConfig->Version < STOR_PERF_VERSION_2 || PerfConfig->Version > STOR_PERF_VERSION || PerfConfig->Size < sizeof(*PerfConfig))
            {
                Status = STOR_STATUS_UNSUPPORTED_VERSION;
                break;
            }

            MiniportExtension = CONTAINING_RECORD(HwDeviceExtension, MINIPORT_DEVICE_EXTENSION, HwDeviceExtension);
            DeviceExtension = MiniportExtension->Miniport->DeviceExtension;
            if (Query)
            {
                PerfConfig->Flags = STORPORT_PERF_SUPPORTED_FLAGS;
                Status = STOR_STATUS_SUCCESS;
                break;
            }
            if ((PerfConfig->Flags & ~STORPORT_PERF_SUPPORTED_FLAGS) != 0 ||
                ((PerfConfig->Flags & STOR_PERF_INTERRUPT_MESSAGE_RANGES) && !(PerfConfig->Flags & STOR_PERF_DPC_REDIRECTION)) ||
                ((PerfConfig->Flags & STOR_PERF_ADV_CONFIG_LOCALITY) && ((PerfConfig->Flags & (STOR_PERF_DPC_REDIRECTION | STOR_PERF_INTERRUPT_MESSAGE_RANGES)) != (STOR_PERF_DPC_REDIRECTION | STOR_PERF_INTERRUPT_MESSAGE_RANGES))) ||
                ((PerfConfig->Flags & (STOR_PERF_OPTIMIZE_FOR_COMPLETION_DURING_STARTIO | STOR_PERF_DPC_REDIRECTION_CURRENT_CPU)) && !(PerfConfig->Flags & STOR_PERF_DPC_REDIRECTION)))
            {
                Status = STOR_STATUS_UNSUCCESSFUL;
                break;
            }

            if (PerfConfig->Flags & STOR_PERF_ADV_CONFIG_LOCALITY)
            {
                PerfConfig->DeviceNode = 0;
                if (PerfConfig->MessageTargets && PerfConfig->LastRedirectionMessageNumber >= PerfConfig->FirstRedirectionMessageNumber)
                {
                    ULONG MessageCount = PerfConfig->LastRedirectionMessageNumber - PerfConfig->FirstRedirectionMessageNumber + 1;
                    ULONG MessageIndex;
                    KAFFINITY ActiveAffinity = KeQueryGroupAffinity(0);

                    for (MessageIndex = 0; MessageIndex < MessageCount; MessageIndex++)
                    {
                        PerfConfig->MessageTargets[MessageIndex].Mask = ActiveAffinity;
                        PerfConfig->MessageTargets[MessageIndex].Group = 0;
                        RtlZeroMemory(PerfConfig->MessageTargets[MessageIndex].Reserved, sizeof(PerfConfig->MessageTargets[MessageIndex].Reserved));
                    }
                }
            }

            DeviceExtension->PerfFlags = PerfConfig->Flags;
            DeviceExtension->PerfConcurrentChannels = (PerfConfig->Flags & STOR_PERF_CONCURRENT_CHANNELS) ? PerfConfig->ConcurrentChannels : 0;
            DeviceExtension->PerfFirstMessage = PerfConfig->FirstRedirectionMessageNumber;
            DeviceExtension->PerfLastMessage = PerfConfig->LastRedirectionMessageNumber;
            DeviceExtension->PerfConfigured = TRUE;
            DPRINT1("StorPort: performance options 0x%08lx, %lu channels\n", DeviceExtension->PerfFlags, DeviceExtension->PerfConcurrentChannels);
            Status = STOR_STATUS_SUCCESS;
            break;
        }

        case ExtFunctionGetStartIoPerformanceParameters:
        {
            PVOID Srb = va_arg(Args, PVOID);
            PSTARTIO_PERFORMANCE_PARAMETERS Parameters = va_arg(Args, PSTARTIO_PERFORMANCE_PARAMETERS);
            PSTORPORT_STARTIO_PERFORMANCE_PARAMETERS_V2 ParametersV2;
            PMINIPORT_DEVICE_EXTENSION MiniportExtension;
            PFDO_DEVICE_EXTENSION DeviceExtension;
            PROCESSOR_NUMBER ProcessorNumber;
            ULONG ProcessorIndex;

            UNREFERENCED_PARAMETER(Srb);
            if (!HwDeviceExtension || !Parameters || Parameters->Size < sizeof(*Parameters))
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }

            MiniportExtension = CONTAINING_RECORD(HwDeviceExtension, MINIPORT_DEVICE_EXTENSION, HwDeviceExtension);
            DeviceExtension = MiniportExtension->Miniport->DeviceExtension;
            ProcessorIndex = KeGetCurrentProcessorNumberEx(&ProcessorNumber);
            Parameters->MessageNumber = PortStartIoMessage(DeviceExtension, &ProcessorNumber, ProcessorIndex);
            Parameters->ChannelNumber = (DeviceExtension->PerfConfigured && DeviceExtension->PerfConcurrentChannels) ? ProcessorIndex % DeviceExtension->PerfConcurrentChannels : 0;
            if (Parameters->Version >= 2 && Parameters->Size >= sizeof(*ParametersV2))
            {
                ParametersV2 = (PSTORPORT_STARTIO_PERFORMANCE_PARAMETERS_V2)Parameters;
                ParametersV2->ProcessorNumber = ProcessorNumber;
            }
            Status = STOR_STATUS_SUCCESS;
            break;
        }

        case ExtFunctionInitializeEvent:
        {
            PSTOR_EVENT Event = va_arg(Args, PSTOR_EVENT);
            STOR_EVENT_TYPE Type = va_arg(Args, STOR_EVENT_TYPE);
            BOOLEAN State = (BOOLEAN)va_arg(Args, ULONG);

            if (!HwDeviceExtension || !Event || (Type != StorNotificationEvent && Type != StorSynchronizationEvent))
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }
            KeInitializeEvent((PKEVENT)Event, (EVENT_TYPE)Type, State);
            Status = STOR_STATUS_SUCCESS;
            break;
        }

        case ExtFunctionWaitForEvent:
        {
            PVOID Object = va_arg(Args, PVOID);
            BOOLEAN Alertable = (BOOLEAN)va_arg(Args, ULONG);
            PLARGE_INTEGER Timeout = va_arg(Args, PLARGE_INTEGER);
            NTSTATUS WaitStatus;

            if (!HwDeviceExtension || !Object)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }
            if (KeGetCurrentIrql() > DISPATCH_LEVEL || ((Timeout == NULL || Timeout->QuadPart != 0) && KeGetCurrentIrql() > APC_LEVEL))
            {
                Status = STOR_STATUS_INVALID_IRQL;
                break;
            }
            WaitStatus = KeWaitForSingleObject(Object, Executive, KernelMode, Alertable, Timeout);
            if (WaitStatus == STATUS_TIMEOUT)
                Status = STOR_STATUS_TIMEOUT;
            else
                Status = NT_SUCCESS(WaitStatus) ? STOR_STATUS_SUCCESS : STOR_STATUS_UNSUCCESSFUL;
            break;
        }

        case ExtFunctionSetEvent:
        {
            PSTOR_EVENT Event = va_arg(Args, PSTOR_EVENT);

            if (!HwDeviceExtension || !Event)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }
            KeSetEvent((PKEVENT)Event, IO_NO_INCREMENT, FALSE);
            Status = STOR_STATUS_SUCCESS;
            break;
        }

        case ExtFunctionGetCurrentProcessorNumber:
        {
            PPROCESSOR_NUMBER ProcessorNumber = va_arg(Args, PPROCESSOR_NUMBER);

            if (!ProcessorNumber)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }
            KeGetCurrentProcessorNumberEx(ProcessorNumber);
            Status = STOR_STATUS_SUCCESS;
            break;
        }

        case ExtFunctionGetActiveGroupCount:
        {
            PUSHORT GroupCount = va_arg(Args, PUSHORT);

            if (!GroupCount)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }
            *GroupCount = KeQueryActiveGroupCount();
            Status = STOR_STATUS_SUCCESS;
            break;
        }

        case ExtFunctionGetGroupAffinity:
        {
            ULONG GroupNumber = va_arg(Args, ULONG);
            PKAFFINITY GroupAffinity = va_arg(Args, PKAFFINITY);

            if (!GroupAffinity || GroupNumber >= KeQueryActiveGroupCount())
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }
            *GroupAffinity = KeQueryGroupAffinity((USHORT)GroupNumber);
            Status = STOR_STATUS_SUCCESS;
            break;
        }

        case ExtFunctionGetActiveNodeCount:
        {
            PULONG NodeCount = va_arg(Args, PULONG);

            if (!NodeCount)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }
            *NodeCount = 1;
            Status = STOR_STATUS_SUCCESS;
            break;
        }

        case ExtFunctionGetNodeAffinity:
        {
            ULONG NodeNumber = va_arg(Args, ULONG);
            PGROUP_AFFINITY NodeAffinity = va_arg(Args, PGROUP_AFFINITY);

            if (!NodeAffinity || NodeNumber != 0)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }
            KeQueryNodeActiveAffinity((USHORT)NodeNumber, NodeAffinity, NULL);
            Status = STOR_STATUS_SUCCESS;
            break;
        }

        case ExtFunctionGetHighestNodeNumber:
        {
            PULONG HighestNode = va_arg(Args, PULONG);

            if (!HighestNode)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }
            *HighestNode = 0;
            Status = STOR_STATUS_SUCCESS;
            break;
        }

        case ExtFunctionGetLogicalProcessorRelationship:
        {
            PPROCESSOR_NUMBER ProcessorNumber = va_arg(Args, PPROCESSOR_NUMBER);
            LOGICAL_PROCESSOR_RELATIONSHIP RelationshipType = va_arg(Args, LOGICAL_PROCESSOR_RELATIONSHIP);
            PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX Information = va_arg(Args, PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX);
            PULONG Length = va_arg(Args, PULONG);
            NTSTATUS QueryStatus;

            if (!Length)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }
            QueryStatus = KeQueryLogicalProcessorRelationship(ProcessorNumber, RelationshipType, Information, Length);
            if (NT_SUCCESS(QueryStatus))
                Status = STOR_STATUS_SUCCESS;
            else if (QueryStatus == STATUS_INFO_LENGTH_MISMATCH || QueryStatus == STATUS_BUFFER_TOO_SMALL)
                Status = STOR_STATUS_BUFFER_TOO_SMALL;
            else if (QueryStatus == STATUS_INVALID_PARAMETER)
                Status = STOR_STATUS_INVALID_PARAMETER;
            else
                Status = STOR_STATUS_UNSUCCESSFUL;
            break;
        }

        case ExtFunctionInitializeTimer:
        {
            PVOID *TimerHandle = va_arg(Args, PVOID *);
            PSTORPORT_MINIPORT_TIMER MiniportTimer;
            PMINIPORT_DEVICE_EXTENSION MiniportExtension;
            KIRQL OldIrql;

            if (!HwDeviceExtension || !TimerHandle)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }
            MiniportTimer = ExAllocatePoolWithTag(NonPagedPool, sizeof(*MiniportTimer), TAG_MINIPORT_DATA);
            if (!MiniportTimer)
            {
                Status = STOR_STATUS_INSUFFICIENT_RESOURCES;
                break;
            }
            RtlZeroMemory(MiniportTimer, sizeof(*MiniportTimer));
            KeInitializeTimerEx(&MiniportTimer->Timer, NotificationTimer);
            KeInitializeDpc(&MiniportTimer->Dpc, PortMiniportTimerExDpc, MiniportTimer);
            MiniportExtension = CONTAINING_RECORD(HwDeviceExtension, MINIPORT_DEVICE_EXTENSION, HwDeviceExtension);
            MiniportTimer->DeviceExtension = MiniportExtension->Miniport->DeviceExtension;
            KeAcquireSpinLock(&MiniportTimer->DeviceExtension->MiniportTimerListLock, &OldIrql);
            InsertTailList(&MiniportTimer->DeviceExtension->MiniportTimerList, &MiniportTimer->ListEntry);
            KeReleaseSpinLock(&MiniportTimer->DeviceExtension->MiniportTimerListLock, OldIrql);
            *TimerHandle = MiniportTimer;
            Status = STOR_STATUS_SUCCESS;
            break;
        }

        case ExtFunctionRequestTimer:
        {
            PSTORPORT_MINIPORT_TIMER MiniportTimer = va_arg(Args, PVOID);
            PHW_TIMER_EX TimerCallback = va_arg(Args, PHW_TIMER_EX);
            PVOID CallbackContext = va_arg(Args, PVOID);
            ULONGLONG TimerValue = va_arg(Args, ULONGLONG);
            ULONGLONG TolerableDelay = va_arg(Args, ULONGLONG);
            LARGE_INTEGER DueTime;

            UNREFERENCED_PARAMETER(TolerableDelay);
            if (!MiniportTimer)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }
            if (TimerValue == 0)
            {
                KeCancelTimer(&MiniportTimer->Timer);
                Status = STOR_STATUS_SUCCESS;
                break;
            }
            MiniportTimer->Callback = TimerCallback;
            MiniportTimer->HwDeviceExtension = HwDeviceExtension;
            MiniportTimer->CallbackContext = CallbackContext;
            /* TimerValue is in microseconds */
            DueTime.QuadPart = -(LONGLONG)TimerValue * 10;
            KeSetTimer(&MiniportTimer->Timer, DueTime, &MiniportTimer->Dpc);
            Status = STOR_STATUS_SUCCESS;
            break;
        }

        case ExtFunctionFreeTimer:
        {
            PSTORPORT_MINIPORT_TIMER MiniportTimer = va_arg(Args, PVOID);

            if (!MiniportTimer)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }
            PortFreeMiniportTimer(MiniportTimer);
            Status = STOR_STATUS_SUCCESS;
            break;
        }

        case ExtFunctionAllocateDmaMemory:
        {
            SIZE_T NumberOfBytes = va_arg(Args, SIZE_T);
            PHYSICAL_ADDRESS LowestAcceptableAddress = va_arg(Args, PHYSICAL_ADDRESS);
            PHYSICAL_ADDRESS HighestAcceptableAddress = va_arg(Args, PHYSICAL_ADDRESS);
            PHYSICAL_ADDRESS BoundaryAddressMultiple = va_arg(Args, PHYSICAL_ADDRESS);
            MEMORY_CACHING_TYPE CacheType = va_arg(Args, MEMORY_CACHING_TYPE);
            ULONG PreferredNode = va_arg(Args, ULONG);
            PVOID *BufferPointer = va_arg(Args, PVOID *);
            PPHYSICAL_ADDRESS PhysicalAddress = va_arg(Args, PPHYSICAL_ADDRESS);

            UNREFERENCED_PARAMETER(PreferredNode);
            if (!BufferPointer || !PhysicalAddress || !NumberOfBytes)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }
            *BufferPointer = MmAllocateContiguousMemorySpecifyCache(NumberOfBytes, LowestAcceptableAddress, HighestAcceptableAddress, BoundaryAddressMultiple, CacheType);
            if (*BufferPointer == NULL)
            {
                PhysicalAddress->QuadPart = 0;
                Status = STOR_STATUS_INSUFFICIENT_RESOURCES;
                break;
            }
            RtlZeroMemory(*BufferPointer, NumberOfBytes);
            *PhysicalAddress = MmGetPhysicalAddress(*BufferPointer);
            Status = STOR_STATUS_SUCCESS;
            break;
        }

        case ExtFunctionFreeDmaMemory:
        {
            PVOID BaseAddress = va_arg(Args, PVOID);
            SIZE_T NumberOfBytes = va_arg(Args, SIZE_T);
            MEMORY_CACHING_TYPE CacheType = va_arg(Args, MEMORY_CACHING_TYPE);

            UNREFERENCED_PARAMETER(NumberOfBytes);
            UNREFERENCED_PARAMETER(CacheType);
            if (!BaseAddress)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }
            MmFreeContiguousMemory(BaseAddress);
            Status = STOR_STATUS_SUCCESS;
            break;
        }

        case ExtFunctionDelayExecution:
        {
            ULONG DelayInMicroseconds = va_arg(Args, ULONG);

            if (KeGetCurrentIrql() < DISPATCH_LEVEL)
            {
                LARGE_INTEGER Interval;
                Interval.QuadPart = -(LONGLONG)DelayInMicroseconds * 10;
                KeDelayExecutionThread(KernelMode, FALSE, &Interval);
            }
            else
            {
                KeStallExecutionProcessor(DelayInMicroseconds);
            }
            Status = STOR_STATUS_SUCCESS;
            break;
        }

        case ExtFunctionGetProcessorIndexFromNumber:
        {
            PPROCESSOR_NUMBER ProcessorNumber = va_arg(Args, PPROCESSOR_NUMBER);
            PULONG ProcessorIndex = va_arg(Args, PULONG);
            KAFFINITY GroupAffinity;

            if (!ProcessorNumber || !ProcessorIndex || ProcessorNumber->Group != 0)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }
            GroupAffinity = KeQueryGroupAffinity(0);
            if (ProcessorNumber->Number >= sizeof(KAFFINITY) * 8 || !(GroupAffinity & ((KAFFINITY)1 << ProcessorNumber->Number)))
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }
            *ProcessorIndex = ProcessorNumber->Number;
            Status = STOR_STATUS_SUCCESS;
            break;
        }

        /*
         * A DRAM-less controller keeps its mapping tables in host memory, so
         * it asks the port for a physically contiguous buffer to hand back as
         * its Host Memory Buffer. The preferred node is a hint and is ignored:
         * these are single-node systems.
         */
        case ExtFunctionAllocateContiguousMemorySpecifyCacheNode:
        {
            SIZE_T NumberOfBytes = va_arg(Args, SIZE_T);
            PHYSICAL_ADDRESS LowestAcceptableAddress = va_arg(Args, PHYSICAL_ADDRESS);
            PHYSICAL_ADDRESS HighestAcceptableAddress = va_arg(Args, PHYSICAL_ADDRESS);
            PHYSICAL_ADDRESS BoundaryAddressMultiple = va_arg(Args, PHYSICAL_ADDRESS);
            MEMORY_CACHING_TYPE CacheType = va_arg(Args, MEMORY_CACHING_TYPE);
            NODE_REQUIREMENT PreferredNode = va_arg(Args, NODE_REQUIREMENT);
            PVOID *BufferPointer = va_arg(Args, PVOID *);

            UNREFERENCED_PARAMETER(PreferredNode);
            if (!BufferPointer || NumberOfBytes == 0)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }

            *BufferPointer = MmAllocateContiguousMemorySpecifyCache(NumberOfBytes, LowestAcceptableAddress, HighestAcceptableAddress, BoundaryAddressMultiple, CacheType);
            Status = *BufferPointer ? STOR_STATUS_SUCCESS
                                    : STOR_STATUS_INSUFFICIENT_RESOURCES;
            break;
        }

        case ExtFunctionFreeContiguousMemorySpecifyCache:
        {
            PVOID BaseAddress = va_arg(Args, PVOID);
            SIZE_T NumberOfBytes = va_arg(Args, SIZE_T);
            MEMORY_CACHING_TYPE CacheType = va_arg(Args, MEMORY_CACHING_TYPE);

            if (!BaseAddress || NumberOfBytes == 0)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }

            MmFreeContiguousMemorySpecifyCache(BaseAddress, NumberOfBytes, CacheType);
            Status = STOR_STATUS_SUCCESS;
            break;
        }

        case ExtFunctionBuildMdlForNonPagedPool:
        {
            PMDL Mdl = va_arg(Args, PMDL);

            if (!Mdl)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }

            MmBuildMdlForNonPagedPool(Mdl);
            Status = STOR_STATUS_SUCCESS;
            break;
        }

        case ExtFunctionGetMessageInterruptInformation:
        {
            ULONG MessageId = va_arg(Args, ULONG);
            PMESSAGE_INTERRUPT_INFORMATION InterruptInfo = va_arg(Args, PMESSAGE_INTERRUPT_INFORMATION);
            PIO_INTERRUPT_MESSAGE_INFO_ENTRY Entry;
            PMINIPORT_DEVICE_EXTENSION MiniportExtension;
            PFDO_DEVICE_EXTENSION DeviceExtension;

            MiniportExtension = CONTAINING_RECORD(HwDeviceExtension, MINIPORT_DEVICE_EXTENSION, HwDeviceExtension);
            DeviceExtension = MiniportExtension->Miniport->DeviceExtension;
            if (!InterruptInfo)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }
            if (!DeviceExtension->MessageInfo)
            {
                Status = STOR_STATUS_NOT_IMPLEMENTED;
                break;
            }
            if (MessageId >= DeviceExtension->MessageInfo->MessageCount)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }

            Entry = &DeviceExtension->MessageInfo->MessageInfo[MessageId];
            InterruptInfo->MessageId = MessageId;
            InterruptInfo->MessageData = Entry->MessageData;
            InterruptInfo->MessageAddress = Entry->MessageAddress;
            InterruptInfo->InterruptVector = Entry->Vector;
            InterruptInfo->InterruptLevel = Entry->Irql;
            InterruptInfo->InterruptMode = Entry->Mode;
            Status = STOR_STATUS_SUCCESS;
            break;
        }

        /*
         * The lock guarding a message is its interrupt object's own spin
         * lock: acquiring it holds off that message's service routine, which
         * is the entire point, and works at DIRQL where a plain spin lock
         * cannot.
         */
        case ExtFunctionAcquireMSISpinLock:
        {
            ULONG MessageId = va_arg(Args, ULONG);
            PULONG OldIrql = va_arg(Args, PULONG);
            PMINIPORT_DEVICE_EXTENSION MiniportExtension;
            PFDO_DEVICE_EXTENSION DeviceExtension;

            MiniportExtension = CONTAINING_RECORD(HwDeviceExtension, MINIPORT_DEVICE_EXTENSION, HwDeviceExtension);
            DeviceExtension = MiniportExtension->Miniport->DeviceExtension;
            if (!OldIrql)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }
            if (!DeviceExtension->MessageInfo)
            {
                Status = STOR_STATUS_NOT_IMPLEMENTED;
                break;
            }
            if (MessageId >= DeviceExtension->MessageInfo->MessageCount)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }

            *OldIrql = KeAcquireInterruptSpinLock(DeviceExtension->MessageInfo->MessageInfo[MessageId].InterruptObject);
            Status = STOR_STATUS_SUCCESS;
            break;
        }

        case ExtFunctionReleaseMSISpinLock:
        {
            ULONG MessageId = va_arg(Args, ULONG);
            ULONG OldIrql = va_arg(Args, ULONG);
            PMINIPORT_DEVICE_EXTENSION MiniportExtension;
            PFDO_DEVICE_EXTENSION DeviceExtension;

            MiniportExtension = CONTAINING_RECORD(HwDeviceExtension, MINIPORT_DEVICE_EXTENSION, HwDeviceExtension);
            DeviceExtension = MiniportExtension->Miniport->DeviceExtension;
            if (!DeviceExtension->MessageInfo)
            {
                Status = STOR_STATUS_NOT_IMPLEMENTED;
                break;
            }
            if (MessageId >= DeviceExtension->MessageInfo->MessageCount)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }

            KeReleaseInterruptSpinLock(DeviceExtension->MessageInfo->MessageInfo[MessageId].InterruptObject, (KIRQL)OldIrql);
            Status = STOR_STATUS_SUCCESS;
            break;
        }

        case ExtFunctionGetPfns:
        {
            PVOID Srb = va_arg(Args, PVOID);
            PMDL Mdl = va_arg(Args, PMDL);
            PVOID *Pfns = va_arg(Args, PVOID *);
            PULONG PfnCount = va_arg(Args, PULONG);
            PULONG StartingOffset = va_arg(Args, PULONG);
            PIRP Irp;

            if (!Srb || !Mdl || !Pfns || !PfnCount || !StartingOffset)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }
            Irp = PortGetOriginalRequestFromSrb(Srb);
            if (!Irp || Irp->MdlAddress != Mdl)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }
            *Pfns = MmGetMdlPfnArray(Mdl);
            *PfnCount = ADDRESS_AND_SIZE_TO_SPAN_PAGES(MmGetMdlVirtualAddress(Mdl), MmGetMdlByteCount(Mdl));
            *StartingOffset = MmGetMdlByteOffset(Mdl);
            Status = STOR_STATUS_SUCCESS;
            break;
        }

        case ExtFunctionGetCurrentProcessorIndex:
        {
            PULONG ProcessorIndex = va_arg(Args, PULONG);

            if (!ProcessorIndex)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }
            *ProcessorIndex = KeGetCurrentProcessorNumberEx(NULL);
            Status = STOR_STATUS_SUCCESS;
            break;
        }

        case ExtFunctionAcquireSpinLock:
        {
            STOR_SPINLOCK SpinLock = va_arg(Args, STOR_SPINLOCK);
            PVOID LockContext = va_arg(Args, PVOID);
            PSTOR_LOCK_HANDLE LockHandle = va_arg(Args, PSTOR_LOCK_HANDLE);
            PMINIPORT_DEVICE_EXTENSION MiniportExtension;

            if (!HwDeviceExtension || !LockHandle)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }
            MiniportExtension = CONTAINING_RECORD(HwDeviceExtension, MINIPORT_DEVICE_EXTENSION, HwDeviceExtension);
            /* Paired with the ReleaseSpinLock notification */
            Status = PortAcquireSpinLock(MiniportExtension->Miniport->DeviceExtension, SpinLock, LockContext, LockHandle);
            break;
        }

        case ExtFunctionGetProcessorCount:
        {
            PULONG ProcessorCount = va_arg(Args, PULONG);

            if (!ProcessorCount)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }
            *ProcessorCount = KeQueryActiveProcessorCountEx(ALL_PROCESSOR_GROUPS);
            Status = STOR_STATUS_SUCCESS;
            break;
        }

        case ExtFunctionQueryConfiguration:
        {
            ULONG Type = va_arg(Args, ULONG);
            PBOOLEAN Enabled = va_arg(Args, PBOOLEAN);

            UNREFERENCED_PARAMETER(Type);
            if (!Enabled)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }
            /* No optional platform configuration is enabled */
            *Enabled = FALSE;
            Status = STOR_STATUS_SUCCESS;
            break;
        }

        case ExtFunctionSetFeatureList:
        {
            ULONG FeatureCount = va_arg(Args, ULONG);
            PBOOLEAN FeatureList = va_arg(Args, PBOOLEAN);

            if (!FeatureList || FeatureCount == 0)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }
            /* The miniport's feature choices are accepted as-is */
            Status = STOR_STATUS_SUCCESS;
            break;
        }

        case ExtFunctionSetAdapterBusType:
        {
            ULONG BusType = va_arg(Args, ULONG);
            PMINIPORT_DEVICE_EXTENSION MiniportExtension;
            PFDO_DEVICE_EXTENSION DeviceExtension;

            if (!HwDeviceExtension)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }
            MiniportExtension = CONTAINING_RECORD(HwDeviceExtension, MINIPORT_DEVICE_EXTENSION, HwDeviceExtension);
            DeviceExtension = MiniportExtension->Miniport->DeviceExtension;
            if (!DeviceExtension->InFindAdapter)
            {
                Status = STOR_STATUS_UNSUCCESSFUL;
                break;
            }
            if (BusType == BusTypeUnknown || BusType >= BusTypeMax)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }
            DeviceExtension->AdapterBusType = BusType;
            Status = STOR_STATUS_SUCCESS;
            break;
        }

        case ExtFunctionGetCurrentIrql:
        {
            PKIRQL Irql = va_arg(Args, PKIRQL);

            if (!Irql)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }
            *Irql = KeGetCurrentIrql();
            Status = STOR_STATUS_SUCCESS;
            break;
        }

        case ExtFunctionQueryDpcWatchdogInformation:
        {
            PSTOR_DPC_WATCHDOG_INFORMATION Watchdog = va_arg(Args, PSTOR_DPC_WATCHDOG_INFORMATION);

            if (!Watchdog)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }
            RtlZeroMemory(Watchdog, sizeof(*Watchdog));
            Status = STOR_STATUS_UNSUCCESSFUL;
#if defined(_WIN64)
            {
                KDPC_WATCHDOG_INFORMATION KernelInfo;

                if (NT_SUCCESS(KeQueryDpcWatchdogInformation(&KernelInfo)))
                {
                    Watchdog->DpcTimeLimit = KernelInfo.DpcTimeLimit;
                    Watchdog->DpcTimeCount = KernelInfo.DpcTimeCount;
                    Watchdog->DpcWatchdogLimit = KernelInfo.DpcWatchdogLimit;
                    Watchdog->DpcWatchdogCount = KernelInfo.DpcWatchdogCount;
                    Status = STOR_STATUS_SUCCESS;
                }
            }
#endif
            break;
        }

        case ExtFunctionAllocateHmb:
        {
            SIZE_T MinimumBytes = va_arg(Args, SIZE_T);
            SIZE_T PreferredBytes = va_arg(Args, SIZE_T);
            ULONGLONG UtilizationBytes = va_arg(Args, ULONGLONG);
            ULONG AlignmentBytes = va_arg(Args, ULONG);
            PHYSICAL_ADDRESS LowestAddress = va_arg(Args, PHYSICAL_ADDRESS);
            PHYSICAL_ADDRESS HighestAddress = va_arg(Args, PHYSICAL_ADDRESS);
            PHYSICAL_ADDRESS Boundary = va_arg(Args, PHYSICAL_ADDRESS);
            PACCESS_RANGE Ranges = va_arg(Args, PACCESS_RANGE);
            PULONG RangeCount = va_arg(Args, PULONG);
            SIZE_T Bytes;
            PVOID Block = NULL;
            PMINIPORT_DEVICE_EXTENSION MiniportExtension;
            PFDO_DEVICE_EXTENSION DeviceExtension;
            PPORT_HMB_BLOCK HmbBlock;

            UNREFERENCED_PARAMETER(UtilizationBytes);
            if (!HwDeviceExtension || !Ranges || !RangeCount || *RangeCount == 0 ||
                Boundary.QuadPart != 0 ||
                (MinimumBytes != 0 && (MinimumBytes & (PAGE_SIZE - 1)) != 0) ||
                (PreferredBytes & (PAGE_SIZE - 1)) != 0 ||
                (PreferredBytes != 0 && PreferredBytes < MinimumBytes) ||
                (AlignmentBytes != 0 && (AlignmentBytes > PAGE_SIZE || (PAGE_SIZE % AlignmentBytes) != 0)))
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }
            MiniportExtension = CONTAINING_RECORD(HwDeviceExtension, MINIPORT_DEVICE_EXTENSION, HwDeviceExtension);
            DeviceExtension = MiniportExtension->Miniport->DeviceExtension;
            Bytes = PreferredBytes != 0 ? PreferredBytes : MinimumBytes;
            if (Bytes == 0 || Bytes > MAXULONG)
            {
                Status = STOR_STATUS_INVALID_BUFFER_SIZE;
                break;
            }
            if (DeviceExtension->HmbBlockCount >= PORT_HMB_MAX_BLOCKS)
            {
                Status = STOR_STATUS_UNSUCCESSFUL;
                break;
            }
            if (HighestAddress.QuadPart == 0)
                HighestAddress.QuadPart = MAXULONGLONG;

            while (Bytes >= PAGE_SIZE)
            {
                Block = MmAllocateContiguousMemorySpecifyCache(Bytes, LowestAddress, HighestAddress, Boundary, MmCached);
                if (Block != NULL)
                    break;
                if (Bytes <= MinimumBytes || Bytes == PAGE_SIZE)
                    break;
                Bytes = (Bytes / 2) & ~((SIZE_T)PAGE_SIZE - 1);
                if (MinimumBytes != 0 && Bytes < MinimumBytes)
                    Bytes = MinimumBytes;
            }
            if (Block == NULL)
            {
                Status = STOR_STATUS_INSUFFICIENT_RESOURCES;
                break;
            }
            RtlZeroMemory(Block, Bytes);

            HmbBlock = &DeviceExtension->HmbBlocks[DeviceExtension->HmbBlockCount];
            HmbBlock->VirtualAddress = Block;
            HmbBlock->Physical = MmGetPhysicalAddress(Block);
            HmbBlock->Bytes = Bytes;

            Ranges[0].RangeStart = HmbBlock->Physical;
            Ranges[0].RangeLength = (ULONG)Bytes;
            Ranges[0].RangeInMemory = TRUE;
            *RangeCount = 1;
            DeviceExtension->HmbBlockCount++;
            DPRINT1("Storport: HMB granted, %Iu bytes\n", Bytes);
            Status = STOR_STATUS_SUCCESS;
            break;
        }

        case ExtFunctionFreeHmb:
        {
            PACCESS_RANGE Ranges = va_arg(Args, PACCESS_RANGE);
            ULONG RangeCount = va_arg(Args, ULONG);
            ULONG RangeIndex;
            ULONG BlockIndex;
            PMINIPORT_DEVICE_EXTENSION MiniportExtension;
            PFDO_DEVICE_EXTENSION DeviceExtension;

            if (!HwDeviceExtension || !Ranges || RangeCount == 0)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }
            MiniportExtension = CONTAINING_RECORD(HwDeviceExtension, MINIPORT_DEVICE_EXTENSION, HwDeviceExtension);
            DeviceExtension = MiniportExtension->Miniport->DeviceExtension;
            for (RangeIndex = 0; RangeIndex < RangeCount; RangeIndex++)
            {
                for (BlockIndex = 0; BlockIndex < DeviceExtension->HmbBlockCount; BlockIndex++)
                {
                    if (DeviceExtension->HmbBlocks[BlockIndex].Physical.QuadPart == Ranges[RangeIndex].RangeStart.QuadPart)
                    {
                        MmFreeContiguousMemory(DeviceExtension->HmbBlocks[BlockIndex].VirtualAddress);
                        DeviceExtension->HmbBlockCount--;
                        DeviceExtension->HmbBlocks[BlockIndex] = DeviceExtension->HmbBlocks[DeviceExtension->HmbBlockCount];
                        break;
                    }
                }
            }
            Status = STOR_STATUS_SUCCESS;
            break;
        }

        case ExtFunctionGetRequestInfo:
        {
            PVOID Srb = va_arg(Args, PVOID);
            PSTOR_REQUEST_INFO RequestInfo = va_arg(Args, PSTOR_REQUEST_INFO);

            Status = PortGetRequestInfo(Srb, RequestInfo);
            break;
        }

        case ExtFunctionInitializeSListHead:
        {
            PSLIST_HEADER SListHead = va_arg(Args, PSLIST_HEADER);

            if (!SListHead)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }
            InitializeSListHead(SListHead);
            Status = STOR_STATUS_SUCCESS;
            break;
        }

        case ExtFunctionInterlockedFlushSList:
        {
            PSLIST_HEADER SListHead = va_arg(Args, PSLIST_HEADER);
            PSLIST_ENTRY *Result = va_arg(Args, PSLIST_ENTRY *);

            if (!SListHead || !Result)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }
            *Result = InterlockedFlushSList(SListHead);
            Status = STOR_STATUS_SUCCESS;
            break;
        }

        case ExtFunctionInterlockedPopEntrySList:
        {
            PSLIST_HEADER SListHead = va_arg(Args, PSLIST_HEADER);
            PSLIST_ENTRY *Result = va_arg(Args, PSLIST_ENTRY *);

            if (!SListHead || !Result)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }
            *Result = InterlockedPopEntrySList(SListHead);
            Status = STOR_STATUS_SUCCESS;
            break;
        }

        case ExtFunctionInterlockedPushEntrySList:
        {
            PSLIST_HEADER SListHead = va_arg(Args, PSLIST_HEADER);
            PSLIST_ENTRY SListEntry = va_arg(Args, PSLIST_ENTRY);
            PSLIST_ENTRY *Result = va_arg(Args, PSLIST_ENTRY *);

            if (!SListHead || !SListEntry || !Result)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }
            *Result = InterlockedPushEntrySList(SListHead, SListEntry);
            Status = STOR_STATUS_SUCCESS;
            break;
        }

        case ExtFunctionQueryDepthSList:
        {
            PSLIST_HEADER SListHead = va_arg(Args, PSLIST_HEADER);
            PSHORT Result = va_arg(Args, PSHORT);

            if (!SListHead || !Result)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }
            *Result = (SHORT)ExQueryDepthSList(SListHead);
            Status = STOR_STATUS_SUCCESS;
            break;
        }

        case ExtFunctionInitializePoFxPower:
        {
            PSTOR_ADDRESS Address = va_arg(Args, PSTOR_ADDRESS);
            PSTOR_POFX_DEVICE Device = va_arg(Args, PSTOR_POFX_DEVICE);
            PBOOLEAN D3ColdEnabled = va_arg(Args, PBOOLEAN);

            Status = PortInitializePoFxPower(HwDeviceExtension, Address, Device, D3ColdEnabled);
            break;
        }

        case ExtFunctionPoFxSetComponentLatency:
        {
            PSTOR_ADDRESS Address = va_arg(Args, PSTOR_ADDRESS);
            ULONG Component = va_arg(Args, ULONG);
            ULONGLONG Latency = va_arg(Args, ULONGLONG);
            PFDO_DEVICE_EXTENSION DeviceExtension;

            if (!HwDeviceExtension)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }
            if (Address != NULL)
            {
                Status = STOR_STATUS_NOT_IMPLEMENTED;
                break;
            }
            DeviceExtension = PortMiniportFdo(HwDeviceExtension);
            if (!DeviceExtension || DeviceExtension->PoFxHandle == NULL)
            {
                Status = STOR_STATUS_UNSUCCESSFUL;
                break;
            }
            PoFxSetComponentLatency(DeviceExtension->PoFxHandle, Component, Latency);
            Status = STOR_STATUS_SUCCESS;
            break;
        }

        case ExtFunctionPoFxSetComponentResidency:
        {
            PSTOR_ADDRESS Address = va_arg(Args, PSTOR_ADDRESS);
            ULONG Component = va_arg(Args, ULONG);
            ULONGLONG Residency = va_arg(Args, ULONGLONG);
            PFDO_DEVICE_EXTENSION DeviceExtension;

            if (!HwDeviceExtension)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }
            if (Address != NULL)
            {
                Status = STOR_STATUS_NOT_IMPLEMENTED;
                break;
            }
            DeviceExtension = PortMiniportFdo(HwDeviceExtension);
            if (!DeviceExtension || DeviceExtension->PoFxHandle == NULL)
            {
                Status = STOR_STATUS_UNSUCCESSFUL;
                break;
            }
            PoFxSetComponentResidency(DeviceExtension->PoFxHandle, Component, Residency);
            Status = STOR_STATUS_SUCCESS;
            break;
        }

        case ExtFunctionPoFxSetPerfState:
        case ExtFunctionMiniportEtwEvent2:
        case ExtFunctionMiniportEtwEvent4:
        case ExtFunctionMiniportEtwEvent8:
        case ExtFunctionMiniportTelemetry:
        case ExtFunctionMiniportTelemetryEx:
        case ExtFunctionMiniportChannelEtwEvent2:
        case ExtFunctionMiniportChannelEtwEvent4:
        case ExtFunctionMiniportChannelEtwEvent8:
        {
            /* TODO: implement PoFx perf states and ETW/telemetry emission */
            Status = STOR_STATUS_SUCCESS;
            break;
        }

        case ExtFunctionInitializeRpmb:
        {
            PSTOR_ADDRESS StorAddress = va_arg(Args, PSTOR_ADDRESS);
            PVOID RpmbCapabilities = va_arg(Args, PVOID);

            UNREFERENCED_PARAMETER(StorAddress);
            if (!HwDeviceExtension || !RpmbCapabilities)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }
            /* TODO: implement RPMB IOCTLs */
            Status = STOR_STATUS_SUCCESS;
            break;
        }

        case ExtFunctionRegistryReadAdapterKey:
        {
            PUCHAR SubKeyName = va_arg(Args, PUCHAR);
            PUCHAR ValueName = va_arg(Args, PUCHAR);
            ULONG ValueType = va_arg(Args, ULONG);
            PVOID *ValueData = va_arg(Args, PVOID *);
            PULONG ValueDataLength = va_arg(Args, PULONG);
            PFDO_DEVICE_EXTENSION DeviceExtension;
            HANDLE DeviceKey = NULL;
            HANDLE TargetKey = NULL;
            UNICODE_STRING SubKeyU = { 0 };
            UNICODE_STRING ValueNameU = { 0 };
            PKEY_VALUE_PARTIAL_INFORMATION Information = NULL;
            OBJECT_ATTRIBUTES ObjectAttributes;
            ULONG Size = 0;
            NTSTATUS RegStatus;

            if (!HwDeviceExtension || !ValueName || !ValueData || !*ValueData || !ValueDataLength)
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }
            if (KeGetCurrentIrql() != PASSIVE_LEVEL)
            {
                Status = STOR_STATUS_INVALID_IRQL;
                break;
            }

            DeviceExtension = PortMiniportFdo(HwDeviceExtension);
            if (!DeviceExtension || !DeviceExtension->PhysicalDevice)
            {
                Status = STOR_STATUS_UNSUCCESSFUL;
                break;
            }

            RegStatus = PortRegistryValueName(ValueName, &ValueNameU);
            if (!NT_SUCCESS(RegStatus))
            {
                Status = STOR_STATUS_INVALID_PARAMETER;
                break;
            }

            RegStatus = IoOpenDeviceRegistryKey(DeviceExtension->PhysicalDevice,
                                                PLUGPLAY_REGKEY_DEVICE,
                                                KEY_READ,
                                                &DeviceKey);
            if (NT_SUCCESS(RegStatus))
            {
                if (SubKeyName != NULL && SubKeyName[0] != ANSI_NULL)
                {
                    RegStatus = PortRegistryValueName(SubKeyName, &SubKeyU);
                    if (NT_SUCCESS(RegStatus))
                    {
                        InitializeObjectAttributes(&ObjectAttributes,
                                                   &SubKeyU,
                                                   OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE,
                                                   DeviceKey,
                                                   NULL);
                        RegStatus = ZwOpenKey(&TargetKey, KEY_READ, &ObjectAttributes);
                    }
                }
                else
                {
                    TargetKey = DeviceKey;
                    DeviceKey = NULL;
                }
            }

            if (NT_SUCCESS(RegStatus))
            {
                RegStatus = ZwQueryValueKey(TargetKey,
                                            &ValueNameU,
                                            KeyValuePartialInformation,
                                            NULL,
                                            0,
                                            &Size);
                if (RegStatus == STATUS_BUFFER_TOO_SMALL || RegStatus == STATUS_BUFFER_OVERFLOW)
                {
                    Information = ExAllocatePoolWithTag(PagedPool, Size, TAG_REGISTRY_BUFFER);
                    if (Information != NULL)
                    {
                        RegStatus = ZwQueryValueKey(TargetKey,
                                                    &ValueNameU,
                                                    KeyValuePartialInformation,
                                                    Information,
                                                    Size,
                                                    &Size);
                    }
                    else
                    {
                        RegStatus = STATUS_INSUFFICIENT_RESOURCES;
                    }
                }
            }

            if (NT_SUCCESS(RegStatus) && Information != NULL)
            {
                if (ValueType != REG_NONE && Information->Type != ValueType)
                {
                    Status = STOR_STATUS_UNSUCCESSFUL;
                }
                else if (Information->DataLength > *ValueDataLength)
                {
                    *ValueDataLength = Information->DataLength;
                    Status = STOR_STATUS_BUFFER_TOO_SMALL;
                }
                else
                {
                    RtlCopyMemory(*ValueData, Information->Data, Information->DataLength);
                    *ValueDataLength = Information->DataLength;
                    Status = STOR_STATUS_SUCCESS;
                }
            }
            else if (RegStatus == STATUS_INSUFFICIENT_RESOURCES)
            {
                Status = STOR_STATUS_INSUFFICIENT_RESOURCES;
            }
            else
            {
                Status = STOR_STATUS_UNSUCCESSFUL;
            }

            if (Information != NULL)
                ExFreePoolWithTag(Information, TAG_REGISTRY_BUFFER);
            if (TargetKey != NULL)
                ZwClose(TargetKey);
            if (DeviceKey != NULL)
                ZwClose(DeviceKey);
            if (SubKeyU.Buffer != NULL)
                RtlFreeUnicodeString(&SubKeyU);
            if (ValueNameU.Buffer != NULL)
                RtlFreeUnicodeString(&ValueNameU);
            break;
        }

        default:
            DPRINT1("StorPortExtendedFunction(%d %p ...) not supported\n",
                    FunctionCode, HwDeviceExtension);
            Status = STOR_STATUS_NOT_IMPLEMENTED;
            break;
    }
    va_end(Args);

    return Status;
}


/*
 * @implemented
 */
STORPORT_API
VOID
NTAPI
StorPortFreeDeviceBase(
    _In_ PVOID HwDeviceExtension,
    _In_ PVOID MappedAddress)
{
    DPRINT1("StorPortFreeDeviceBase(%p %p)\n",
            HwDeviceExtension, MappedAddress);
}


/*
 * @implemented
 */
STORPORT_API
VOID
NTAPI
StorPortFreeRegistryBuffer(
    _In_ PVOID HwDeviceExtension,
    _In_ PUCHAR Buffer)
{
    PFDO_DEVICE_EXTENSION DeviceExtension = PortMiniportFdo(HwDeviceExtension);

    if ((DeviceExtension == NULL) || (Buffer == NULL))
        return;
    if (InterlockedCompareExchangePointer(&DeviceExtension->RegistryBuffer, NULL, Buffer) == Buffer)
        ExFreePoolWithTag(Buffer, TAG_REGISTRY_BUFFER);
}


/*
 * @implemented
 */
STORPORT_API
ULONG
NTAPI
StorPortGetBusData(
    _In_ PVOID DeviceExtension,
    _In_ ULONG BusDataType,
    _In_ ULONG SystemIoBusNumber,
    _In_ ULONG SlotNumber,
    _Out_ _When_(Length != 0, _Out_writes_bytes_(Length)) PVOID Buffer,
    _In_ ULONG Length)
{
    PMINIPORT_DEVICE_EXTENSION MiniportExtension;
    PBUS_INTERFACE_STANDARD Interface;
    ULONG ReturnLength;

    DPRINT("StorPortGetBusData(%p %lu %lu %lu %p %lu)\n",
            DeviceExtension, BusDataType, SystemIoBusNumber, SlotNumber, Buffer, Length);

    /* Get the miniport extension */
    MiniportExtension = CONTAINING_RECORD(DeviceExtension,
                                          MINIPORT_DEVICE_EXTENSION,
                                          HwDeviceExtension);
    DPRINT("DeviceExtension %p  MiniportExtension %p\n",
            DeviceExtension, MiniportExtension);

    Interface = &MiniportExtension->Miniport->DeviceExtension->BusInterface;

    if (!MiniportExtension->Miniport->DeviceExtension->BusInitialized || Interface->GetBusData == NULL)
        return 0;

    if (BusDataType == 4)
        BusDataType = 0;

    ReturnLength = Interface->GetBusData(Interface->Context,
                                         BusDataType,
                                         Buffer,
                                         0,
                                         Length);
    DPRINT("ReturnLength: %lu\n", ReturnLength);

    return ReturnLength;
}


/*
 * @implemented
 */
STORPORT_API
PVOID
NTAPI
StorPortGetDeviceBase(
    _In_ PVOID HwDeviceExtension,
    _In_ INTERFACE_TYPE BusType,
    _In_ ULONG SystemIoBusNumber,
    _In_ STOR_PHYSICAL_ADDRESS IoAddress,
    _In_ ULONG NumberOfBytes,
    _In_ BOOLEAN InIoSpace)
{
    PMINIPORT_DEVICE_EXTENSION MiniportExtension;
    PHYSICAL_ADDRESS TranslatedAddress;
    BOOLEAN TranslatedInIoSpace;
    PVOID MappedAddress;
    NTSTATUS Status;

    DPRINT("StorPortGetDeviceBase(%p %lu %lu 0x%I64x %lu %u)\n",
            HwDeviceExtension, BusType, SystemIoBusNumber, IoAddress.QuadPart, NumberOfBytes, InIoSpace);

    /* Get the miniport extension */
    MiniportExtension = CONTAINING_RECORD(HwDeviceExtension,
                                          MINIPORT_DEVICE_EXTENSION,
                                          HwDeviceExtension);
    DPRINT("HwDeviceExtension %p  MiniportExtension %p\n",
            HwDeviceExtension, MiniportExtension);

    if (!TranslateResourceListAddress(MiniportExtension->Miniport->DeviceExtension,
                                      BusType,
                                      SystemIoBusNumber,
                                      IoAddress,
                                      NumberOfBytes,
                                      InIoSpace,
                                      &TranslatedAddress,
                                      &TranslatedInIoSpace))
    {
        DPRINT1("Checkpoint!\n");
        return NULL;
    }

    DPRINT("Translated Address: 0x%I64x\n", TranslatedAddress.QuadPart);

    /* In I/O space */
    if (TranslatedInIoSpace)
    {
        DPRINT1("Translated Address: %p\n", (PVOID)(ULONG_PTR)TranslatedAddress.QuadPart);
        return (PVOID)(ULONG_PTR)TranslatedAddress.QuadPart;
    }

    /* In memory space */
    MappedAddress = MmMapIoSpace(TranslatedAddress,
                                 NumberOfBytes,
                                 FALSE);
    DPRINT("Mapped Address: %p\n", MappedAddress);

    Status = AllocateAddressMapping(&MiniportExtension->Miniport->DeviceExtension->MappedAddressList,
                                    IoAddress,
                                    MappedAddress,
                                    NumberOfBytes,
                                    SystemIoBusNumber);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("Checkpoint!\n");
        MappedAddress = NULL;
    }

    DPRINT("Mapped Address: %p\n", MappedAddress);
    return MappedAddress;
}


/*
 * @implemented
 */
STORPORT_API
PVOID
NTAPI
StorPortGetLogicalUnit(
    _In_ PVOID HwDeviceExtension,
    _In_ UCHAR PathId,
    _In_ UCHAR TargetId,
    _In_ UCHAR Lun)
{
    PMINIPORT_DEVICE_EXTENSION MiniportExtension;

    DPRINT("StorPortGetLogicalUnit(%p %u %u %u)\n", HwDeviceExtension, PathId, TargetId, Lun);

    if (HwDeviceExtension == NULL)
        return NULL;
    MiniportExtension = CONTAINING_RECORD(HwDeviceExtension, MINIPORT_DEVICE_EXTENSION, HwDeviceExtension);
    ASSERT(MiniportExtension->Miniport != NULL);
    ASSERT(MiniportExtension->Miniport->DeviceExtension != NULL);
    return PortFindLuExtension(MiniportExtension->Miniport->DeviceExtension, PathId, TargetId, Lun);
}


/*
 * @implemented
 */
STORPORT_API
STOR_PHYSICAL_ADDRESS
NTAPI
StorPortGetPhysicalAddress(
    _In_ PVOID HwDeviceExtension,
    _In_opt_ PSCSI_REQUEST_BLOCK Srb,
    _In_ PVOID VirtualAddress,
    _Out_ ULONG *Length)
{
    PMINIPORT_DEVICE_EXTENSION MiniportExtension;
    PFDO_DEVICE_EXTENSION DeviceExtension;
    STOR_PHYSICAL_ADDRESS PhysicalAddress;
    PVOID SenseBuffer;
    ULONG SenseLength;

    DPRINT("StorPortGetPhysicalAddress(%p %p %p %p)\n",
           HwDeviceExtension, Srb, VirtualAddress, Length);

    /* Get the miniport extension */
    MiniportExtension = CONTAINING_RECORD(HwDeviceExtension,
                                          MINIPORT_DEVICE_EXTENSION,
                                          HwDeviceExtension);
    DPRINT("HwDeviceExtension %p  MiniportExtension %p\n",
           HwDeviceExtension, MiniportExtension);

    DeviceExtension = MiniportExtension->Miniport->DeviceExtension;

    if (PortGetDmaAddress(DeviceExtension, VirtualAddress, &PhysicalAddress, Length))
        return PhysicalAddress;

    /* Request data is mapped for the lifetime of its SRB. */
    if (Srb)
    {
        PVOID DataBuffer = PortIsExtendedSrb(Srb) ?
            ((PSTORAGE_REQUEST_BLOCK)Srb)->DataBuffer : Srb->DataBuffer;
        PSTOR_SCATTER_GATHER_LIST Sgl = StorPortGetScatterGatherList(HwDeviceExtension, Srb);
        ULONG_PTR Offset = (ULONG_PTR)VirtualAddress - (ULONG_PTR)DataBuffer;
        ULONG Index;
        for (Index = 0; DataBuffer && (ULONG_PTR)VirtualAddress >= (ULONG_PTR)DataBuffer &&
             Sgl && Index < Sgl->NumberOfElements; Index++)
        {
            if (Offset < Sgl->List[Index].Length)
            {
                PhysicalAddress.QuadPart = Sgl->List[Index].PhysicalAddress.QuadPart + Offset;
                *Length = Sgl->List[Index].Length - Offset;
                return PhysicalAddress;
            }
            Offset -= Sgl->List[Index].Length;
        }

        if (PortGetSrbSenseBuffer(Srb, &SenseBuffer, &SenseLength) &&
            (ULONG_PTR)VirtualAddress >= (ULONG_PTR)SenseBuffer &&
            (ULONG_PTR)VirtualAddress - (ULONG_PTR)SenseBuffer < SenseLength)
        {
            PhysicalAddress = MmGetPhysicalAddress(VirtualAddress);
            *Length = min(SenseLength - (ULONG)((ULONG_PTR)VirtualAddress - (ULONG_PTR)SenseBuffer),
                          PAGE_SIZE - BYTE_OFFSET(VirtualAddress));
            return PhysicalAddress;
        }
    }

    /* An unmapped CPU pointer does not have a device DMA address. */
    PhysicalAddress.QuadPart = 0;
    *Length = 0;

    return PhysicalAddress;
}


/*
 * @unimplemented
 */
STORPORT_API
PSTOR_SCATTER_GATHER_LIST
NTAPI
StorPortGetScatterGatherList(
    _In_ PVOID DeviceExtension,
    _In_ PSCSI_REQUEST_BLOCK Srb)
{
    PSTOR_SRB_CONTEXT SrbContext;
    PIRP Irp;

    UNREFERENCED_PARAMETER(DeviceExtension);

    /* The list was built for this request in PortPdoScsi and lives in the
     * per-request context anchored on the IRP. */
    if (Srb == NULL)
        return NULL;

    Irp = PortGetOriginalRequestFromSrb(Srb);
    if (Irp == NULL)
        return NULL;

    SrbContext = PortGetSrbContext(Irp);
    if (SrbContext == NULL)
        return NULL;

    return SrbContext->Sgl;
}


/*
 * @implemented
 */
STORPORT_API
PSCSI_REQUEST_BLOCK
NTAPI
StorPortGetSrb(
    _In_ PVOID DeviceExtension,
    _In_ UCHAR PathId,
    _In_ UCHAR TargetId,
    _In_ UCHAR Lun,
    _In_ LONG QueueTag)
{
    DPRINT("StorPortGetSrb()\n");
    return NULL;
}


/*
 * @implemented
 */
STORPORT_API
PVOID
NTAPI
StorPortGetUncachedExtension(
    _In_ PVOID HwDeviceExtension,
    _In_ PPORT_CONFIGURATION_INFORMATION ConfigInfo,
    _In_ ULONG NumberOfBytes)
{
    PMINIPORT_DEVICE_EXTENSION MiniportExtension;
    PFDO_DEVICE_EXTENSION DeviceExtension;

    DPRINT("StorPortGetUncachedExtension(%p %p %lu)\n",
            HwDeviceExtension, ConfigInfo, NumberOfBytes);

    /* Get the miniport extension */
    MiniportExtension = CONTAINING_RECORD(HwDeviceExtension,
                                          MINIPORT_DEVICE_EXTENSION,
                                          HwDeviceExtension);
    DPRINT("HwDeviceExtension %p  MiniportExtension %p\n",
            HwDeviceExtension, MiniportExtension);

    DeviceExtension = MiniportExtension->Miniport->DeviceExtension;

    /* Return the uncached extension base address if we already have one */
    if (DeviceExtension->UncachedExtensionVirtualBase != NULL)
        return DeviceExtension->UncachedExtensionVirtualBase;

    if (!NT_SUCCESS(PortInitializeDma(DeviceExtension, ConfigInfo)))
        return NULL;

    DeviceExtension->UncachedExtensionVirtualBase = PortAllocateDmaBuffer(
        DeviceExtension, NumberOfBytes, FALSE, &DeviceExtension->UncachedExtensionPhysicalBase);
    if (DeviceExtension->UncachedExtensionVirtualBase == NULL)
        return NULL;

    DeviceExtension->UncachedExtensionSize = NumberOfBytes;

    return DeviceExtension->UncachedExtensionVirtualBase;
}


/*
 * @unimplemented
 */
STORPORT_API
PVOID
NTAPI
StorPortGetVirtualAddress(
    _In_ PVOID HwDeviceExtension,
    _In_ STOR_PHYSICAL_ADDRESS PhysicalAddress)
{
    DPRINT1("StorPortGetVirtualAddress(%p %I64x)\n",
            HwDeviceExtension, PhysicalAddress.QuadPart);
    UNIMPLEMENTED;
    return NULL;
}


static
ULONG
PortReadServiceBusType(
    _In_ PUNICODE_STRING RegistryPath)
{
    UNICODE_STRING ParametersName = RTL_CONSTANT_STRING(L"Parameters");
    UNICODE_STRING ValueName = RTL_CONSTANT_STRING(L"BusType");
    union
    {
        KEY_VALUE_PARTIAL_INFORMATION Information;
        UCHAR Raw[FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + sizeof(ULONG)];
    } Buffer;
    PKEY_VALUE_PARTIAL_INFORMATION Value = &Buffer.Information;
    OBJECT_ATTRIBUTES ObjectAttributes;
    HANDLE ServiceKey;
    HANDLE ParametersKey;
    ULONG BusType = BusTypeUnknown;
    ULONG Length;
    NTSTATUS Status;

    InitializeObjectAttributes(&ObjectAttributes, RegistryPath, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwOpenKey(&ServiceKey, KEY_READ, &ObjectAttributes);
    if (!NT_SUCCESS(Status))
        return BusTypeUnknown;

    InitializeObjectAttributes(&ObjectAttributes, &ParametersName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, ServiceKey, NULL);
    Status = ZwOpenKey(&ParametersKey, KEY_READ, &ObjectAttributes);
    ZwClose(ServiceKey);
    if (!NT_SUCCESS(Status))
        return BusTypeUnknown;

    Status = ZwQueryValueKey(ParametersKey, &ValueName, KeyValuePartialInformation, Value, sizeof(Buffer), &Length);
    ZwClose(ParametersKey);
    if (NT_SUCCESS(Status) && Value->Type == REG_DWORD && Value->DataLength == sizeof(ULONG))
        RtlCopyMemory(&BusType, Value->Data, sizeof(ULONG));

    return (BusType < BusTypeMax) ? BusType : BusTypeUnknown;
}


/*
 * @implemented
 */
STORPORT_API
ULONG
NTAPI
StorPortInitialize(
    _In_ PVOID Argument1,
    _In_ PVOID Argument2,
    _In_ struct _HW_INITIALIZATION_DATA *HwInitializationData,
    _In_opt_ PVOID HwContext)
{
    PDRIVER_OBJECT DriverObject = (PDRIVER_OBJECT)Argument1;
    PUNICODE_STRING RegistryPath = (PUNICODE_STRING)Argument2;
    PDRIVER_OBJECT_EXTENSION DriverObjectExtension;
    NTSTATUS Status = STATUS_SUCCESS;

    DPRINT("StorPortInitialize(%p %p %p %p)\n",
            Argument1, Argument2, HwInitializationData, HwContext);

    /* Check parameters before inspecting the caller-owned initialization data. */
    if ((DriverObject == NULL) ||
        (RegistryPath == NULL) ||
        (HwInitializationData == NULL))
    {
        DPRINT1("Invalid parameter!\n");
        return STATUS_INVALID_PARAMETER;
    }

    DPRINT("HwInitializationDataSize: %lu\n", HwInitializationData->HwInitializationDataSize);
    DPRINT("AdapterInterfaceType: %u\n", HwInitializationData->AdapterInterfaceType);
    DPRINT("HwInitialize: %p\n", HwInitializationData->HwInitialize);
    DPRINT("HwStartIo: %p\n", HwInitializationData->HwStartIo);
    DPRINT("HwInterrupt: %p\n", HwInitializationData->HwInterrupt);
    DPRINT("HwFindAdapter: %p\n", HwInitializationData->HwFindAdapter);
    DPRINT("HwResetBus: %p\n", HwInitializationData->HwResetBus);
    DPRINT("HwDmaStarted: %p\n", HwInitializationData->HwDmaStarted);
    DPRINT("HwAdapterState: %p\n", HwInitializationData->HwAdapterState);
    DPRINT("DeviceExtensionSize: %lu\n", HwInitializationData->DeviceExtensionSize);
    DPRINT("SpecificLuExtensionSize: %lu\n", HwInitializationData->SpecificLuExtensionSize);
    DPRINT("SrbExtensionSize: %lu\n", HwInitializationData->SrbExtensionSize);
    DPRINT("NumberOfAccessRanges: %lu\n", HwInitializationData->NumberOfAccessRanges);
    if (HwInitializationData->HwInitializationDataSize >= FIELD_OFFSET(HW_INITIALIZATION_DATA, Reserved1) + sizeof(ULONG))
    {
        DPRINT("FeatureSupport: 0x%08lx SrbTypeFlags: 0x%08lx AddressTypeFlags: 0x%08lx\n",
                HwInitializationData->FeatureSupport,
                HwInitializationData->SrbTypeFlags,
                HwInitializationData->AddressTypeFlags);
    }

    /* Check initialization data */
    if ((HwInitializationData->HwInitializationDataSize < HW_INIT_DATA_SIZE_PHYSICAL) ||
        (HwInitializationData->HwInitialize == NULL) ||
        (HwInitializationData->HwStartIo == NULL) ||
        (HwInitializationData->HwFindAdapter == NULL) ||
        (HwInitializationData->HwResetBus == NULL))
    {
        DPRINT1("Revision mismatch!\n");
        return STATUS_REVISION_MISMATCH;
    }

    DriverObjectExtension = IoGetDriverObjectExtension(DriverObject,
                                                       (PVOID)DriverEntry);
    if (DriverObjectExtension == NULL)
    {
        DPRINT("No driver object extension!\n");

        Status = IoAllocateDriverObjectExtension(DriverObject,
                                                 (PVOID)DriverEntry,
                                                 sizeof(DRIVER_OBJECT_EXTENSION),
                                                 (PVOID *)&DriverObjectExtension);
        if (!NT_SUCCESS(Status))
        {
            DPRINT1("IoAllocateDriverObjectExtension() failed (Status 0x%08lx)\n", Status);
            return Status;
        }

        DPRINT("Driver object extension created!\n");

        /* Initialize the driver object extension */
        RtlZeroMemory(DriverObjectExtension,
                      sizeof(DRIVER_OBJECT_EXTENSION));

        DriverObjectExtension->ExtensionType = DriverExtension;
        DriverObjectExtension->DriverObject = DriverObject;

        InitializeListHead(&DriverObjectExtension->AdapterListHead);
        KeInitializeSpinLock(&DriverObjectExtension->AdapterListLock);

        InitializeListHead(&DriverObjectExtension->InitDataListHead);
        DriverObjectExtension->BusType = PortReadServiceBusType(RegistryPath);

        /* Set handlers */
        DriverObject->DriverExtension->AddDevice = PortAddDevice;
//        DriverObject->DriverStartIo = PortStartIo;
        DriverObject->DriverUnload = PortUnload;
        DriverObject->MajorFunction[IRP_MJ_CREATE] = PortDispatchCreate;
        DriverObject->MajorFunction[IRP_MJ_CLOSE] = PortDispatchClose;
        DriverObject->MajorFunction[IRP_MJ_DEVICE_CONTROL] = PortDispatchDeviceControl;
        DriverObject->MajorFunction[IRP_MJ_SCSI] = PortDispatchScsi;
        DriverObject->MajorFunction[IRP_MJ_POWER] = PortDispatchPower;
        DriverObject->MajorFunction[IRP_MJ_SYSTEM_CONTROL] = PortDispatchSystemControl;
        DriverObject->MajorFunction[IRP_MJ_PNP] = PortDispatchPnp;
    }

    /* Add the initialzation data to the driver extension */
    Status = PortAddDriverInitData(DriverObjectExtension,
                                   HwInitializationData);

    DPRINT("StorPortInitialize() done (Status 0x%08lx)\n", Status);

    return Status;
}


/*
 * @unimplemented
 */
STORPORT_API
VOID
NTAPI
StorPortLogError(
    _In_ PVOID HwDeviceExtension,
    _In_opt_ PSCSI_REQUEST_BLOCK Srb,
    _In_ UCHAR PathId,
    _In_ UCHAR TargetId,
    _In_ UCHAR Lun,
    _In_ ULONG ErrorCode,
    _In_ ULONG UniqueId)
{
    DPRINT1("ScsiPortLogError() called\n");
    DPRINT1("PathId: 0x%02x  TargetId: 0x%02x  Lun: 0x%02x  ErrorCode: 0x%08lx  UniqueId: 0x%08lx\n",
            PathId, TargetId, Lun, ErrorCode, UniqueId);

    DPRINT1("ScsiPortLogError() done\n");
}


/*
 * @implemented
 */
STORPORT_API
VOID
NTAPI
StorPortMoveMemory(
    _Out_writes_bytes_(Length) PVOID Destination,
    _In_reads_bytes_(Length) PVOID Source,
    _In_ ULONG Length)
{
    RtlMoveMemory(Destination, Source, Length);
}


/*
 * @unimplemented
 */
STORPORT_API
VOID
StorPortNotification(
    _In_ SCSI_NOTIFICATION_TYPE NotificationType,
    _In_ PVOID HwDeviceExtension,
    ...)
{
    PMINIPORT_DEVICE_EXTENSION MiniportExtension = NULL;
    PFDO_DEVICE_EXTENSION DeviceExtension = NULL;
    PHW_PASSIVE_INITIALIZE_ROUTINE HwPassiveInitRoutine;
    PHW_TIMER HwTimerRoutine;
    PSTORPORT_EXTENDED_FUNCTIONS *ppExtendedFunctions;
    PBOOLEAN Result;
    PSTOR_DPC Dpc;
    PHW_DPC_ROUTINE HwDpcRoutine;
    va_list ap;

    STOR_SPINLOCK SpinLock;
    PVOID LockContext;
    PSTOR_LOCK_HANDLE LockHandle;
    PSCSI_REQUEST_BLOCK Srb;
    PVOID SystemArgument1;
    PVOID SystemArgument2;
    PLONG DpcResult;
    ULONG TimerValue;
    KIRQL OldIrql;

    DPRINT("StorPortNotification(%x %p)\n",
           NotificationType, HwDeviceExtension);

    /* Get the miniport extension */
    if (HwDeviceExtension != NULL)
    {
        MiniportExtension = CONTAINING_RECORD(HwDeviceExtension,
                                              MINIPORT_DEVICE_EXTENSION,
                                              HwDeviceExtension);
        DPRINT("HwDeviceExtension %p  MiniportExtension %p\n",
               HwDeviceExtension, MiniportExtension);

        DeviceExtension = MiniportExtension->Miniport->DeviceExtension;
    }

    va_start(ap, HwDeviceExtension);

    switch (NotificationType)
    {
        case RequestComplete:
        {
            PIRP Irp;

            DPRINT("RequestComplete\n");
            Srb = (PSCSI_REQUEST_BLOCK)va_arg(ap, PSCSI_REQUEST_BLOCK);
            if (Srb != NULL)
                DPRINT("StorPort: RequestComplete %p function 0x%02x status 0x%02x\n", Srb, Srb->Function, Srb->SrbStatus);
            Irp = Srb != NULL ? PortGetOriginalRequestFromSrb(Srb) : NULL;
            if ((Irp != NULL) && !PortClaimCompletion(DeviceExtension, Srb, Irp))
                Irp = NULL;
            if (Irp != NULL)
            {
                if ((DeviceExtension != NULL) && !DeviceExtension->DumpMode &&
                    ((KeGetCurrentIrql() > DISPATCH_LEVEL) || !PortStartIoSerialized(DeviceExtension) ||
                     (DeviceExtension->StartIoOwner == KeGetCurrentProcessorNumberEx(NULL))))
                {
                    Irp->Tail.Overlay.DriverContext[1] = Srb;
                    ExInterlockedInsertTailList(&DeviceExtension->CompletionListHead,
                                                &Irp->Tail.Overlay.ListEntry,
                                                &DeviceExtension->CompletionLock);
                    KeInsertQueueDpc(&DeviceExtension->CompletionDpc, NULL, NULL);
                }
                else
                {
                    PortCompleteRequest(DeviceExtension, Srb, Irp);
                }
            }
            break;
        }

        case IssueDpc:
            DPRINT("IssueDpc\n");
            Dpc = (PSTOR_DPC)va_arg(ap, PSTOR_DPC);
            SystemArgument1 = (PVOID)va_arg(ap, PVOID);
            SystemArgument2 = (PVOID)va_arg(ap, PVOID);
            DpcResult = (PLONG)va_arg(ap, PLONG);

            /* Without this the miniport's completion DPC never runs. */
            if (DpcResult != NULL)
                *DpcResult = FALSE;

            if (Dpc != NULL)
            {
                if ((DeviceExtension != NULL) && DeviceExtension->DumpMode)
                {
                    HwDpcRoutine = (PHW_DPC_ROUTINE)Dpc->Dpc.DeferredRoutine;
                    HwDpcRoutine(Dpc, HwDeviceExtension, SystemArgument1, SystemArgument2);
                    if (DpcResult != NULL)
                        *DpcResult = TRUE;
                }
                else
                {
                    BOOLEAN Queued = KeInsertQueueDpc((PRKDPC)&Dpc->Dpc, SystemArgument1, SystemArgument2);
                    if (DpcResult != NULL)
                        *DpcResult = (LONG)Queued;
                }
            }
            break;

        case RequestTimerCall:
        {
            BOOLEAN QueueRequestDpc;

            HwTimerRoutine = (PHW_TIMER)va_arg(ap, PHW_TIMER);
            TimerValue = (ULONG)va_arg(ap, ULONG);

            if (DeviceExtension == NULL)
                break;

            QueueRequestDpc = FALSE;
            OldIrql = PortAcquireTimerLock(DeviceExtension);
            DeviceExtension->MiniportTimerArmed = FALSE;
            DeviceExtension->MiniportTimerRequestedRoutine = HwTimerRoutine;
            DeviceExtension->MiniportTimerRequestedValue = TimerValue;
            DeviceExtension->MiniportTimerRequestPending = TRUE;
            if (!DeviceExtension->MiniportTimerRequestDpcActive)
            {
                DeviceExtension->MiniportTimerRequestDpcActive = TRUE;
                QueueRequestDpc = TRUE;
            }
            PortReleaseTimerLock(DeviceExtension, OldIrql);

            if (QueueRequestDpc)
            {
                KeInsertQueueDpc(&DeviceExtension->MiniportTimerRequestDpc,
                                 NULL,
                                 NULL);
            }
            break;
        }

        case GetExtendedFunctionTable:
            DPRINT1("GetExtendedFunctionTable\n");
            ppExtendedFunctions = (PSTORPORT_EXTENDED_FUNCTIONS*)va_arg(ap, PSTORPORT_EXTENDED_FUNCTIONS*);
            if (ppExtendedFunctions != NULL)
                *ppExtendedFunctions = NULL; /* FIXME */
            break;

        case EnablePassiveInitialization:
            DPRINT("EnablePassiveInitialization\n");
            HwPassiveInitRoutine = (PHW_PASSIVE_INITIALIZE_ROUTINE)va_arg(ap, PHW_PASSIVE_INITIALIZE_ROUTINE);
            DPRINT("HwPassiveInitRoutine %p\n", HwPassiveInitRoutine);
            Result = (PBOOLEAN)va_arg(ap, PBOOLEAN);

            *Result = FALSE;

            if ((DeviceExtension != NULL) &&
                (DeviceExtension->HwPassiveInitRoutine == NULL))
            {
                DeviceExtension->HwPassiveInitRoutine = HwPassiveInitRoutine;
                *Result = TRUE;
            }
            break;

        case InitializeDpc:
            DPRINT("InitializeDpc\n");
            Dpc = (PSTOR_DPC)va_arg(ap, PSTOR_DPC);
            DPRINT("Dpc %p\n", Dpc);
            HwDpcRoutine = (PHW_DPC_ROUTINE)va_arg(ap, PHW_DPC_ROUTINE);
            DPRINT("HwDpcRoutine %p\n", HwDpcRoutine);

            /* The miniport's DPC routine receives its own HwDeviceExtension as
             * the deferred context, not the port driver's FDO extension. */
            KeInitializeDpc((PRKDPC)&Dpc->Dpc,
                            (PKDEFERRED_ROUTINE)HwDpcRoutine,
                            HwDeviceExtension);
            KeInitializeSpinLock(&Dpc->Lock);
            break;

        case InitializeDpcWithContext:
        case InitializeThreadedDpc:
        {
            PVOID DpcContext;
            ULONG Importance;

            Dpc = (PSTOR_DPC)va_arg(ap, PSTOR_DPC);
            HwDpcRoutine = (PHW_DPC_ROUTINE)va_arg(ap, PHW_DPC_ROUTINE);
            DpcContext = va_arg(ap, PVOID);
            Importance = va_arg(ap, ULONG);

            if (NotificationType == InitializeThreadedDpc)
                KeInitializeThreadedDpc((PRKDPC)&Dpc->Dpc, (PKDEFERRED_ROUTINE)HwDpcRoutine, DpcContext);
            else
                KeInitializeDpc((PRKDPC)&Dpc->Dpc, (PKDEFERRED_ROUTINE)HwDpcRoutine, DpcContext);
            KeSetImportanceDpc((PRKDPC)&Dpc->Dpc, (KDPC_IMPORTANCE)Importance);
            break;
        }

        case AcquireSpinLock:
            DPRINT("AcquireSpinLock\n");
            SpinLock = (STOR_SPINLOCK)va_arg(ap, STOR_SPINLOCK);
            DPRINT("SpinLock %lu\n", SpinLock);
            LockContext = (PVOID)va_arg(ap, PVOID);
            DPRINT("LockContext %p\n", LockContext);
            LockHandle = (PSTOR_LOCK_HANDLE)va_arg(ap, PSTOR_LOCK_HANDLE);
            DPRINT("LockHandle %p\n", LockHandle);
            if (SpinLock == DpcLock || SpinLock == StartIoLock || SpinLock == InterruptLock)
                PortAcquireSpinLock(DeviceExtension,
                                    SpinLock,
                                    LockContext,
                                    LockHandle);
            else
                LockHandle->Lock = InvalidLock;
            break;

        case ReleaseSpinLock:
            DPRINT("ReleaseSpinLock\n");
            LockHandle = (PSTOR_LOCK_HANDLE)va_arg(ap, PSTOR_LOCK_HANDLE);
            DPRINT("LockHandle %p\n", LockHandle);
            PortReleaseSpinLock(DeviceExtension,
                                LockHandle);
            break;

        case BusChangeDetected:
            DPRINT("BusChangeDetected\n");
            if (DeviceExtension != NULL)
            {
                DeviceExtension->BusRescanPending = TRUE;
                KeInsertQueueDpc(&DeviceExtension->BusChangeDpc, NULL, NULL);
            }
            break;

        case MarkDeviceFailedEx:
        {
            PSTOR_ADDRESS StorAddress = (PSTOR_ADDRESS)va_arg(ap, PSTOR_ADDRESS);
            ULONG Flags = va_arg(ap, ULONG);
            ULONG FaultCode = va_arg(ap, ULONG);
            PWSTR FaultDescription = (PWSTR)va_arg(ap, PWSTR);
            ULONG AdditionalDataSize = va_arg(ap, ULONG);
            PUCHAR AdditionalData = (PUCHAR)va_arg(ap, PUCHAR);
            ULONG CriticalDataSize = va_arg(ap, ULONG);
            PUCHAR CriticalData = (PUCHAR)va_arg(ap, PUCHAR);
            PULONG Status = (PULONG)va_arg(ap, PULONG);

            UNREFERENCED_PARAMETER(StorAddress);
            UNREFERENCED_PARAMETER(AdditionalData);
            UNREFERENCED_PARAMETER(CriticalData);
            DPRINT1("StorPort: MarkDeviceFailedEx flags 0x%08lx fault 0x%04lx additional %lu critical %lu\n",
                    Flags, FaultCode, AdditionalDataSize, CriticalDataSize);
            if (FaultDescription)
                DPRINT1("StorPort: device failure: %S\n", FaultDescription);
            if (Status)
                *Status = STOR_STATUS_NOT_IMPLEMENTED;
            break;
        }

        default:
            DPRINT1("Unsupported Notification %lx\n", NotificationType);
            break;
    }

    va_end(ap);
}


static
BOOLEAN
PortSetPause(
    _In_ PVOID HwDeviceExtension,
    _In_ BOOLEAN Unit,
    _In_ UCHAR PathId,
    _In_ UCHAR TargetId,
    _In_ UCHAR Lun,
    _In_ ULONGLONG Until)
{
    PFDO_DEVICE_EXTENSION DeviceExtension = PortMiniportFdo(HwDeviceExtension);
    PPORT_LU_ENTRY LuEntry;

    if ((DeviceExtension == NULL) || DeviceExtension->DumpMode)
        return FALSE;
    if (Unit)
    {
        LuEntry = PortFindLuEntry(DeviceExtension, PathId, TargetId, Lun);
        if (LuEntry == NULL)
            return FALSE;
        InterlockedExchange64(&LuEntry->PausedUntil, (LONG64)Until);
    }
    else
    {
        InterlockedExchange64(&DeviceExtension->PausedUntil, (LONG64)Until);
    }
    KeInsertQueueDpc(&DeviceExtension->RequestRestartDpc, NULL, NULL);
    return TRUE;
}


/*
 * @implemented
 */
STORPORT_API
BOOLEAN
NTAPI
StorPortPause(
    _In_ PVOID HwDeviceExtension,
    _In_ ULONG TimeOut)
{
    return PortSetPause(HwDeviceExtension, FALSE, 0, 0, 0, KeQueryInterruptTime() + (ULONGLONG)TimeOut * 10000000ULL);
}


/*
 * @implemented
 */
STORPORT_API
BOOLEAN
NTAPI
StorPortPauseDevice(
    _In_ PVOID HwDeviceExtension,
    _In_ UCHAR PathId,
    _In_ UCHAR TargetId,
    _In_ UCHAR Lun,
    _In_ ULONG TimeOut)
{
    return PortSetPause(HwDeviceExtension, TRUE, PathId, TargetId, Lun,
                        KeQueryInterruptTime() + (ULONGLONG)TimeOut * 10000000ULL);
}


#if defined(_WIN64)
/*
 * @implemented
 */
/* KeQuerySystemTime is an inline function,
   so we cannot forward the export to ntoskrnl */
STORPORT_API
VOID
NTAPI
StorPortQuerySystemTime(
    _Out_ PLARGE_INTEGER CurrentTime)
{
    DPRINT1("StorPortQuerySystemTime(%p)\n", CurrentTime);

    KeQuerySystemTime(CurrentTime);
}
#endif /* defined(_WIN64) */


/*
 * @implemented
 */
STORPORT_API
BOOLEAN
NTAPI
StorPortReady(
    _In_ PVOID HwDeviceExtension)
{
    PFDO_DEVICE_EXTENSION DeviceExtension = PortMiniportFdo(HwDeviceExtension);

    if ((DeviceExtension == NULL) || DeviceExtension->DumpMode || (KeGetCurrentIrql() > DISPATCH_LEVEL))
    {
        /* TODO: defer ready notifications made above DISPATCH_LEVEL */
        return FALSE;
    }
    return PortFdoSetBusy(DeviceExtension, FALSE, 0, 0, 0, 0);
}


/*
 * @implemented
 */
STORPORT_API
BOOLEAN
NTAPI
StorPortRegistryRead(
    _In_ PVOID HwDeviceExtension,
    _In_ PUCHAR ValueName,
    _In_ ULONG Global,
    _In_ ULONG Type,
    _In_ PUCHAR Buffer,
    _In_ PULONG BufferLength)
{
    PFDO_DEVICE_EXTENSION DeviceExtension = PortMiniportFdo(HwDeviceExtension);
    PKEY_VALUE_PARTIAL_INFORMATION Information = NULL;
    UNICODE_STRING Name = { 0 };
    HANDLE Key = NULL;
    ULONG Capacity, Size, Required;
    BOOLEAN Result = FALSE;
    NTSTATUS Status;

    if (BufferLength == NULL)
        return FALSE;
    Capacity = *BufferLength;
    *BufferLength = 0;
    if ((DeviceExtension == NULL) || (ValueName == NULL) || (Buffer == NULL) ||
        (KeGetCurrentIrql() != PASSIVE_LEVEL) || !NT_SUCCESS(PortRegistryValueName(ValueName, &Name)))
    {
        return FALSE;
    }
    Status = PortOpenMiniportRegistryKey(DeviceExtension, Global != 0, FALSE, &Key);
    if (NT_SUCCESS(Status))
    {
        Status = ZwQueryValueKey(Key, &Name, KeyValuePartialInformation, NULL, 0, &Size);
        if ((Status == STATUS_BUFFER_TOO_SMALL) || (Status == STATUS_BUFFER_OVERFLOW))
        {
            Information = ExAllocatePoolWithTag(PagedPool, Size, TAG_REGISTRY_BUFFER);
            Status = (Information != NULL) ?
                ZwQueryValueKey(Key, &Name, KeyValuePartialInformation, Information, Size, &Size) :
                STATUS_INSUFFICIENT_RESOURCES;
        }
    }
    if (NT_SUCCESS(Status) && (Information != NULL) && (Information->Type == Type))
    {
        if (PortRegistryStringType(Type))
        {
            UNICODE_STRING Data;
            ANSI_STRING Ansi;

            Required = 0;
            Status = STATUS_BUFFER_OVERFLOW;
            if (Information->DataLength <= UNICODE_STRING_MAX_BYTES)
            {
                Data.Buffer = (PWCH)Information->Data;
                Data.Length = Data.MaximumLength = (USHORT)(Information->DataLength & ~1UL);
                Status = RtlUnicodeStringToAnsiString(&Ansi, &Data, TRUE);
            }
            if (NT_SUCCESS(Status))
            {
                Required = Ansi.Length;
                if (Required <= Capacity)
                    RtlCopyMemory(Buffer, Ansi.Buffer, Required);
                RtlFreeAnsiString(&Ansi);
            }
        }
        else
        {
            Required = Information->DataLength;
            if (Required <= Capacity)
                RtlCopyMemory(Buffer, Information->Data, Required);
        }
        if (NT_SUCCESS(Status))
        {
            *BufferLength = Required;
            Result = (Required <= Capacity);
        }
    }
    if (Information != NULL)
        ExFreePoolWithTag(Information, TAG_REGISTRY_BUFFER);
    if (Key != NULL)
        ZwClose(Key);
    RtlFreeUnicodeString(&Name);
    return Result;
}


/*
 * @implemented
 */
STORPORT_API
BOOLEAN
NTAPI
StorPortRegistryWrite(
    _In_ PVOID HwDeviceExtension,
    _In_ PUCHAR ValueName,
    _In_ ULONG Global,
    _In_ ULONG Type,
    _In_ PUCHAR Buffer,
    _In_ ULONG BufferLength)
{
    PFDO_DEVICE_EXTENSION DeviceExtension = PortMiniportFdo(HwDeviceExtension);
    UNICODE_STRING Name = { 0 };
    UNICODE_STRING Unicode = { 0 };
    PWCH Data = NULL;
    HANDLE Key = NULL;
    ULONG Size = BufferLength;
    NTSTATUS Status;

    if ((DeviceExtension == NULL) || (ValueName == NULL) || ((Buffer == NULL) && (BufferLength != 0)) ||
        (KeGetCurrentIrql() != PASSIVE_LEVEL) || !NT_SUCCESS(PortRegistryValueName(ValueName, &Name)))
    {
        return FALSE;
    }
    Status = STATUS_SUCCESS;
    if (PortRegistryStringType(Type) && (BufferLength != 0))
    {
        ANSI_STRING Ansi;

        Status = STATUS_BUFFER_OVERFLOW;
        if (BufferLength <= MAXUSHORT)
        {
            Ansi.Buffer = (PCHAR)Buffer;
            Ansi.Length = Ansi.MaximumLength = (USHORT)BufferLength;
            Status = RtlAnsiStringToUnicodeString(&Unicode, &Ansi, TRUE);
        }
        if (NT_SUCCESS(Status))
        {
            Data = Unicode.Buffer;
            Size = Unicode.Length;
        }
    }
    if (NT_SUCCESS(Status))
        Status = PortOpenMiniportRegistryKey(DeviceExtension, Global != 0, TRUE, &Key);
    if (NT_SUCCESS(Status))
        Status = ZwSetValueKey(Key, &Name, 0, Type, (Data != NULL) ? (PVOID)Data : (PVOID)Buffer, Size);
    if (Key != NULL)
        ZwClose(Key);
    RtlFreeUnicodeString(&Unicode);
    RtlFreeUnicodeString(&Name);
    return NT_SUCCESS(Status);
}


/*
 * @implemented
 */
STORPORT_API
BOOLEAN
NTAPI
StorPortResume(
    _In_ PVOID HwDeviceExtension)
{
    return PortSetPause(HwDeviceExtension, FALSE, 0, 0, 0, 0);
}


/*
 * @implemented
 */
STORPORT_API
BOOLEAN
NTAPI
StorPortResumeDevice(
    _In_ PVOID HwDeviceExtension,
    _In_ UCHAR PathId,
    _In_ UCHAR TargetId,
    _In_ UCHAR Lun)
{
    return PortSetPause(HwDeviceExtension, TRUE, PathId, TargetId, Lun, 0);
}


/*
 * @implemented
 */
STORPORT_API
ULONG
NTAPI
StorPortSetBusDataByOffset(
    _In_ PVOID DeviceExtension,
    _In_ ULONG BusDataType,
    _In_ ULONG SystemIoBusNumber,
    _In_ ULONG SlotNumber,
    _In_reads_bytes_(Length) PVOID Buffer,
    _In_ ULONG Offset,
    _In_ ULONG Length)
{
    PMINIPORT_DEVICE_EXTENSION MiniportExtension;
    PBUS_INTERFACE_STANDARD Interface;
    ULONG ReturnLength;

    DPRINT("StorPortSetBusData(%p %lu %lu %lu %p %lu %lu)\n",
            DeviceExtension, BusDataType, SystemIoBusNumber, SlotNumber, Buffer, Offset, Length);

    MiniportExtension = CONTAINING_RECORD(DeviceExtension,
                                          MINIPORT_DEVICE_EXTENSION,
                                          HwDeviceExtension);
    DPRINT("DeviceExtension %p  MiniportExtension %p\n",
            DeviceExtension, MiniportExtension);

    Interface = &MiniportExtension->Miniport->DeviceExtension->BusInterface;

    if (!MiniportExtension->Miniport->DeviceExtension->BusInitialized || Interface->SetBusData == NULL)
        return 0;

    /* Miniports pass PCIConfiguration; the bus interface speaks WHICHSPACE. */
    if (BusDataType == PCIConfiguration)
        BusDataType = PCI_WHICHSPACE_CONFIG;

    ReturnLength = Interface->SetBusData(Interface->Context,
                                         BusDataType,
                                         Buffer,
                                         Offset,
                                         Length);
    DPRINT("ReturnLength: %lu\n", ReturnLength);

    return ReturnLength;
}


/*
 * @unimplemented
 */
STORPORT_API
BOOLEAN
NTAPI
StorPortSetDeviceQueueDepth(
    _In_ PVOID HwDeviceExtension,
    _In_ UCHAR PathId,
    _In_ UCHAR TargetId,
    _In_ UCHAR Lun,
    _In_ ULONG Depth)
{
    BOOLEAN Found;
    PLIST_ENTRY Entry;
    KLOCK_QUEUE_HANDLE LockHandle;
    PPDO_DEVICE_EXTENSION PdoExtension;
    PFDO_DEVICE_EXTENSION FdoExtension;
    PMINIPORT_DEVICE_EXTENSION MiniportExtension;

    if ((HwDeviceExtension == NULL) || (Depth == 0))
    {
        return FALSE;
    }

    MiniportExtension = CONTAINING_RECORD(HwDeviceExtension,
                                          MINIPORT_DEVICE_EXTENSION,
                                          HwDeviceExtension);
    FdoExtension = MiniportExtension->Miniport->DeviceExtension;
    Found = FALSE;

    KeAcquireInStackQueuedSpinLock(&FdoExtension->PdoListLock, &LockHandle);

    for (Entry = FdoExtension->PdoListHead.Flink;
         Entry != &FdoExtension->PdoListHead;
         Entry = Entry->Flink)
    {
        PdoExtension = CONTAINING_RECORD(Entry,
                                         PDO_DEVICE_EXTENSION,
                                         PdoListEntry);

        if ((PdoExtension->Bus == PathId) &&
            (PdoExtension->Target == TargetId) &&
            (PdoExtension->Lun == Lun))
        {
            PdoExtension->QueueDepth = Depth;
            Found = TRUE;
            break;
        }
    }

    KeReleaseInStackQueuedSpinLock(&LockHandle);

    DPRINT("StorPortSetDeviceQueueDepth(%u:%u:%u) depth %lu: %s\n",
           PathId,
           TargetId,
           Lun,
           Depth,
           Found ? "set" : "device not found");

    return Found;
}


/*
 * @implemented
 */
STORPORT_API
VOID
NTAPI
StorPortStallExecution(
    _In_ ULONG Delay)
{
    KeStallExecutionProcessor(Delay);
}


/*
 * @unimplemented
 */
STORPORT_API
BOOLEAN
NTAPI
StorPortSynchronizeAccess(
    _In_ PVOID HwDeviceExtension,
    _In_ PSTOR_SYNCHRONIZED_ACCESS SynchronizedAccessRoutine,
    _In_opt_ PVOID Context)
{
    PMINIPORT_DEVICE_EXTENSION MiniportExtension;
    PFDO_DEVICE_EXTENSION DeviceExtension;
    STOR_LOCK_HANDLE LockHandle;
    BOOLEAN Result;

    MiniportExtension = CONTAINING_RECORD(HwDeviceExtension, MINIPORT_DEVICE_EXTENSION, HwDeviceExtension);
    DeviceExtension = MiniportExtension->Miniport->DeviceExtension;

    PortAcquireSpinLock(DeviceExtension, InterruptLock, NULL, &LockHandle);
    Result = SynchronizedAccessRoutine(HwDeviceExtension, Context);
    PortReleaseSpinLock(DeviceExtension, &LockHandle);
    return Result;
}


/*
 * @implemented
 */
STORPORT_API
BOOLEAN
NTAPI
StorPortValidateRange(
    _In_ PVOID HwDeviceExtension,
    _In_ INTERFACE_TYPE BusType,
    _In_ ULONG SystemIoBusNumber,
    _In_ STOR_PHYSICAL_ADDRESS IoAddress,
    _In_ ULONG NumberOfBytes,
    _In_ BOOLEAN InIoSpace)
{
    DPRINT1("StorPortValidateRange()\n");
    return TRUE;
}

/* EOF */
