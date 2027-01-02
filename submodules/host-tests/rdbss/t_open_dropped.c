/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An open that is cancelled or refused while it takes its file leaves nothing behind and touches nothing unlocked
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma GCC diagnostic ignored "-Wincompatible-pointer-types"
#include "sdk/lib/drivers/rxce/rxce.c"
#include "sdk/lib/drivers/rdbsslib/rdbss.c"
#include <hostrt.h>

typedef struct _LOCK
{
    PERESOURCE Resource;
    ULONG Held;
    BOOLEAN Gone;
} LOCK, *PLOCK;

static LOCK Locks[256];
static ULONG LockCount, HeldCount;
static MINIRDR_DISPATCH Dispatch;
static RDBSS_DEVICE_OBJECT Device;
static SRV_CALL Server;
static NET_ROOT NetRoot;
static V_NET_ROOT Share;
static FCB Folder;
static FILE_OBJECT FolderObject, Object;
static IO_SECURITY_CONTEXT Security;
static IO_STACK_LOCATION Stack;
static IRP Irp;
static RX_CONTEXT Context;
static UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\file.txt");
static PSRV_OPEN Opening;
static BOOLEAN CancelAtTable, CollapsedUnlocked;

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE Type, SIZE_T Bytes, ULONG Tag) { return calloc(1, Bytes); }
PVOID NTAPI ExAllocatePool3(POOL_FLAGS Flags, SIZE_T Bytes, ULONG Tag, PCPOOL_EXTENDED_PARAMETER Parameters, ULONG Count)
{
    return calloc(1, Bytes);
}
/* freed memory stays readable, so that a use after the end shows up as a lock that is gone */
VOID NTAPI ExFreePoolWithTag(PVOID Memory, ULONG Tag) { }

static PLOCK FindLock(PERESOURCE Resource)
{
    ULONG i;

    for (i = 0; i < LockCount; i++)
        if (Locks[i].Resource == Resource)
            return &Locks[i];
    HOST_CHECK(LockCount < RTL_NUMBER_OF(Locks));
    Locks[LockCount].Resource = Resource;
    return &Locks[LockCount++];
}

static BOOLEAN Take(PERESOURCE Resource)
{
    PLOCK Lock = FindLock(Resource);

    HOST_CHECK_MSG(!Lock->Gone, "a lock is taken after its file was freed");
    if (Resource == &NetRoot.FcbTable.TableLock && CancelAtTable)
        SetFlag(Context.Flags, RX_CONTEXT_FLAG_CANCELLED);
    Lock->Held++;
    HeldCount++;
    return TRUE;
}

BOOLEAN NTAPI ExAcquireResourceExclusiveLite(PERESOURCE Resource, BOOLEAN Wait) { return Take(Resource); }
BOOLEAN NTAPI ExAcquireResourceSharedLite(PERESOURCE Resource, BOOLEAN Wait) { return Take(Resource); }

VOID NTAPI ExReleaseResourceLite(PERESOURCE Resource)
{
    PLOCK Lock = FindLock(Resource);

    HOST_CHECK_MSG(!Lock->Gone, "a lock is released after its file was freed");
    HOST_CHECK(Lock->Gone || Lock->Held != 0);
    if (Lock->Held != 0)
    {
        Lock->Held--;
        HeldCount--;
    }

    /* the other opener was waiting for this lock: it finishes, and this open is cancelled */
    if (Opening != NULL && Resource == Opening->pFcb->Header.Resource)
    {
        Opening->Condition = Condition_Good;
        SetFlag(Context.Flags, RX_CONTEXT_FLAG_CANCELLED);
    }
}

NTSTATUS NTAPI ExDeleteResourceLite(PERESOURCE Resource)
{
    PLOCK Lock = FindLock(Resource);

    HeldCount -= Lock->Held;
    Lock->Held = 0;
    Lock->Gone = TRUE;
    return STATUS_SUCCESS;
}

BOOLEAN NTAPI ExIsResourceAcquiredExclusiveLite(PERESOURCE Resource) { return FindLock(Resource)->Held != 0; }
ULONG NTAPI ExIsResourceAcquiredSharedLite(PERESOURCE Resource) { return FindLock(Resource)->Held; }

VOID NTAPI FsRtlTeardownPerStreamContexts(PFSRTL_ADVANCED_FCB_HEADER Header) { }
VOID NTAPI FsRtlUninitializeFileLock(PFILE_LOCK Lock) { }

static NTSTATUS NTAPI DeallocateForFcb(PMRX_FCB File) { return STATUS_SUCCESS; }
static NTSTATUS NTAPI ShouldCollapse(PRX_CONTEXT RxContext) { return STATUS_SUCCESS; }
static NTSTATUS NTAPI Collapse(PRX_CONTEXT RxContext)
{
    CollapsedUnlocked = FindLock(RxContext->pFcb->Header.Resource)->Held != 1;
    return STATUS_SUCCESS;
}

static VOID NewContext(VOID)
{
    RtlZeroMemory(&Context, sizeof(Context));
    NodeType(&Context) = RDBSS_NTC_RX_CONTEXT;
    Context.Flags = RX_CONTEXT_FLAG_WAIT;
    Context.MajorFunction = IRP_MJ_CREATE;
    Context.CurrentIrp = &Irp;
    Context.CurrentIrpSp = &Stack;
    Context.RxDeviceObject = &Device;
    Context.Create.pNetRoot = (PMRX_NET_ROOT)&NetRoot;
    Context.Create.pVNetRoot = (PMRX_V_NET_ROOT)&Share;
    Context.Create.NtCreateParameters.Disposition = FILE_OPEN;
}

static NTSTATUS Open(BOOLEAN Cancelled, BOOLEAN FolderDeleted)
{
    NTSTATUS Status;

    NewContext();
    CancelAtTable = Cancelled;
    Object.RelatedFileObject = FolderDeleted ? &FolderObject : NULL;
    _SEH2_TRY
    {
        Status = RxFindOrCreateFcb(&Context, &Name);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    CancelAtTable = FALSE;
    return Status;
}

static PFCB InTable(VOID)
{
    PFCB File = RxFcbTableLookupFcb(&NetRoot.FcbTable, &Name);

    if (File != NULL)
        RxDereferenceNetFcb(File);
    return File;
}

static VOID NewTable(VOID)
{
    RtlZeroMemory(&NetRoot, sizeof(NetRoot));
    NodeType(&NetRoot) = RDBSS_NTC_NETROOT;
    NetRoot.NodeReferenceCount = 9;
    NetRoot.pSrvCall = (PMRX_SRV_CALL)&Server;
    NetRoot.Type = NET_ROOT_DISK;
    RxInitializeFcbTable(&NetRoot.FcbTable, TRUE);
    HeldCount = 0;
}

/* a file that somebody has open, or that somebody's failed open left to the last one that uses it */
static PFCB ExistingFile(BOOLEAN StillOpen)
{
    PFCB File;

    HOST_CHECK(Open(FALSE, FALSE) == STATUS_SUCCESS);
    File = (PFCB)Context.pFcb;
    HOST_CHECK(Context.Create.FcbAcquired && Context.AcquireReleaseFcbTrackerX == 1);
    File->OpenCount = StillOpen;
    RxTransitionNetFcb(File, StillOpen ? Condition_Good : Condition_Bad);
    RxDereferenceNetFcb(File);
    RxReleaseFcb(&Context, File);
    HOST_CHECK(File->NodeReferenceCount == 1 && HeldCount == 0);
    return File;
}

#define CheckRefused(Exists, StillOpen, FolderDeleted) CheckRefusedAt(__LINE__, Exists, StillOpen, FolderDeleted)

static VOID CheckRefusedAt(ULONG Line, BOOLEAN Exists, BOOLEAN StillOpen, BOOLEAN FolderDeleted)
{
    PFCB File = NULL, Left;
    NTSTATUS Status;

    NewTable();
    if (Exists)
        File = ExistingFile(StillOpen);

    Status = Open(!FolderDeleted, FolderDeleted);
    HOST_CHECK_MSG(Status == (FolderDeleted ? STATUS_DELETE_PENDING : STATUS_CANCELLED), "line %u: the open returned %x",
                   (unsigned)Line, (unsigned)Status);
    HOST_CHECK_MSG(!Context.Create.FcbAcquired, "line %u: the refused open thinks that it holds the file", (unsigned)Line);
    HOST_CHECK_MSG(Context.AcquireReleaseFcbTrackerX == 0, "line %u: the refused open holds the file %d times",
                   (unsigned)Line, (int)Context.AcquireReleaseFcbTrackerX);
    HOST_CHECK_MSG(HeldCount == 0, "line %u: %u locks stay held", (unsigned)Line, (unsigned)HeldCount);

    Left = InTable();
    if (StillOpen)
    {
        HOST_CHECK(Left == File);
        HOST_CHECK_MSG(File->NodeReferenceCount == 1, "line %u: the refused open keeps a reference", (unsigned)Line);
    }
    else
    {
        HOST_CHECK_MSG(Left == NULL, "line %u: the file stays behind%s", (unsigned)Line,
                       Left != NULL && !StableCondition(Left->Condition) ? ", and the next open waits for it for ever" : "");
    }
}

/* the open found another open of the same file that isn't finished, and is cancelled while it waits for that one */
static VOID CheckReuse(VOID)
{
    PFCB File;
    PSRV_OPEN Other;

    NewTable();
    File = ExistingFile(TRUE);
    Other = File->InternalSrvOpen;
    Other->pFcb = RX_GET_MRX_FCB(File);
    Other->pVNetRoot = (PMRX_V_NET_ROOT)&Share;
    Other->NodeReferenceCount = 5;
    Other->OpenCount = 1;
    Other->Condition = Condition_InTransition;
    InitializeListHead(&Other->TransitionWaitList);
    InsertTailList(&File->SrvOpenList, &Other->SrvOpenQLinks);

    HOST_CHECK(Open(FALSE, FALSE) == STATUS_SUCCESS);
    CollapsedUnlocked = FALSE;
    Opening = Other;
    RxCollapseOrCreateSrvOpen(&Context);
    Opening = NULL;

    HOST_CHECK_MSG(!CollapsedUnlocked, "the open of somebody else is reused without the lock of the file");
    HOST_CHECK_MSG(Context.Create.FcbAcquired && HeldCount == 1 && Context.AcquireReleaseFcbTrackerX == 1,
                   "the opener came back without the lock of the file");
    HOST_CHECK(File->UncleanCount == 0 && Other->OpenCount == 1 && Other->NodeReferenceCount == 5);
}

int main(void)
{
    NodeType(&Dispatch) = RDBSS_NTC_MINIRDR_DISPATCH;
    Dispatch.MRxDeallocateForFcb = DeallocateForFcb;
    Dispatch.MRxShouldTryToCollapseThisOpen = ShouldCollapse;
    Dispatch.MRxCollapseOpen = Collapse;
    Device.Dispatch = &Dispatch;
    NodeType(&Server) = RDBSS_NTC_SRVCALL;
    Server.RxDeviceObject = &Device;
    NodeType(&Share) = RDBSS_NTC_V_NETROOT;
    Share.NodeReferenceCount = 99;
    Share.NetRoot = &NetRoot;
    Share.pNetRoot = (PMRX_NET_ROOT)&NetRoot;
    NodeType(&Folder) = RDBSS_NTC_STORAGE_TYPE_DIRECTORY;
    Folder.FcbState = FCB_STATE_DELETE_ON_CLOSE;
    FolderObject.FsContext = &Folder;
    Stack.MajorFunction = IRP_MJ_CREATE;
    Stack.FileObject = &Object;
    Stack.Parameters.Create.SecurityContext = &Security;
    KeInitializeMutex(&RxSerializationMutex, 1);
    KeInitializeMutex(&RxScavengerMutex, 1);

    CheckRefused(FALSE, FALSE, FALSE);
    CheckRefused(TRUE, TRUE, FALSE);
    CheckRefused(TRUE, FALSE, FALSE);
    CheckRefused(FALSE, FALSE, TRUE);
    CheckRefused(TRUE, TRUE, TRUE);
    CheckRefused(TRUE, FALSE, TRUE);
    CheckReuse();
    return HOST_CHECK_DONE();
}
