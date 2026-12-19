/*
 * PROJECT:     LiberNT DirectX Graphics Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Stable circular present-queue removal core
 */

#include "present_queue_core.h"

NTSTATUS
DxgkPresentQueueCoreProcess(
    _Inout_ PKMUTEX ExecutionMutex,
    _In_ PDXGK_PRESENT_QUEUE_PROCESS Process,
    _In_ PVOID Context)
{
    NTSTATUS Status;

    PAGED_CODE();
    KeWaitForSingleObject(ExecutionMutex, Executive, KernelMode, FALSE, NULL);
    Status = Process(Context);
    KeReleaseMutex(ExecutionMutex, FALSE);
    return Status;
}

VOID DxgkPresentLimitCoreInitialize(_Out_ PDXGK_PRESENT_LIMIT_CORE State, _In_ ULONG DefaultLimit)
{
    ASSERT(State != NULL);
    ASSERT(DefaultLimit != 0);
    KeInitializeSpinLock(&State->Lock);
    KeInitializeEvent(&State->AvailableEvent, NotificationEvent, TRUE);
    State->Limit = DefaultLimit;
    State->RequestedLimit = DefaultLimit;
    State->Reserved = 0;
}

NTSTATUS DxgkPresentLimitCoreSet(_Inout_ PDXGK_PRESENT_LIMIT_CORE State, _In_ ULONG RequestedLimit, _In_ ULONG DefaultLimit, _In_ ULONG MaximumLimit)
{
    KIRQL OldIrql;
    ULONG NewLimit;

    if (State == NULL || DefaultLimit == 0 || MaximumLimit < DefaultLimit)
        return STATUS_INVALID_PARAMETER;
    NewLimit = RequestedLimit != 0 ? RequestedLimit : DefaultLimit;
    KeAcquireSpinLock(&State->Lock, &OldIrql);
    State->RequestedLimit = NewLimit;
    /* FIXME: a limit above the queue depth admits only as many presents as the queue holds */
    State->Limit = min(NewLimit, MaximumLimit);
    if (State->Reserved < State->Limit)
        KeSetEvent(&State->AvailableEvent, IO_NO_INCREMENT, FALSE);
    else
        KeClearEvent(&State->AvailableEvent);
    KeReleaseSpinLock(&State->Lock, OldIrql);
    return STATUS_SUCCESS;
}

BOOLEAN DxgkPresentLimitCoreTryReserve(_Inout_ PDXGK_PRESENT_LIMIT_CORE State)
{
    BOOLEAN Reserved = FALSE;
    KIRQL OldIrql;

    if (State == NULL)
        return FALSE;
    KeAcquireSpinLock(&State->Lock, &OldIrql);
    if (State->Limit != 0 && State->Reserved < State->Limit)
    {
        State->Reserved++;
        if (State->Reserved == State->Limit)
            KeClearEvent(&State->AvailableEvent);
        Reserved = TRUE;
    }
    KeReleaseSpinLock(&State->Lock, OldIrql);
    return Reserved;
}

VOID DxgkPresentLimitCoreRelease(_Inout_ PDXGK_PRESENT_LIMIT_CORE State)
{
    KIRQL OldIrql;

    if (State == NULL)
        return;
    KeAcquireSpinLock(&State->Lock, &OldIrql);
    ASSERT(State->Reserved != 0);
    if (State->Reserved != 0)
        State->Reserved--;
    if (State->Reserved < State->Limit)
        KeSetEvent(&State->AvailableEvent, IO_NO_INCREMENT, FALSE);
    KeReleaseSpinLock(&State->Lock, OldIrql);
}

BOOLEAN DxgkPresentLimitCoreIsReached(_Inout_ PDXGK_PRESENT_LIMIT_CORE State)
{
    BOOLEAN Reached;
    KIRQL OldIrql;

    if (State == NULL)
        return FALSE;
    KeAcquireSpinLock(&State->Lock, &OldIrql);
    Reached = State->Limit != 0 && State->Reserved >= State->Limit;
    KeReleaseSpinLock(&State->Lock, OldIrql);
    return Reached;
}

ULONG DxgkPresentLimitCoreGetLimit(_Inout_ PDXGK_PRESENT_LIMIT_CORE State)
{
    KIRQL OldIrql;
    ULONG Limit;

    if (State == NULL)
        return 0;
    KeAcquireSpinLock(&State->Lock, &OldIrql);
    Limit = State->RequestedLimit;
    KeReleaseSpinLock(&State->Lock, OldIrql);
    return Limit;
}

ULONG DxgkPresentLimitCoreGetReserved(_Inout_ PDXGK_PRESENT_LIMIT_CORE State)
{
    KIRQL OldIrql;
    ULONG Reserved;

    if (State == NULL)
        return 0;
    KeAcquireSpinLock(&State->Lock, &OldIrql);
    Reserved = State->Reserved;
    KeReleaseSpinLock(&State->Lock, OldIrql);
    return Reserved;
}

VOID DxgkDevicePresentLimitInitialize(_Out_ PDXGK_DEVICE_PRESENT_LIMIT Limit, _In_ ULONG DefaultLimit)
{
    ULONG Index;

    ASSERT(Limit != NULL);
    for (Index = 0; Index < RTL_NUMBER_OF(Limit->Source); ++Index)
        DxgkPresentLimitCoreInitialize(&Limit->Source[Index], DefaultLimit);
}

NTSTATUS DxgkDevicePresentLimitSet(_Inout_ PDXGK_DEVICE_PRESENT_LIMIT Limit, _In_ ULONG RequestedLimit, _In_ ULONG DefaultLimit, _In_ ULONG MaximumLimit)
{
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Index;

    ASSERT(Limit != NULL);
    for (Index = 0; Index < RTL_NUMBER_OF(Limit->Source) && NT_SUCCESS(Status); ++Index)
        Status = DxgkPresentLimitCoreSet(&Limit->Source[Index], RequestedLimit, DefaultLimit, MaximumLimit);
    return Status;
}

PDXGK_PRESENT_LIMIT_CORE DxgkDevicePresentLimitForSource(_In_ PDXGK_DEVICE_PRESENT_LIMIT Limit, _In_ ULONG SourceId)
{
    ASSERT(Limit != NULL);
    return &Limit->Source[min(SourceId, RTL_NUMBER_OF(Limit->Source) - 1)];
}

BOOLEAN
DxgkPresentQueueCoreRemove(
    _Inout_ PKSPIN_LOCK Lock,
    _Inout_ PVOID Entries,
    _In_ SIZE_T EntrySize,
    _In_ ULONG Capacity,
    _Inout_ PULONG Head,
    _Inout_ PULONG Tail,
    _Inout_ PULONG Count,
    _In_ PDXGK_PRESENT_QUEUE_MATCH Match,
    _In_opt_ PVOID MatchContext,
    _Out_ PVOID RemovedEntry)
{
    PUCHAR EntryBytes = Entries;
    KIRQL OldIrql;
    ULONG Offset;
    ULONG Shift;

    if (Lock == NULL || Entries == NULL || EntrySize == 0 || Capacity == 0 || Head == NULL || Tail == NULL || Count == NULL || Match == NULL || RemovedEntry == NULL)
        return FALSE;

    KeAcquireSpinLock(Lock, &OldIrql);
    if (*Head >= Capacity || *Tail >= Capacity || *Count > Capacity || Capacity > MAXULONG_PTR / EntrySize)
    {
        KeReleaseSpinLock(Lock, OldIrql);
        return FALSE;
    }
    for (Offset = 0; Offset < *Count; ++Offset)
    {
        ULONG Index = (*Head + Offset) % Capacity;
        PVOID Entry = EntryBytes + ((SIZE_T)Index * EntrySize);

        if (!Match(Entry, MatchContext))
            continue;
        RtlCopyMemory(RemovedEntry, Entry, EntrySize);
        for (Shift = Offset; Shift + 1 < *Count; ++Shift)
        {
            ULONG Destination = (*Head + Shift) % Capacity;
            ULONG Source = (*Head + Shift + 1) % Capacity;

            RtlCopyMemory(EntryBytes + ((SIZE_T)Destination * EntrySize), EntryBytes + ((SIZE_T)Source * EntrySize), EntrySize);
        }
        *Tail = (*Tail + Capacity - 1) % Capacity;
        RtlZeroMemory(EntryBytes + ((SIZE_T)*Tail * EntrySize), EntrySize);
        (*Count)--;
        KeReleaseSpinLock(Lock, OldIrql);
        return TRUE;
    }
    KeReleaseSpinLock(Lock, OldIrql);
    return FALSE;
}

NTSTATUS DxgkPresentVBlankWaitResult(_In_ BOOLEAN VBlankArrived)
{
    return VBlankArrived ? STATUS_SUCCESS : STATUS_TIMEOUT;
}

/* A source outside the desktop topology has no v-blank to wait for, so the wait is refused at once. */
NTSTATUS
DxgkPresentVBlankSourceStatus(
    _In_ BOOLEAN VsyncInterruptEnabled,
    _In_ BOOLEAN ModeKnown,
    _In_ BOOLEAN ScanoutPath)
{
    UNREFERENCED_PARAMETER(VsyncInterruptEnabled);
    UNREFERENCED_PARAMETER(ScanoutPath);
    return ModeKnown ? STATUS_SUCCESS : STATUS_GRAPHICS_PRESENT_OCCLUDED;
}

/* A desktop source without hardware v-blank (no VSync interrupt or no scan-out path) keeps a cadence at its refresh rate. */
BOOLEAN
DxgkPresentVBlankSourceSynthesized(
    _In_ BOOLEAN VsyncInterruptEnabled,
    _In_ BOOLEAN ModeKnown,
    _In_ BOOLEAN ScanoutPath)
{
    return ModeKnown && (!VsyncInterruptEnabled || !ScanoutPath);
}

ULONGLONG
DxgkPresentVBlankSynthesizedPeriod(
    _In_ ULONG RefreshNumerator,
    _In_ ULONG RefreshDenominator)
{
    ULONGLONG Period;

    /* Fall back to 60 Hz only when the mode specifies no refresh rate at all. */
    if (RefreshNumerator == 0 || RefreshDenominator == 0)
        return 10000000ULL / 60;
    Period = 10000000ULL * RefreshDenominator / RefreshNumerator;
    if (Period == 0)
        return 1;
    return Period < DXGK_VBLANK_WAIT_TIMEOUT_100NS ? Period : DXGK_VBLANK_WAIT_TIMEOUT_100NS;
}

LONGLONG
DxgkPresentVBlankSynthesizedNextDue(
    _In_ ULONGLONG InterruptTime,
    _In_ ULONGLONG Period)
{
    ULONGLONG Remaining;

    ASSERT(Period != 0);
    ASSERT(Period <= DXGK_VBLANK_WAIT_TIMEOUT_100NS);
    Remaining = Period - (InterruptTime % Period);
    ASSERT(Remaining != 0);
    ASSERT(Remaining <= Period);
    return -(LONGLONG)Remaining;
}

VOID
DxgkPresentSynthesizedScanLine(
    _In_ ULONGLONG InterruptTime,
    _In_ ULONGLONG Period,
    _In_ ULONG ActiveHeight,
    _Out_ PULONG ScanLine,
    _Out_ PBOOLEAN InVerticalBlank)
{
    ULONGLONG Phase;
    ULONG BlankLines;
    ULONG TotalLines;
    ULONG Line;

    ASSERT(Period != 0);
    ASSERT(ScanLine != NULL);
    ASSERT(InVerticalBlank != NULL);

    if (ActiveHeight == 0)
    {
        *ScanLine = 0;
        *InVerticalBlank = TRUE;
        return;
    }

    BlankLines = ActiveHeight / 20;
    if (BlankLines == 0)
        BlankLines = 1;
    TotalLines = ActiveHeight + BlankLines;
    Phase = InterruptTime % Period;
    Line = (ULONG)((Phase * TotalLines) / Period);
    if (Line >= ActiveHeight)
    {
        *ScanLine = 0;
        *InVerticalBlank = TRUE;
    }
    else
    {
        *ScanLine = Line;
        *InVerticalBlank = FALSE;
    }
}

DXGK_CROSS_PRESENT_ACTION
DxgkPresentCrossAdapterAction(
    _In_ ULONG FlipInterval,
    _In_ BOOLEAN VBlankDelivered)
{
    if (FlipInterval == 0)
        return DxgkCrossPresentCopy;
    /* Sources with hardware or synthesized v-blank pulse the queue and take DxgkCrossPresentQueue. */
    return VBlankDelivered ? DxgkCrossPresentQueue : DxgkCrossPresentCopyThenWait;
}

BOOLEAN
DxgkPresentIntervalElapsed(
    _In_ LONG64 VBlankCount,
    _In_ LONG64 LastPresentVBlank,
    _In_ ULONG FlipInterval)
{
    ASSERT(VBlankCount >= LastPresentVBlank);
    return FlipInterval == 0 || VBlankCount - LastPresentVBlank >= (LONG64)FlipInterval;
}

NTSTATUS
DxgkFlipCoreWaitStatus(
    _In_ BOOLEAN Armed,
    _In_ BOOLEAN AdapterStopped,
    _In_ BOOLEAN PresenterGone)
{
    if (AdapterStopped || (PresenterGone && !Armed))
        return STATUS_DEVICE_REMOVED;
    return STATUS_SUCCESS;
}

VOID
DxgkFlipCoreRecordFault(
    _Inout_ PDXGK_FLIP_FAULT_CORE Fault,
    _In_ NTSTATUS Status,
    _In_ LONG64 ModeSetGeneration)
{
    ASSERT(!NT_SUCCESS(Status));
    ASSERT(NT_SUCCESS(Fault->Status));
    Fault->Status = Status;
    Fault->ModeSetGeneration = ModeSetGeneration;
}

BOOLEAN
DxgkFlipCoreFaultSuperseded(
    _In_ const DXGK_FLIP_FAULT_CORE *Fault,
    _In_ LONG64 ModeSetGeneration)
{
    ASSERT(ModeSetGeneration >= Fault->ModeSetGeneration);
    return !NT_SUCCESS(Fault->Status) && Fault->ModeSetGeneration != ModeSetGeneration;
}
