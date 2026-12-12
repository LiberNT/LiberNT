/*
 * PROJECT:     LiberNT SMB client redirector
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     MRxLowIOSubmit[NOTIFY_CHANGE_DIRECTORY]: one CHANGE_NOTIFY on the
 *              directory's handle, the server's list in the caller's buffer
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * The buffer RDBSS locked and mapped for the request (rdbss.c:7659, a system address) is the
 * completion's output: the FILE_NOTIFY_INFORMATION list the server reports, which
 * RxLowIoNotifyChangeDirectoryCompletion (rdbss.c:7306) hands to the IRP. The completion
 * filter is the caller's (FILE_NOTIFY_CHANGE_*: the SMB2 values, [MS-SMB2] 2.2.35), WatchTree
 * is SL_WATCH_TREE. A notify waits for the budget of the channel; STATUS_NOTIFY_ENUM_DIR is
 * the server's word for a buffer too small, as it is the IRP's.
 *
 * An overlapped caller (RX_CONTEXT_FLAG_ASYNC_OPERATION) gets STATUS_PENDING at once: the
 * upcall waits in a worker thread, which answers the request through RxLowIoCompletion (the
 * contract RxLowIoCompletion's comment spells out: the tail runs the completion routine and
 * completes the IRP, dropping the submitter's reference; the dispatcher's was dropped on
 * STATUS_PENDING, rdbss.c RxCommonDirectoryControl). A synchronous caller is answered inline,
 * as every other upcall is. The context's cancel routine completes the entry in flight with
 * STATUS_CANCELLED, so CancelIo and the handle's cleanup end the wait in both cases.
 */
#define MINIRDR__NAME "Value is ignored, only fact of definition"
#include <rx.h>
#include <windef.h>
#include <winerror.h>
#include <debug.h>

#define MRXSMB_KERNEL
#include "mrxsmb.h"
#include "mrxsmb_write.h"

typedef struct _MRXSMB_NOTIFY_WORK {
    WORK_QUEUE_ITEM WorkItem;
    PRX_CONTEXT RxContext;
} MRXSMB_NOTIFY_WORK, *PMRXSMB_NOTIFY_WORK;

/* the upcall itself, in the caller's thread: the list lands in the locked buffer and the
 * count in the context's IoStatusBlock for the completion routine */
static NTSTATUS
MrxsmbNotifyUpcall(PRX_CONTEXT RxContext)
{
    PLOWIO_CONTEXT LowIo = &RxContext->LowIoContext;
    PMRX_SRV_OPEN SrvOpen = RxContext->pRelevantSrvOpen;
    MrxsmbGetDeviceExtension(RxContext, DevExt);
    SMB2_UPCALL_REQUEST Request;
    SMB2_NOTIFY_PARAMS Notify;
    PUCHAR Buffer;
    ULONG Length, Returned;
    NTSTATUS status;

    Length = LowIo->ParamsFor.NotifyChangeDirectory.NotificationBufferLength;
    Buffer = LowIo->ParamsFor.NotifyChangeDirectory.pNotificationBuffer;
    if (Buffer == NULL || Length == 0)
        return STATUS_INVALID_PARAMETER;
    if (Length > SMB2_RDR_MAX_DATA)
        Length = SMB2_RDR_MAX_DATA;

    RtlZeroMemory(&Notify, sizeof(Notify));
    Notify.CompletionFilter = LowIo->ParamsFor.NotifyChangeDirectory.CompletionFilter;
    Notify.WatchTree = LowIo->ParamsFor.NotifyChangeDirectory.WatchTree ? 1 : 0;
    if (SrvOpen == NULL || !MrxsmbUpcallForOpen(&Request, SrvOpen, SMB2_OP_NOTIFY, &Notify, sizeof(Notify)))
        return STATUS_CONNECTION_DISCONNECTED;
    Request.Data = NULL;
    Request.DataLength = 0;
    Request.DataCapacity = Length;
    Request.Owner = RxContext;
    status = Smb2ChannelUpcall(&DevExt->Channel, &Request, Buffer, Length, &Returned);
    DPRINT1("mrxsmb: notify handle %I64u: status %08lX, returned %lu of %lu\n",
            Request.Handle, (ULONG)status, Returned, Length);
    if (status == STATUS_SUCCESS)
        RxContext->IoStatusBlock.Information = Returned;
    return status;
}

/* the worker's half: the upcall, then the answer to the I/O manager */
static VOID NTAPI
MrxsmbNotifyWorker(PVOID Context)
{
    PMRXSMB_NOTIFY_WORK Work = Context;
    PRX_CONTEXT RxContext = Work->RxContext;
    NTSTATUS status;

    ExFreePool(Work);
    /* the cancel may have come before the upcall was raised: nothing is in flight to complete */
    if (BooleanFlagOn(RxContext->Flags, RX_CONTEXT_FLAG_CANCELLED))
        status = STATUS_CANCELLED;
    else
        status = MrxsmbNotifyUpcall(RxContext);
    RxContext->IoStatusBlock.Status = status;
    DPRINT1("mrxsmb: notify worker %p: status %08lX, information %lu\n", RxContext, (ULONG)status,
            (ULONG)RxContext->IoStatusBlock.Information);
    RxLowIoCompletion(RxContext);
}

/* the context's cancel routine (RDBSS calls it from RxpCancelRoutine): the entry in flight
 * completes with STATUS_CANCELLED, which ends the wait of the inline or the worker's upcall;
 * RDBSS drops the cancel's reference itself, the IRP is completed by the request's own path */
static NTSTATUS NTAPI
MrxsmbNotifyCancelRoutine(PRX_CONTEXT RxContext)
{
    MrxsmbGetDeviceExtension(RxContext, DevExt);
    ULONG Count = Smb2ChannelCancelOwner(&DevExt->Channel, RxContext);

    DPRINT1("mrxsmb: notify cancel %p: %lu in flight\n", RxContext, Count);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
MrxsmbNotifyChangeDirectory(PRX_CONTEXT RxContext)
{
    PMRXSMB_NOTIFY_WORK Work;

    RxContext->MRxCancelRoutine = MrxsmbNotifyCancelRoutine;
    if (!BooleanFlagOn(RxContext->Flags, RX_CONTEXT_FLAG_ASYNC_OPERATION))
        return MrxsmbNotifyUpcall(RxContext);

    Work = RxAllocatePoolWithTag(NonPagedPool, sizeof(*Work), SMB2_POOL_TAG);
    if (Work == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Work->RxContext = RxContext;
    ExInitializeWorkItem(&Work->WorkItem, MrxsmbNotifyWorker, Work);
    ExQueueWorkItem(&Work->WorkItem, DelayedWorkQueue);
    return STATUS_PENDING;
}
