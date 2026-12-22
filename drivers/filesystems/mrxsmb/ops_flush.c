/*
 * PROJECT:     LiberNT SMB client redirector
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     MRxFlush: one FLUSH on the handle of a file that was written
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * Every file is uncached here (ops.c), so there is nothing of ours to flush: FLUSH asks the
 * server to write back what it buffered for the handle, which is what FlushFileBuffers means
 * for a remote file ([MS-SMB2] 3.3.5.15). An open without write access is refused as the file
 * systems do; an open that never wrote asks nothing of the server: RDBSS sets FO_FILE_MODIFIED
 * after every successful write (rdbss.c:7558). RDBSS calls this from RxCommonFlushBuffers
 * (rdbss.c:2924).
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
MrxsmbFlush(PRX_CONTEXT RxContext)
{
    PMRX_SRV_OPEN SrvOpen = RxContext->pRelevantSrvOpen;
    PFILE_OBJECT FileObject = RxContext->CurrentIrpSp->FileObject;
    MrxsmbGetDeviceExtension(RxContext, DevExt);
    SMB2_UPCALL_REQUEST Request;
    ULONG Returned;

    if (FileObject != NULL && !FileObject->WriteAccess)
        return STATUS_ACCESS_DENIED;
    if (FileObject != NULL && !BooleanFlagOn(FileObject->Flags, FO_FILE_MODIFIED))
        return STATUS_SUCCESS;
    if (SrvOpen == NULL || !MrxsmbUpcallForOpen(&Request, SrvOpen, SMB2_OP_FLUSH, NULL, 0))
        return STATUS_CONNECTION_DISCONNECTED;
    Request.Data = NULL;
    Request.DataLength = 0;
    Request.DataCapacity = 0;
    return Smb2ChannelUpcall(&DevExt->Channel, &Request, NULL, 0, &Returned);
}
