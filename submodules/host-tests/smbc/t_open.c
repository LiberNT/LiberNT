/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A caller that gives up on a server does not wait for its answer
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma GCC diagnostic ignored "-Wincompatible-pointer-types"
#include "drivers/filesystems/mrxsmb/channel.c"
#include "drivers/filesystems/mrxsmb/ops.c"
#include "drivers/filesystems/mrxsmb/ops_query.c"
#include "drivers/filesystems/mrxsmb/ops_security.c"
#include <hostrt.h>

static struct { RDBSS_DEVICE_OBJECT Rdbss; SMB2_DEVICE_EXTENSION Extension; } Device;
static PSMB2_CHANNEL const Channel = &Device.Extension.Channel;
static UCHAR Record[SMB2_RDR_MAX_RECORD];
static PSMB2_UPCALL_HEADER const Header = (PSMB2_UPCALL_HEADER)Record;
static RX_CONTEXT Context;
static ULONG Opcode, Asserts;
static ULONGLONG Xid;
static BOOLEAN Fetched;

VOID NTAPI RtlAssert(PVOID FailedAssertion, PVOID FileName, ULONG LineNumber, PCHAR Message)
{
    Asserts++;
}

LONG NTAPI KeSetEvent(PRKEVENT Event, KPRIORITY Increment, BOOLEAN Wait)
{
    return InterlockedExchange((volatile LONG *)&Event->Header.SignalState, 1);
}

/* the server says nothing, and the caller cancels: what RDBSS does then */
NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable,
                                     PLARGE_INTEGER Timeout)
{
    ULONG Returned;

    if (Fetched)
    {
        HOST_CHECK(Smb2ChannelRead(Channel, Record, sizeof(Record), &Returned) == STATUS_SUCCESS);
        HOST_CHECK(Header->Opcode == Opcode);
        Xid = Header->Xid;
    }
    SetFlag(Context.Flags, RX_CONTEXT_FLAG_CANCELLED);
    if (Context.MRxCancelRoutine != NULL)
        Context.MRxCancelRoutine(&Context);
    return ((PRKEVENT)Object)->Header.SignalState ? STATUS_SUCCESS : STATUS_TIMEOUT;
}

BOOLEAN MrxsmbIsPipe(PRX_CONTEXT RxContext) { return FALSE; }

static VOID CheckCancel(PCSTR Name, ULONG Expected, NTSTATUS (NTAPI *Routine)(PRX_CONTEXT))
{
    static SMB2_SRVCALL Server;
    static SMB2_V_NET_ROOT Session = { .Session = 5 };
    static SMB2_SRV_OPEN Open = { .Session = 5, .Handle = 7 };
    static MRX_SRV_CALL SrvCall = { .Context = &Server };
    static NET_ROOT NetRoot;
    static V_NET_ROOT VNetRoot;
    static MRX_SRV_OPEN SrvOpen = { .Context = &Open };
    static UNICODE_STRING Path = RTL_CONSTANT_STRING(L"\\folder"), ServerName = RTL_CONSTANT_STRING(L"\\server");
    static FCB Fcb;
    static IO_STACK_LOCATION Stack;
    static FILE_OBJECT FileObject;
    static IRP Irp;
    static UCHAR Buffer[512];
    ULONG Returned, Round;
    NTSTATUS Status;

    RtlInitUnicodeString(&Server.Server, L"server");
    RtlInitUnicodeString(&NetRoot.PrefixEntry.Prefix, L"\\server\\share");
    RtlInitUnicodeString(&VNetRoot.PrefixEntry.Prefix, L"\\server\\share");
    SrvCall.pSrvCallName = &ServerName;
    NetRoot.pSrvCall = &SrvCall;
    NetRoot.pNetRootName = &NetRoot.PrefixEntry.Prefix;
    VNetRoot.pNetRoot = &NetRoot;
    VNetRoot.Context = &Session;
    SrvOpen.pVNetRoot = &VNetRoot;
    SrvOpen.pAlreadyPrefixedName = &Path;
    Stack.FileObject = &FileObject;
    Opcode = Expected;
    for (Round = 0; Round < 3; Round++)
    {
        RtlZeroMemory(&Context, sizeof(Context));
        Smb2ChannelInitialize(Channel);
        Context.CurrentIrp = &Irp;
        Context.CurrentIrpSp = &Stack;
        Context.RxDeviceObject = &Device.Rdbss;
        Context.pRelevantSrvOpen = &SrvOpen;
        Context.pFcb = &Fcb;
        if (Expected != SMB2_OP_CREATE)
        {
            Context.Info.Buffer = Buffer;
            Context.Info.Length = sizeof(Buffer);
            Context.Info.FileInformationClass = FileBothDirectoryInformation;
        }
        /* waiting for the engine, waiting for the server, and cancelled before either */
        Fetched = Round == 1;
        if (Round == 2)
            SetFlag(Context.Flags, RX_CONTEXT_FLAG_CANCELLED);
        Status = Routine(&Context);
        HOST_CHECK_MSG(Status == STATUS_CANCELLED, "%s, round %u: 0x%08X", Name, (unsigned)Round, (unsigned)Status);
        if (Round == 1)
        {
            HOST_CHECK(Smb2ChannelRead(Channel, Record, sizeof(Record), &Returned) == STATUS_SUCCESS);
            HOST_CHECK(Header->Opcode == SMB2_OP_CANCEL);
            HOST_CHECK(((PSMB2_UPCALL_PARAMS)(Record + Header->Params.Offset))->Cancel.Xid == Xid);
            /* the engine closes a file that nobody waits for */
            HOST_CHECK(Smb2ChannelComplete(Channel, Xid, STATUS_SUCCESS, 0, NULL, 0) == STATUS_NOT_FOUND);
        }
        HOST_CHECK(IsListEmpty(&Channel->Queue) && IsListEmpty(&Channel->InFlight) && Channel->QueuedCount == 0);
        Smb2ChannelDrain(Channel, STATUS_CONNECTION_DISCONNECTED);
    }

    /* the system must not page to a server */
    if (Expected == SMB2_OP_CREATE)
    {
        RtlZeroMemory(&Context, sizeof(Context));
        Smb2ChannelInitialize(Channel);
        Context.CurrentIrp = &Irp;
        Context.CurrentIrpSp = &Stack;
        Context.RxDeviceObject = &Device.Rdbss;
        Context.pRelevantSrvOpen = &SrvOpen;
        Context.pFcb = &Fcb;
        Stack.Flags = SL_OPEN_PAGING_FILE;
        Fetched = FALSE;
        Status = Routine(&Context);
        Stack.Flags = 0;
        HOST_CHECK_MSG(Status == STATUS_NOT_IMPLEMENTED, "a paging file: 0x%08X", (unsigned)Status);
        HOST_CHECK_MSG(Context.MRxCancelRoutine == NULL, "the engine was asked");
        Smb2ChannelDrain(Channel, STATUS_CONNECTION_DISCONNECTED);
    }
}

static NTSTATUS NTAPI QueryVolume(PRX_CONTEXT RxContext)
{
    RxContext->Info.FsInformationClass = FileFsSizeInformation;
    return MrxsmbQueryVolumeInfo(RxContext);
}

int main(void)
{
    CheckCancel("open", SMB2_OP_CREATE, MrxsmbCreate);
    CheckCancel("directory", SMB2_OP_QUERY_DIRECTORY, MrxsmbQueryDirectory);
    CheckCancel("information", SMB2_OP_QUERY_INFO, MrxsmbQueryFileInfo);
    CheckCancel("volume", SMB2_OP_QUERY_INFO, QueryVolume);
    HOST_CHECK_MSG(!Asserts, "%u assertions", (unsigned)Asserts);
    HOST_CHECK_MSG(HostPoolAllocations == HostPoolFrees, "%u allocations, %u frees", (unsigned)HostPoolAllocations,
                   (unsigned)HostPoolFrees);
    return HOST_CHECK_DONE();
}
