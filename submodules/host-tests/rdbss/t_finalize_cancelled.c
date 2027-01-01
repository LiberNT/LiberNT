/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A file that stays after a failed open is still locked by the opener, also when the open was cancelled
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma GCC diagnostic ignored "-Wincompatible-pointer-types"
#include "sdk/lib/drivers/rxce/rxce.c"
#include "sdk/lib/drivers/rdbsslib/rdbss.c"
#include <hostrt.h>

static MINIRDR_DISPATCH Dispatch;
static RDBSS_DEVICE_OBJECT Device;
static NET_ROOT NetRoot;
static V_NET_ROOT Share;
static PFCB Fcb;
static ERESOURCE FcbResource, PagingResource, LocksResource;
static IO_STACK_LOCATION Stack;
static IRP Irp;
static RX_CONTEXT Context;
static BOOLEAN Cancel, OpenedMeanwhile;
static ULONG FcbHeld, TableHeld, Frees;

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE Type, SIZE_T Bytes, ULONG Tag) { return calloc(1, Bytes); }

VOID NTAPI ExFreePoolWithTag(PVOID Memory, ULONG Tag)
{
    if (Memory == Fcb)
        Frees++;
    free(Memory);
}

/* another thread has the table; it opens the file, or the caller is cancelled, before this thread gets it */
BOOLEAN NTAPI ExAcquireResourceExclusiveLite(PERESOURCE Resource, BOOLEAN Wait)
{
    if (Resource == &FcbResource)
    {
        HOST_CHECK(FcbHeld == 0);
        FcbHeld++;
        return TRUE;
    }
    HOST_CHECK(Resource == &NetRoot.FcbTable.TableLock && TableHeld == 0);
    if (!Wait)
        return FALSE;
    HOST_CHECK_MSG(FcbHeld == 0, "the file is locked while its opener waits for the table");
    if (Cancel)
        SetFlag(Context.Flags, RX_CONTEXT_FLAG_CANCELLED);
    if (OpenedMeanwhile)
        Fcb->OpenCount++;
    TableHeld++;
    return TRUE;
}

VOID NTAPI ExReleaseResourceLite(PERESOURCE Resource)
{
    PULONG Held = Resource == &FcbResource ? &FcbHeld : &TableHeld;

    HOST_CHECK(*Held == 1);
    *Held = 0;
}

BOOLEAN NTAPI ExIsResourceAcquiredExclusiveLite(PERESOURCE Resource)
{
    return (Resource == &FcbResource ? FcbHeld : TableHeld) != 0;
}

ULONG NTAPI ExIsResourceAcquiredSharedLite(PERESOURCE Resource)
{
    return Resource == &FcbResource ? FcbHeld : TableHeld;
}

NTSTATUS NTAPI ExDeleteResourceLite(PERESOURCE Resource) { return STATUS_SUCCESS; }

VOID NTAPI FsRtlTeardownPerStreamContexts(PFSRTL_ADVANCED_FCB_HEADER Header) { }
VOID NTAPI FsRtlUninitializeFileLock(PFILE_LOCK Lock) { }

static NTSTATUS NTAPI DeallocateForFcb(PMRX_FCB File) { return STATUS_SUCCESS; }

static VOID CheckAt(ULONG Line, BOOLEAN Cancelled, BOOLEAN Opened)
{
    BOOLEAN Freed;

    Cancel = Cancelled;
    OpenedMeanwhile = Opened;
    FcbHeld = Frees = 0;
    RtlZeroMemory(&Context, sizeof(Context));
    NodeType(&Context) = RDBSS_NTC_RX_CONTEXT;
    Context.Flags = RX_CONTEXT_FLAG_WAIT;
    Context.CurrentIrp = &Irp;
    Context.CurrentIrpSp = &Stack;

    Fcb = calloc(1, sizeof(*Fcb));
    NodeType(Fcb) = RDBSS_NTC_STORAGE_TYPE_FILE;
    Fcb->NonPaged = Fcb->CopyOfNonPaged = calloc(1, sizeof(NON_PAGED_FCB));
    NodeType(Fcb->NonPaged) = RDBSS_NTC_NONPAGED_FCB;
    Fcb->NonPaged->FcbBackPointer = Fcb;
    Fcb->Header.Resource = &FcbResource;
    Fcb->Header.PagingIoResource = &PagingResource;
    Fcb->BufferedLocks.Resource = &LocksResource;
    Fcb->MRxDispatch = &Dispatch;
    Fcb->RxDeviceObject = &Device;
    Fcb->pNetRoot = (PMRX_NET_ROOT)&NetRoot;
    Fcb->VNetRoot = &Share;
    Fcb->FcbState = FCB_STATE_NAME_ALREADY_REMOVED;
    InitializeListHead(&Fcb->FcbTableEntry.HashLinks);
    InitializeListHead(&Fcb->Header.FilterContexts);
    Share.NodeReferenceCount = 9;
    /* the opener's, and the one of the table */
    Fcb->NodeReferenceCount = 2;

    HOST_CHECK(RxAcquireExclusiveFcb(&Context, Fcb) == STATUS_SUCCESS);
    Freed = RxDereferenceAndFinalizeNetFcb(Fcb, &Context, FALSE, FALSE);
    HOST_CHECK_MSG(Freed == !Opened && Frees == !Opened, "line %u: the file %s", (unsigned)Line, Freed ? "is gone" : "stays");
    HOST_CHECK(TableHeld == 0);
    HOST_CHECK_MSG(Context.AcquireReleaseFcbTrackerX == 1, "line %u: the opener holds the file %d times",
                   (unsigned)Line, (int)Context.AcquireReleaseFcbTrackerX);
    if (!Freed)
    {
        HOST_CHECK_MSG(FcbHeld == 1, "line %u: the file stays, and its opener lost the lock without knowing", (unsigned)Line);
        HOST_CHECK(Fcb->NodeReferenceCount == 1);
    }
}

#define Check(Cancelled, Opened) CheckAt(__LINE__, Cancelled, Opened)

int main(void)
{
    NodeType(&Dispatch) = RDBSS_NTC_MINIRDR_DISPATCH;
    Dispatch.MRxDeallocateForFcb = DeallocateForFcb;
    NodeType(&NetRoot) = RDBSS_NTC_NETROOT;
    NetRoot.NodeReferenceCount = 9;
    NodeType(&Share) = RDBSS_NTC_V_NETROOT;
    Share.NetRoot = &NetRoot;
    Share.pNetRoot = (PMRX_NET_ROOT)&NetRoot;
    KeInitializeMutex(&RxSerializationMutex, 1);
    KeInitializeMutex(&RxScavengerMutex, 1);

    Check(FALSE, FALSE);
    Check(FALSE, TRUE);
    Check(TRUE, FALSE);
    Check(TRUE, TRUE);
    return HOST_CHECK_DONE();
}
