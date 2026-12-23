/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A file that is not deleted after all is still found by its name, together with those who have it open
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma GCC diagnostic ignored "-Wincompatible-pointer-types"
#include "sdk/lib/drivers/rxce/rxce.c"
#include "sdk/lib/drivers/rdbsslib/rdbss.c"
#include <hostrt.h>

static MINIRDR_DISPATCH Dispatch;
static RDBSS_DEVICE_OBJECT Device;
static RDBSS_SCAVENGER Scavenger;
static SRV_CALL SrvCall;
static NET_ROOT NetRoot;
static V_NET_ROOT Share;
static FCB Fcb, Other;
static NON_PAGED_FCB NonPaged;
static ERESOURCE FcbResource;
static NTSTATUS Answer;
static ULONG Asked;

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE Type, SIZE_T Bytes, ULONG Tag) { return malloc(Bytes); }
VOID NTAPI ExFreePoolWithTag(PVOID Memory, ULONG Tag) { free(Memory); }

static BOOLEAN Runs;
BOOLEAN NTAPI MmFlushImageSection(PSECTION_OBJECT_POINTERS Pointers, MMFLUSH_TYPE Type) { return !Runs; }

static PFCB FoundLocked(PCWSTR Name)
{
    UNICODE_STRING Path;
    PFCB Result;

    RtlInitUnicodeString(&Path, Name);
    Result = RxFcbTableLookupFcb(&NetRoot.FcbTable, &Path);
    if (Result != NULL)
        RxDereferenceNetFcb(Result);
    return Result;
}

static PFCB Found(PCWSTR Name)
{
    PFCB Result;

    ExAcquireResourceExclusiveLite(&NetRoot.FcbTable.TableLock, TRUE);
    Result = FoundLocked(Name);
    ExReleaseResourceLite(&NetRoot.FcbTable.TableLock);
    return Result;
}

/* nobody can open the file by its name while the server has not answered */
static NTSTATUS NTAPI SetFileInfo(PRX_CONTEXT RxContext)
{
    Asked++;
    HOST_CHECK(RxIsFcbTableLockExclusive(&NetRoot.FcbTable) && RxIsFcbAcquiredExclusive(&Fcb));
    return Answer;
}

static NTSTATUS Dispose(BOOLEAN Delete, PFILE_OBJECT FileObject)
{
    FILE_DISPOSITION_INFORMATION Info = { Delete };
    IO_STACK_LOCATION Stack = { 0 };
    RX_CONTEXT Context = { 0 };
    IRP Irp = { 0 };
    NTSTATUS Status;

    Stack.FileObject = FileObject;
    Stack.Parameters.SetFile.Length = sizeof(Info);
    Stack.Parameters.SetFile.FileInformationClass = FileDispositionInformation;
    Irp.AssociatedIrp.SystemBuffer = &Info;
    NodeType(&Context) = RDBSS_NTC_RX_CONTEXT;
    Context.Flags = RX_CONTEXT_FLAG_WAIT;
    Context.RxDeviceObject = &Device;
    Context.CurrentIrp = &Irp;
    Context.CurrentIrpSp = &Stack;
    Context.pFcb = (PMRX_FCB)&Fcb;
    Status = RxCommonSetInformation(&Context, &Irp);
    HOST_CHECK(FcbResource.ActiveCount == 0 && NetRoot.FcbTable.TableLock.ActiveCount == 0);
    return Status;
}

static VOID CheckAt(ULONG Line, PFCB Expected, BOOLEAN Pending, ULONG References)
{
    PFCB Now = Found(L"\\dir\\file");

    HOST_CHECK_MSG(Now == Expected, "line %u: an open of the name finds %s", (unsigned)Line,
                   Now == NULL ? "nothing" : Now == &Fcb ? "the file" : "another file");
    HOST_CHECK_MSG(BooleanFlagOn(Fcb.FcbState, FCB_STATE_DELETE_ON_CLOSE) == Pending, "line %u", (unsigned)Line);
    HOST_CHECK_MSG(BooleanFlagOn(Fcb.FcbState, FCB_STATE_NAME_ALREADY_REMOVED) == (Expected != &Fcb), "line %u", (unsigned)Line);
    HOST_CHECK_MSG(Fcb.NodeReferenceCount == References, "line %u: %u references", (unsigned)Line, (unsigned)Fcb.NodeReferenceCount);
}

#define Check(Expected, Pending) CheckAt(__LINE__, Expected, Pending, References)

int main(void)
{
    static WCHAR Opened[] = L"\\dir\\file", Renamed[] = L"\\dir\\new";
    FILE_OBJECT First = { 0 }, Second = { 0 };
    ULONG References;

    NodeType(&Dispatch) = RDBSS_NTC_MINIRDR_DISPATCH;
    Dispatch.MRxSetFileInfo = SetFileInfo;
    RxInitializeFcbTable(&NetRoot.FcbTable, TRUE);
    NetRoot.Type = NET_ROOT_DISK;
    NetRoot.pSrvCall = (PMRX_SRV_CALL)&SrvCall;
    InitializeListHead(&NetRoot.PurgeSyncronizationContext.ContextsAwaitingPurgeCompletion);
    SrvCall.RxDeviceObject = &Device;
    Device.pRdbssScavenger = &Scavenger;
    Device.Dispatch = &Dispatch;
    InitializeListHead(&Scavenger.ClosePendingFobxsList);
    InitializeListHead(&Scavenger.FobxFinalizationList);
    KeInitializeEvent(&Scavenger.ScavengeEvent, SynchronizationEvent, TRUE);
    KeInitializeEvent(&Scavenger.ClosePendingProcessingSyncEvent, NotificationEvent, FALSE);
    KeInitializeMutex(&RxScavengerMutex, 1);
    KeInitializeMutex(&RxSerializationMutex, 1);
    NodeType(&Share) = RDBSS_NTC_V_NETROOT;
    Share.NetRoot = &NetRoot;
    NodeType(&Fcb) = RDBSS_NTC_STORAGE_TYPE_FILE;
    ExInitializeResourceLite(&FcbResource);
    Fcb.Header.Resource = &FcbResource;
    Fcb.NonPaged = Fcb.CopyOfNonPaged = &NonPaged;
    NodeType(&NonPaged) = RDBSS_NTC_NONPAGED_FCB;
    NonPaged.FcbBackPointer = &Fcb;
    Fcb.NodeReferenceCount = 2;
    Fcb.pNetRoot = (PMRX_NET_ROOT)&NetRoot;
    Fcb.VNetRoot = &Share;
    Fcb.MRxDispatch = &Dispatch;
    RtlInitUnicodeString(&Fcb.PrivateAlreadyPrefixedName, Opened);
    Fcb.FcbTableEntry.Path = Fcb.PrivateAlreadyPrefixedName;
    ExAcquireResourceExclusiveLite(&NetRoot.FcbTable.TableLock, TRUE);
    RxFcbTableInsertFcb(&NetRoot.FcbTable, &Fcb);
    ExReleaseResourceLite(&NetRoot.FcbTable.TableLock);
    References = Fcb.NodeReferenceCount;
    Check(&Fcb, FALSE);

    /* the server refuses, as for a read-only file */
    Answer = STATUS_CANNOT_DELETE;
    HOST_CHECK(Dispose(TRUE, &First) == STATUS_CANNOT_DELETE && Asked == 1 && !First.DeletePending);
    Check(&Fcb, FALSE);

    /* a program that runs is not even asked for */
    Runs = TRUE;
    HOST_CHECK(Dispose(TRUE, &First) == STATUS_CANNOT_DELETE && Asked == 1 && !First.DeletePending);
    Check(&Fcb, FALSE);
    Runs = FALSE;

    /* deleted, and then not, by the same open and by another one */
    Answer = STATUS_SUCCESS;
    HOST_CHECK(Dispose(TRUE, &First) == STATUS_SUCCESS && First.DeletePending);
    Check(NULL, TRUE);
    HOST_CHECK(Dispose(TRUE, &First) == STATUS_SUCCESS);
    Check(NULL, TRUE);
    HOST_CHECK(Dispose(FALSE, &First) == STATUS_SUCCESS && !First.DeletePending);
    Check(&Fcb, FALSE);
    HOST_CHECK(Dispose(FALSE, &First) == STATUS_SUCCESS);
    Check(&Fcb, FALSE);
    HOST_CHECK(Dispose(TRUE, &First) == STATUS_SUCCESS);
    HOST_CHECK(Dispose(FALSE, &Second) == STATUS_SUCCESS);
    Check(&Fcb, FALSE);

    /* a cancel that fails leaves it deleted */
    HOST_CHECK(Dispose(TRUE, &First) == STATUS_SUCCESS);
    Answer = STATUS_CONNECTION_DISCONNECTED;
    HOST_CHECK(Dispose(FALSE, &First) == STATUS_CONNECTION_DISCONNECTED);
    Check(NULL, TRUE);

    /* the name has another owner by now */
    Answer = STATUS_SUCCESS;
    NodeType(&Other) = RDBSS_NTC_STORAGE_TYPE_FILE;
    Other.NodeReferenceCount = 1;
    Other.pNetRoot = Fcb.pNetRoot;
    RtlInitUnicodeString(&Other.FcbTableEntry.Path, L"\\dir\\file");
    ExAcquireResourceExclusiveLite(&NetRoot.FcbTable.TableLock, TRUE);
    RxFcbTableInsertFcb(&NetRoot.FcbTable, &Other);
    ExReleaseResourceLite(&NetRoot.FcbTable.TableLock);
    HOST_CHECK(Dispose(FALSE, &First) == STATUS_SUCCESS);
    Check(&Other, FALSE);
    HOST_CHECK(Other.NodeReferenceCount == 2);
    ExAcquireResourceExclusiveLite(&NetRoot.FcbTable.TableLock, TRUE);
    RxFcbTableRemoveFcb(&NetRoot.FcbTable, &Other);
    ExReleaseResourceLite(&NetRoot.FcbTable.TableLock);
    HOST_CHECK(Dispose(FALSE, &First) == STATUS_SUCCESS);
    Check(&Fcb, FALSE);

    /* neither a renamed file nor one of a lost connection gets a name back */
    HOST_CHECK(Dispose(TRUE, &First) == STATUS_SUCCESS);
    RtlInitUnicodeString(&Fcb.FcbTableEntry.Path, Renamed);
    HOST_CHECK(Dispose(FALSE, &First) == STATUS_SUCCESS);
    Check(NULL, FALSE);
    HOST_CHECK(Found(Renamed) == NULL);
    Fcb.FcbTableEntry.Path = Fcb.PrivateAlreadyPrefixedName;
    SetFlag(Fcb.FcbState, FCB_STATE_ORPHANED);
    HOST_CHECK(Dispose(FALSE, &First) == STATUS_SUCCESS);
    Check(NULL, FALSE);
    return HOST_CHECK_DONE();
}
