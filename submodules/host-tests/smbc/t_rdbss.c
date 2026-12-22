/*
 * PROJECT:     LiberNT host tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A cancelled request reaches the mini-redirector, whatever its place among the requests under way
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

/* long is not LONG on the host */
#pragma clang diagnostic ignored "-Wincompatible-pointer-types"
#include "sdk/lib/drivers/rdbsslib/rdbss.c"
#include <hostcheck.h>

static ULONG CancelLocks, ContextLocks;
static PRX_CONTEXT Cancelled;
static KIRQL Irql;

KIRQL NTAPI KeAcquireSpinLockRaiseToDpc(PKSPIN_LOCK Lock) { HOST_CHECK(Lock == &RxStrucSupSpinLock && !ContextLocks); ContextLocks = 1; return DISPATCH_LEVEL; }
VOID NTAPI KeReleaseSpinLock(PKSPIN_LOCK Lock, KIRQL OldIrql) { HOST_CHECK(ContextLocks == 1); ContextLocks = 0; }
VOID NTAPI IoReleaseCancelSpinLock(KIRQL OldIrql) { HOST_CHECK(CancelLocks == 1 && !ContextLocks); CancelLocks = 0; Irql = OldIrql; }
KIRQL NTAPI KeGetCurrentIrql(VOID) { return Irql; }

VOID NTAPI RxDereferenceAndDeleteRxContext_Real(PRX_CONTEXT RxContext)
{
    HOST_CHECK(!ContextLocks);
    /* the last reference takes the context off the list of the active ones */
    HOST_CHECK_MSG(RxContext->ContextListEntry.Flink->Blink == &RxContext->ContextListEntry &&
                   RxContext->ContextListEntry.Blink->Flink == &RxContext->ContextListEntry, "not in the list");
    InterlockedDecrement((volatile LONG *)&RxContext->ReferenceCount);
}

static NTSTATUS NTAPI Cancel(PRX_CONTEXT RxContext)
{
    HOST_CHECK(Cancelled == NULL && !CancelLocks && !ContextLocks && Irql == PASSIVE_LEVEL);
    HOST_CHECK(BooleanFlagOn(RxContext->Flags, RX_CONTEXT_FLAG_CANCELLED) && RxContext->ReferenceCount == 2);
    Cancelled = RxContext;
    return STATUS_SUCCESS;
}

static PRX_CONTEXT CancelIrp(PIRP Irp)
{
    Cancelled = NULL;
    CancelLocks = 1;
    Irql = DISPATCH_LEVEL;
    Irp->CancelIrql = PASSIVE_LEVEL;
    RxCancelRoutine(NULL, Irp);
    HOST_CHECK(!CancelLocks && !ContextLocks && Irql == PASSIVE_LEVEL);
    return Cancelled;
}

static ULONG Ended;

static NTSTATUS NTAPI End(PRX_CONTEXT RxContext)
{
    HOST_CHECK(!ContextLocks && BooleanFlagOn(RxContext->Flags, RX_CONTEXT_FLAG_CANCELLED));
    Ended |= 1 << RxContext->SerialNumber;
    return STATUS_SUCCESS;
}

static VOID CheckShare(VOID)
{
    static RX_CONTEXT Contexts[3];
    static V_NET_ROOT Share, Other;
    static IRP Irp;
    ULONG i;

    InitializeListHead(&RxActiveContexts);
    HOST_CHECK(RxCancelNotifyChangeDirectoryRequestsForVNetRoot(&Share, FALSE) == STATUS_SUCCESS);
    for (i = 0; i < RTL_NUMBER_OF(Contexts); i++)
    {
        Contexts[i].CurrentIrp = &Irp;
        Contexts[i].SerialNumber = i;
        Contexts[i].ReferenceCount = 1;
        Contexts[i].MajorFunction = IRP_MJ_DIRECTORY_CONTROL;
        Contexts[i].MinorFunction = IRP_MN_NOTIFY_CHANGE_DIRECTORY;
        Contexts[i].pFcb = (PMRX_FCB)&Irp;
        Contexts[i].NotifyChangeDirectory.pVNetRoot = (PMRX_V_NET_ROOT)(i == 1 ? &Other : &Share);
        Contexts[i].MRxCancelRoutine = End;
        InsertTailList(&RxActiveContexts, &Contexts[i].ContextListEntry);
    }
    Ended = 0;
    HOST_CHECK(RxCancelNotifyChangeDirectoryRequestsForVNetRoot(&Share, FALSE) == STATUS_FILES_OPEN && Ended == 0);
    HOST_CHECK(RxCancelNotifyChangeDirectoryRequestsForVNetRoot(&Share, TRUE) == STATUS_SUCCESS && Ended == 5);
    HOST_CHECK(RxCancelNotifyChangeDirectoryRequestsForVNetRoot(&Share, FALSE) == STATUS_SUCCESS);
}

/* closing a folder ends its own watches and no others, one that is only on its way to the mini-redirector included */
static VOID CheckFolder(VOID)
{
    static RX_CONTEXT Contexts[8];
    static FOBX Folder, Other;
    static IRP Irp;
    PLIST_ENTRY Entry;
    ULONG i, Count = 0;

    InitializeListHead(&RxActiveContexts);
    for (i = 0; i < RTL_NUMBER_OF(Contexts); i++)
    {
        Contexts[i].CurrentIrp = &Irp;
        Contexts[i].SerialNumber = i;
        Contexts[i].ReferenceCount = 1;
        Contexts[i].MajorFunction = IRP_MJ_DIRECTORY_CONTROL;
        Contexts[i].MinorFunction = i == 2 ? IRP_MN_QUERY_DIRECTORY : IRP_MN_NOTIFY_CHANGE_DIRECTORY;
        Contexts[i].pFobx = (PMRX_FOBX)(i == 1 ? &Other : &Folder);
        Contexts[i].MRxCancelRoutine = i == 4 ? NULL : End;
        InsertTailList(&RxActiveContexts, &Contexts[i].ContextListEntry);
    }
    SetFlag(Contexts[5].Flags, RX_CONTEXT_FLAG_CANCELLED);
    Irql = PASSIVE_LEVEL;
    RxCancelNotifyChangeDirectoryRequestsForFobx(&Folder);
    HOST_CHECK_MSG(Ended == 0xC9, "ended %x", (unsigned)Ended);
    for (i = 0; i < RTL_NUMBER_OF(Contexts); i++)
    {
        HOST_CHECK(Contexts[i].ReferenceCount == 1);
        HOST_CHECK_MSG(BooleanFlagOn(Contexts[i].Flags, RX_CONTEXT_FLAG_CANCELLED) == (i != 1 && i != 2), "request %u",
                       (unsigned)i);
    }
    for (Entry = RxActiveContexts.Flink; Entry != &RxActiveContexts && Count < 20; Entry = Entry->Flink)
        Count++;
    HOST_CHECK_MSG(Count == RTL_NUMBER_OF(Contexts), "%u requests in the list", (unsigned)Count);
}

int main(void)
{
    static RX_CONTEXT Contexts[3];
    static IRP Irps[3], Stranger;
    ULONG Count, i;

    for (Count = 0; Count <= RTL_NUMBER_OF(Contexts); Count++)
    {
        InitializeListHead(&RxActiveContexts);
        for (i = 0; i < Count; i++)
        {
            RtlZeroMemory(&Contexts[i], sizeof(Contexts[i]));
            Contexts[i].CurrentIrp = &Irps[i];
            Contexts[i].ReferenceCount = 1;
            Contexts[i].MRxCancelRoutine = Cancel;
            InsertTailList(&RxActiveContexts, &Contexts[i].ContextListEntry);
        }
        HOST_CHECK(CancelIrp(&Stranger) == NULL);
        for (i = 0; i < Count; i++)
        {
            HOST_CHECK_MSG(CancelIrp(&Irps[i]) == &Contexts[i], "request %u of %u", (unsigned)i + 1, (unsigned)Count);
            HOST_CHECK(CancelIrp(&Irps[i]) == NULL);
            HOST_CHECK(Contexts[i].ReferenceCount == 1);
        }
    }
    CheckFolder();
    CheckShare();
    return HOST_CHECK_DONE();
}
