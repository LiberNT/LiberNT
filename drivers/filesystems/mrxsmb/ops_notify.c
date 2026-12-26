/*
 * PROJECT:     LiberNT SMB client redirector
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     MRxLowIOSubmit[NOTIFY_CHANGE_DIRECTORY]: one CHANGE_NOTIFY that the server answers when the folder changes
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * The answer is the server's FILE_NOTIFY_INFORMATION list, or STATUS_NOTIFY_ENUM_DIR when the list does not fit. An
 * overlapped request holds no thread while it waits, and its caller's cancel reaches the server. The caller gets its
 * thread back when the server has been asked, so that the watch sees whatever the caller does next.
 */
#define MINIRDR__NAME "Value is ignored, only fact of definition"
#include <rx.h>
#include <windef.h>
#include <debug.h>

#define MRXSMB_KERNEL
#include "mrxsmb.h"
#include "mrxsmb_write.h"

static VOID
MrxsmbNotifyComplete(PVOID Context, NTSTATUS Status, ULONG Information, const VOID *Data, ULONG DataLength)
{
    PRX_CONTEXT RxContext = Context;
    PLOWIO_CONTEXT LowIo = &RxContext->LowIoContext;

    UNREFERENCED_PARAMETER(Information);
    DataLength = min(DataLength, LowIo->ParamsFor.NotifyChangeDirectory.NotificationBufferLength);
    if (Status != STATUS_SUCCESS)
        DataLength = 0;
    RtlCopyMemory(LowIo->ParamsFor.NotifyChangeDirectory.pNotificationBuffer, Data, DataLength);
    RxContext->IoStatusBlock.Status = Status;
    RxContext->IoStatusBlock.Information = DataLength;
    RxLowIoCompletion(RxContext);
}

/* the caller cancelled the request, or closes the folder; RDBSS marks the context first */
static NTSTATUS
MrxsmbNotifyCancelStatus(PRX_CONTEXT RxContext)
{
    return RxContext->CurrentIrp->Cancel ? STATUS_CANCELLED : STATUS_NOTIFY_CLEANUP;
}

static NTSTATUS NTAPI
MrxsmbNotifyCancelRoutine(PRX_CONTEXT RxContext)
{
    MrxsmbGetDeviceExtension(RxContext, DevExt);

    ASSERT(BooleanFlagOn(RxContext->Flags, RX_CONTEXT_FLAG_CANCELLED));
    Smb2ChannelCancelOwner(&DevExt->Channel, RxContext, MrxsmbNotifyCancelStatus(RxContext));
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
MrxsmbNotifyChangeDirectory(PRX_CONTEXT RxContext)
{
    PLOWIO_CONTEXT LowIo = &RxContext->LowIoContext;
    PMRX_SRV_OPEN SrvOpen = RxContext->pRelevantSrvOpen;
    MrxsmbGetDeviceExtension(RxContext, DevExt);
    PVOID Buffer = LowIo->ParamsFor.NotifyChangeDirectory.pNotificationBuffer;
    ULONG Length = LowIo->ParamsFor.NotifyChangeDirectory.NotificationBufferLength, Returned;
    SMB2_UPCALL_REQUEST Request;
    SMB2_NOTIFY_PARAMS Notify;
    KEVENT Started;
    NTSTATUS status;

    if (Buffer == NULL || Length == 0)
        return STATUS_INVALID_PARAMETER;
    RtlZeroMemory(&Notify, sizeof(Notify));
    Notify.CompletionFilter = LowIo->ParamsFor.NotifyChangeDirectory.CompletionFilter;
    Notify.WatchTree = LowIo->ParamsFor.NotifyChangeDirectory.WatchTree ? 1 : 0;
    if (SrvOpen == NULL || !MrxsmbUpcallForOpen(&Request, SrvOpen, SMB2_OP_NOTIFY, &Notify, sizeof(Notify)))
        return STATUS_CONNECTION_DISCONNECTED;
    Request.DataCapacity = min(Length, SMB2_RDR_MAX_DATA);
    Request.TimeoutMs = SMB2_RDR_NO_TIMEOUT;
    Request.Owner = RxContext;
    Request.OwnerFlags = &RxContext->Flags;
    Request.OwnerCancelled = RX_CONTEXT_FLAG_CANCELLED;
    RxContext->MRxCancelRoutine = MrxsmbNotifyCancelRoutine;
    KeMemoryBarrier();
    if (BooleanFlagOn(RxContext->Flags, RX_CONTEXT_FLAG_ASYNC_OPERATION))
    {
        KeInitializeEvent(&Started, NotificationEvent, FALSE);
        Request.Started = &Started;
        status = Smb2ChannelSend(&DevExt->Channel, &Request, MrxsmbNotifyComplete, RxContext);
        if (status == STATUS_CANCELLED)
            return MrxsmbNotifyCancelStatus(RxContext);
        if (status != STATUS_SUCCESS)
            return status;
        KeWaitForSingleObject(&Started, Executive, KernelMode, FALSE, NULL);
        return STATUS_PENDING;
    }
    status = Smb2ChannelUpcall(&DevExt->Channel, &Request, Buffer, Length, &Returned);
    if (status == STATUS_SUCCESS)
        RxContext->IoStatusBlock.Information = Returned;
    return status;
}
