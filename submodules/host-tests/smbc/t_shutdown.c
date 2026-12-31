/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The files of the shares are written out before the system stops, and those of a drive before it goes away
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma GCC diagnostic ignored "-Wincompatible-pointer-types"
#include "drivers/filesystems/mrxsmb/driver.c"
#include "drivers/filesystems/mrxsmb/channel.c"
#include <hostrt.h>

static struct { RDBSS_DEVICE_OBJECT Rdbss; SMB2_DEVICE_EXTENSION Extension; } Device;
static RX_PREFIX_TABLE Names;
static SRV_CALL Servers[2];
static NET_ROOT Shares[3];
static V_NET_ROOT Users[3];
static FCB Files[8];
static NON_PAGED_FCB Sections[8];
static NTSTATUS Answers[8];
static ULONG Flushes[8], Held, Asserts, Completions, Allocations, Limit = ~0u, Dispatched;
static NTSTATUS RequestStatus;
static BOOLEAN RequestDone;

VOID NTAPI RtlAssert(PVOID FailedAssertion, PVOID FileName, ULONG LineNumber, PCHAR Message) { Asserts++; }
PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE Type, SIZE_T Bytes, ULONG Tag) { if (Allocations >= Limit) return NULL; Allocations++; return malloc(Bytes); }
VOID NTAPI ExFreePoolWithTag(PVOID Memory, ULONG Tag) { Allocations--; free(Memory); }
VOID NTAPI ExFreePool(PVOID Memory) { Allocations--; free(Memory); }

NTSTATUS NTAPI RxFsdDispatch(PRDBSS_DEVICE_OBJECT RxDeviceObject, PIRP Irp)
{
    Dispatched++;
    return Irp->IoStatus.Status = STATUS_INVALID_DEVICE_REQUEST;
}

VOID FASTCALL IofCompleteRequest(PIRP Irp, CCHAR Boost) { RequestDone = TRUE; RequestStatus = Irp->IoStatus.Status; }

BOOLEAN RxpAcquirePrefixTableLockShared(PRX_PREFIX_TABLE Table, BOOLEAN Wait, BOOLEAN Process) { return ExAcquireResourceSharedLite(&Table->TableLock, Wait); }
VOID RxpReleasePrefixTableLock(PRX_PREFIX_TABLE Table, BOOLEAN Process) { ExReleaseResourceLite(&Table->TableLock); }

static BOOLEAN TablesFree(VOID)
{
    ULONG i;

    if (Names.TableLock.ActiveCount != 0)
        return FALSE;
    for (i = 0; i < RTL_NUMBER_OF(Shares); i++)
    {
        if (Shares[i].FcbTable.TableLock.ActiveCount != 0)
            return FALSE;
    }
    return TRUE;
}

NTSTATUS __RxAcquireFcb(PFCB Fcb, PRX_CONTEXT Context, ULONG Mode, ULONG Line, PCSTR File, ULONG Serial)
{
    HOST_CHECK_MSG(TablesFree(), "a file is waited for with a table held");
    HOST_CHECK_MSG(KeAreApcsDisabled(), "the thread can be suspended with a file locked");
    HOST_CHECK(Mode == FCB_MODE_EXCLUSIVE && Context == NULL && Held == 0);
    Held = 1 + (ULONG)(Fcb - Files);
    return STATUS_SUCCESS;
}

VOID __RxReleaseFcb(PRX_CONTEXT Context, PMRX_FCB Fcb, ULONG Line, PCSTR File, ULONG Serial)
{
    HOST_CHECK(Held == 1 + (ULONG)((PFCB)Fcb - Files));
    Held = 0;
}

VOID RxpTrackReference(ULONG TraceType, PCSTR FileName, ULONG Line, PVOID Instance) { }
BOOLEAN RxpTrackDereference(ULONG TraceType, PCSTR FileName, ULONG Line, PVOID Instance) { return TRUE; }
LONG RxpReferenceNetFcb(PFCB Fcb) { HOST_CHECK(!TablesFree()); return InterlockedIncrement((volatile LONG *)&Fcb->NodeReferenceCount); }

BOOLEAN RxpDereferenceAndFinalizeNetFcb(PFCB Fcb, PRX_CONTEXT Context, BOOLEAN Recursive, BOOLEAN Force)
{
    HOST_CHECK(Held == 1 + (ULONG)(Fcb - Files) && Context == NULL && !Recursive && !Force);
    Fcb->NodeReferenceCount--;
    if (Fcb != &Files[2])
        return FALSE;
    Held = 0;
    return TRUE;
}

NTSTATUS RxFlushFcbInSystemCache(PFCB Fcb, BOOLEAN SynchronizeWithLazyWriter)
{
    ULONG i = (ULONG)(Fcb - Files);

    HOST_CHECK_MSG(Held == 1 + i, "file %u is written without its lock", (unsigned)i);
    HOST_CHECK_MSG(Fcb->NodeReferenceCount == 2, "file %u can go away while it is written", (unsigned)i);
    HOST_CHECK_MSG(!IsListEmpty(&Device.Extension.Channel.Queue), "file %u is written after the engine was given up", (unsigned)i);
    Flushes[i]++;
    return Answers[i];
}

static VOID Answered(PVOID Context, NTSTATUS Status, ULONG Information, PVOID Data, ULONG DataLength)
{
    HOST_CHECK_MSG(Status == STATUS_CONNECTION_DISCONNECTED, "a waiting request ended with 0x%08X", (unsigned)Status);
    Completions++;
}

static NTSTATUS Ask(ULONG Opcode)
{
    static const LUID LogonId = { 1, 0 };
    SMB2_UPCALL_REQUEST Request;

    RtlZeroMemory(&Request, sizeof(Request));
    Request.Opcode = Opcode;
    Request.LogonId = &LogonId;
    Request.DataCapacity = 4;
    return Smb2ChannelSend(&Device.Extension.Channel, &Request, Answered, NULL);
}

static VOID AddName(PRX_PREFIX_ENTRY Entry, PVOID Record)
{
    Entry->ContainingRecord = Record;
    InsertTailList(&Names.MemberQueue, &Entry->MemberQLinks);
}

static VOID AddFile(ULONG i, ULONG Share, ULONG Bucket, NODE_TYPE_CODE Type)
{
    Files[i].Header.NodeTypeCode = Type;
    Files[i].NodeReferenceCount = 1;
    Files[i].NonPaged = &Sections[i];
    Files[i].VNetRoot = &Users[Share];
    InsertTailList(&Shares[Share].FcbTable.HashBuckets[Bucket], &Files[i].FcbTableEntry.HashLinks);
}

static VOID Build(VOID)
{
    ULONG i, Bucket;

    RtlZeroMemory(&Device, sizeof(Device));
    RtlZeroMemory(&Names, sizeof(Names));
    RtlZeroMemory(Servers, sizeof(Servers));
    RtlZeroMemory(Shares, sizeof(Shares));
    RtlZeroMemory(Users, sizeof(Users));
    RtlZeroMemory(Files, sizeof(Files));
    RtlZeroMemory(Sections, sizeof(Sections));
    RtlZeroMemory(Answers, sizeof(Answers));
    RtlZeroMemory(Flushes, sizeof(Flushes));
    Held = Asserts = Completions = Dispatched = 0;
    RequestDone = FALSE;
    MrxsmbDevice = &Device.Rdbss;
    Device.Rdbss.pRxNetNameTable = &Names;
    Device.Extension.State = SMB2_RDR_STATE_STARTED;
    Smb2ChannelInitialize(&Device.Extension.Channel);
    InitializeListHead(&Names.MemberQueue);
    for (i = 0; i < RTL_NUMBER_OF(Servers); i++)
    {
        Servers[i].NodeTypeCode = RDBSS_NTC_SRVCALL;
        AddName(&Servers[i].PrefixEntry, &Servers[i]);
    }
    for (i = 0; i < RTL_NUMBER_OF(Shares); i++)
    {
        Shares[i].NodeTypeCode = RDBSS_NTC_NETROOT;
        Shares[i].pSrvCall = (PMRX_SRV_CALL)&Servers[i / 2];
        Shares[i].FcbTable.NumberOfBuckets = RX_FCB_TABLE_NUMBER_OF_HASH_BUCKETS;
        for (Bucket = 0; Bucket < RX_FCB_TABLE_NUMBER_OF_HASH_BUCKETS; Bucket++)
            InitializeListHead(&Shares[i].FcbTable.HashBuckets[Bucket]);
        AddName(&Shares[i].PrefixEntry, &Shares[i]);
        Users[i].NodeTypeCode = RDBSS_NTC_V_NETROOT;
        Users[i].pNetRoot = (PMRX_NET_ROOT)&Shares[i];
        AddName(&Users[i].PrefixEntry, &Users[i]);
    }
    /* cached, mapped and closed already on two shares of a server, and one of another server */
    AddFile(0, 0, 0, RDBSS_NTC_STORAGE_TYPE_FILE);
    AddFile(1, 0, 0, RDBSS_NTC_STORAGE_TYPE_FILE);
    AddFile(2, 1, 31, RDBSS_NTC_STORAGE_TYPE_FILE);
    AddFile(3, 2, 7, RDBSS_NTC_STORAGE_TYPE_FILE);
    Sections[0].SectionObjectPointers.SharedCacheMap = &Sections[0];
    Sections[1].SectionObjectPointers.DataSectionObject = &Sections[1];
    Sections[2].SectionObjectPointers.DataSectionObject = &Sections[2];
    Sections[3].SectionObjectPointers.SharedCacheMap = &Sections[3];
    /* nothing in memory, a program that runs from the share, and a folder */
    AddFile(4, 0, 3, RDBSS_NTC_STORAGE_TYPE_FILE);
    AddFile(5, 0, 3, RDBSS_NTC_STORAGE_TYPE_FILE);
    Sections[5].SectionObjectPointers.ImageSectionObject = &Sections[5];
    AddFile(6, 0, 4, RDBSS_NTC_STORAGE_TYPE_DIRECTORY);
    /* the root of a share has no name in the table */
    AddFile(7, 2, 9, RDBSS_NTC_STORAGE_TYPE_FILE);
    RemoveEntryList(&Files[7].FcbTableEntry.HashLinks);
    InitializeListHead(&Files[7].FcbTableEntry.HashLinks);
    Shares[2].FcbTable.TableEntryForNull = &Files[7].FcbTableEntry;
    Sections[7].SectionObjectPointers.SharedCacheMap = &Sections[7];
}

static VOID ShutDown(VOID)
{
    static struct { IRP Irp; IO_STACK_LOCATION Stack[2]; } Request;
    ULONG Returned, i;
    UCHAR Record[256];
    NTSTATUS Status;

    RtlZeroMemory(&Request, sizeof(Request));
    Request.Irp.Tail.Overlay.CurrentStackLocation = &Request.Stack[0];
    Request.Stack[0].MajorFunction = IRP_MJ_SHUTDOWN;
    HOST_CHECK(Ask(SMB2_OP_READ) == STATUS_PENDING || !IsListEmpty(&Device.Extension.Channel.Queue));
    Status = MrxsmbFsdDispatch((PDEVICE_OBJECT)&Device, &Request.Irp);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && RequestDone && RequestStatus == STATUS_SUCCESS && Dispatched == 0,
                   "the shutdown request returned 0x%08X", (unsigned)Status);
    HOST_CHECK(TablesFree() && Held == 0);
    for (i = 0; i < RTL_NUMBER_OF(Files); i++)
        HOST_CHECK_MSG(Files[i].NodeReferenceCount == 1, "file %u has %u references", (unsigned)i, (unsigned)Files[i].NodeReferenceCount);

    /* the memory manager closes files after this, when no thread of the engine runs any more */
    HOST_CHECK_MSG(Completions == 1, "a request still waits for the engine");
    HOST_CHECK_MSG(Ask(SMB2_OP_CLOSE) == STATUS_CONNECTION_DISCONNECTED, "a close waits for the engine");
    HOST_CHECK(IsListEmpty(&Device.Extension.Channel.Queue) && IsListEmpty(&Device.Extension.Channel.InFlight));
    if (IsListEmpty(&Device.Extension.Channel.Queue) && Device.Extension.Channel.QueuedCount == 0 && Completions == 1)
    {
        Status = Smb2ChannelRead(&Device.Extension.Channel, Record, sizeof(Record), &Returned);
        HOST_CHECK_MSG(Status == STATUS_DEVICE_NOT_READY, "the engine's read returned 0x%08X", (unsigned)Status);
    }
    else
        Smb2ChannelDrain(&Device.Extension.Channel, STATUS_CONNECTION_DISCONNECTED);
    HOST_CHECK_MSG(Asserts == 0, "%u assertions", (unsigned)Asserts);
    HOST_CHECK_MSG(Allocations == 0, "%u blocks left", (unsigned)Allocations);
}

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    HOST_CHECK_MSG(FALSE, "a wait during the shutdown");
    return STATUS_TIMEOUT;
}

/* a service that is started again now does not open the channel again */
static VOID StartAgain(VOID)
{
    ULONG Version = SMB2_RDR_PROTOCOL_VERSION;
    IO_STACK_LOCATION Stack;
    RX_CONTEXT Context;
    NTSTATUS Status;
    IRP Irp;

    RtlZeroMemory(&Stack, sizeof(Stack));
    RtlZeroMemory(&Context, sizeof(Context));
    RtlZeroMemory(&Irp, sizeof(Irp));
    Irp.RequestorMode = KernelMode;
    Context.CurrentIrp = &Irp;
    Context.CurrentIrpSp = &Stack;
    Context.RxDeviceObject = &Device.Rdbss;
    Context.LowIoContext.ParamsFor.FsCtl.FsControlCode = IOCTL_SMB2_START;
    Context.LowIoContext.ParamsFor.FsCtl.pInputBuffer = &Version;
    Context.LowIoContext.ParamsFor.FsCtl.InputBufferLength = sizeof(Version);
    Status = MrxsmbDeviceControl(&Context);
    HOST_CHECK_MSG(Status == STATUS_SHUTDOWN_IN_PROGRESS, "a start returned 0x%08X", (unsigned)Status);
    HOST_CHECK(Ask(SMB2_OP_CLOSE) == STATUS_CONNECTION_DISCONNECTED);
}

#define WRITTEN(a, b, c, d, e, f, g, h) \
    HOST_CHECK_MSG(Flushes[0] == a && Flushes[1] == b && Flushes[2] == c && Flushes[3] == d && Flushes[4] == e && \
                   Flushes[5] == f && Flushes[6] == g && Flushes[7] == h, "written: %u %u %u %u %u %u %u %u", \
                   (unsigned)Flushes[0], (unsigned)Flushes[1], (unsigned)Flushes[2], (unsigned)Flushes[3], \
                   (unsigned)Flushes[4], (unsigned)Flushes[5], (unsigned)Flushes[6], (unsigned)Flushes[7])

/* the files of a drive are written out before its connection ends, and the engine goes on */
static NTSTATUS Flush(ULONG Size, ULONG LogonId, WCHAR Drive)
{
    SMB2_FLUSH_REQUEST Request = { sizeof(Request), Drive, { LogonId, 0 } };
    IO_STACK_LOCATION Stack;
    RX_CONTEXT Context;
    NTSTATUS Status;
    IRP Irp;
    ULONG i;

    RtlZeroMemory(&Stack, sizeof(Stack));
    RtlZeroMemory(&Context, sizeof(Context));
    RtlZeroMemory(&Irp, sizeof(Irp));
    Irp.RequestorMode = KernelMode;
    Context.CurrentIrp = &Irp;
    Context.CurrentIrpSp = &Stack;
    Context.RxDeviceObject = &Device.Rdbss;
    Context.LowIoContext.ParamsFor.FsCtl.FsControlCode = IOCTL_SMB2_FLUSH;
    Context.LowIoContext.ParamsFor.FsCtl.pInputBuffer = &Request;
    Context.LowIoContext.ParamsFor.FsCtl.InputBufferLength = Size;
    Ask(SMB2_OP_READ);
    HOST_CHECK(!IsListEmpty(&Device.Extension.Channel.Queue));
    FsRtlEnterFileSystem();
    Status = MrxsmbDeviceControl(&Context);
    FsRtlExitFileSystem();
    HOST_CHECK(TablesFree() && Held == 0);
    for (i = 0; i < RTL_NUMBER_OF(Files); i++)
        HOST_CHECK_MSG(Files[i].NodeReferenceCount == 1, "file %u has %u references", (unsigned)i, (unsigned)Files[i].NodeReferenceCount);
    HOST_CHECK_MSG(Completions == 0 && !IsListEmpty(&Device.Extension.Channel.Queue), "the engine was given up");
    Smb2ChannelDrain(&Device.Extension.Channel, STATUS_CONNECTION_DISCONNECTED);
    HOST_CHECK_MSG(Asserts == 0, "%u assertions", (unsigned)Asserts);
    HOST_CHECK_MSG(Allocations == 0, "%u blocks left", (unsigned)Allocations);
    return Status;
}

static VOID BuildDrives(VOID)
{
    Build();
    RtlInitUnicodeString(&Users[0].PrefixEntry.Prefix, L"\\;Z:00000000000000ab\\nas\\data");
    RtlInitUnicodeString(&Users[1].PrefixEntry.Prefix, L"\\;Y:00000000000000ab\\nas\\photos");
    RtlInitUnicodeString(&Users[2].PrefixEntry.Prefix, L"\\;z:00000000000000cd\\pc\\data");
    Users[0].LogonId.LowPart = Users[1].LogonId.LowPart = 0xab;
    Users[2].LogonId.LowPart = 0xcd;
}

static VOID FlushDrives(VOID)
{
    BuildDrives();
    HOST_CHECK(Flush(sizeof(SMB2_FLUSH_REQUEST), 0xab, L'Z') == STATUS_SUCCESS);
    WRITTEN(1, 1, 0, 0, 0, 0, 0, 0);
    BuildDrives();
    HOST_CHECK(Flush(sizeof(SMB2_FLUSH_REQUEST), 0xcd, L'Z') == STATUS_SUCCESS);
    WRITTEN(0, 0, 0, 1, 0, 0, 0, 1);

    /* a drive of nobody, a share that was reached by its name, and a request that is cut off */
    BuildDrives();
    HOST_CHECK(Flush(sizeof(SMB2_FLUSH_REQUEST), 0xcd, L'Y') == STATUS_SUCCESS);
    WRITTEN(0, 0, 0, 0, 0, 0, 0, 0);
    BuildDrives();
    RtlInitUnicodeString(&Users[0].PrefixEntry.Prefix, L"\\;:1\\nas\\data");
    HOST_CHECK(Flush(sizeof(SMB2_FLUSH_REQUEST), 0xab, L'Z') == STATUS_SUCCESS);
    WRITTEN(0, 0, 0, 0, 0, 0, 0, 0);
    BuildDrives();
    HOST_CHECK(Flush(sizeof(SMB2_FLUSH_REQUEST) - 1, 0xab, L'Z') == STATUS_INVALID_PARAMETER);
    WRITTEN(0, 0, 0, 0, 0, 0, 0, 0);

    /* the server is gone: one file is waited for */
    BuildDrives();
    Answers[0] = STATUS_IO_TIMEOUT;
    HOST_CHECK(Flush(sizeof(SMB2_FLUSH_REQUEST), 0xab, L'Z') == STATUS_SUCCESS);
    WRITTEN(1, 0, 0, 0, 0, 0, 0, 0);
}

int main(void)
{
    static const NTSTATUS Lost[] =
    {
        STATUS_IO_TIMEOUT, STATUS_CONNECTION_DISCONNECTED, STATUS_NETWORK_UNREACHABLE, STATUS_HOST_UNREACHABLE,
        STATUS_BAD_NETWORK_PATH, STATUS_NETWORK_NAME_DELETED, STATUS_CONNECTION_REFUSED, STATUS_CONNECTION_RESET
    };
    ULONG i;

    Build();
    ShutDown();
    WRITTEN(1, 1, 1, 1, 0, 0, 0, 1);
    StartAgain();

    /* one file that cannot be written does not keep the others back */
    Build();
    Answers[0] = STATUS_DISK_FULL;
    ShutDown();
    WRITTEN(1, 1, 1, 1, 0, 0, 0, 1);

    /* a server that is gone is waited for once, the other server gets its data */
    for (i = 0; i < RTL_NUMBER_OF(Lost); i++)
    {
        Build();
        Answers[0] = Lost[i];
        ShutDown();
        WRITTEN(1, 0, 0, 1, 0, 0, 0, 1);
    }

    /* no memory: the machine still shuts down */
    Build();
    Limit = 2;
    HOST_CHECK(Limit > Allocations);
    ShutDown();
    Limit = ~0u;

    /* no engine ever started */
    Build();
    RtlZeroMemory(&Names.MemberQueue, sizeof(Names.MemberQueue));
    InitializeListHead(&Names.MemberQueue);
    ShutDown();
    WRITTEN(0, 0, 0, 0, 0, 0, 0, 0);

    FlushDrives();
    return HOST_CHECK_DONE();
}
