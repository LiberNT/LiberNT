/*
 * PROJECT:     LiberNT DirectX Graphics Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Generic per-owner accepted-work ledger
 */

#include "device_work_core.h"

static NTSTATUS DxgkpDeviceWorkQueryTerminalLocked(_In_ PDXGK_DEVICE_WORK_LEDGER Ledger)
{
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    if (Ledger->Terminal.Destroying != NULL && InterlockedCompareExchange(Ledger->Terminal.Destroying, 0, 0) != 0)
        return NT_SUCCESS(Ledger->Terminal.TerminalStatus) ? STATUS_DEVICE_REMOVED : Ledger->Terminal.TerminalStatus;
    if (Ledger->Terminal.ExecutionState != NULL && InterlockedCompareExchange(Ledger->Terminal.ExecutionState, 0, 0) != Ledger->Terminal.ActiveExecutionState)
        return NT_SUCCESS(Ledger->Terminal.TerminalStatus) ? STATUS_DEVICE_REMOVED : Ledger->Terminal.TerminalStatus;
    if (Ledger->Terminal.Query == NULL)
        return STATUS_SUCCESS;
    Status = Ledger->Terminal.Query(Ledger->Terminal.QueryContext);
    return NT_SUCCESS(Status) ? STATUS_SUCCESS : Status;
}

static BOOLEAN DxgkpDeviceWorkKeepsMemoryLocked(_In_ PDXGK_DEVICE_WORK_LEDGER Ledger)
{
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    return (Ledger->Terminal.Destroying == NULL || InterlockedCompareExchange(Ledger->Terminal.Destroying, 0, 0) == 0) &&
           (Ledger->Terminal.ExecutionState == NULL ||
            InterlockedCompareExchange(Ledger->Terminal.ExecutionState, 0, 0) != Ledger->Terminal.StoppedExecutionState);
}

static BOOLEAN DxgkpDeviceWorkOutstandingLocked(_In_ PDXGK_DEVICE_WORK_LEDGER Ledger, _In_ ULONGLONG TargetSequence, _In_ BOOLEAN IncludeIdleOnly)
{
    PLIST_ENTRY Entry;

    ASSERT(KeGetCurrentIrql() >= DISPATCH_LEVEL);
    for (Entry = Ledger->OutstandingList.Flink; Entry != &Ledger->OutstandingList; Entry = Entry->Flink)
    {
        PDXGK_DEVICE_WORK_ITEM Item = CONTAINING_RECORD(Entry, DXGK_DEVICE_WORK_ITEM, ListEntry);

        ASSERT(Item->State == DxgkDeviceWorkItemActive);
        if (Item->Sequence > TargetSequence)
            return FALSE;
        if (IncludeIdleOnly || !Item->IdleOnly)
            return TRUE;
    }
    return FALSE;
}

/* Wakes the waiters and runs every marker whose work has ended. */
static VOID DxgkpDeviceWorkProgressLocked(_Inout_ PDXGK_DEVICE_WORK_LEDGER Ledger)
{
    BOOLEAN Terminal;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    KeSetEvent(&Ledger->ProgressEvent, IO_NO_INCREMENT, FALSE);
    if (IsListEmpty(&Ledger->MarkerList))
        return;
    Terminal = !NT_SUCCESS(DxgkpDeviceWorkQueryTerminalLocked(Ledger));
    while (!IsListEmpty(&Ledger->MarkerList))
    {
        PDXGK_DEVICE_WORK_MARKER Marker = CONTAINING_RECORD(Ledger->MarkerList.Flink, DXGK_DEVICE_WORK_MARKER, ListEntry);

        ASSERT(Marker->TargetSequence <= Ledger->LastAssignedSequence);
        if (!Terminal && DxgkpDeviceWorkOutstandingLocked(Ledger, Marker->TargetSequence, FALSE))
            break;
        RemoveEntryList(&Marker->ListEntry);
        InitializeListHead(&Marker->ListEntry);
        Marker->Reached(Marker->Context);
    }
}

static NTSTATUS DxgkpDeviceWorkWaitUntil(_Inout_ PDXGK_DEVICE_WORK_LEDGER Ledger, _In_ ULONGLONG TargetSequence, _In_ BOOLEAN IncludeIdleOnly, _Inout_opt_ PKEVENT ArmedEvent, _In_opt_ PLARGE_INTEGER Deadline)
{
    KIRQL OldIrql;
    NTSTATUS Status;

    PAGED_CODE();
    KeAcquireSpinLock(&Ledger->Lock, &OldIrql);
    if (TargetSequence > Ledger->LastAssignedSequence)
    {
        KeReleaseSpinLock(&Ledger->Lock, OldIrql);
        return STATUS_INVALID_PARAMETER;
    }
    for (;;)
    {
        Status = DxgkpDeviceWorkQueryTerminalLocked(Ledger);
        if (!NT_SUCCESS(Status))
        {
            KeReleaseSpinLock(&Ledger->Lock, OldIrql);
            return Status;
        }
        if (!DxgkpDeviceWorkOutstandingLocked(Ledger, TargetSequence, IncludeIdleOnly))
        {
            KeReleaseSpinLock(&Ledger->Lock, OldIrql);
            return STATUS_SUCCESS;
        }
        KeClearEvent(&Ledger->ProgressEvent);
        if (ArmedEvent != NULL)
            KeSetEvent(ArmedEvent, IO_NO_INCREMENT, FALSE);
        KeReleaseSpinLock(&Ledger->Lock, OldIrql);
        Status = KeWaitForSingleObject(&Ledger->ProgressEvent, Executive, KernelMode, FALSE, Deadline);
        if (Status == STATUS_TIMEOUT)
            return STATUS_TIMEOUT;
        if (!NT_SUCCESS(Status))
            return Status;
        KeAcquireSpinLock(&Ledger->Lock, &OldIrql);
    }
}

VOID DxgkDeviceWorkCoreInitializeLedger(_Out_ PDXGK_DEVICE_WORK_LEDGER Ledger, _In_opt_ const DXGK_DEVICE_WORK_TERMINAL_STATE *Terminal)
{
    RtlZeroMemory(Ledger, sizeof(*Ledger));
    KeInitializeSpinLock(&Ledger->Lock);
    InitializeListHead(&Ledger->OutstandingList);
    InitializeListHead(&Ledger->MarkerList);
    KeInitializeEvent(&Ledger->ProgressEvent, NotificationEvent, FALSE);
    if (Terminal != NULL)
        Ledger->Terminal = *Terminal;
}

VOID DxgkDeviceWorkCoreInitializeItem(_Out_ PDXGK_DEVICE_WORK_ITEM Item, _In_ PDXGK_DEVICE_WORK_LEDGER Ledger)
{
    RtlZeroMemory(Item, sizeof(*Item));
    InitializeListHead(&Item->ListEntry);
    Item->Ledger = Ledger;
    Item->State = DxgkDeviceWorkItemDormant;
}

VOID DxgkDeviceWorkCoreInitializeIdleItem(_Out_ PDXGK_DEVICE_WORK_ITEM Item, _In_ PDXGK_DEVICE_WORK_LEDGER Ledger)
{
    DxgkDeviceWorkCoreInitializeItem(Item, Ledger);
    Item->IdleOnly = TRUE;
}

VOID DxgkDeviceWorkCoreInitializeMemoryItem(_Out_ PDXGK_DEVICE_WORK_ITEM Item, _In_ PDXGK_DEVICE_WORK_LEDGER Ledger)
{
    DxgkDeviceWorkCoreInitializeItem(Item, Ledger);
    Item->MemoryWork = TRUE;
}

NTSTATUS DxgkDeviceWorkCoreActivate(_Inout_ PDXGK_DEVICE_WORK_ITEM Item)
{
    PDXGK_DEVICE_WORK_LEDGER Ledger;
    KIRQL OldIrql;
    NTSTATUS Status;

    if (Item == NULL || Item->Ledger == NULL)
        return STATUS_INVALID_PARAMETER;
    Ledger = Item->Ledger;
    KeAcquireSpinLock(&Ledger->Lock, &OldIrql);
    if (Item->State == DxgkDeviceWorkItemActive)
    {
        Status = STATUS_SUCCESS;
        goto Exit;
    }
    if (Item->State != DxgkDeviceWorkItemDormant)
    {
        Status = STATUS_INVALID_DEVICE_STATE;
        goto Exit;
    }
    Status = DxgkpDeviceWorkQueryTerminalLocked(Ledger);
    if (!NT_SUCCESS(Status) && !(Item->MemoryWork && DxgkpDeviceWorkKeepsMemoryLocked(Ledger)))
        goto Exit;
    if (Ledger->LastAssignedSequence == MAXULONGLONG)
    {
        Status = STATUS_INTEGER_OVERFLOW;
        goto Exit;
    }
    Item->Sequence = ++Ledger->LastAssignedSequence;
    InsertTailList(&Ledger->OutstandingList, &Item->ListEntry);
    Item->State = DxgkDeviceWorkItemActive;
    Status = STATUS_SUCCESS;

Exit:
    KeReleaseSpinLock(&Ledger->Lock, OldIrql);
    return Status;
}

VOID DxgkDeviceWorkCoreComplete(_Inout_opt_ PDXGK_DEVICE_WORK_ITEM Item)
{
    PDXGK_DEVICE_WORK_LEDGER Ledger;
    KIRQL OldIrql;

    if (Item == NULL || Item->Ledger == NULL)
        return;
    Ledger = Item->Ledger;
    KeAcquireSpinLock(&Ledger->Lock, &OldIrql);
    if (Item->State == DxgkDeviceWorkItemActive)
    {
        RemoveEntryList(&Item->ListEntry);
        InitializeListHead(&Item->ListEntry);
        Item->State = DxgkDeviceWorkItemCompleted;
        DxgkpDeviceWorkProgressLocked(Ledger);
    }
    else if (Item->State == DxgkDeviceWorkItemDormant)
    {
        Item->State = DxgkDeviceWorkItemCompleted;
    }
    KeReleaseSpinLock(&Ledger->Lock, OldIrql);
}

VOID DxgkDeviceWorkCoreNotifyStateChange(_Inout_opt_ PDXGK_DEVICE_WORK_LEDGER Ledger)
{
    KIRQL OldIrql;

    if (Ledger == NULL)
        return;
    KeAcquireSpinLock(&Ledger->Lock, &OldIrql);
    DxgkpDeviceWorkProgressLocked(Ledger);
    KeReleaseSpinLock(&Ledger->Lock, OldIrql);
}

VOID DxgkDeviceWorkCoreTransitionTerminal(_Inout_opt_ PDXGK_DEVICE_WORK_LEDGER Ledger, _Inout_opt_ volatile LONG *State, _In_ LONG Value)
{
    KIRQL OldIrql;

    if (Ledger == NULL || State == NULL)
        return;
    KeAcquireSpinLock(&Ledger->Lock, &OldIrql);
    InterlockedExchange(State, Value);
    DxgkpDeviceWorkProgressLocked(Ledger);
    KeReleaseSpinLock(&Ledger->Lock, OldIrql);
}

BOOLEAN
DxgkDeviceWorkCoreTryTransitionTerminal(
    _Inout_opt_ PDXGK_DEVICE_WORK_LEDGER Ledger,
    _Inout_opt_ volatile LONG *State,
    _In_ LONG ExpectedValue,
    _In_ LONG NewValue)
{
    KIRQL OldIrql;
    BOOLEAN Transitioned = FALSE;

    if (Ledger == NULL || State == NULL)
        return FALSE;
    KeAcquireSpinLock(&Ledger->Lock, &OldIrql);
    if (InterlockedCompareExchange(State, NewValue, ExpectedValue) ==
        ExpectedValue)
    {
        DxgkpDeviceWorkProgressLocked(Ledger);
        Transitioned = TRUE;
    }
    KeReleaseSpinLock(&Ledger->Lock, OldIrql);
    return Transitioned;
}

NTSTATUS DxgkDeviceWorkCoreCaptureSnapshot(_Inout_ PDXGK_DEVICE_WORK_LEDGER Ledger, _Out_ PDXGK_DEVICE_WORK_SNAPSHOT Snapshot)
{
    KIRQL OldIrql;

    if (Ledger == NULL || Snapshot == NULL)
        return STATUS_INVALID_PARAMETER;
    KeAcquireSpinLock(&Ledger->Lock, &OldIrql);
    Snapshot->Ledger = Ledger;
    Snapshot->TargetSequence = Ledger->LastAssignedSequence;
    KeReleaseSpinLock(&Ledger->Lock, OldIrql);
    return STATUS_SUCCESS;
}

NTSTATUS DxgkDeviceWorkCoreWaitForSnapshot(_Inout_ PDXGK_DEVICE_WORK_LEDGER Ledger, _In_ const DXGK_DEVICE_WORK_SNAPSHOT *Snapshot, _Inout_opt_ PKEVENT ArmedEvent)
{
    if (Ledger == NULL || Snapshot == NULL || Snapshot->Ledger != Ledger)
        return STATUS_INVALID_PARAMETER;
    return DxgkpDeviceWorkWaitUntil(Ledger, Snapshot->TargetSequence, FALSE, ArmedEvent, NULL);
}

NTSTATUS DxgkDeviceWorkCoreWaitForSnapshotUntil(_Inout_ PDXGK_DEVICE_WORK_LEDGER Ledger, _In_ const DXGK_DEVICE_WORK_SNAPSHOT *Snapshot, _In_opt_ PLARGE_INTEGER Deadline)
{
    if (Ledger == NULL || Snapshot == NULL || Snapshot->Ledger != Ledger)
        return STATUS_INVALID_PARAMETER;
    return DxgkpDeviceWorkWaitUntil(Ledger, Snapshot->TargetSequence, FALSE, NULL, Deadline);
}

NTSTATUS DxgkDeviceWorkCoreWaitForIdle(_Inout_ PDXGK_DEVICE_WORK_LEDGER Ledger, _Inout_opt_ PKEVENT ArmedEvent)
{
    DXGK_DEVICE_WORK_SNAPSHOT Snapshot;
    KIRQL OldIrql;

    PAGED_CODE();
    if (Ledger == NULL)
        return STATUS_INVALID_PARAMETER;
    KeAcquireSpinLock(&Ledger->Lock, &OldIrql);
    Snapshot.Ledger = Ledger;
    Snapshot.TargetSequence = Ledger->LastAssignedSequence;
    KeReleaseSpinLock(&Ledger->Lock, OldIrql);
    return DxgkpDeviceWorkWaitUntil(Ledger, Snapshot.TargetSequence, TRUE, ArmedEvent, NULL);
}

NTSTATUS DxgkDeviceWorkCoreWaitForItemUntil(_Inout_ PDXGK_DEVICE_WORK_ITEM Item, _In_opt_ PLARGE_INTEGER Deadline)
{
    PDXGK_DEVICE_WORK_LEDGER Ledger;
    KIRQL OldIrql;
    NTSTATUS Status;

    PAGED_CODE();
    if (Item == NULL || Item->Ledger == NULL)
        return STATUS_INVALID_PARAMETER;
    Ledger = Item->Ledger;
    KeAcquireSpinLock(&Ledger->Lock, &OldIrql);
    for (;;)
    {
        if (Item->State != DxgkDeviceWorkItemActive)
        {
            KeReleaseSpinLock(&Ledger->Lock, OldIrql);
            return STATUS_SUCCESS;
        }
        Status = DxgkpDeviceWorkQueryTerminalLocked(Ledger);
        if (!NT_SUCCESS(Status))
        {
            KeReleaseSpinLock(&Ledger->Lock, OldIrql);
            return Status;
        }
        KeClearEvent(&Ledger->ProgressEvent);
        KeReleaseSpinLock(&Ledger->Lock, OldIrql);
        Status = KeWaitForSingleObject(&Ledger->ProgressEvent, Executive, KernelMode, FALSE, Deadline);
        if (Status == STATUS_TIMEOUT)
            return STATUS_TIMEOUT;
        if (!NT_SUCCESS(Status))
            return Status;
        KeAcquireSpinLock(&Ledger->Lock, &OldIrql);
    }
}

BOOLEAN DxgkDeviceWorkCorePlaceMarker(_Inout_ PDXGK_DEVICE_WORK_LEDGER Ledger, _Out_ PDXGK_DEVICE_WORK_MARKER Marker, _In_ PDXGK_DEVICE_WORK_REACHED Reached, _In_opt_ PVOID Context)
{
    KIRQL OldIrql;
    BOOLEAN Placed;

    ASSERT(Reached != NULL);
    InitializeListHead(&Marker->ListEntry);
    Marker->Reached = Reached;
    Marker->Context = Context;
    KeAcquireSpinLock(&Ledger->Lock, &OldIrql);
    Marker->TargetSequence = Ledger->LastAssignedSequence;
    Placed = NT_SUCCESS(DxgkpDeviceWorkQueryTerminalLocked(Ledger)) &&
             DxgkpDeviceWorkOutstandingLocked(Ledger, Marker->TargetSequence, FALSE);
    if (Placed)
        InsertTailList(&Ledger->MarkerList, &Marker->ListEntry);
    KeReleaseSpinLock(&Ledger->Lock, OldIrql);
    return Placed;
}

BOOLEAN DxgkDeviceWorkCoreIsEmpty(_Inout_opt_ PDXGK_DEVICE_WORK_LEDGER Ledger)
{
    KIRQL OldIrql;
    BOOLEAN Empty;

    if (Ledger == NULL)
        return TRUE;
    KeAcquireSpinLock(&Ledger->Lock, &OldIrql);
    Empty = IsListEmpty(&Ledger->OutstandingList);
    KeReleaseSpinLock(&Ledger->Lock, OldIrql);
    return Empty;
}


VOID
DxgkDeviceWorkCoreDumpTimeout(
    _Inout_ PDXGK_DEVICE_WORK_LEDGER Ledger,
    _In_ ULONGLONG TargetSequence)
{
    KIRQL OldIrql;
    PLIST_ENTRY Entry;
    ULONGLONG Oldest = 0;
    ULONGLONG Newest = 0;
    ULONGLONG LastAssigned = 0;
    ULONG Pending = 0;
    ULONG Total = 0;

    if (Ledger == NULL)
        return;

    KeAcquireSpinLock(&Ledger->Lock, &OldIrql);

    LastAssigned = Ledger->LastAssignedSequence;

    for (Entry = Ledger->OutstandingList.Flink;
         Entry != &Ledger->OutstandingList;
         Entry = Entry->Flink)
    {
        PDXGK_DEVICE_WORK_ITEM Item =
            CONTAINING_RECORD(
                Entry,
                DXGK_DEVICE_WORK_ITEM,
                ListEntry);

        Total++;

        if (Item->Sequence <= TargetSequence)
        {
            if (Pending == 0)
                Oldest = Item->Sequence;

            Newest = Item->Sequence;
            Pending++;
        }
    }

    KeReleaseSpinLock(&Ledger->Lock, OldIrql);

    DbgPrint(
        "DXGK_WORK_DIAG: ledger=%p target=%I64u "
        "last=%I64u pending=%lu total=%lu "
        "oldest=%I64u newest=%I64u\n",
        Ledger,
        TargetSequence,
        LastAssigned,
        Pending,
        Total,
        Oldest,
        Newest);
}
