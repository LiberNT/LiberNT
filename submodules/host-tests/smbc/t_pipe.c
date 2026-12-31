/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Requests for a named pipe of a server: their order, their cancels and their ends
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma GCC diagnostic ignored "-Wincompatible-pointer-types"
#include "drivers/filesystems/mrxsmb/channel.c"
#include "drivers/filesystems/mrxsmb/ops_fsctl.c"
#include "drivers/filesystems/mrxsmb/ops_pipe.c"
#include <hostrt.h>

#define TRANSCEIVE 0x0011C017
#define LONG_WRITE (2 * SMB2_RDR_MAX_DATA + 100)

typedef struct
{
    RX_CONTEXT Context;
    IRP Irp;
    PUCHAR Buffer;
    ULONG Ended;            /* 1 for the first that ended, and so on; 0 while it waits */
} REQUEST;

static struct
{
    RDBSS_DEVICE_OBJECT Rdbss;
    SMB2_DEVICE_EXTENSION Extension;
} Device;
static PSMB2_CHANNEL const Channel = &Device.Extension.Channel;
static UCHAR Record[SMB2_RDR_MAX_RECORD];
static PSMB2_UPCALL_HEADER const Header = (PSMB2_UPCALL_HEADER)Record;
static UCHAR Buffers[4][512], Long[LONG_WRITE], Gathered[LONG_WRITE];
static UNICODE_STRING Server = RTL_CONSTANT_STRING(L"server");
static MRX_NET_ROOT NetRoot;
static MRX_FCB Fcb;
static MRX_FOBX Fobx;
static MRX_PIPE_HANDLE_INFORMATION Mode;
static SMB2_SRV_OPEN Open;
static MRX_SRV_OPEN SrvOpen;
static REQUEST Requests[4];
static ULONG Ends;
static BOOLEAN Refuse;

BOOLEAN MrxsmbUpcallForOpen(SMB2_UPCALL_REQUEST *Request, PMRX_SRV_OPEN SrvOpen, ULONG Opcode, PVOID Params, ULONG ParamsLength)
{
    static const LUID LogonId = { 1, 0 };

    RtlZeroMemory(Request, sizeof(*Request));
    Request->Opcode = Opcode;
    Request->Params = Params;
    Request->ParamsLength = ParamsLength;
    Request->LogonId = &LogonId;
    Request->Server = &Server;
    return !Refuse;
}

PVOID RxNewMapUserBuffer(PRX_CONTEXT RxContext) { return CONTAINING_RECORD(RxContext, REQUEST, Context)->Buffer; }

VOID NTAPI RxLockUserBuffer(PRX_CONTEXT RxContext, PIRP Irp, LOCK_OPERATION Operation, ULONG Length)
{
    static MDL Mdl;

    HOST_CHECK(Operation == IoWriteAccess && Irp->MdlAddress == NULL);
    Mdl.MdlFlags = MDL_MAPPED_TO_SYSTEM_VA;
    Mdl.MappedSystemVa = Buffers[3];
    Irp->MdlAddress = &Mdl;
}

NTSTATUS NTAPI RxLowIoCompletion(PRX_CONTEXT RxContext)
{
    REQUEST *Request = CONTAINING_RECORD(RxContext, REQUEST, Context);

    HOST_CHECK(Request->Ended == 0 && RxContext->MRxContext[0] == NULL);
    Request->Ended = ++Ends;
    return RxContext->IoStatusBlock.Status;
}

static NTSTATUS Submit(ULONG Index, USHORT Operation, PVOID Buffer, ULONG Length)
{
    REQUEST *Request = &Requests[Index];
    PRX_CONTEXT Context = &Request->Context;

    RtlZeroMemory(Request, sizeof(*Request));
    Request->Buffer = Buffer;
    Context->RxDeviceObject = &Device.Rdbss;
    Context->pRelevantSrvOpen = &SrvOpen;
    Context->pFcb = &Fcb;
    Context->pFobx = &Fobx;
    Context->CurrentIrp = &Request->Irp;
    Context->Flags = RX_CONTEXT_FLAG_ASYNC_OPERATION;
    Context->LowIoContext.Operation = Operation;
    Context->LowIoContext.ParamsFor.ReadWrite.ByteCount = Length;
    return MrxsmbPipeIo(Context);
}

static NTSTATUS SubmitRead(ULONG Index) { return Submit(Index, LOWIO_OP_READ, Buffers[Index], sizeof(Buffers[Index])); }

static void CancelRequest(ULONG Index)
{
    SetFlag(Requests[Index].Context.Flags, RX_CONTEXT_FLAG_CANCELLED);
    if (Requests[Index].Context.MRxCancelRoutine != NULL)
        Requests[Index].Context.MRxCancelRoutine(&Requests[Index].Context);
}

/* the engine takes the next request, which must be of this kind */
static void Take(ULONG Opcode)
{
    ULONG Returned;

    HOST_CHECK(Channel->QueuedCount != 0);
    HOST_CHECK(Smb2ChannelRead(Channel, Record, sizeof(Record), &Returned) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Header->Opcode == Opcode, "opcode %u, not %u", (unsigned)Header->Opcode, (unsigned)Opcode);
    HOST_CHECK(Opcode == SMB2_OP_CANCEL || Header->TimeoutMs == SMB2_RDR_NO_TIMEOUT);
}

static void Reply(ULONGLONG Xid, NTSTATUS Status, const VOID *Data, ULONG Length)
{
    HOST_CHECK(Smb2ChannelComplete(Channel, Xid, Status, Length, Data, Length) == STATUS_SUCCESS);
}

static BOOLEAN EndedWith(ULONG Index, NTSTATUS Status, ULONG Information)
{
    return Requests[Index].Ended != 0 && Requests[Index].Context.IoStatusBlock.Status == Status &&
           Requests[Index].Context.IoStatusBlock.Information == Information;
}

static void Begin(void)
{
    HOST_CHECK(IsListEmpty(&Open.PipeReads) && IsListEmpty(&Open.PipeWrites));
    HOST_CHECK(Channel->QueuedCount == 0 && IsListEmpty(&Channel->InFlight));
    Ends = 0;
    Mode.ReadMode = FILE_PIPE_MESSAGE_MODE;
}

/* what is read first is what came first, whatever thread of the engine is faster */
static void TestOrder(void)
{
    ULONG Written = 72;
    ULONGLONG Read;

    Begin();
    HOST_CHECK(SubmitRead(0) == STATUS_PENDING && SubmitRead(1) == STATUS_PENDING);
    HOST_CHECK(Channel->QueuedCount == 1);
    Take(SMB2_OP_READ);
    Read = Header->Xid;
    HOST_CHECK(Submit(2, LOWIO_OP_WRITE, Buffers[2], 72) == STATUS_PENDING && Channel->QueuedCount == 1);
    Take(SMB2_OP_WRITE);
    HOST_CHECK(Header->Data.Length == 72);
    Reply(Header->Xid, STATUS_SUCCESS, &Written, sizeof(Written));
    HOST_CHECK(EndedWith(2, STATUS_SUCCESS, 72) && Requests[2].Ended == 1 && Channel->QueuedCount == 0);

    Reply(Read, STATUS_SUCCESS, "first", 5);
    HOST_CHECK(EndedWith(0, STATUS_SUCCESS, 5) && !memcmp(Buffers[0], "first", 5) && Requests[1].Ended == 0);
    Take(SMB2_OP_READ);
    Reply(Header->Xid, STATUS_SUCCESS, "second", 6);
    HOST_CHECK(EndedWith(1, STATUS_SUCCESS, 6) && !memcmp(Buffers[1], "second", 6));
}

static void TestCancel(void)
{
    ULONGLONG Read;

    /* one that waits for another never gets to the server */
    Begin();
    SubmitRead(0);
    SubmitRead(1);
    SubmitRead(2);
    Take(SMB2_OP_READ);
    Read = Header->Xid;
    CancelRequest(1);
    HOST_CHECK(EndedWith(1, STATUS_CANCELLED, 0) && Channel->QueuedCount == 0);
    /* the server has this one: it is told, and the next goes out */
    CancelRequest(0);
    HOST_CHECK(EndedWith(0, STATUS_CANCELLED, 0) && Requests[2].Ended == 0 && Channel->QueuedCount == 2);
    HOST_CHECK(Smb2ChannelComplete(Channel, Read, STATUS_SUCCESS, 0, NULL, 0) == STATUS_NOT_FOUND);
    Take(SMB2_OP_READ);
    Read = Header->Xid;
    Take(SMB2_OP_CANCEL);
    Reply(Read, STATUS_SUCCESS, "third", 5);
    HOST_CHECK(EndedWith(2, STATUS_SUCCESS, 5));
    /* too late */
    CancelRequest(2);
    HOST_CHECK(Requests[2].Ended == 3 && Channel->QueuedCount == 0);

    /* cancelled before it got here, and between the end of the one before it and its own start */
    Begin();
    RtlZeroMemory(&Requests[0], sizeof(Requests[0]));
    SubmitRead(0);
    SubmitRead(1);
    SetFlag(Requests[1].Context.Flags, RX_CONTEXT_FLAG_CANCELLED);
    Take(SMB2_OP_READ);
    Reply(Header->Xid, STATUS_PIPE_BROKEN, NULL, 0);
    HOST_CHECK(EndedWith(0, STATUS_PIPE_BROKEN, 0) && EndedWith(1, STATUS_CANCELLED, 0) && Channel->QueuedCount == 0);
    Requests[1].Context.MRxCancelRoutine(&Requests[1].Context);
    HOST_CHECK(Ends == 2);
}

static void TestEarlyCancel(void)
{
    REQUEST *Request = &Requests[0];

    Begin();
    SubmitRead(0);
    Take(SMB2_OP_READ);
    Reply(Header->Xid, STATUS_SUCCESS, "x", 1);
    Request->Ended = 0;
    SetFlag(Request->Context.Flags, RX_CONTEXT_FLAG_CANCELLED);
    HOST_CHECK(MrxsmbPipeIo(&Request->Context) == STATUS_CANCELLED);
    HOST_CHECK(Request->Ended == 0 && Request->Context.MRxContext[0] == NULL && Channel->QueuedCount == 0);
}

static void TestMessages(void)
{
    Begin();
    SubmitRead(0);
    Take(SMB2_OP_READ);
    Reply(Header->Xid, STATUS_BUFFER_OVERFLOW, Long, 512);
    HOST_CHECK(EndedWith(0, STATUS_BUFFER_OVERFLOW, 512));
    Mode.ReadMode = FILE_PIPE_BYTE_STREAM_MODE;
    SubmitRead(0);
    Take(SMB2_OP_READ);
    Reply(Header->Xid, STATUS_BUFFER_OVERFLOW, Long, 512);
    HOST_CHECK(EndedWith(0, STATUS_SUCCESS, 512));
}

static void TestLongWrite(void)
{
    ULONG Total = 0, Parts, Length;

    Begin();
    HOST_CHECK(Submit(0, LOWIO_OP_WRITE, Long, LONG_WRITE) == STATUS_PENDING);
    HOST_CHECK(Submit(1, LOWIO_OP_WRITE, Buffers[1], 10) == STATUS_PENDING);
    for (Parts = 0; Requests[0].Ended == 0 && Parts < 10; Parts++)
    {
        HOST_CHECK(Channel->QueuedCount == 1);
        Take(SMB2_OP_WRITE);
        Length = Header->Data.Length;
        HOST_CHECK(Total + Length <= LONG_WRITE && Header->Size <= SMB2_RDR_MAX_RECORD);
        memcpy(Gathered + Total, Record + Header->Data.Offset, Length);
        Total += Length;
        Reply(Header->Xid, STATUS_SUCCESS, &Length, sizeof(Length));
    }
    HOST_CHECK(Parts == 3 && EndedWith(0, STATUS_SUCCESS, LONG_WRITE) && !memcmp(Gathered, Long, LONG_WRITE));
    Take(SMB2_OP_WRITE);
    Reply(Header->Xid, STATUS_PIPE_BROKEN, NULL, 0);
    HOST_CHECK(EndedWith(1, STATUS_PIPE_BROKEN, 0));

    /* what the server took before it failed was written */
    Submit(0, LOWIO_OP_WRITE, Long, LONG_WRITE);
    Take(SMB2_OP_WRITE);
    Total = Header->Data.Length;
    Reply(Header->Xid, STATUS_SUCCESS, &Total, sizeof(Total));
    Take(SMB2_OP_WRITE);
    Reply(Header->Xid, STATUS_PIPE_BROKEN, NULL, 0);
    HOST_CHECK(EndedWith(0, STATUS_SUCCESS, Total));
    Submit(0, LOWIO_OP_WRITE, Long, 10);
    Take(SMB2_OP_WRITE);
    Reply(Header->Xid, STATUS_SUCCESS, NULL, 0);
    HOST_CHECK(EndedWith(0, STATUS_INVALID_NETWORK_RESPONSE, 0));
}

static void TestTransact(void)
{
    REQUEST *Request = &Requests[0];
    PSMB2_FSCTL_PARAMS Params = (PSMB2_FSCTL_PARAMS)(Header + 1);
    UCHAR Input[] = "question", Output[100];

    Begin();
    SubmitRead(1);
    Take(SMB2_OP_READ);
    CancelRequest(1);
    Take(SMB2_OP_CANCEL);

    memset(Output, 0xCC, sizeof(Output));
    RtlZeroMemory(Request, sizeof(*Request));
    Request->Context.RxDeviceObject = &Device.Rdbss;
    Request->Context.pRelevantSrvOpen = &SrvOpen;
    Request->Context.pFcb = &Fcb;
    Request->Context.pFobx = &Fobx;
    Request->Context.CurrentIrp = &Request->Irp;
    Request->Context.Flags = RX_CONTEXT_FLAG_ASYNC_OPERATION;
    Request->Context.LowIoContext.Operation = LOWIO_OP_FSCTL;
    Request->Context.LowIoContext.ParamsFor.FsCtl.FsControlCode = TRANSCEIVE;
    Request->Context.LowIoContext.ParamsFor.FsCtl.pInputBuffer = Input;
    Request->Context.LowIoContext.ParamsFor.FsCtl.InputBufferLength = 8;
    Request->Context.LowIoContext.ParamsFor.FsCtl.pOutputBuffer = Output;
    Request->Context.LowIoContext.ParamsFor.FsCtl.OutputBufferLength = sizeof(Output);
    HOST_CHECK(MrxsmbFsCtl(&Request->Context) == STATUS_PENDING);
    memset(Input, 0, sizeof(Input));
    Take(SMB2_OP_FSCTL);
    HOST_CHECK(Params->ControlCode == TRANSCEIVE && Params->OutputLength == sizeof(Output));
    HOST_CHECK(Header->Data.Length == 8 && !memcmp(Record + Header->Data.Offset, "question", 8));
    Reply(Header->Xid, STATUS_BUFFER_OVERFLOW, "answer", 6);
    HOST_CHECK(EndedWith(0, STATUS_BUFFER_OVERFLOW, 6) && !memcmp(Buffers[3], "answer", 6) && Output[0] == 0xCC);
}

/* every request ends, once, when there is nobody left to ask */
static void TestNoEngine(void)
{
    ULONG i;

    Begin();
    Refuse = TRUE;
    HOST_CHECK(SubmitRead(0) == STATUS_PENDING && EndedWith(0, STATUS_PIPE_DISCONNECTED, 0));
    Refuse = FALSE;
    for (i = 0; i < 3; i++)
        SubmitRead(i);
    Take(SMB2_OP_READ);
    Smb2ChannelEngineGone(Channel);
    for (i = 0; i < 3; i++)
        HOST_CHECK(Requests[i].Ended == i + 2 && NT_ERROR(Requests[i].Context.IoStatusBlock.Status));
    HOST_CHECK(SubmitRead(3) == STATUS_PENDING && Requests[3].Ended == 5);
    HOST_CHECK(IsListEmpty(&Open.PipeReads));
}

int main(void)
{
    ULONG i;

    for (i = 0; i < sizeof(Long); i++)
        Long[i] = (UCHAR)(i * 7 + i / 251);
    NetRoot.Type = NET_ROOT_PIPE;
    Fcb.pNetRoot = &NetRoot;
    Fobx.PipeHandleInformation = &Mode;
    SrvOpen.Context = &Open;
    InitializeListHead(&Open.PipeReads);
    InitializeListHead(&Open.PipeWrites);
    Smb2ChannelInitialize(Channel);
    MrxsmbPipeStart();
    TestOrder();
    TestCancel();
    TestEarlyCancel();
    TestMessages();
    TestLongWrite();
    TestTransact();
    TestNoEngine();
    HOST_CHECK(HostPoolAllocations == HostPoolFrees);
    return HOST_CHECK_DONE();
}
