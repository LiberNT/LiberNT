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

/* A folder that is closed ends its watch in another way than the caller's cancel. The IRP can be looked at only by
 * whoever is about to complete it */
static NTSTATUS
MrxsmbNotifyStatus(PRX_CONTEXT RxContext, NTSTATUS Status)
{
    if (Status != STATUS_CANCELLED || !BooleanFlagOn(RxContext->Flags, RX_CONTEXT_FLAG_CANCELLED) ||
        RxContext->CurrentIrp->Cancel)
        return Status;
    return STATUS_NOTIFY_CLEANUP;
}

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
    RxContext->IoStatusBlock.Status = MrxsmbNotifyStatus(RxContext, Status);
    RxContext->IoStatusBlock.Information = DataLength;
    RxLowIoCompletion(RxContext);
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
    MrxsmbCancelWithCaller(&Request, RxContext);
    if (BooleanFlagOn(RxContext->Flags, RX_CONTEXT_FLAG_ASYNC_OPERATION))
    {
        KeInitializeEvent(&Started, NotificationEvent, FALSE);
        Request.Started = &Started;
        status = Smb2ChannelSend(&DevExt->Channel, &Request, MrxsmbNotifyComplete, RxContext);
        if (status != STATUS_SUCCESS)
            return MrxsmbNotifyStatus(RxContext, status);
        KeWaitForSingleObject(&Started, Executive, KernelMode, FALSE, NULL);
        return STATUS_PENDING;
    }
    status = Smb2ChannelUpcall(&DevExt->Channel, &Request, Buffer, Length, &Returned);
    if (status == STATUS_SUCCESS)
        RxContext->IoStatusBlock.Information = Returned;
    return MrxsmbNotifyStatus(RxContext, status);
}
