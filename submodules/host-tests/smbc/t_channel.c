/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A request to the SMB engine survives a queued user APC, a paging request runs at APC_LEVEL, and only the system serves the channel
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma GCC diagnostic ignored "-Wincompatible-pointer-types"
#include "drivers/filesystems/mrxsmb/channel.c"
#include <hostrt.h>

static SMB2_CHANNEL Channel;
static ULONG Asserts, UnlockedSets;
static BOOLEAN UserApcQueued, ThreadTerminating, EngineFetches, EngineAnswers;
static UCHAR Record[4096];

VOID NTAPI RtlAssert(PVOID FailedAssertion, PVOID FileName, ULONG LineNumber, PCHAR Message)
{
    Asserts++;
}

LONG NTAPI KeSetEvent(PRKEVENT Event, KPRIORITY Increment, BOOLEAN Wait)
{
    if (Event != &Channel.UpcallEvent && Channel.Lock.Owner == NULL)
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

    CheckPrivilege();
    HOST_CHECK_MSG(HostPoolAllocations == HostPoolFrees, "%u allocations, %u frees", (unsigned)HostPoolAllocations,
                   (unsigned)HostPoolFrees);
    return HOST_CHECK_DONE();
}
