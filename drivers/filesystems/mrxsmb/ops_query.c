/*
 * PROJECT:     LiberNT SMB client redirector
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     MRxQueryVolumeInfo: the server's answer for the volume a share is on
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#define MINIRDR__NAME "Value is ignored, only fact of definition"
#include <rx.h>
#include <windef.h>
#include <winerror.h>
#include <debug.h>

#define MRXSMB_KERNEL
#include "mrxsmb.h"
#include "mrxsmb_write.h"

/* the largest class is a volume label or a file system's name behind a short header */
#define MRXSMB_VOLUME_BYTES 1024
#define MRXSMB_VOLUME_TAG   'vbmS'

NTSTATUS NTAPI
MrxsmbQueryVolumeInfo(PRX_CONTEXT RxContext)
{
    PMRX_SRV_OPEN SrvOpen = RxContext->pRelevantSrvOpen;
    MrxsmbGetDeviceExtension(RxContext, DevExt);
    SMB2_UPCALL_REQUEST Request;
    SMB2_QUERY_INFO_PARAMS Query;
    ULONG Returned = 0, Copied;
    PVOID Answer;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    ASSERT(RxContext->Info.Length >= 0);
    RtlZeroMemory(&Query, sizeof(Query));
    Query.FileInformationClass = (ULONG)RxContext->Info.FsInformationClass;
    Query.InfoType = SMB2_INFO_FILESYSTEM;
    if (RxContext->Info.FsInformationClass == FileFsDeviceInformation)
    {
        PFILE_FS_DEVICE_INFORMATION Device = RxContext->Info.Buffer;

        if (RxContext->Info.Length < (LONG)sizeof(*Device))
            return STATUS_BUFFER_OVERFLOW;
        Device->DeviceType = MrxsmbIsPipe(RxContext) ? FILE_DEVICE_NAMED_PIPE : FILE_DEVICE_DISK;
        Device->Characteristics = FILE_REMOTE_DEVICE;
        RxContext->Info.Length -= sizeof(*Device);
        return STATUS_SUCCESS;
    }
    if (SrvOpen == NULL || !MrxsmbUpcallForOpen(&Request, SrvOpen, SMB2_OP_QUERY_INFO, &Query, sizeof(Query)))
        return STATUS_CONNECTION_DISCONNECTED;
    Answer = ExAllocatePoolWithTag(PagedPool, MRXSMB_VOLUME_BYTES, MRXSMB_VOLUME_TAG);
    if (Answer == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Request.DataCapacity = MRXSMB_VOLUME_BYTES;
    MrxsmbCancelWithCaller(&Request, RxContext);
    Status = Smb2ChannelUpcall(&DevExt->Channel, &Request, Answer, MRXSMB_VOLUME_BYTES, &Returned);
    if (Status == STATUS_SUCCESS)
    {
        ASSERT(Returned <= MRXSMB_VOLUME_BYTES);
        Copied = min(Returned, (ULONG)RxContext->Info.Length);
        RtlCopyMemory(RxContext->Info.Buffer, Answer, Copied);
        RxContext->Info.Length -= Copied;
        if (Copied < Returned)
            Status = STATUS_BUFFER_OVERFLOW;
    }
    ExFreePoolWithTag(Answer, MRXSMB_VOLUME_TAG);
    return Status;
}
