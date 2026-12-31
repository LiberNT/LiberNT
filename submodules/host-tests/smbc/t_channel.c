/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Requests to the SMB engine: their waits, their cancels, the watches of folders, and who serves the channel
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma GCC diagnostic ignored "-Wincompatible-pointer-types"
#include "drivers/filesystems/mrxsmb/channel.c"
#include "drivers/filesystems/mrxsmb/ops_notify.c"
#include "drivers/filesystems/mrxsmb/ops_lock.c"
#include <hostrt.h>

static SMB2_CHANNEL Channel;
static struct { RDBSS_DEVICE_OBJECT Rdbss; SMB2_DEVICE_EXTENSION Extension; } Device;
static ULONG Asserts, UnlockedSets;
static BOOLEAN UserApcQueued, ThreadTerminating, EngineFetches, EngineAnswers;
static UCHAR Record[4096];
static ULONG Starts;
static VOID (*InStart)(PRKEVENT Started);
static VOID (*InWait)(VOID);
static VOID (*BeforeWait)(VOID);

VOID NTAPI RtlAssert(PVOID FailedAssertion, PVOID FileName, ULONG LineNumber, PCHAR Message)
{
    Asserts++;
}

LONG NTAPI KeSetEvent(PRKEVENT Event, KPRIORITY Increment, BOOLEAN Wait)
{
    if (Event != &Channel.UpcallEvent && Event != &Device.Extension.Channel.UpcallEvent && Channel.Lock.Owner == NULL &&
        Device.Extension.Channel.Lock.Owner == NULL)
        UnlockedSets++;
    return InterlockedExchange((volatile LONG *)&Event->Header.SignalState, 1);
}

static ULONG Fetch(ULONGLONG *Xid)
{
    ULONG Returned;

    if (Smb2ChannelRead(&Channel, Record, sizeof(Record), &Returned) != STATUS_SUCCESS)
        return 0;
    *Xid = ((PSMB2_UPCALL_HEADER)Record)->Xid;
    return ((PSMB2_UPCALL_HEADER)Record)->Opcode;
}

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable,
                                     PLARGE_INTEGER Timeout)
{
    ULONGLONG Xid = 0;

    /* a watch waits here until the engine has sent it */
    if (WaitMode == KernelMode && Timeout == NULL)
    {
        VOID (*Now)(PRKEVENT Started) = InStart;

        HOST_CHECK(!Alertable && Device.Extension.Channel.Lock.Owner == NULL);
        Starts++;
        InStart = NULL;
        if (Now != NULL)
        {
            HOST_CHECK(((PRKEVENT)Object)->Header.SignalState == 0);
            Now(Object);
            HOST_CHECK(((PRKEVENT)Object)->Header.SignalState == 1);
        }
        else
        {
            /* the watch goes on as if it had been sent, and its event is gone with the caller's stack */
            PSMB2_UPCALL_ENTRY Entry = CONTAINING_RECORD(Device.Extension.Channel.Queue.Blink, SMB2_UPCALL_ENTRY, ListEntry);

            HOST_CHECK(Entry->Started == Object);
            Entry->Started = NULL;
        }
        return STATUS_SUCCESS;
    }
    if (InWait != NULL)
    {
        VOID (*Now)(VOID) = InWait;

        InWait = NULL;
        Now();
        return STATUS_SUCCESS;
    }
    if (BeforeWait != NULL)
    {
        VOID (*Now)(VOID) = BeforeWait;

        BeforeWait = NULL;
        Now();
    }
    if (EngineFetches)
        HOST_CHECK_MSG(Fetch(&Xid) == SMB2_OP_READ, "the engine did not get the read");
    if (WaitMode == UserMode && (ThreadTerminating || (Alertable && UserApcQueued)))
        return STATUS_USER_APC;
    if (EngineAnswers)
    {
        HOST_CHECK(Smb2ChannelComplete(&Channel, Xid, STATUS_SUCCESS, 4, "data", 4) == STATUS_SUCCESS);
        return STATUS_SUCCESS;
    }
    return STATUS_TIMEOUT;
}

static NTSTATUS Read(BOOLEAN PagingIo, KIRQL Irql, PCHAR Buffer)
{
    static const LUID LogonId = { 1, 0 };
    SMB2_UPCALL_REQUEST Request;
    ULONG Returned;
    NTSTATUS Status;
    KIRQL OldIrql;

    RtlZeroMemory(&Request, sizeof(Request));
    Request.Opcode = SMB2_OP_READ;
    Request.LogonId = &LogonId;
    Request.DataCapacity = 4;
    Request.PagingIo = PagingIo;
    RtlZeroMemory(Buffer, 5);
    KeRaiseIrql(Irql, &OldIrql);
    Status = Smb2ChannelUpcall(&Channel, &Request, Buffer, 4, &Returned);
    HOST_CHECK(KeGetCurrentIrql() == Irql);
    KeLowerIrql(OldIrql);
    return Status;
}

static VOID Reset(BOOLEAN Fetches, BOOLEAN Answers, BOOLEAN Apc, BOOLEAN Terminating)
{
    if (Channel.Queue.Flink != NULL)
        Smb2ChannelDrain(&Channel, STATUS_CONNECTION_DISCONNECTED);
    Smb2ChannelInitialize(&Channel);
    EngineFetches = Fetches;
    EngineAnswers = Answers;
    UserApcQueued = Apc;
    ThreadTerminating = Terminating;
    Asserts = UnlockedSets = 0;
}

static SE_EXPORTS Exports = { .SeTcbPrivilege = { SE_TCB_PRIVILEGE, 0 } };
PSE_EXPORTS SeExports = &Exports;
static BOOLEAN CallerIsSystem;
static ULONG TokenReferences;

PEPROCESS NTAPI IoGetRequestorProcess(PIRP Irp) { return (PEPROCESS)&Exports; }
PACCESS_TOKEN NTAPI PsReferencePrimaryToken(PEPROCESS Process) { TokenReferences++; return &Exports; }
VOID NTAPI PsDereferencePrimaryToken(PACCESS_TOKEN Token) { TokenReferences--; }

BOOLEAN NTAPI SePrivilegeCheck(PPRIVILEGE_SET Privileges, PSECURITY_SUBJECT_CONTEXT Subject, KPROCESSOR_MODE Mode)
{
    HOST_CHECK(Privileges->PrivilegeCount == 1 && Privileges->Privilege[0].Luid.LowPart == SE_TCB_PRIVILEGE);
    HOST_CHECK(Subject->PrimaryToken == &Exports && Subject->ClientToken == NULL && Mode == UserMode);
    return CallerIsSystem;
}

static NTSTATUS Control(ULONG Code, PVOID Input, ULONG InputLength, PVOID Output, ULONG OutputLength)
{
    static struct { RDBSS_DEVICE_OBJECT Device; SMB2_DEVICE_EXTENSION Extension; } Device;
    static RX_CONTEXT RxContext;
    static IRP Irp;

    RtlZeroMemory(&RxContext, sizeof(RxContext));
    Irp.RequestorMode = UserMode;
    RxContext.CurrentIrp = &Irp;
    RxContext.RxDeviceObject = &Device.Device;
    RxContext.LowIoContext.ParamsFor.FsCtl.FsControlCode = Code;
    RxContext.LowIoContext.ParamsFor.FsCtl.pInputBuffer = Input;
    RxContext.LowIoContext.ParamsFor.FsCtl.InputBufferLength = InputLength;
    RxContext.LowIoContext.ParamsFor.FsCtl.pOutputBuffer = Output;
    RxContext.LowIoContext.ParamsFor.FsCtl.OutputBufferLength = OutputLength;
    if (Device.Extension.Channel.Queue.Flink == NULL)
        Smb2ChannelInitialize(&Device.Extension.Channel);
    return MrxsmbDeviceControl(&RxContext);
}

static ULONG Completed;

BOOLEAN MrxsmbUpcallForOpen(SMB2_UPCALL_REQUEST *Request, PMRX_SRV_OPEN SrvOpen, ULONG Opcode, PVOID Params, ULONG Length)
{
    static const LUID LogonId = { 1, 0 };

    RtlZeroMemory(Request, sizeof(*Request));
    Request->Opcode = Opcode;
    Request->Params = Params;
    Request->ParamsLength = Length;
    Request->LogonId = &LogonId;
    return TRUE;
}

NTSTATUS NTAPI RxLowIoCompletion(PRX_CONTEXT RxContext)
{
    HOST_CHECK(Device.Extension.Channel.Lock.Owner == NULL);
    HOST_CHECK(BooleanFlagOn(RxContext->Flags, RX_CONTEXT_FLAG_ASYNC_OPERATION));
    Completed++;
    return STATUS_SUCCESS;
}

NTSTATUS RxCompleteRequest(PRX_CONTEXT RxContext, NTSTATUS Status)
{
    HOST_CHECK(Device.Extension.Channel.Lock.Owner == NULL && RxContext != NULL && Status == STATUS_CANCELLED);
    Completed++;
    return Status;
}

typedef struct _WATCH {
    RX_CONTEXT Context;
    IRP Irp;
    MRX_SRV_OPEN SrvOpen;
    UCHAR Buffer[64];
} WATCH;

static NTSTATUS StartWatch(WATCH *Watch, ULONG Flags)
{
    BOOLEAN Cancel = Watch->Irp.Cancel && BooleanFlagOn(Flags, RX_CONTEXT_FLAG_CANCELLED);

    RtlZeroMemory(Watch, sizeof(*Watch));
    Watch->Irp.Cancel = Cancel;
    Watch->Context.CurrentIrp = &Watch->Irp;
    Watch->Context.Flags = Flags;
    Watch->Context.RxDeviceObject = &Device.Rdbss;
    Watch->Context.pRelevantSrvOpen = &Watch->SrvOpen;
    Watch->Context.LowIoContext.ParamsFor.NotifyChangeDirectory.pNotificationBuffer = Watch->Buffer;
    Watch->Context.LowIoContext.ParamsFor.NotifyChangeDirectory.NotificationBufferLength = 16;
    Watch->Context.LowIoContext.ParamsFor.NotifyChangeDirectory.CompletionFilter = 3;
    return MrxsmbNotifyChangeDirectory(&Watch->Context);
}

/* what RDBSS does when the folder is closed, and when the caller cancels the request */
static VOID CloseWatch(WATCH *Watch)
{
    SetFlag(Watch->Context.Flags, RX_CONTEXT_FLAG_CANCELLED);
    if (Watch->Context.MRxCancelRoutine != NULL)
        Watch->Context.MRxCancelRoutine(&Watch->Context);
}

static VOID CancelWatch(WATCH *Watch)
{
    Watch->Irp.Cancel = TRUE;
    CloseWatch(Watch);
}

static ULONG FetchFrom(PSMB2_CHANNEL From, ULONGLONG *Xid)
{
    ULONG Returned;

    HOST_CHECK(!IsListEmpty(&From->Queue));
    if (IsListEmpty(&From->Queue) || Smb2ChannelRead(From, Record, sizeof(Record), &Returned) != STATUS_SUCCESS)
        return 0;
    *Xid = ((PSMB2_UPCALL_HEADER)Record)->Xid;
    return ((PSMB2_UPCALL_HEADER)Record)->Opcode;
}

#define WATCH_ENDS(Watch, Count, Result, Bytes) \
    HOST_CHECK_MSG(Completed == (Count) && (Watch).Context.IoStatusBlock.Status == (Result) && \
                   (Watch).Context.IoStatusBlock.Information == (Bytes), "%u completed, 0x%08X, %u bytes", (unsigned)Completed, \
                   (unsigned)(Watch).Context.IoStatusBlock.Status, (unsigned)(Watch).Context.IoStatusBlock.Information)

static WATCH *Starting;
static ULONGLONG StartingXid;

static VOID EngineSends(PRKEVENT Started)
{
    PSMB2_CHANNEL Of = &Device.Extension.Channel;

    HOST_CHECK(FetchFrom(Of, &StartingXid) == SMB2_OP_NOTIFY && Started->Header.SignalState == 0);
    HOST_CHECK(Smb2ChannelComplete(Of, StartingXid, STATUS_PENDING, 0, NULL, 0) == STATUS_SUCCESS);
}

static VOID EngineAnswersAtOnce(PRKEVENT Started)
{
    HOST_CHECK(FetchFrom(&Device.Extension.Channel, &StartingXid) == SMB2_OP_NOTIFY);
    Smb2ChannelComplete(&Device.Extension.Channel, StartingXid, STATUS_SUCCESS, 4, "four", 4);
}

static VOID CallerCancels(PRKEVENT Started) { CancelWatch(Starting); }
static VOID EngineLeaves(PRKEVENT Started) { Smb2ChannelEngineGone(&Device.Extension.Channel); }

/* the caller has its thread back when the server has been asked: what it changes next is seen by the watch */
static VOID CheckStart(VOID)
{
    PSMB2_CHANNEL Of = &Device.Extension.Channel;
    static WATCH Watch;
    PSMB2_UPCALL_ENTRY Entry;

    Reset(FALSE, FALSE, FALSE, FALSE);
    Smb2ChannelInitialize(Of);
    Completed = Starts = 0;
    Starting = &Watch;
    InStart = EngineSends;
    HOST_CHECK(StartWatch(&Watch, RX_CONTEXT_FLAG_ASYNC_OPERATION) == STATUS_PENDING);
    HOST_CHECK(Starts == 1 && InStart == NULL && Completed == 0 && !IsListEmpty(&Of->InFlight));
    /* said twice, it changes nothing */
    HOST_CHECK(Smb2ChannelComplete(Of, StartingXid, STATUS_PENDING, 0, NULL, 0) == STATUS_SUCCESS && Completed == 0);
    Smb2ChannelComplete(Of, StartingXid, STATUS_SUCCESS, 4, "four", 4);
    WATCH_ENDS(Watch, 1, STATUS_SUCCESS, 4);
    HOST_CHECK(IsListEmpty(&Of->InFlight));

    InStart = EngineAnswersAtOnce;
    HOST_CHECK(StartWatch(&Watch, RX_CONTEXT_FLAG_ASYNC_OPERATION) == STATUS_PENDING);
    WATCH_ENDS(Watch, 2, STATUS_SUCCESS, 4);
    InStart = CallerCancels;
    HOST_CHECK(StartWatch(&Watch, RX_CONTEXT_FLAG_ASYNC_OPERATION) == STATUS_PENDING);
    WATCH_ENDS(Watch, 3, STATUS_CANCELLED, 0);
    InStart = EngineLeaves;
    HOST_CHECK(StartWatch(&Watch, RX_CONTEXT_FLAG_ASYNC_OPERATION) == STATUS_PENDING);
    WATCH_ENDS(Watch, 4, STATUS_CONNECTION_DISCONNECTED, 0);
    /* nothing was sent, nothing is waited for */
    HOST_CHECK(StartWatch(&Watch, RX_CONTEXT_FLAG_ASYNC_OPERATION) == STATUS_CONNECTION_DISCONNECTED && Starts == 4);
    HOST_CHECK(UnlockedSets == 0 && Asserts == 0);
    Completed = 0;
}

static VOID CheckWatches(VOID)
{
    static const ULONG Async = RX_CONTEXT_FLAG_ASYNC_OPERATION;
    PSMB2_CHANNEL Of = &Device.Extension.Channel;
    static WATCH Watch, Many[20];
    ULONGLONG Xid, Later, i;
    PSMB2_UPCALL_HEADER Header = (PSMB2_UPCALL_HEADER)Record;

    Reset(FALSE, FALSE, FALSE, FALSE);
    Smb2ChannelInitialize(Of);

    /* the caller has its thread back, and the answer comes with the change */
    HOST_CHECK(StartWatch(&Watch, Async) == STATUS_PENDING && Completed == 0);
    HOST_CHECK(FetchFrom(Of, &Xid) == SMB2_OP_NOTIFY && Header->TimeoutMs == SMB2_RDR_NO_TIMEOUT && Header->DataCapacity == 16);
    HOST_CHECK(((PSMB2_NOTIFY_PARAMS)(Record + Header->Params.Offset))->CompletionFilter == 3);
    HOST_CHECK(Smb2ChannelComplete(Of, Xid, STATUS_SUCCESS, 12, "twelve bytes", 12) == STATUS_SUCCESS);
    WATCH_ENDS(Watch, 1, STATUS_SUCCESS, 12);
    HOST_CHECK(!memcmp(Watch.Buffer, "twelve bytes", 12) && Watch.Buffer[12] == 0);
    HOST_CHECK(Smb2ChannelComplete(Of, Xid, STATUS_SUCCESS, 12, "twelve bytes", 12) == STATUS_NOT_FOUND && Completed == 1);

    /* more than the caller's buffer holds, and the server's word for that */
    StartWatch(&Watch, Async);
    FetchFrom(Of, &Xid);
    Smb2ChannelComplete(Of, Xid, STATUS_SUCCESS, 24, "twenty-four bytes in all", 24);
    WATCH_ENDS(Watch, 2, STATUS_SUCCESS, 16);
    HOST_CHECK(Watch.Buffer[16] == 0);
    StartWatch(&Watch, Async);
    FetchFrom(Of, &Xid);
    Smb2ChannelComplete(Of, Xid, STATUS_NOTIFY_ENUM_DIR, 0, NULL, 0);
    WATCH_ENDS(Watch, 3, STATUS_NOTIFY_ENUM_DIR, 0);

    /* cancelled before the engine has it, while the server has it, and before it is sent */
    StartWatch(&Watch, Async);
    CancelWatch(&Watch);
    WATCH_ENDS(Watch, 4, STATUS_CANCELLED, 0);
    HOST_CHECK(IsListEmpty(&Of->Queue) && IsListEmpty(&Of->InFlight) && Of->QueuedCount == 0);
    StartWatch(&Watch, Async);
    FetchFrom(Of, &Xid);
    CancelWatch(&Watch);
    WATCH_ENDS(Watch, 5, STATUS_CANCELLED, 0);
    HOST_CHECK(FetchFrom(Of, &Later) == SMB2_OP_CANCEL && ((PSMB2_UPCALL_PARAMS)(Record + Header->Params.Offset))->Cancel.Xid == Xid);
    HOST_CHECK(Smb2ChannelComplete(Of, Xid, STATUS_CANCELLED, 0, NULL, 0) == STATUS_NOT_FOUND && Completed == 5);
    HOST_CHECK(StartWatch(&Watch, Async | RX_CONTEXT_FLAG_CANCELLED) == STATUS_CANCELLED && Completed == 5);
    HOST_CHECK(IsListEmpty(&Of->Queue));

    /* the same three when the folder is closed */
    Completed = 0;
    StartWatch(&Watch, Async);
    CloseWatch(&Watch);
    WATCH_ENDS(Watch, 1, STATUS_NOTIFY_CLEANUP, 0);
    StartWatch(&Watch, Async);
    FetchFrom(Of, &Xid);
    CloseWatch(&Watch);
    WATCH_ENDS(Watch, 2, STATUS_NOTIFY_CLEANUP, 0);
    HOST_CHECK(FetchFrom(Of, &Later) == SMB2_OP_CANCEL && ((PSMB2_UPCALL_PARAMS)(Record + Header->Params.Offset))->Cancel.Xid == Xid);
    HOST_CHECK(StartWatch(&Watch, Async | RX_CONTEXT_FLAG_CANCELLED) == STATUS_NOTIFY_CLEANUP && Completed == 2);
    HOST_CHECK(IsListEmpty(&Of->Queue));
    Completed = 5;

    /* one of many */
    for (i = 0; i < RTL_NUMBER_OF(Many); i++)
        HOST_CHECK(StartWatch(&Many[i], Async) == STATUS_PENDING);
    for (i = 0; i < RTL_NUMBER_OF(Many) / 2; i++)
        FetchFrom(Of, &Xid);
    CancelWatch(&Many[3]);
    WATCH_ENDS(Many[3], 6, STATUS_CANCELLED, 0);
    CancelWatch(&Many[15]);
    WATCH_ENDS(Many[15], 7, STATUS_CANCELLED, 0);

    /* the engine leaves: every watch ends, and a new one is refused */
    Smb2ChannelEngineGone(Of);
    WATCH_ENDS(Many[0], 5 + RTL_NUMBER_OF(Many), STATUS_CONNECTION_DISCONNECTED, 0);
    WATCH_ENDS(Many[19], 5 + RTL_NUMBER_OF(Many), STATUS_CONNECTION_DISCONNECTED, 0);
    HOST_CHECK(StartWatch(&Watch, Async) == STATUS_CONNECTION_DISCONNECTED);
    HOST_CHECK(IsListEmpty(&Of->Queue) && IsListEmpty(&Of->InFlight) && Of->QueuedCount == 0);
    HOST_CHECK_MSG(!Asserts, "%u assertions", (unsigned)Asserts);
}

static NTSTATUS StartLock(WATCH *Lock, ULONG Flags)
{
    RtlZeroMemory(Lock, sizeof(*Lock));
    Lock->Context.CurrentIrp = &Lock->Irp;
    Lock->Context.Flags = Flags;
    Lock->Context.RxDeviceObject = &Device.Rdbss;
    Lock->Context.pRelevantSrvOpen = &Lock->SrvOpen;
    Lock->Context.LowIoContext.Operation = LOWIO_OP_EXCLUSIVELOCK;
    Lock->Context.LowIoContext.ParamsFor.Locks.Length = 100;
    return MrxsmbLock(&Lock->Context);
}

static VOID EngineSendsLock(PRKEVENT Started)
{
    PSMB2_CHANNEL Of = &Device.Extension.Channel;

    HOST_CHECK(FetchFrom(Of, &StartingXid) == SMB2_OP_LOCK && ((PSMB2_UPCALL_HEADER)Record)->TimeoutMs == SMB2_RDR_NO_TIMEOUT);
    HOST_CHECK(Smb2ChannelComplete(Of, StartingXid, STATUS_PENDING, 0, NULL, 0) == STATUS_SUCCESS);
}

static ULONGLONG SentLock(WATCH *Lock)
{
    InStart = EngineSendsLock;
    HOST_CHECK(StartLock(Lock, RX_CONTEXT_FLAG_ASYNC_OPERATION) == STATUS_PENDING && InStart == NULL);
    return StartingXid;
}

/* The program unlocks the range as soon as its cancelled lock has ended, and the server must hear of the cancel first.
 * Windows 11 sends the cancel before it ends the lock, and does not wait for the server's answer. */
static VOID CheckCancelledLocks(VOID)
{
    PSMB2_CHANNEL Of = &Device.Extension.Channel;
    PSMB2_UPCALL_HEADER Header = (PSMB2_UPCALL_HEADER)Record;
    ULONGLONG Xid, Later;
    static WATCH Lock;

    Reset(FALSE, FALSE, FALSE, FALSE);
    Smb2ChannelInitialize(Of);
    Completed = 0;

    Xid = SentLock(&Lock);
    CancelWatch(&Lock);
    HOST_CHECK_MSG(Completed == 0, "the lock ended before the engine heard of the cancel");
    HOST_CHECK(FetchFrom(Of, &Later) == SMB2_OP_CANCEL && ((PSMB2_UPCALL_PARAMS)(Record + Header->Params.Offset))->Cancel.Xid == Xid);
    HOST_CHECK_MSG(Completed == 0, "the lock ended before the server was told");
    HOST_CHECK(Smb2ChannelComplete(Of, Xid, STATUS_CANCELLED, 0, NULL, 0) == STATUS_SUCCESS);
    WATCH_ENDS(Lock, 1, STATUS_CANCELLED, 0);
    HOST_CHECK(Smb2ChannelComplete(Of, Xid, STATUS_SUCCESS, 0, NULL, 0) == STATUS_NOT_FOUND && Completed == 1);

    /* the server gave the range before it heard of the cancel */
    Xid = SentLock(&Lock);
    CancelWatch(&Lock);
    HOST_CHECK(Smb2ChannelComplete(Of, Xid, STATUS_SUCCESS, 0, NULL, 0) == STATUS_SUCCESS);
    WATCH_ENDS(Lock, 2, STATUS_SUCCESS, 0);
    HOST_CHECK(FetchFrom(Of, &Later) == SMB2_OP_CANCEL);
    HOST_CHECK(Smb2ChannelComplete(Of, Xid, STATUS_CANCELLED, 0, NULL, 0) == STATUS_NOT_FOUND && Completed == 2);

    /* the engine has not seen it, and never will */
    Starting = &Lock;
    InStart = CallerCancels;
    HOST_CHECK(StartLock(&Lock, RX_CONTEXT_FLAG_ASYNC_OPERATION) == STATUS_PENDING);
    WATCH_ENDS(Lock, 3, STATUS_CANCELLED, 0);
    HOST_CHECK(IsListEmpty(&Of->Queue) && IsListEmpty(&Of->InFlight));
    HOST_CHECK(StartLock(&Lock, RX_CONTEXT_FLAG_ASYNC_OPERATION | RX_CONTEXT_FLAG_CANCELLED) == STATUS_CANCELLED && Completed == 3);

    /* nobody is left to tell the server */
    SentLock(&Lock);
    HostPoolFailAfter = 0;
    CancelWatch(&Lock);
    HostPoolFailAfter = -1;
    WATCH_ENDS(Lock, 4, STATUS_CANCELLED, 0);
    HOST_CHECK(IsListEmpty(&Of->Queue) && IsListEmpty(&Of->InFlight));
    SentLock(&Lock);
    CancelWatch(&Lock);
    Smb2ChannelEngineGone(Of);
    WATCH_ENDS(Lock, 5, STATUS_CONNECTION_DISCONNECTED, 0);
    HOST_CHECK(IsListEmpty(&Of->Queue) && IsListEmpty(&Of->InFlight) && Of->QueuedCount == 0);
    HOST_CHECK_MSG(!Asserts && !UnlockedSets, "%u assertions", (unsigned)Asserts);
}

/* the arguments are refused by each command itself, so none of them has an effect here */
static VOID CheckPrivilege(VOID)
{
    static const struct { ULONG Code; NTSTATUS Status; } Commands[] =
    {
        { IOCTL_SMB2_START, STATUS_REVISION_MISMATCH },
        { IOCTL_SMB2_STOP, STATUS_SUCCESS },
        { IOCTL_SMB2_READ, STATUS_INVALID_PARAMETER },
        { IOCTL_SMB2_WRITE, STATUS_INVALID_PARAMETER },
        { IOCTL_SMB2_CANCEL, STATUS_INVALID_PARAMETER },
    };
    SMB2_VERSION_INFO Info;
    ULONG Input = ~0u, i;
    NTSTATUS Status;

    for (i = 0; i < RTL_NUMBER_OF(Commands); i++)
    {
        CallerIsSystem = FALSE;
        Status = Control(Commands[i].Code, &Input, sizeof(Input), NULL, 0);
        HOST_CHECK_MSG(Status == STATUS_PRIVILEGE_NOT_HELD, "a user's command 0x%x returned 0x%08X",
                       (unsigned)Commands[i].Code, (unsigned)Status);
        CallerIsSystem = TRUE;
        Status = Control(Commands[i].Code, &Input, sizeof(Input), NULL, 0);
        HOST_CHECK_MSG(Status == Commands[i].Status, "the engine's command 0x%x returned 0x%08X",
                       (unsigned)Commands[i].Code, (unsigned)Status);
    }
    CallerIsSystem = FALSE;
    HOST_CHECK(Control(IOCTL_SMB2_VERSION, NULL, 0, &Info, sizeof(Info)) == STATUS_SUCCESS);
    HOST_CHECK(Control(IOCTL_SMB2_ECHO, NULL, 0, NULL, 0) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(TokenReferences == 0);
}

/* RDBSS found the watch while it waited, and calls its routine when the change has ended it already */
static VOID CheckLateCancel(VOID)
{
    PSMB2_CHANNEL Of = &Device.Extension.Channel;
    static WATCH Watch;
    ULONGLONG Xid;

    Reset(FALSE, FALSE, FALSE, FALSE);
    Smb2ChannelInitialize(Of);
    Completed = 0;
    HOST_CHECK(StartWatch(&Watch, RX_CONTEXT_FLAG_ASYNC_OPERATION) == STATUS_PENDING);
    HOST_CHECK(FetchFrom(Of, &Xid) == SMB2_OP_NOTIFY);
    SetFlag(Watch.Context.Flags, RX_CONTEXT_FLAG_CANCELLED);
    HOST_CHECK(Smb2ChannelComplete(Of, Xid, STATUS_SUCCESS, 4, "four", 4) == STATUS_SUCCESS);
    WATCH_ENDS(Watch, 1, STATUS_SUCCESS, 4);
    Watch.Context.CurrentIrp = NULL;
    HOST_CHECK(Watch.Context.MRxCancelRoutine(&Watch.Context) == STATUS_SUCCESS);
    WATCH_ENDS(Watch, 1, STATUS_SUCCESS, 4);
    HOST_CHECK(IsListEmpty(&Of->Queue) && IsListEmpty(&Of->InFlight) && !Asserts);
}

static NTSTATUS Close(VOID)
{
    static const LUID LogonId = { 1, 0 };
    SMB2_UPCALL_REQUEST Request;
    ULONG Returned;

    RtlZeroMemory(&Request, sizeof(Request));
    Request.Opcode = SMB2_OP_CLOSE;
    Request.LogonId = &LogonId;
    Request.Handle = 7;
    return Smb2ChannelUpcall(&Channel, &Request, NULL, 0, &Returned);
}

static ULONGLONG CloseXid;

static VOID EngineTakesClose(VOID)
{
    HOST_CHECK(Fetch(&CloseXid) == SMB2_OP_CLOSE);
}

/* a program that is ended while it closes a file: the server closes it all the same */
static VOID CheckAbandonedClose(VOID)
{
    PSMB2_UPCALL_HEADER Header = (PSMB2_UPCALL_HEADER)Record;
    ULONG Used;

    Reset(FALSE, FALSE, FALSE, TRUE);
    Used = HostPoolAllocations - HostPoolFrees;
    HOST_CHECK(Close() == STATUS_CANCELLED);
    HOST_CHECK_MSG(Channel.QueuedCount == 1, "the engine does not hear of the close");
    if (Channel.QueuedCount == 1)
        HOST_CHECK(Fetch(&CloseXid) == SMB2_OP_CLOSE && Header->Handle == 7);
    HOST_CHECK(Smb2ChannelComplete(&Channel, CloseXid, STATUS_SUCCESS, 0, NULL, 0) == STATUS_NOT_FOUND);
    HOST_CHECK(IsListEmpty(&Channel.Queue) && IsListEmpty(&Channel.InFlight) && Channel.QueuedCount == 0);

    BeforeWait = EngineTakesClose;
    HOST_CHECK(Close() == STATUS_CANCELLED);
    HOST_CHECK_MSG(IsListEmpty(&Channel.Queue), "the engine calls the close off");
    HOST_CHECK(Smb2ChannelComplete(&Channel, CloseXid, STATUS_SUCCESS, 0, NULL, 0) == STATUS_SUCCESS);
    HOST_CHECK(IsListEmpty(&Channel.InFlight));

    /* the engine leaves with it */
    HOST_CHECK(Close() == STATUS_CANCELLED);
    Smb2ChannelEngineGone(&Channel);
    HOST_CHECK(IsListEmpty(&Channel.Queue) && Channel.QueuedCount == 0 && !Asserts);
    HOST_CHECK_MSG(HostPoolAllocations - HostPoolFrees == Used, "%u left in memory",
                   (unsigned)(HostPoolAllocations - HostPoolFrees - Used));
}

static struct { IRP Irp; IO_STACK_LOCATION Stack; } Reader;
static RX_CONTEXT ReaderContext;
static UCHAR ReaderRecord[4096];

static VOID CancelReader(VOID)
{
    PDRIVER_CANCEL Routine;

    IoAcquireCancelSpinLock(&Reader.Irp.CancelIrql);
    Reader.Irp.Cancel = TRUE;
    Routine = IoSetCancelRoutine(&Reader.Irp, NULL);
    HOST_CHECK(Routine != NULL);
    if (Routine != NULL)
        Routine((PDEVICE_OBJECT)&Device, &Reader.Irp);
    else
        IoReleaseCancelSpinLock(Reader.Irp.CancelIrql);
    /* completed: the I/O manager gives the memory to somebody else */
    HOST_CHECK(Completed == 1);
    RtlFillMemory(&Reader, sizeof(Reader), 0xA5);
}

static NTSTATUS ReadRecord(VOID)
{
    RtlZeroMemory(&Reader, sizeof(Reader));
    RtlZeroMemory(&ReaderContext, sizeof(ReaderContext));
    Reader.Irp.RequestorMode = KernelMode;
    Reader.Irp.Tail.Overlay.CurrentStackLocation = &Reader.Stack;
    Reader.Stack.DeviceObject = (PDEVICE_OBJECT)&Device;
    ReaderContext.CurrentIrp = &Reader.Irp;
    ReaderContext.CurrentIrpSp = &Reader.Stack;
    ReaderContext.RxDeviceObject = &Device.Rdbss;
    ReaderContext.LowIoContext.ParamsFor.FsCtl.FsControlCode = IOCTL_SMB2_READ;
    ReaderContext.LowIoContext.ParamsFor.FsCtl.pOutputBuffer = ReaderRecord;
    ReaderContext.LowIoContext.ParamsFor.FsCtl.OutputBufferLength = sizeof(ReaderRecord);
    return MrxsmbDeviceControl(&ReaderContext);
}

/* the engine's read ends once: by the record, or by the cancel, which takes the IRP away */
static VOID CheckReader(VOID)
{
    PSMB2_CHANNEL Of = &Device.Extension.Channel;
    static WATCH Watch;
    NTSTATUS Status;
    ULONG i;

    Smb2ChannelInitialize(Of);
    Asserts = Completed = 0;
    InWait = CancelReader;
    Status = ReadRecord();
    HOST_CHECK_MSG(Status == STATUS_PENDING && Completed == 1 && Of->Gone, "0x%08X, completed %u times", (unsigned)Status,
                   (unsigned)Completed);
    for (i = 0; i < sizeof(Reader) && ((PUCHAR)&Reader)[i] == 0xA5; i++)
        ;
    HOST_CHECK_MSG(i == sizeof(Reader), "the IRP is written to at %u after it was completed", (unsigned)i);
    HOST_CHECK(Of->ReaderContext == NULL);

    Smb2ChannelInitialize(Of);
    Completed = 0;
    HOST_CHECK(StartWatch(&Watch, RX_CONTEXT_FLAG_ASYNC_OPERATION) == STATUS_PENDING);
    Status = ReadRecord();
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Of->ReaderContext == NULL && Reader.Irp.CancelRoutine == NULL, "0x%08X", (unsigned)Status);
    HOST_CHECK(ReaderContext.InformationToReturn == ((PSMB2_UPCALL_HEADER)ReaderRecord)->Size);
    /* a cancel that took the routine just before: the record is the reader's */
    IoAcquireCancelSpinLock(&Reader.Irp.CancelIrql);
    Smb2ChannelReadCancel((PDEVICE_OBJECT)&Device, &Reader.Irp);
    HOST_CHECK_MSG(!Of->Gone && Completed == 0, "a late cancel ends the engine");
    CloseWatch(&Watch);

    /* one reader at a time */
    Smb2ChannelDrain(Of, STATUS_CONNECTION_DISCONNECTED);
    Smb2ChannelInitialize(Of);
    Of->ReaderContext = &Watch.Context;
    Status = ReadRecord();
    HOST_CHECK_MSG(Status == STATUS_INVALID_DEVICE_STATE && Of->ReaderContext == &Watch.Context, "a second reader: 0x%08X", (unsigned)Status);
    Of->ReaderContext = NULL;
    HOST_CHECK_MSG(!Asserts, "%u assertions", (unsigned)Asserts);
}

/* The engine has room for every record that the driver makes, and what it has no room for is refused */
static VOID CheckRecordSize(VOID)
{
    static WCHAR Long[0x7FFF];
    static UCHAR Data[SMB2_RDR_MAX_DATA + 16];
    UNICODE_STRING Server = RTL_CONSTANT_STRING(L"nas"), Share = RTL_CONSTANT_STRING(L"data"), Path = { 0xFFFE, 0xFFFE, Long };
    SMB2_UPCALL_REQUEST Request = { 0 };
    PSMB2_UPCALL_ENTRY Entry = NULL;
    LUID LogonId = { 1, 0 };
    NTSTATUS Status;

    Request.Opcode = SMB2_OP_FSCTL;
    Request.LogonId = &LogonId;
    Request.Server = &Server;
    Request.Share = &Share;
    Request.Path = &Path;
    Request.Data = Data;
    Request.DataLength = Request.DataCapacity = SMB2_RDR_MAX_DATA;
    Status = Smb2ChannelBuild(&Request, &Entry);
    HOST_CHECK(Status == STATUS_SUCCESS && Entry->RecordSize <= SMB2_RDR_MAX_LONG_RECORD);
    if (Status == STATUS_SUCCESS)
        Smb2FreeEntry(Entry);
    Request.DataLength = Request.DataCapacity = SMB2_RDR_MAX_DATA + 16;
    Status = Smb2ChannelBuild(&Request, &Entry);
    HOST_CHECK_MSG(Status == STATUS_INVALID_PARAMETER, "more data than a record takes: 0x%08X", (unsigned)Status);
    if (Status == STATUS_SUCCESS)
        Smb2FreeEntry(Entry);
}

int main(void)
{
    CHAR Buffer[5];
    ULONGLONG Xid;
    NTSTATUS Status;

    Reset(TRUE, TRUE, FALSE, FALSE);
    Status = Read(FALSE, PASSIVE_LEVEL, Buffer);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && !strcmp(Buffer, "data"), "a read returned 0x%08X", (unsigned)Status);
    HOST_CHECK_MSG(!Asserts, "a read at PASSIVE_LEVEL fired %u assertions", (unsigned)Asserts);
    HOST_CHECK_MSG(!UnlockedSets, "the waiter was woken after it could free its entry");

    Reset(TRUE, TRUE, TRUE, FALSE);
    Status = Read(FALSE, PASSIVE_LEVEL, Buffer);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "a read with a user APC queued returned 0x%08X", (unsigned)Status);

    Reset(TRUE, TRUE, TRUE, TRUE);
    Status = Read(TRUE, APC_LEVEL, Buffer);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && !strcmp(Buffer, "data"), "a paging read returned 0x%08X", (unsigned)Status);
    HOST_CHECK_MSG(!Asserts, "a paging read fired %u assertions", (unsigned)Asserts);

    Reset(TRUE, FALSE, FALSE, TRUE);
    Status = Read(FALSE, PASSIVE_LEVEL, Buffer);
    HOST_CHECK_MSG(Status == STATUS_CANCELLED, "a read of a thread that ends returned 0x%08X", (unsigned)Status);
    HOST_CHECK_MSG(Fetch(&Xid) == SMB2_OP_CANCEL, "the engine was not told that the read is gone");
    HOST_CHECK(IsListEmpty(&Channel.InFlight) && IsListEmpty(&Channel.Queue));

    Reset(TRUE, FALSE, FALSE, FALSE);
    Status = Read(TRUE, APC_LEVEL, Buffer);
    HOST_CHECK_MSG(Status == STATUS_IO_TIMEOUT, "a paging read without an answer returned 0x%08X", (unsigned)Status);

    Reset(FALSE, FALSE, FALSE, FALSE);
    Status = Read(FALSE, PASSIVE_LEVEL, Buffer);
    HOST_CHECK_MSG(Status == STATUS_IO_TIMEOUT, "a read nobody fetched returned 0x%08X", (unsigned)Status);
    HOST_CHECK(IsListEmpty(&Channel.Queue));
    Smb2ChannelDrain(&Channel, STATUS_CONNECTION_DISCONNECTED);

    CheckStart();
    CheckWatches();
    CheckCancelledLocks();
    CheckLateCancel();
    CheckAbandonedClose();
    CheckPrivilege();
    CheckReader();
    CheckRecordSize();
    HOST_CHECK_MSG(HostPoolAllocations == HostPoolFrees, "%u allocations, %u frees", (unsigned)HostPoolAllocations,
                   (unsigned)HostPoolFrees);
    return HOST_CHECK_DONE();
}
