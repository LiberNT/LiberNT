/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A connection to a server that is not there, or for which memory runs out, leaves nothing behind
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma GCC diagnostic ignored "-Wincompatible-pointer-types"
#include "sdk/lib/drivers/rxce/rxce.c"
#include <hostrt.h>

KMUTEX RxScavengerMutex, RxSerializationMutex;
ULONG ReadAheadGranularity;
RDBSS_DATA RxData;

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

int main(void)
{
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

    CheckAsync();
    CheckNoShare(RX_NETROOT_POOLTAG);
    CheckNoShare(RX_V_NETROOT_POOLTAG);
    CheckRefused(STATUS_BAD_NETWORK_PATH);
    CheckRefused(STATUS_IO_TIMEOUT);
    CheckNoWorker();
    return HOST_CHECK_DONE();
}
