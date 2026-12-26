/*
 * PROJECT:     LiberNT SMB client redirector
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     File system control requests, which the server answers, and the links it stops at
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define MRXSMB_KERNEL
#include <rx.h>
#include <windef.h>
#include "mrxsmb_write.h"

/* MS-SMB2 2.2.31 */
#define FSCTL_SRV_REQUEST_RESUME_KEY 0x00140078

NTSTATUS
MrxsmbCaptureInput(PRX_CONTEXT RxContext, PVOID Input, ULONG Length, PVOID Copy, BOOLEAN Probe)
{
    NTSTATUS Status = STATUS_SUCCESS;

    _SEH2_TRY
    {
        if (Probe && RxContext->CurrentIrp->RequestorMode != KernelMode)
            ProbeForRead(Input, Length, sizeof(UCHAR));
        RtlCopyMemory(Copy, Input, Length);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

static NTSTATUS
MrxsmbReturnOutput(PRX_CONTEXT RxContext, PVOID Output, ULONG Length, const VOID *Copy)
{
    NTSTATUS Status = STATUS_SUCCESS;

    _SEH2_TRY
    {
        if (RxContext->CurrentIrp->RequestorMode != KernelMode)
            ProbeForWrite(Output, Length, sizeof(UCHAR));
        RtlCopyMemory(Output, Copy, Length);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

/* The server copies what it has, which is not what a program changed in a view of the file */
static NTSTATUS
MrxsmbWriteViews(PRX_CONTEXT RxContext)
{
    PFCB Fcb = (PFCB)RxContext->pFcb;
    NTSTATUS Status;

    if (NodeType(Fcb) != RDBSS_NTC_STORAGE_TYPE_FILE)
        return STATUS_SUCCESS;
    Status = RxAcquireExclusiveFcb(NULL, Fcb);
    ASSERT(Status == STATUS_SUCCESS);
    Status = RxFlushFcbInSystemCache(Fcb, TRUE);
    RxReleaseFcb(NULL, Fcb);
    return Status;
}

NTSTATUS NTAPI
MrxsmbFsCtl(PRX_CONTEXT RxContext)
{
    ULONG ControlCode = RxContext->LowIoContext.ParamsFor.FsCtl.FsControlCode;
    ULONG InputLength = RxContext->LowIoContext.ParamsFor.FsCtl.InputBufferLength;
    ULONG OutputLength = RxContext->LowIoContext.ParamsFor.FsCtl.OutputBufferLength;
    PVOID Input = RxContext->LowIoContext.ParamsFor.FsCtl.pInputBuffer;
    PVOID Output = RxContext->LowIoContext.ParamsFor.FsCtl.pOutputBuffer;
    PMRX_SRV_OPEN SrvOpen = RxContext->pRelevantSrvOpen;
    MrxsmbGetDeviceExtension(RxContext, DevExt);
    SMB2_UPCALL_REQUEST Request;
    SMB2_FSCTL_PARAMS Params;
    PVOID Bounce = NULL;
    NTSTATUS Status, Copied;
    ULONG Returned = 0;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    ASSERT(InputLength == 0 || Input != NULL);
    ASSERT(OutputLength == 0 || Output != NULL);
    if (MrxsmbIsPipe(RxContext))
        return MrxsmbPipeIo(RxContext);
    if (InputLength > SMB2_RDR_MAX_DATA)
        return STATUS_INVALID_PARAMETER;
    if (ControlCode == FSCTL_SRV_REQUEST_RESUME_KEY)
    {
        Status = MrxsmbWriteViews(RxContext);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    OutputLength = min(OutputLength, SMB2_RDR_MAX_DATA);
    RtlZeroMemory(&Params, sizeof(Params));
    Params.ControlCode = ControlCode;
    Params.OutputLength = OutputLength;
    if (SrvOpen == NULL || !MrxsmbUpcallForOpen(&Request, SrvOpen, SMB2_OP_FSCTL, &Params, sizeof(Params)))
        return STATUS_CONNECTION_DISCONNECTED;

    /* the buffers of METHOD_NEITHER are the caller's own */
    if (METHOD_FROM_CTL_CODE(ControlCode) == METHOD_NEITHER && (InputLength != 0 || OutputLength != 0))
    {
        Bounce = RxAllocatePoolWithTag(PagedPool, max(InputLength, OutputLength), SMB2_POOL_TAG);
        if (Bounce == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
        Status = InputLength != 0 ? MrxsmbCaptureInput(RxContext, Input, InputLength, Bounce, TRUE) : STATUS_SUCCESS;
        if (!NT_SUCCESS(Status))
        {
            RxFreePool(Bounce);
            return Status;
        }
    }
    Request.Data = Bounce != NULL ? Bounce : Input;
    Request.DataLength = InputLength;
    Request.DataCapacity = max(InputLength, OutputLength);
    Status = Smb2ChannelUpcall(&DevExt->Channel, &Request, Bounce != NULL ? Bounce : Output, OutputLength, &Returned);
    ASSERT(Returned <= OutputLength);
    if (Bounce != NULL)
    {
        if (!NT_ERROR(Status) && Returned != 0)
        {
            Copied = MrxsmbReturnOutput(RxContext, Output, Returned, Bounce);
            if (!NT_SUCCESS(Copied))
            {
                Status = Copied;
                Returned = 0;
            }
        }
        RxFreePool(Bounce);
    }
    RxContext->IoStatusBlock.Information = Returned;
    return Status;
}

/* the I/O manager starts over with the name that the link stands for; the data goes along with the IRP and is its to free */
NTSTATUS
MrxsmbFollowLink(PRX_CONTEXT RxContext, const VOID *Data, ULONG Length)
{
    PIRP Irp = RxContext->CurrentIrp;
    PREPARSE_DATA_BUFFER Reparse;

    ASSERT(Irp->Tail.Overlay.AuxiliaryBuffer == NULL);
    if (Length < REPARSE_DATA_BUFFER_HEADER_SIZE)
        return STATUS_INVALID_NETWORK_RESPONSE;
    Reparse = ExAllocatePoolWithTag(PagedPool, Length, SMB2_POOL_TAG);
    if (Reparse == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlCopyMemory(Reparse, Data, Length);
    if (Reparse->ReparseTag != IO_REPARSE_TAG_SYMLINK ||
        REPARSE_DATA_BUFFER_HEADER_SIZE + Reparse->ReparseDataLength != Length)
    {
        ExFreePoolWithTag(Reparse, SMB2_POOL_TAG);
        return STATUS_INVALID_NETWORK_RESPONSE;
    }
    /* RDBSS took the last backslash off the name: it is a part of the path that the server did not see */
    if (BooleanFlagOn(RxContext->Create.Flags, RX_CONTEXT_CREATE_FLAG_STRIPPED_TRAILING_BACKSLASH))
        Reparse->Reserved += sizeof(WCHAR);
    Irp->Tail.Overlay.AuxiliaryBuffer = (PCHAR)Reparse;
    RxContext->Create.ReturnedCreateInformation = IO_REPARSE_TAG_SYMLINK;
    return STATUS_REPARSE;
}
