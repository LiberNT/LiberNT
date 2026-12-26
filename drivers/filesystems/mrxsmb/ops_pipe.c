/*
 * PROJECT:     LiberNT SMB client redirector
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Named pipes of the server: reads, writes and control requests that wait for as long as the pipe makes them
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * No request holds a thread or a lock of the file while it waits. The reads of an open go to the server one after the other,
 * and so do its writes; a read never holds up a write.
 */
#define MINIRDR__NAME "Value is ignored, only fact of definition"
#define MRXSMB_KERNEL
#include <rx.h>
#include <windef.h>
#include "mrxsmb_write.h"

PVOID RxNewMapUserBuffer(PRX_CONTEXT RxContext);

typedef struct _MRXSMB_PIPE_REQUEST {
    LIST_ENTRY Link;
    PRX_CONTEXT RxContext;
    PLIST_ENTRY Queue;      /* the requests that go in order with this one, or NULL */
    BOOLEAN Started;        /* the server may have it: only the channel can call it off */
    PUCHAR Buffer;
    ULONG Length;
    ULONG Done;
    ULONG Sent;             /* bytes of the write that is on its way */
    PVOID Input;            /* of a control request */
    ULONG InputLength;
} MRXSMB_PIPE_REQUEST, *PMRXSMB_PIPE_REQUEST;

/* guards the queues, Started, and MRxContext[0] of a pipe's requests */
static FAST_MUTEX MrxsmbPipeLock;

VOID
MrxsmbPipeStart(VOID)
{
    ExInitializeFastMutex(&MrxsmbPipeLock);
}

BOOLEAN
MrxsmbIsPipe(PRX_CONTEXT RxContext)
{
    return RxContext->pFcb != NULL && RxContext->pFcb->pNetRoot->Type == NET_ROOT_PIPE;
}

static VOID MrxsmbPipeComplete(PVOID Context, NTSTATUS Status, ULONG Information, const VOID *Data, ULONG DataLength);

static NTSTATUS
MrxsmbPipeSend(PMRXSMB_PIPE_REQUEST Pipe)
{
    PRX_CONTEXT RxContext = Pipe->RxContext;
    PMRX_SRV_OPEN SrvOpen = RxContext->pRelevantSrvOpen;
    MrxsmbGetDeviceExtension(RxContext, DevExt);
    USHORT Operation = RxContext->LowIoContext.Operation;
    SMB2_UPCALL_REQUEST Request;
    SMB2_READ_PARAMS Read;
    SMB2_WRITE_PARAMS Write;
    SMB2_FSCTL_PARAMS Control;
    BOOLEAN Open;

    ASSERT(Pipe->Started);
    ASSERT(Pipe->Done <= Pipe->Length);
    if (Operation == LOWIO_OP_READ)
    {
        RtlZeroMemory(&Read, sizeof(Read));
        Read.Length = min(Pipe->Length, SMB2_RDR_MAX_DATA);
        Open = MrxsmbUpcallForOpen(&Request, SrvOpen, SMB2_OP_READ, &Read, sizeof(Read));
        Request.DataCapacity = Read.Length;
    }
    else if (Operation == LOWIO_OP_WRITE)
    {
        RtlZeroMemory(&Write, sizeof(Write));
        Open = MrxsmbUpcallForOpen(&Request, SrvOpen, SMB2_OP_WRITE, &Write, sizeof(Write));
        if (Open)
        {
            /* the names are in the record as well, which is no longer than SMB2_RDR_MAX_RECORD */
            Pipe->Sent = SMB2_RDR_MAX_DATA - Request.Server->Length - (Request.Share != NULL ? Request.Share->Length : 0);
            Pipe->Sent = min(Pipe->Sent, Pipe->Length - Pipe->Done);
            Write.Length = Pipe->Sent;
            Request.Data = Pipe->Buffer + Pipe->Done;
            Request.DataLength = Pipe->Sent;
            Request.DataCapacity = max(Pipe->Sent, sizeof(ULONG));
        }
    }
    else
    {
        ASSERT(Operation == LOWIO_OP_FSCTL);
        RtlZeroMemory(&Control, sizeof(Control));
        Control.ControlCode = RxContext->LowIoContext.ParamsFor.FsCtl.FsControlCode;
        Control.OutputLength = Pipe->Length;
        Open = MrxsmbUpcallForOpen(&Request, SrvOpen, SMB2_OP_FSCTL, &Control, sizeof(Control));
        Request.Data = Pipe->Input;
        Request.DataLength = Pipe->InputLength;
        Request.DataCapacity = max(Pipe->InputLength, Pipe->Length);
    }
    if (!Open)
        return STATUS_PIPE_DISCONNECTED;
    Request.TimeoutMs = SMB2_RDR_NO_TIMEOUT;
    Request.Owner = RxContext;
    Request.OwnerFlags = &RxContext->Flags;
    Request.OwnerCancelled = RX_CONTEXT_FLAG_CANCELLED;
    return Smb2ChannelSend(&DevExt->Channel, &Request, MrxsmbPipeComplete, Pipe);
}

/* the caller holds the lock */
static VOID
MrxsmbPipeForget(PMRXSMB_PIPE_REQUEST Pipe)
{
    ASSERT(Pipe->RxContext->MRxContext[0] == Pipe);
    Pipe->RxContext->MRxContext[0] = NULL;
    if (Pipe->Queue != NULL)
        RemoveEntryList(&Pipe->Link);
}

static VOID
MrxsmbPipeAnswer(PMRXSMB_PIPE_REQUEST Pipe, NTSTATUS Status)
{
    PRX_CONTEXT RxContext = Pipe->RxContext;

    ASSERT(Status != STATUS_PENDING);
    ASSERT(Pipe->Done <= Pipe->Length);
    RxContext->IoStatusBlock.Status = Status;
    RxContext->IoStatusBlock.Information = NT_ERROR(Status) ? 0 : Pipe->Done;
    if (Pipe->Input != NULL)
        RxFreePool(Pipe->Input);
    RxFreePool(Pipe);
    RxLowIoCompletion(RxContext);
}

/* ends a request that was started, and starts the one that waited for it */
static VOID
MrxsmbPipeFinish(PMRXSMB_PIPE_REQUEST Pipe, NTSTATUS Status)
{
    PMRXSMB_PIPE_REQUEST Next;

    do
    {
        Next = NULL;
        ExAcquireFastMutex(&MrxsmbPipeLock);
        ASSERT(Pipe->Started);
        ASSERT(Pipe->Queue == NULL || Pipe->Queue->Flink == &Pipe->Link);
        MrxsmbPipeForget(Pipe);
        if (Pipe->Queue != NULL && !IsListEmpty(Pipe->Queue))
        {
            Next = CONTAINING_RECORD(Pipe->Queue->Flink, MRXSMB_PIPE_REQUEST, Link);
            ASSERT(!Next->Started);
            Next->Started = TRUE;
        }
        ExReleaseFastMutex(&MrxsmbPipeLock);
        MrxsmbPipeAnswer(Pipe, Status);

        Pipe = Next;
        if (Pipe != NULL)
            Status = MrxsmbPipeSend(Pipe);
    } while (Pipe != NULL && Status != STATUS_SUCCESS);
}

static VOID
MrxsmbPipeComplete(PVOID Context, NTSTATUS Status, ULONG Information, const VOID *Data, ULONG DataLength)
{
    PMRXSMB_PIPE_REQUEST Pipe = Context;
    PRX_CONTEXT RxContext = Pipe->RxContext;
    USHORT Operation = RxContext->LowIoContext.Operation;
    ULONG Count;

    UNREFERENCED_PARAMETER(Information);
    if (Operation == LOWIO_OP_WRITE)
    {
        if (Status == STATUS_SUCCESS && DataLength != sizeof(Count))
            Status = STATUS_INVALID_NETWORK_RESPONSE;
        if (Status == STATUS_SUCCESS)
        {
            RtlCopyMemory(&Count, Data, sizeof(Count));
            Pipe->Done += min(Count, Pipe->Sent);
            if (Count >= Pipe->Sent && Pipe->Done < Pipe->Length)
            {
                Status = MrxsmbPipeSend(Pipe);
                if (Status == STATUS_SUCCESS)
                    return;
            }
        }
        if (Pipe->Done != 0)
            Status = STATUS_SUCCESS;
    }
    else if (!NT_ERROR(Status))
    {
        Pipe->Done = min(DataLength, Pipe->Length);
        if (Pipe->Done != 0)
            RtlCopyMemory(Pipe->Buffer, Data, Pipe->Done);
        /* the server tells where a message ends; a reader of bytes does not want to know */
        if (Operation == LOWIO_OP_READ && Status == STATUS_BUFFER_OVERFLOW &&
            RxContext->pFobx->PipeHandleInformation->ReadMode == FILE_PIPE_BYTE_STREAM_MODE)
            Status = STATUS_SUCCESS;
    }
    MrxsmbPipeFinish(Pipe, Status);
}

/* the caller cancelled the request, or closes the pipe; RDBSS marks the context first */
static NTSTATUS NTAPI
MrxsmbPipeCancel(PRX_CONTEXT RxContext)
{
    MrxsmbGetDeviceExtension(RxContext, DevExt);
    PMRXSMB_PIPE_REQUEST Pipe;
    BOOLEAN Waits;

    ASSERT(BooleanFlagOn(RxContext->Flags, RX_CONTEXT_FLAG_CANCELLED));
    ExAcquireFastMutex(&MrxsmbPipeLock);
    Pipe = RxContext->MRxContext[0];
    Waits = Pipe != NULL && !Pipe->Started;
    if (Waits)
        MrxsmbPipeForget(Pipe);
    ExReleaseFastMutex(&MrxsmbPipeLock);
    if (Waits)
        MrxsmbPipeAnswer(Pipe, STATUS_CANCELLED);
    else
        Smb2ChannelCancelOwner(&DevExt->Channel, RxContext, STATUS_CANCELLED);
    return STATUS_SUCCESS;
}

/* the answer comes on a thread of the engine, which cannot see the caller's own buffers */
static NTSTATUS
MrxsmbPipeControlBuffers(PRX_CONTEXT RxContext, PMRXSMB_PIPE_REQUEST Pipe)
{
    PLOWIO_CONTEXT LowIo = &RxContext->LowIoContext;
    PIRP Irp = RxContext->CurrentIrp;
    BOOLEAN Neither = METHOD_FROM_CTL_CODE(LowIo->ParamsFor.FsCtl.FsControlCode) == METHOD_NEITHER;
    NTSTATUS Status = STATUS_SUCCESS;

    if (LowIo->ParamsFor.FsCtl.InputBufferLength > SMB2_RDR_MAX_DATA)
        return STATUS_INVALID_PARAMETER;
    Pipe->Length = min(LowIo->ParamsFor.FsCtl.OutputBufferLength, SMB2_RDR_MAX_DATA);
    Pipe->Buffer = LowIo->ParamsFor.FsCtl.pOutputBuffer;
    Pipe->InputLength = LowIo->ParamsFor.FsCtl.InputBufferLength;
    if (Pipe->InputLength != 0)
    {
        Pipe->Input = RxAllocatePoolWithTag(PagedPool, Pipe->InputLength, SMB2_POOL_TAG);
        if (Pipe->Input == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
        Status = MrxsmbCaptureInput(RxContext, LowIo->ParamsFor.FsCtl.pInputBuffer, Pipe->InputLength, Pipe->Input,
                                    Neither);
    }
    if (!NT_SUCCESS(Status) || !Neither || Pipe->Length == 0)
        return Status;

    ASSERT(Irp->MdlAddress == NULL);
    _SEH2_TRY
    {
        RxLockUserBuffer(RxContext, Irp, IoWriteAccess, Pipe->Length);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        return Status;
    Pipe->Buffer = MmGetSystemAddressForMdlSafe(Irp->MdlAddress, NormalPagePriority);
    return Pipe->Buffer != NULL ? STATUS_SUCCESS : STATUS_INSUFFICIENT_RESOURCES;
}

NTSTATUS
MrxsmbPipeIo(PRX_CONTEXT RxContext)
{
    PLOWIO_CONTEXT LowIo = &RxContext->LowIoContext;
    PMRXSMB_PIPE_REQUEST Pipe;
    NTSTATUS Status = STATUS_SUCCESS;
    BOOLEAN Start = FALSE;
    PSMB2_SRV_OPEN Open;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    ASSERT(MrxsmbIsPipe(RxContext));
    ASSERT(BooleanFlagOn(RxContext->Flags, RX_CONTEXT_FLAG_ASYNC_OPERATION));
    if (RxContext->pRelevantSrvOpen == NULL)
        return STATUS_PIPE_DISCONNECTED;
    Open = (PSMB2_SRV_OPEN)RxContext->pRelevantSrvOpen->Context;
    Pipe = RxAllocatePoolWithTag(NonPagedPool, sizeof(*Pipe), SMB2_POOL_TAG);
    if (Pipe == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Pipe, sizeof(*Pipe));
    Pipe->RxContext = RxContext;
    if (LowIo->Operation == LOWIO_OP_FSCTL)
    {
        Status = MrxsmbPipeControlBuffers(RxContext, Pipe);
    }
    else
    {
        Pipe->Queue = LowIo->Operation == LOWIO_OP_READ ? &Open->PipeReads : &Open->PipeWrites;
        Pipe->Length = LowIo->ParamsFor.ReadWrite.ByteCount;
        Pipe->Buffer = RxNewMapUserBuffer(RxContext);
        if (Pipe->Buffer == NULL)
            Status = STATUS_INSUFFICIENT_RESOURCES;
    }

    if (NT_SUCCESS(Status))
    {
        ExAcquireFastMutex(&MrxsmbPipeLock);
        RxContext->MRxCancelRoutine = MrxsmbPipeCancel;
        /* pairs with RDBSS, which sets the flag before it looks at the routine */
        KeMemoryBarrier();
        if (BooleanFlagOn(RxContext->Flags, RX_CONTEXT_FLAG_CANCELLED))
        {
            Status = STATUS_CANCELLED;
        }
        else
        {
            Start = Pipe->Queue == NULL || IsListEmpty(Pipe->Queue);
            Pipe->Started = Start;
            if (Pipe->Queue != NULL)
                InsertTailList(Pipe->Queue, &Pipe->Link);
            ASSERT(RxContext->MRxContext[0] == NULL);
            RxContext->MRxContext[0] = Pipe;
        }
        ExReleaseFastMutex(&MrxsmbPipeLock);
    }
    if (!NT_SUCCESS(Status))
    {
        if (Pipe->Input != NULL)
            RxFreePool(Pipe->Input);
        RxFreePool(Pipe);
        return Status;
    }

    /* a request that is not started belongs to the one before it from here on */
    if (Start)
    {
        Status = MrxsmbPipeSend(Pipe);
        if (Status != STATUS_SUCCESS)
            MrxsmbPipeFinish(Pipe, Status);
    }
    return STATUS_PENDING;
}
