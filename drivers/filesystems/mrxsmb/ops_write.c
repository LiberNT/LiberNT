/*
 * PROJECT:     LiberNT SMB client redirector
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     MRxLowIOSubmit[LOWIO_OP_WRITE]: WRITE upcalls of at most the record's data
 *              section, the mirror image of MrxsmbRead (ops.c)
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * The buffer of a lowio write is locked and mapped by RDBSS (RxLockUserBuffer, rdbss.c:4141
 * and before): one upcall per chunk of SMB2_RDR_MAX_DATA, the chunk in the record's data
 * section, the completion's data a ULONG with the bytes the server took (design section 20).
 * A short chunk ends the write; what went before a failure is a short write, as a lost
 * connection leaves it. RxLowIoSubmit hands the result to RxLowIoWriteShellCompletion
 * (rdbss.c:7498), which moves IoStatusBlock.Information to the IRP. Modelled on
 * nfs41_Write (nfs41_driver.c:6048 is the read it mirrors).
 */
#define MINIRDR__NAME "Value is ignored, only fact of definition"
#include <rx.h>
#include <windef.h>
#include <winerror.h>
#include <debug.h>

#define MRXSMB_KERNEL
#include "mrxsmb.h"
#include "mrxsmb_write.h"

/* rxce.c: the system address of the user buffer of the current IRP (its MDL mapped) */
PVOID RxNewMapUserBuffer(PRX_CONTEXT RxContext);

NTSTATUS NTAPI
MrxsmbWrite(PRX_CONTEXT RxContext)
{
    PLOWIO_CONTEXT LowIo = &RxContext->LowIoContext;
    PMRX_SRV_OPEN SrvOpen = RxContext->pRelevantSrvOpen;
    PFILE_OBJECT FileObject = RxContext->CurrentIrpSp->FileObject;
    MrxsmbGetDeviceExtension(RxContext, DevExt);
    SMB2_UPCALL_REQUEST Request;
    SMB2_WRITE_PARAMS Write;
    PUCHAR Buffer;
    ULONGLONG Offset;
    ULONG Remaining, Total = 0, Length, Count, Returned, MaxData;
    NTSTATUS status;

    Remaining = LowIo->ParamsFor.ReadWrite.ByteCount;
    Offset = LowIo->ParamsFor.ReadWrite.ByteOffset;
    RtlZeroMemory(&Write, sizeof(Write));
    if (Remaining == 0)
        return STATUS_SUCCESS;
    if (MrxsmbIsPipe(RxContext))
        return MrxsmbPipeIo(RxContext);
    Buffer = RxNewMapUserBuffer(RxContext);
    if (Buffer == NULL)
        return STATUS_INVALID_PARAMETER;
    if (SrvOpen == NULL ||
        !MrxsmbUpcallForOpen(&Request, SrvOpen, SMB2_OP_WRITE, &Write, sizeof(Write)))
        return STATUS_CONNECTION_DISCONNECTED;
    Request.PagingIo = BooleanFlagOn(LowIo->ParamsFor.ReadWrite.Flags, LOWIO_READWRITEFLAG_PAGING_IO);
    if (FileObject != NULL && BooleanFlagOn(FileObject->Flags, FO_WRITE_THROUGH))
        Write.Flags = SMB2_WRITE_FLAG_WRITE_THROUGH;
    /* the record carries the open's server and share names ahead of the data (ops.c,
     * MrxsmbBeginOpenUpcall), and the engine fetches records in one buffer of
     * SMB2_RDR_MAX_RECORD (service.c): a chunk is what the data section has left */
    MaxData = SMB2_RDR_MAX_DATA;
    if (Request.Server != NULL)
        MaxData -= Request.Server->Length;
    if (Request.Share != NULL)
        MaxData -= Request.Share->Length;
    if (MaxData == 0 || MaxData > SMB2_RDR_MAX_DATA)
        return STATUS_INVALID_PARAMETER;

    /* one upcall per chunk of the data section (MaxData); a short chunk ends the write */
    while (Remaining > 0)
    {
        Length = Remaining > MaxData ? MaxData : Remaining;
        Write.ByteOffset.QuadPart = Offset;
        Write.Length = Length;
        Write.Key = LowIo->ParamsFor.ReadWrite.Key;
        Request.Data = Buffer + Total;
        Request.DataLength = Length;
        Request.DataCapacity = max(Length, sizeof(Count));
        Count = 0;
        Returned = 0;
        status = Smb2ChannelUpcall(&DevExt->Channel, &Request, &Count, sizeof(Count), &Returned);
        if (status != STATUS_SUCCESS)
        {
            /* what arrived before the failure is a short write, as a lost connection leaves it */
            if (Total != 0)
                status = STATUS_SUCCESS;
            break;
        }
        if (Returned != sizeof(Count))
        {
            if (Total == 0)
                status = STATUS_INVALID_NETWORK_RESPONSE;
            break;
        }
        if (Count > Length)
            Count = Length;
        Total += Count;
        Offset += Count;
        Remaining -= Count;
        if (Count < Length)
            break; /* the server took less than the chunk: done */
    }

    RxContext->IoStatusBlock.Information = Total;
    return status;
}

/*
 * MRxExtendForNonCache: a write past the allocation size (every first write into a new file)
 * makes RxCommonWrite ask the mini-redirector for the allocation before the low I/O write
 * (rdbss.c:4549); with the entry NULL the guarded call answers STATUS_NOT_IMPLEMENTED and the
 * write fails before it reaches the server. There is no cache map to extend in an uncached
 * redirector: the server extends the file when it takes the write, so the new size is the
 * allocation RDBSS keeps in the FCB. The return is the NTSTATUS as the call-down's ULONG.
 */
ULONG NTAPI
MrxsmbExtendForNonCache(PRX_CONTEXT RxContext, PLARGE_INTEGER NewFileSize, PLARGE_INTEGER NewAllocationSize)
{
    UNREFERENCED_PARAMETER(RxContext);
    NewAllocationSize->QuadPart = NewFileSize->QuadPart;
    return STATUS_SUCCESS;
}
