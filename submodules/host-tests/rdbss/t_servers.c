/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A connection that fails, runs out of memory or is no longer waited for leaves nothing behind
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma GCC diagnostic ignored "-Wincompatible-pointer-types"
#include "sdk/lib/drivers/rxce/rxce.c"
#include <hostrt.h>

KMUTEX RxScavengerMutex, RxSerializationMutex;
ULONG ReadAheadGranularity;
RDBSS_DATA RxData;
PRDBSS_DEVICE_OBJECT RxFileSystemDeviceObject;

static MINIRDR_DISPATCH Dispatch;
static RDBSS_DEVICE_OBJECT Device;
static RDBSS_SCAVENGER Scavenger;
static RX_PREFIX_TABLE Table;
static RX_CONTEXT Context;
static IO_STACK_LOCATION Stack;
static IRP Irp;
static NTSTATUS Answer;
static ULONG Finalized, Resumed, User, MissingTag;
static LONG Allocations, TableHeld;
static BOOLEAN Hold;
static PMRX_SRVCALL_CALLBACK_CONTEXT Held;
static VOID (*DuringWait)(VOID);
static NTSTATUS WaitResult;
static ULONG Waits, Signals;

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE Type, SIZE_T Bytes, ULONG Tag)
{
    if (Tag == MissingTag)
        return NULL;
    Allocations++;
    return calloc(1, Bytes);
}

VOID NTAPI ExFreePoolWithTag(PVOID Memory, ULONG Tag) { Allocations--; free(Memory); }
VOID NTAPI ExFreePool(PVOID Memory) { ExFreePoolWithTag(Memory, 0); }

BOOLEAN NTAPI ExAcquireResourceExclusiveLite(PERESOURCE Resource, BOOLEAN Wait)
{
    if (Resource == &Table.TableLock)
    {
        if (TableHeld > 0 && !Wait)
            return FALSE;
        HOST_CHECK(TableHeld <= 0);
        TableHeld--;
    }
    return TRUE;
}

BOOLEAN NTAPI ExAcquireResourceSharedLite(PERESOURCE Resource, BOOLEAN Wait)
{
    HOST_CHECK(Resource == &Table.TableLock && TableHeld >= 0);
    TableHeld++;
    return TRUE;
}

VOID NTAPI ExReleaseResourceLite(PERESOURCE Resource)
{
    if (Resource != &Table.TableLock)
        return;
    HOST_CHECK(TableHeld != 0);
    TableHeld += TableHeld < 0 ? 1 : -1;
}

BOOLEAN NTAPI ExIsResourceAcquiredExclusiveLite(PERESOURCE Resource) { return Resource != &Table.TableLock || TableHeld < 0; }
ULONG NTAPI ExIsResourceAcquiredSharedLite(PERESOURCE Resource) { return Resource != &Table.TableLock || TableHeld != 0; }
NTSTATUS NTAPI ExDeleteResourceLite(PERESOURCE Resource) { return STATUS_SUCCESS; }

BOOLEAN NTAPI SeTokenIsRestricted(PACCESS_TOKEN Token) { return FALSE; }

NTSTATUS NTAPI SeQueryAuthenticationIdToken(PACCESS_TOKEN Token, PLUID LogonId)
{
    LogonId->LowPart = *(PULONG)Token;
    LogonId->HighPart = 0;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI SeQuerySessionIdToken(PACCESS_TOKEN Token, PULONG SessionId)
{
    *SessionId = 1;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI Resume(PRX_CONTEXT RxContext, PIRP Request)
{
    Resumed++;
    return STATUS_PENDING;
}

static NTSTATUS NTAPI CreateSrvCall(PMRX_SRV_CALL SrvCall, PMRX_SRVCALL_CALLBACK_CONTEXT Callback)
{
    PMRX_SRVCALLDOWN_STRUCTURE Calldown = Callback->SrvCalldownStructure;

    if (Hold)
    {
        HOST_CHECK(Held == NULL);
        Held = Callback;
        return STATUS_PENDING;
    }

    Callback->Status = Answer;
    if (!BooleanFlagOn(Calldown->RxContext->Flags, RX_CONTEXT_FLAG_ASYNC_OPERATION))
    {
        Calldown->CallBack(Callback);
        return STATUS_PENDING;
    }

    /* the worker is faster: it answers the request, and the context goes to the next one */
    Calldown->BestFinisher = Answer == STATUS_SUCCESS ? &Device : NULL;
    HOST_CHECK(RxFinishSrvCallConstruction(Calldown) == STATUS_PENDING);
    RtlZeroMemory(&Context, sizeof(Context));
    return STATUS_PENDING;
}

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    if (Object != &RxScavengerMutex && Object != &RxSerializationMutex && Resumed != 0)
    {
        HOST_CHECK_MSG(FALSE, "waits for an answer that was already given");
        exit(HOST_CHECK_DONE());
    }
    return STATUS_SUCCESS;
}

/* The answer comes, or the request is cancelled, while the open waits */
NTSTATUS NTAPI FsRtlCancellableWaitForSingleObject(PVOID Object, PLARGE_INTEGER Timeout, PIRP Request)
{
    VOID (*Hook)(VOID) = DuringWait;
    NTSTATUS Status = WaitResult;

    HOST_CHECK(TableHeld == 0 && Request == &Irp);
    Waits++;
    DuringWait = NULL;
    WaitResult = STATUS_SUCCESS;
    if (Hook != NULL)
        Hook();
    return Status;
}

LONG NTAPI KeSetEvent(PRKEVENT Event, KPRIORITY Increment, BOOLEAN Wait)
{
    Signals++;
    return 0;
}

/* a worker that is always free */
LONG NTAPI KeInsertQueue(PRKQUEUE Queue, PLIST_ENTRY Entry)
{
    PRX_WORK_QUEUE_ITEM Item = CONTAINING_RECORD(Entry, RX_WORK_QUEUE_ITEM, List);

    Item->WorkerRoutine(Item->Parameter);
    return 0;
}

LONG NTAPI KeReleaseMutex(PRKMUTEX Mutex, BOOLEAN Wait) { return 0; }
VOID RxPrePostIrp(PVOID RxContext, PIRP Request) { IoMarkIrpPending(Request); }
VOID RxpPrepareCreateContextForReuse(PRX_CONTEXT RxContext) { }

static NTSTATUS NTAPI WinnerNotify(PMRX_SRV_CALL SrvCall, BOOLEAN Primary, PVOID Recommunicate) { return STATUS_SUCCESS; }
static NTSTATUS NTAPI FinalizeSrvCall(PMRX_SRV_CALL SrvCall, BOOLEAN Force) { Finalized++; return STATUS_SUCCESS; }
static NTSTATUS NTAPI FinalizeVNetRoot(PMRX_V_NET_ROOT VNetRoot, PBOOLEAN Force) { return STATUS_SUCCESS; }
static NTSTATUS NTAPI FinalizeNetRoot(PMRX_NET_ROOT NetRoot, PBOOLEAN Force) { return STATUS_SUCCESS; }

static NTSTATUS NTAPI CreateVNetRoot(PMRX_CREATENETROOT_CONTEXT Create)
{
    Create->VirtualNetRootStatus = Create->NetRootStatus = STATUS_SUCCESS;
    Create->Callback(Create);
    return STATUS_PENDING;
}

static VOID NTAPI ExtractNetRootName(PUNICODE_STRING Path, PMRX_SRV_CALL SrvCall, PUNICODE_STRING Name, PUNICODE_STRING Rest)
{
    RtlInitUnicodeString(Name, L"\\share");
}

static NTSTATUS Open(PCWSTR Path, ULONG Flags)
{
    static ACCESS_STATE AccessState;
    static IO_SECURITY_CONTEXT Security;
    UNICODE_STRING Name, Rest;
    NTSTATUS Status;

    Resumed = 0;
    RtlZeroMemory(&Context, sizeof(Context));
    RtlZeroMemory(&Irp, sizeof(Irp));
    AccessState.SubjectSecurityContext.PrimaryToken = &User;
    Security.AccessState = &AccessState;
    NodeType(&Context) = RDBSS_NTC_RX_CONTEXT;
    Irp.Tail.Overlay.CurrentStackLocation = &Stack;
    Context.MajorFunction = IRP_MJ_CREATE;
    Context.Flags = Flags;
    Context.ReferenceCount = 2;
    Context.RxDeviceObject = &Device;
    Context.CurrentIrp = &Irp;
    Context.CurrentIrpSp = &Stack;
    Context.ResumeRoutine = Resume;
    Context.Create.NtCreateParameters.SecurityContext = &Security;
    RtlInitUnicodeString(&Name, Path);
    Status = RxFindOrConstructVirtualNetRoot(&Context, &Irp, &Name, NET_ROOT_DISK, &Rest);
    HOST_CHECK(TableHeld == 0);
    return Status;
}

static PSRV_CALL Find(PCWSTR Name)
{
    PLIST_ENTRY Entry;
    PSRV_CALL SrvCall;
    UNICODE_STRING Wanted;

    RtlInitUnicodeString(&Wanted, Name);
    for (Entry = Table.MemberQueue.Flink; Entry != &Table.MemberQueue; Entry = Entry->Flink)
    {
        SrvCall = CONTAINING_RECORD(Entry, RX_PREFIX_ENTRY, MemberQLinks)->ContainingRecord;
        if ((NodeType(SrvCall) & ~RX_SCAVENGER_MASK) == RDBSS_NTC_SRVCALL && RtlEqualUnicodeString(&SrvCall->PrefixEntry.Prefix, &Wanted, TRUE))
            return SrvCall;
    }
    return NULL;
}

/* the answer comes before the caller of the mini-redirector goes on */
static VOID CheckAsync(VOID)
{
    PSRV_CALL SrvCall;

    Answer = STATUS_SUCCESS;
    HOST_CHECK(Open(L"\\async\\share\\file", RX_CONTEXT_FLAG_ASYNC_OPERATION) == STATUS_PENDING);
    HOST_CHECK(Resumed == 1);
    SrvCall = Find(L"\\async");
    HOST_CHECK(SrvCall != NULL && SrvCall->Condition == Condition_Good);
    /* the table and the scavenger */
    HOST_CHECK_MSG(SrvCall != NULL && SrvCall->NodeReferenceCount == 2, "%d references", SrvCall != NULL ? (int)SrvCall->NodeReferenceCount : 0);
    HOST_CHECK(Open(L"\\async\\share\\file", 0) == STATUS_SUCCESS);
}

/* no memory for the share: the server keeps no reference of the open */
static VOID CheckNoShare(ULONG Tag)
{
    PSRV_CALL SrvCall;
    ULONG i;

    Answer = STATUS_SUCCESS;
    for (i = 0; i < 3; i++)
    {
        MissingTag = Tag;
        HOST_CHECK(Open(L"\\noshare\\share\\file", 0) == STATUS_INSUFFICIENT_RESOURCES);
        MissingTag = 0;
        SrvCall = Find(L"\\noshare");
        HOST_CHECK_MSG(SrvCall == NULL || SrvCall->NodeReferenceCount == 1, "%d references", SrvCall != NULL ? (int)SrvCall->NodeReferenceCount : 0);
    }
}


/* a server that is not there is forgotten at once */
static VOID CheckRefused(NTSTATUS Status)
{
    static const PCWSTR Paths[] = { L"\\gone1\\share\\file", L"\\gone2\\share\\file", L"\\gone1\\other" };
    LONG Before = Allocations;
    ULONG i;

    Answer = Status;
    Finalized = 0;
    for (i = 0; i < RTL_NUMBER_OF(Paths); i++)
    {
        HOST_CHECK(Open(Paths[i], 0) == Status);
        HOST_CHECK_MSG(Finalized == i + 1, "%u of %u servers ended", (unsigned)Finalized, (unsigned)i + 1);
        HOST_CHECK_MSG(Allocations == Before, "%d blocks stay allocated", (int)(Allocations - Before));
        HOST_CHECK(Find(L"\\gone1") == NULL && Find(L"\\gone2") == NULL);
    }
}


/* no worker can be asked to end the server */
static VOID CheckNoWorker(VOID)
{
    RxData.OurProcess = NULL;
    RxDispatcher.State = RxDispatcherInactive;
    CheckRefused(STATUS_BAD_NETWORK_PATH);
    RxData.OurProcess = IoGetCurrentProcess();
}

static VOID GiveAnswer(VOID)
{
    PMRX_SRVCALL_CALLBACK_CONTEXT Callback = Held;

    Held = NULL;
    HOST_CHECK(Callback != NULL);
    Callback->Status = Answer;
    Callback->SrvCalldownStructure->CallBack(Callback);
    HOST_CHECK(TableHeld == 0);
}

static NTSTATUS OpenHeld(PCWSTR Path, NTSTATUS Result, VOID (*Hook)(VOID))
{
    Hold = TRUE;
    Waits = Signals = 0;
    WaitResult = Result;
    DuringWait = Hook;
    return Open(Path, 0);
}

/* nobody waits for the server any more when it answers */
static VOID CheckAbandoned(NTSTATUS Status)
{
    LONG Before = Allocations;
    PSRV_CALL SrvCall;

    Answer = Status;
    Finalized = 0;
    HOST_CHECK(OpenHeld(L"\\slow\\share\\file", STATUS_CANCELLED, NULL) == STATUS_CANCELLED);
    HOST_CHECK(Waits == 1 && Held != NULL && Finalized == 0);
    SrvCall = Find(L"\\slow");
    HOST_CHECK(SrvCall != NULL && SrvCall->Condition == Condition_InTransition);

    /* so is the next one, who waits for the same answer */
    HOST_CHECK(OpenHeld(L"\\slow\\share\\file", STATUS_CANCELLED, NULL) == STATUS_CANCELLED);
    HOST_CHECK(Waits == 1 && Find(L"\\slow") == SrvCall && SrvCall->Condition == Condition_InTransition);
    HOST_CHECK(IsListEmpty(&SrvCall->TransitionWaitList));
    HOST_CHECK(!BooleanFlagOn(Context.Flags, RX_CONTEXT_FLAG_IN_SERIALIZATION_QUEUE));

    RtlFillMemory(&Context, sizeof(Context), 0xDD);
    GiveAnswer();
    HOST_CHECK_MSG(Signals == 0, "%u waits woken", (unsigned)Signals);
    HOST_CHECK_MSG(Finalized == 1, "%u servers ended", (unsigned)Finalized);
    HOST_CHECK(Find(L"\\slow") == NULL);
    HOST_CHECK_MSG(Allocations == Before, "%d blocks stay allocated", (int)(Allocations - Before));
    Hold = FALSE;
}

/* the open that made the connection is gone, another one still waits for it */
static VOID CheckOther(NTSTATUS Result)
{
    PSRV_CALL SrvCall;

    Answer = STATUS_SUCCESS;
    HOST_CHECK(OpenHeld(L"\\other\\share\\file", STATUS_CANCELLED, NULL) == STATUS_CANCELLED);
    HOST_CHECK(OpenHeld(L"\\other\\share\\file", Result, GiveAnswer) == Result);
    /* the open itself, and then the connection to the share */
    HOST_CHECK_MSG(Signals == (Result == STATUS_SUCCESS ? 2 : 1), "%u waits woken", (unsigned)Signals);
    Hold = FALSE;
    SrvCall = Find(L"\\other");
    HOST_CHECK((Result == STATUS_SUCCESS) == (SrvCall != NULL && SrvCall->Condition == Condition_Good));
}

/* the answer is faster than the cancel */
static VOID CheckTooLate(VOID)
{
    Answer = STATUS_SUCCESS;
    HOST_CHECK(OpenHeld(L"\\late\\share\\file", STATUS_CANCELLED, GiveAnswer) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Signals == 2, "%u waits woken", (unsigned)Signals);
    Hold = FALSE;
}

int main(void)
{
    PRX_WORK_QUEUE WorkQueue = &RxDispatcherWorkQueues.WorkQueue[CriticalWorkQueue];
    ULONG i;

    setvbuf(stdout, NULL, _IONBF, 0);
    NodeType(&Dispatch) = RDBSS_NTC_MINIRDR_DISPATCH;
    Dispatch.MRxCreateSrvCall = CreateSrvCall;
    Dispatch.MRxSrvCallWinnerNotify = WinnerNotify;
    Dispatch.MRxFinalizeSrvCall = FinalizeSrvCall;
    Dispatch.MRxCreateVNetRoot = CreateVNetRoot;
    Dispatch.MRxExtractNetRootName = ExtractNetRootName;
    Dispatch.MRxFinalizeVNetRoot = FinalizeVNetRoot;
    Dispatch.MRxFinalizeNetRoot = FinalizeNetRoot;
    Device.Dispatch = &Dispatch;
    Device.pRxNetNameTable = &Table;
    Device.pRdbssScavenger = &Scavenger;
    InitializeListHead(&Scavenger.SrvCallFinalizationList);
    InitializeListHead(&Scavenger.NetRootFinalizationList);
    InitializeListHead(&Scavenger.VNetRootFinalizationList);
    Scavenger.State = RDBSS_SCAVENGER_DORMANT;
    KeInitializeMutex(&RxScavengerMutex, 1);
    RxData.OurProcess = IoGetCurrentProcess();
    Table.IsNetNameTable = Table.CaseInsensitiveMatch = TRUE;
    Table.TableSize = RX_PREFIX_TABLE_DEFAULT_LENGTH;
    InitializeListHead(&Table.MemberQueue);
    for (i = 0; i < RX_PREFIX_TABLE_DEFAULT_LENGTH; i++)
        InitializeListHead(&Table.HashBuckets[i]);

    InitializeListHead(&RxSrvCalldownList);
    RxFileSystemDeviceObject = &Device;
    RxDispatcher.State = RxDispatcherActive;
    RxDispatcher.pWorkQueueDispatcher = &RxDispatcherWorkQueues;
    WorkQueue->State = RxWorkQueueActive;
    WorkQueue->NumberOfIdleWorkerThreads = MAXSHORT;

    CheckAbandoned(STATUS_BAD_NETWORK_PATH);
    CheckAbandoned(STATUS_SUCCESS);
    CheckOther(STATUS_CANCELLED);
    CheckOther(STATUS_SUCCESS);
    CheckTooLate();
    CheckAsync();
    CheckNoShare(RX_NETROOT_POOLTAG);
    CheckNoShare(RX_V_NETROOT_POOLTAG);
    CheckRefused(STATUS_BAD_NETWORK_PATH);
    CheckRefused(STATUS_IO_TIMEOUT);
    CheckNoWorker();
    return HOST_CHECK_DONE();
}
