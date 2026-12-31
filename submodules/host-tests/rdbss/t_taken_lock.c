/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A queued or refused request is answered once and holds no lock by then, and a query of a file may wait
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma GCC diagnostic ignored "-Wincompatible-pointer-types"
#include "sdk/lib/drivers/rxce/rxce.c"
#include "sdk/lib/drivers/rdbsslib/rdbss.c"
#include <hostrt.h>

static ERESOURCE FcbLock, PagingLock;
static PERESOURCE Taken;
static int Held;
static ULONG Queued, Completed, Asked;
static NTSTATUS Answer;
static PWORKER_THREAD_ROUTINE Worker;
static PVOID WorkerContext;
static BOOLEAN Repost, WorkerFirst;

static MINIRDR_DISPATCH Dispatch;
static RDBSS_DEVICE_OBJECT Device;
static RDBSS_SCAVENGER Scavenger;
static SRV_CALL Server;
static NET_ROOT NetRoot;
static SRV_OPEN SrvOpen;
static FOBX Fobx;
static NON_PAGED_FCB NonPaged;
static FCB Fcb;
static FILE_OBJECT FileObject;
static IO_STACK_LOCATION Stack;
static IRP Irp;
static RX_CONTEXT Context;
static LARGE_INTEGER LockLength;
static ULONGLONG Buffer[64];

static BOOLEAN Take(PERESOURCE Resource, BOOLEAN Wait)
{
    if (Resource == Taken)
    {
        if (!Wait)
            return FALSE;
        Taken = NULL;
    }
    Held++;
    return TRUE;
}

BOOLEAN NTAPI ExAcquireResourceExclusiveLite(PERESOURCE Resource, BOOLEAN Wait) { return Take(Resource, Wait); }
BOOLEAN NTAPI ExAcquireResourceSharedLite(PERESOURCE Resource, BOOLEAN Wait) { return Take(Resource, Wait); }
BOOLEAN NTAPI ExAcquireSharedWaitForExclusive(PERESOURCE Resource, BOOLEAN Wait) { return Take(Resource, Wait); }
VOID NTAPI ExReleaseResourceLite(PERESOURCE Resource)
{
    HOST_CHECK_MSG(Completed == 0, "a lock was released after the request was answered");
    Held--;
}
VOID NTAPI ExConvertExclusiveToSharedLite(PERESOURCE Resource) { }
BOOLEAN NTAPI ExIsResourceAcquiredExclusiveLite(PERESOURCE Resource) { return Held != 0; }
ULONG NTAPI ExIsResourceAcquiredSharedLite(PERESOURCE Resource) { return Held; }

VOID NTAPI ExQueueWorkItem(PWORK_QUEUE_ITEM Item, WORK_QUEUE_TYPE Queue)
{
    Queued++;
    Worker = Item->WorkerRoutine;
    WorkerContext = Item->Parameter;
    if (WorkerFirst)
    {
        SetFlag(Context.Flags, RX_CONTEXT_FLAG_CANCELLED);
        Worker(WorkerContext);
    }
}

static PIRP TopLevel;
PIRP NTAPI IoGetTopLevelIrp(VOID) { return TopLevel; }
VOID NTAPI IoSetTopLevelIrp(PIRP Request) { TopLevel = Request; }

VOID NTAPI IofCompleteRequest(PIRP Request, CCHAR Boost)
{
    HOST_CHECK(Request == &Irp && Held == 0);
    Completed++;
    Answer = Request->IoStatus.Status;
}

BOOLEAN NTAPI IoIsOperationSynchronous(PIRP Request)
{
    return BooleanFlagOn(Request->Flags, IRP_SYNCHRONOUS_API) || BooleanFlagOn(FileObject.Flags, FO_SYNCHRONOUS_IO);
}

VOID NTAPI IoGetStackLimits(PULONG_PTR LowLimit, PULONG_PTR HighLimit)
{
    *LowLimit = 0;
    *HighLimit = ~(ULONG_PTR)0;
}

static LONG Contexts;
static PVOID NTAPI Allocate(POOL_TYPE Type, SIZE_T Bytes, ULONG Tag) { Contexts++; return calloc(1, Bytes); }
static VOID NTAPI Free(PVOID Memory) { Contexts--; free(Memory); }

BOOLEAN NTAPI FsRtlCheckLockForReadAccess(PFILE_LOCK FileLock, PIRP Request) { return TRUE; }
BOOLEAN NTAPI FsRtlCheckLockForWriteAccess(PFILE_LOCK FileLock, PIRP Request) { return TRUE; }

VOID NTAPI CcFlushCache(PSECTION_OBJECT_POINTERS Pointers, PLARGE_INTEGER Offset, ULONG Length, PIO_STATUS_BLOCK Result)
{
    Result->Status = STATUS_SUCCESS;
}

BOOLEAN NTAPI FsRtlIsNtstatusExpected(NTSTATUS Status)
{
    return Status != STATUS_ACCESS_VIOLATION && Status != STATUS_DATATYPE_MISALIGNMENT;
}

/* What is wrong with the buffer of the caller, and whether a list describes it */
static NTSTATUS BufferFault;
static LONG Lists;

PMDL NTAPI IoAllocateMdl(PVOID Address, ULONG Length, BOOLEAN Secondary, BOOLEAN Charge, PIRP Request)
{
    static MDL List;

    if (BufferFault == STATUS_INSUFFICIENT_RESOURCES)
        return NULL;
    Lists++;
    RtlZeroMemory(&List, sizeof(List));
    Request->MdlAddress = &List;
    return &List;
}

VOID NTAPI IoFreeMdl(PMDL List)
{
    HOST_CHECK_MSG(List != NULL, "a list that was never made is freed");
    Lists -= List != NULL;
}

VOID NTAPI MmProbeAndLockPages(PMDL List, KPROCESSOR_MODE Mode, LOCK_OPERATION Operation)
{
    ExRaiseStatus(BufferFault);
}

PVOID NTAPI MmMapLockedPagesSpecifyCache(PMDL List, KPROCESSOR_MODE Mode, MEMORY_CACHING_TYPE Type, PVOID Address,
                                         ULONG BugCheck, ULONG Priority)
{
    return NULL;
}

static NTSTATUS NTAPI Ask(PRX_CONTEXT RxContext)
{
    Asked++;
    if (Repost && Asked == 1)
        RxContext->PostRequest = TRUE;
    return STATUS_SUCCESS;
}

static VOID Prepare(UCHAR Major, UCHAR Minor, PERESOURCE Resource, BOOLEAN Wait)
{
    ZeroAndInitializeNodeType(&Context, RDBSS_NTC_RX_CONTEXT, sizeof(Context));
    RtlZeroMemory(&Stack, sizeof(Stack));
    RtlZeroMemory(&Irp, sizeof(Irp));
    RtlZeroMemory(&Fobx, sizeof(Fobx));
    Taken = Resource;
    Held = 0;
    Queued = Completed = Asked = 0;
    Worker = NULL;
    Stack.MajorFunction = Major;
    Stack.MinorFunction = Minor;
    Stack.FileObject = &FileObject;
    Irp.Tail.Overlay.CurrentStackLocation = &Stack;
    Irp.Tail.Overlay.Thread = PsGetCurrentThread();
    Irp.AssociatedIrp.SystemBuffer = Buffer;
    Irp.UserBuffer = Buffer;
    Fobx.pSrvOpen = (PMRX_SRV_OPEN)&SrvOpen;
    Context.MajorFunction = Major;
    Context.MinorFunction = Minor;
    Context.CurrentIrp = &Irp;
    Context.CurrentIrpSp = &Stack;
    Context.ReferenceCount = 2;
    Context.RxDeviceObject = &Device;
    Context.Flags = Wait ? RX_CONTEXT_FLAG_WAIT : 0;
    Context.pFcb = (PMRX_FCB)&Fcb;
    Context.pFobx = (PMRX_FOBX)&Fobx;
    Context.pRelevantSrvOpen = (PMRX_SRV_OPEN)&SrvOpen;
}

static VOID Request(PCSTR Name, PRX_DISPATCH Routine)
{
    NTSTATUS Status;

    Context.ResumeRoutine = Routine;
    Context.PendingReturned = TRUE;
    Status = Routine(&Context, &Irp);
    HOST_CHECK_MSG(Status == STATUS_PENDING, "%s returned 0x%08X", Name, (unsigned)Status);
    HOST_CHECK_MSG(Held == 0, "%s kept %d locks", Name, Held);
    HOST_CHECK_MSG(Queued == 1, "%s was queued %u times", Name, (unsigned)Queued);
    HOST_CHECK_MSG(BooleanFlagOn(Stack.Control, SL_PENDING_RETURNED), "%s was not marked pending", Name);
    HOST_CHECK(Completed == 0);
    if (Worker == NULL)
        return;
    Worker(WorkerContext);
    HOST_CHECK_MSG(Completed == 1 && Answer == STATUS_SUCCESS, "%s was answered %u times, 0x%08X", Name,
                   (unsigned)Completed, (unsigned)Answer);
    HOST_CHECK_MSG(Queued == 1 && Held == 0, "%s: queued %u times, %d locks", Name, (unsigned)Queued, Held);
}

/* A cancelled request does not wait for the FCB: the worker is done before the thread that queued it goes on */
static VOID Cancelled(PCSTR Name, PRX_DISPATCH Routine)
{
    NTSTATUS Status;

    WorkerFirst = TRUE;
    Context.ResumeRoutine = Routine;
    Context.PendingReturned = TRUE;
    Status = Routine(&Context, &Irp);
    WorkerFirst = FALSE;
    HOST_CHECK_MSG(Status == STATUS_PENDING && Queued == 1, "%s returned 0x%08X, queued %u times", Name,
                   (unsigned)Status, (unsigned)Queued);
    HOST_CHECK_MSG(Completed == 1 && Answer == STATUS_CANCELLED, "%s was answered %u times, 0x%08X", Name,
                   (unsigned)Completed, (unsigned)Answer);
    HOST_CHECK_MSG(Held == 0 && Context.AcquireReleaseFcbTrackerX == 0, "%s kept %d locks", Name, Held);
}

static VOID Query(FILE_INFORMATION_CLASS Class, ULONG Length)
{
    Prepare(IRP_MJ_QUERY_INFORMATION, 0, &FcbLock, FALSE);
    Stack.Parameters.QueryFile.FileInformationClass = Class;
    Stack.Parameters.QueryFile.Length = Length;
    Request("a query", RxCommonQueryInformation);
}

static VOID Set(FILE_INFORMATION_CLASS Class, ULONG Length, PERESOURCE Resource)
{
    RtlZeroMemory(Buffer, sizeof(Buffer));
    Prepare(IRP_MJ_SET_INFORMATION, 0, Resource, FALSE);
    Stack.Parameters.SetFile.FileInformationClass = Class;
    Stack.Parameters.SetFile.Length = Length;
    Request(Resource == &FcbLock ? "a change, file taken," : "a change, table taken,", RxCommonSetInformation);
}

static VOID MayWait(UCHAR Major, ULONG IrpFlags, ULONG FileFlags, BOOLEAN Expected)
{
    BOOLEAN Refused;

    Prepare(Major, 0, &FcbLock, FALSE);
    Irp.Flags = IrpFlags;
    FileObject.Flags = FileFlags;
    Stack.Parameters.QueryFile.FileInformationClass = FileAttributeTagInformation;
    Stack.Parameters.QueryFile.Length = sizeof(FILE_ATTRIBUTE_TAG_INFORMATION);
    RxFsdCommonDispatch(&RxFsdDispatchVector[0], Major, &Stack, &FileObject, &Irp, &Device);
    Refused = Queued != 0;
    HOST_CHECK_MSG(Refused == !Expected, "major %u, flags %x: %s", Major, (unsigned)IrpFlags,
                   Refused ? "queued" : "waited");
    if (Worker != NULL)
        Worker(WorkerContext);
    HOST_CHECK_MSG(Completed == 1 && Held == 0, "major %u was answered %u times", Major, (unsigned)Completed);
    FileObject.Flags = 0;
}

/* The dispatcher or a worker answers what a routine refuses by raising it */
static VOID Refused(PCSTR Name, BOOLEAN Queue, NTSTATUS Expected)
{
    NTSTATUS Raised = STATUS_SUCCESS;
    LONG Before = Contexts;

    Irp.Flags = IRP_NOCACHE | (Queue ? 0 : IRP_SYNCHRONOUS_API);
    _SEH2_TRY
    {
        RxFsdCommonDispatch(&RxFsdDispatchVector[0], Stack.MajorFunction, &Stack, &FileObject, &Irp, &Device);
        if (Worker != NULL)
            Worker(WorkerContext);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Raised = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    HOST_CHECK_MSG(Raised == STATUS_SUCCESS, "%s: 0x%08X leaves the driver", Name, (unsigned)Raised);
    HOST_CHECK_MSG(Completed == 1 && Answer == Expected, "%s was answered %u times, 0x%08X", Name, (unsigned)Completed,
                   (unsigned)Answer);
    HOST_CHECK_MSG(Held == 0, "%s kept %d locks", Name, Held);
    HOST_CHECK_MSG(Contexts == Before, "%s kept %d contexts", Name, (int)(Contexts - Before));
    HOST_CHECK_MSG(Lists == 0 && Irp.MdlAddress == NULL, "%s kept %d lists", Name, (int)Lists);
    Contexts = Before;
    Lists = 0;
}

/* A request is cancelled before a worker had room for it */
static VOID Overflowed(WORK_QUEUE_TYPE Queue, ULONG QueueFlag)
{
    LONG Before = Contexts;
    PRX_CONTEXT Waiting;

    Prepare(IRP_MJ_FLUSH_BUFFERS, 0, NULL, FALSE);
    Waiting = RxCreateRxContext(&Irp, &Device, 0);
    SetFlag(Waiting->Flags, QueueFlag);
    InsertTailList(&Device.OverflowQueue[Queue], &Waiting->OverflowListEntry);
    Device.OverflowQueueCount[Queue] = 1;
    HOST_CHECK(RxCancelOperationInOverflowQueue(Waiting));
    HOST_CHECK(Completed == 1 && Answer == STATUS_CANCELLED);
    HOST_CHECK(IsListEmpty(&Device.OverflowQueue[Queue]) && Device.OverflowQueueCount[Queue] == 0);
    HOST_CHECK_MSG(Contexts == Before, "queue %d kept %d contexts", (int)Queue, (int)(Contexts - Before));
    Contexts = Before;
}

/* The buffer is locked, but there is no room to map it: this is no empty listing */
static VOID Unmapped(VOID)
{
    MDL List = { .MdlFlags = MDL_PAGES_LOCKED };
    LONG Before = Contexts;

    Prepare(IRP_MJ_DIRECTORY_CONTROL, IRP_MN_QUERY_DIRECTORY, NULL, FALSE);
    Stack.Parameters.QueryDirectory.Length = 512;
    Irp.MdlAddress = &List;
    Irp.Flags = IRP_SYNCHRONOUS_API;
    RxFsdCommonDispatch(&RxFsdDispatchVector[0], Stack.MajorFunction, &Stack, &FileObject, &Irp, &Device);
    HOST_CHECK(Asked == 0 && Completed == 1 && Held == 0 && Contexts == Before);
    HOST_CHECK_MSG(Answer == STATUS_INSUFFICIENT_RESOURCES, "a listing without room was answered 0x%08X", (unsigned)Answer);
    HOST_CHECK_MSG(Irp.IoStatus.Information == 0, "a listing without room has %u bytes", (unsigned)Irp.IoStatus.Information);
}

static VOID BadBuffer(NTSTATUS Fault, NTSTATUS Expected)
{
    static const UCHAR Majors[] = { IRP_MJ_READ, IRP_MJ_WRITE, IRP_MJ_DIRECTORY_CONTROL, IRP_MJ_DIRECTORY_CONTROL };
    static const PCSTR Names[] = { "a read", "a write", "a listing", "a watch" };
    ULONG Case, Busy;

    BufferFault = Fault;
    for (Case = 0; Case < RTL_NUMBER_OF(Majors); Case++)
    {
        for (Busy = 0; Busy < 2; Busy++)
        {
            Prepare(Majors[Case], Case == 2 ? IRP_MN_QUERY_DIRECTORY : Case == 3 ? IRP_MN_NOTIFY_CHANGE_DIRECTORY : 0,
                    Busy ? &FcbLock : NULL, FALSE);
            if (Case < 2)
                Stack.Parameters.Read.Length = 512;
            else if (Case == 2)
                Stack.Parameters.QueryDirectory.Length = 512;
            else
                Stack.Parameters.NotifyDirectory.Length = 512;
            Refused(Names[Case], Busy, Expected);
        }
    }
    BufferFault = STATUS_SUCCESS;
}

int main(void)
{
    static WCHAR Name[] = L"\\file.txt";

    ZeroAndInitializeNodeType(&Dispatch, RDBSS_NTC_MINIRDR_DISPATCH, sizeof(Dispatch));
    Dispatch.MRxQueryFileInfo = Ask;
    Dispatch.MRxSetFileInfo = Ask;
    Dispatch.MRxFlush = Ask;
    Dispatch.MRxQueryDirectory = Ask;
    KeInitializeMutex(&RxScavengerMutex, 0);
    KeInitializeMutex(&RxSerializationMutex, 0);
    KeInitializeEvent(&Scavenger.ScavengeEvent, SynchronizationEvent, TRUE);
    InitializeListHead(&Scavenger.ClosePendingFobxsList);
    Device.pRdbssScavenger = &Scavenger;
    Server.RxDeviceObject = &Device;
    NetRoot.Type = NET_ROOT_DISK;
    NetRoot.pSrvCall = (PMRX_SRV_CALL)&Server;
    InitializeListHead(&NetRoot.PurgeSyncronizationContext.ContextsAwaitingPurgeCompletion);
    Fcb.Header.NodeTypeCode = RDBSS_NTC_STORAGE_TYPE_FILE;
    Fcb.Header.Resource = &FcbLock;
    Fcb.Header.PagingIoResource = &PagingLock;
    ZeroAndInitializeNodeType(&NonPaged, RDBSS_NTC_NONPAGED_FCB, sizeof(NonPaged));
    Fcb.NonPaged = Fcb.CopyOfNonPaged = &NonPaged;
    NonPaged.FcbBackPointer = &Fcb;
    Fcb.MRxDispatch = &Dispatch;
    Fcb.NetRoot = &NetRoot;
    Fcb.pNetRoot = (PMRX_NET_ROOT)&NetRoot;
    FileObject.FsContext = &Fcb;
    FileObject.FsContext2 = &Fobx;
    FileObject.SectionObjectPointer = &NonPaged.SectionObjectPointers;
    RtlInitUnicodeString(&FileObject.FileName, Name);
    RxContextLookasideList.L.Allocate = Allocate;
    RxContextLookasideList.L.Free = Free;
    RxContextLookasideList.L.Size = sizeof(RX_CONTEXT);
    InitializeListHead(&RxActiveContexts);
    InitializeListHead(&Device.OverflowQueue[CriticalWorkQueue]);
    InitializeListHead(&Device.OverflowQueue[DelayedWorkQueue]);
    ExInitializeFastMutex(&RxContextPerFileSerializationMutex);
    RxFileSystemDeviceObject = &Device;
    Device.StartStopContext.State = RDBSS_STARTED;

    Query(FileAttributeTagInformation, sizeof(FILE_ATTRIBUTE_TAG_INFORMATION));
    HOST_CHECK(Asked == 1);
    Query(FilePositionInformation, sizeof(FILE_POSITION_INFORMATION));

    Set(FileBasicInformation, sizeof(FILE_BASIC_INFORMATION), &FcbLock);
    Set(FileDispositionInformation, sizeof(FILE_DISPOSITION_INFORMATION), &FcbLock);
    Set(FileDispositionInformation, sizeof(FILE_DISPOSITION_INFORMATION), &NetRoot.FcbTable.TableLock);

    Prepare(IRP_MJ_FLUSH_BUFFERS, 0, &FcbLock, FALSE);
    Request("a flush", RxCommonFlushBuffers);

    Prepare(IRP_MJ_LOCK_CONTROL, IRP_MN_UNLOCK_ALL, &FcbLock, FALSE);
    Stack.Parameters.LockControl.Length = &LockLength;
    Request("an unlock", RxCommonLockControl);

    Prepare(IRP_MJ_DIRECTORY_CONTROL, IRP_MN_QUERY_DIRECTORY, &FcbLock, FALSE);
    Request("a listing", RxCommonDirectoryControl);
    Prepare(IRP_MJ_DIRECTORY_CONTROL, IRP_MN_QUERY_DIRECTORY, NULL, TRUE);
    Repost = TRUE;
    Request("a listing sent back", RxCommonDirectoryControl);
    Prepare(IRP_MJ_DIRECTORY_CONTROL, IRP_MN_QUERY_DIRECTORY, NULL, TRUE);
    Cancelled("a listing sent back", RxCommonDirectoryControl);
    Prepare(IRP_MJ_SET_INFORMATION, 0, NULL, TRUE);
    Stack.Parameters.SetFile.FileInformationClass = FileBasicInformation;
    Stack.Parameters.SetFile.Length = sizeof(FILE_BASIC_INFORMATION);
    Cancelled("a change sent back", RxCommonSetInformation);
    Repost = FALSE;
    Prepare(IRP_MJ_SET_INFORMATION, 0, NULL, FALSE);
    Stack.Parameters.SetFile.FileInformationClass = FileLinkInformation;
    Stack.Parameters.SetFile.Length = sizeof(FILE_LINK_INFORMATION);
    Cancelled("a link", RxCommonSetInformation);

    Fcb.Header.FileSize.QuadPart = Fcb.Header.ValidDataLength.QuadPart = 4096;
    Fcb.Header.AllocationSize.QuadPart = 4096;
    Fcb.CachedNetRootType = NET_ROOT_DISK;
    BadBuffer(STATUS_ACCESS_VIOLATION, STATUS_INVALID_USER_BUFFER);
    BadBuffer(STATUS_WORKING_SET_QUOTA, STATUS_WORKING_SET_QUOTA);
    BadBuffer(STATUS_INSUFFICIENT_RESOURCES, STATUS_INSUFFICIENT_RESOURCES);
    Unmapped();
    SetFlag(SrvOpen.Flags, SRVOPEN_FLAG_FILE_DELETED);
    Prepare(IRP_MJ_FLUSH_BUFFERS, 0, NULL, FALSE);
    Refused("a flush of a deleted file", FALSE, STATUS_FILE_DELETED);
    Prepare(IRP_MJ_FLUSH_BUFFERS, 0, &FcbLock, FALSE);
    Refused("a queued flush of a deleted file", TRUE, STATUS_FILE_DELETED);
    ClearFlag(SrvOpen.Flags, SRVOPEN_FLAG_FILE_DELETED);

    Overflowed(CriticalWorkQueue, RX_CONTEXT_FLAG_FSP_CRITICAL_OVERFLOW_QUEUE);
    Overflowed(DelayedWorkQueue, RX_CONTEXT_FLAG_FSP_DELAYED_OVERFLOW_QUEUE);

    MayWait(IRP_MJ_QUERY_INFORMATION, 0, 0, TRUE);
    MayWait(IRP_MJ_QUERY_INFORMATION, IRP_SYNCHRONOUS_API, 0, TRUE);
    MayWait(IRP_MJ_QUERY_INFORMATION, 0, FO_SYNCHRONOUS_IO, TRUE);
    MayWait(IRP_MJ_FLUSH_BUFFERS, 0, 0, FALSE);
    MayWait(IRP_MJ_FLUSH_BUFFERS, 0, FO_SYNCHRONOUS_IO, TRUE);
    return HOST_CHECK_DONE();
}
