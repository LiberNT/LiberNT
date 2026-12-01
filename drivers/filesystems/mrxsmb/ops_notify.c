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
 */
#define MINIRDR__NAME "Value is ignored, only fact of definition"
#include <rx.h>
#include <windef.h>
#include <winerror.h>
#include <debug.h>

#define MRXSMB_KERNEL
#include "mrxsmb.h"
#include "mrxsmb_write.h"

NTSTATUS NTAPI
MrxsmbNotifyChangeDirectory(PRX_CONTEXT RxContext)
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
    status = Smb2ChannelUpcall(&DevExt->Channel, &Request, Buffer, Length, &Returned);
    if (status == STATUS_SUCCESS)
        RxContext->IoStatusBlock.Information = Returned;
    return status;
}
