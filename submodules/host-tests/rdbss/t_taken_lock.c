/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A queued request is answered once and holds no lock by then, and a query of a file may wait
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

static PVOID NTAPI Allocate(POOL_TYPE Type, SIZE_T Bytes, ULONG Tag) { return calloc(1, Bytes); }
static VOID NTAPI Free(PVOID Memory) { free(Memory); }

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

    MayWait(IRP_MJ_QUERY_INFORMATION, 0, 0, TRUE);
    MayWait(IRP_MJ_QUERY_INFORMATION, IRP_SYNCHRONOUS_API, 0, TRUE);
    MayWait(IRP_MJ_QUERY_INFORMATION, 0, FO_SYNCHRONOUS_IO, TRUE);
    MayWait(IRP_MJ_FLUSH_BUFFERS, 0, 0, FALSE);
    MayWait(IRP_MJ_FLUSH_BUFFERS, 0, FO_SYNCHRONOUS_IO, TRUE);
    return HOST_CHECK_DONE();
}
