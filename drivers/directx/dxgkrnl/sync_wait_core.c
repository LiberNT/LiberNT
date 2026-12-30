/*
 * PROJECT:     LiberNT WDDM DirectX Graphics Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Nonpaged monitored-fence CPU wait registry core
 */

#include "sync_wait_core.h"

#define DXGK_SYNC_WAIT_STATE_INITIAL 0
#define DXGK_SYNC_WAIT_STATE_REGISTERED 1
#define DXGK_SYNC_WAIT_STATE_COMPLETED 2

static UINT64
DxgkpSyncWaitReadEffectivePage(
    _In_ const DXGK_SYNC_WAIT_CORE_UPDATE *Update)
{
    UINT64 Effective = Update->NewValue;

    if (Update->PublishedValue != NULL)
    {
        UINT64 PageNow = (UINT64)InterlockedCompareExchange64((volatile LONG64 *)Update->PublishedValue, 0, 0);

        if (PageNow > Effective)
            Effective = PageNow;
    }
    return Effective;
}

static UINT64
DxgkpSyncWaitPublishMax64(
    _Inout_ volatile LONG64 *Target,
    _In_ UINT64 FloorValue)
{
    UINT64 Current;

    ASSERT(Target != NULL);
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    Current = (UINT64)InterlockedCompareExchange64(Target, 0, 0);
    while (Current < FloorValue)
    {
        UINT64 Observed = (UINT64)InterlockedCompareExchange64(Target,
                                                               (LONG64)FloorValue,
                                                               (LONG64)Current);

        if (Observed == Current)
        {
            Current = FloorValue;
            break;
        }
        Current = Observed;
    }
    ASSERT(Current >= FloorValue);
    return Current;
}

C_ASSERT((DXGK_SYNC_WAIT_CORE_BUCKETS & (DXGK_SYNC_WAIT_CORE_BUCKETS - 1)) == 0);

static UINT64
DxgkpSyncWaitReadFenceValue(
    _In_ volatile LONG64 *FenceValue)
{
    return (UINT64)InterlockedCompareExchange64(FenceValue, 0, 0);
}

static ULONG
DxgkpSyncWaitObjectBucket(
    _In_ PVOID Object)
{
    ULONG_PTR Value = (ULONG_PTR)Object;

    return (ULONG)(((Value >> 4) ^ (Value >> 12)) & (DXGK_SYNC_WAIT_CORE_BUCKETS - 1));
}

static BOOLEAN
DxgkpSyncWaitConditionSatisfiedLocked(
    _In_ PDXGK_SYNC_WAIT_CORE_REQUEST Request)
{
    ULONG Index;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    for (Index = 0; Index < Request->TargetCount; ++Index)
    {
        BOOLEAN Reached = DxgkpSyncWaitReadFenceValue(Request->Targets[Index].FenceValue) >= Request->Targets[Index].TargetValue;

        if (Request->WaitAny && Reached)
            return TRUE;
        if (!Request->WaitAny && !Reached)
            return FALSE;
    }
    return Request->WaitAny ? FALSE : TRUE;
}

static VOID
DxgkpSyncWaitCompleteList(
    _Inout_ PLIST_ENTRY CompletionList)
{
    while (!IsListEmpty(CompletionList))
    {
        PDXGK_SYNC_WAIT_CORE_REQUEST Request = CONTAINING_RECORD(RemoveHeadList(CompletionList), DXGK_SYNC_WAIT_CORE_REQUEST, RegistryEntry);

        InitializeListHead(&Request->RegistryEntry);
        Request->CompletionRoutine(Request, Request->CompletionStatus, Request->CompletionContext);
    }
}

static VOID
DxgkpSyncWaitMoveCompletedLocked(
    _Inout_ PDXGK_SYNC_WAIT_CORE_REGISTRY Registry,
    _Inout_ PDXGK_SYNC_WAIT_CORE_REQUEST Request,
    _In_ NTSTATUS Status,
    _Inout_ PLIST_ENTRY CompletionList)
{
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(Request->State == DXGK_SYNC_WAIT_STATE_REGISTERED);
    RemoveEntryList(&Request->RegistryEntry);
    if (Request->TargetCount == 1)
    {
        ASSERT(Registry->SingleCount > 0);
        Registry->SingleCount--;
    }
    Request->State = DXGK_SYNC_WAIT_STATE_COMPLETED;
    Request->CompletionStatus = Status;
    InsertTailList(CompletionList, &Request->RegistryEntry);
}

static VOID
DxgkpSyncWaitCollectListSatisfiedLocked(
    _Inout_ PDXGK_SYNC_WAIT_CORE_REGISTRY Registry,
    _Inout_ PLIST_ENTRY ListHead,
    _Inout_ PLIST_ENTRY CompletionList)
{
    PLIST_ENTRY Entry = ListHead->Flink;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    while (Entry != ListHead)
    {
        PDXGK_SYNC_WAIT_CORE_REQUEST Request = CONTAINING_RECORD(Entry, DXGK_SYNC_WAIT_CORE_REQUEST, RegistryEntry);
        PLIST_ENTRY Next = Entry->Flink;

        if (DxgkpSyncWaitConditionSatisfiedLocked(Request))
            DxgkpSyncWaitMoveCompletedLocked(Registry, Request, STATUS_SUCCESS, CompletionList);
        Entry = Next;
    }
}

static VOID
DxgkpSyncWaitCollectBucketSatisfiedLocked(
    _Inout_ PDXGK_SYNC_WAIT_CORE_REGISTRY Registry,
    _Inout_ PLIST_ENTRY Bucket,
    _In_ PVOID Object,
    _In_ UINT64 NewValue,
    _Inout_ PLIST_ENTRY CompletionList)
{
    PLIST_ENTRY Entry = Bucket->Flink;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    while (Entry != Bucket)
    {
        PDXGK_SYNC_WAIT_CORE_REQUEST Request = CONTAINING_RECORD(Entry, DXGK_SYNC_WAIT_CORE_REQUEST, RegistryEntry);
        PLIST_ENTRY Next = Entry->Flink;

        ASSERT(Request->TargetCount == 1);
        if (Request->Targets[0].TargetValue > NewValue)
            break;
        if (Request->Targets[0].Object == Object &&
            DxgkpSyncWaitReadFenceValue(Request->Targets[0].FenceValue) >= Request->Targets[0].TargetValue)
        {
            DxgkpSyncWaitMoveCompletedLocked(Registry, Request, STATUS_SUCCESS, CompletionList);
        }
        Entry = Next;
    }
}

VOID
DxgkSyncWaitCoreInitializeRegistry(
    _Out_ PDXGK_SYNC_WAIT_CORE_REGISTRY Registry)
{
    ULONG BucketIndex;

    RtlZeroMemory(Registry, sizeof(*Registry));
    KeInitializeSpinLock(&Registry->Lock);
    InitializeListHead(&Registry->RequestList);
    for (BucketIndex = 0; BucketIndex < DXGK_SYNC_WAIT_CORE_BUCKETS; ++BucketIndex)
        InitializeListHead(&Registry->SingleBuckets[BucketIndex]);
    Registry->ShutdownStatus = STATUS_DEVICE_REMOVED;
}

VOID
DxgkSyncWaitCoreInitializeRequest(
    _Out_ PDXGK_SYNC_WAIT_CORE_REQUEST Request,
    _In_reads_(TargetCount) PDXGK_SYNC_WAIT_CORE_TARGET Targets,
    _In_ ULONG TargetCount,
    _In_ BOOLEAN WaitAny,
    _In_opt_ PDXGK_SYNC_WAIT_CORE_ADMISSION AdmissionRoutine,
    _In_ PDXGK_SYNC_WAIT_CORE_COMPLETION CompletionRoutine,
    _In_opt_ PVOID CompletionContext)
{
    RtlZeroMemory(Request, sizeof(*Request));
    InitializeListHead(&Request->RegistryEntry);
    Request->WaitAny = WaitAny;
    Request->TargetCount = TargetCount;
    Request->Targets = Targets;
    Request->AdmissionRoutine = AdmissionRoutine;
    Request->CompletionRoutine = CompletionRoutine;
    Request->CompletionContext = CompletionContext;
}

NTSTATUS
DxgkSyncWaitCoreRegister(
    _Inout_ PDXGK_SYNC_WAIT_CORE_REGISTRY Registry,
    _Inout_ PDXGK_SYNC_WAIT_CORE_REQUEST Request)
{
    KIRQL OldIrql;
    BOOLEAN CompleteNow;
    NTSTATUS Status = STATUS_SUCCESS;

    if (Registry == NULL || Request == NULL || Request->Targets == NULL || Request->TargetCount == 0 || Request->CompletionRoutine == NULL)
        return STATUS_INVALID_PARAMETER;
    KeAcquireSpinLock(&Registry->Lock, &OldIrql);
    if (Registry->ShuttingDown)
    {
        Status = Registry->ShutdownStatus;
        CompleteNow = FALSE;
    }
    else if (Request->AdmissionRoutine != NULL && !NT_SUCCESS(Status = Request->AdmissionRoutine(Request, Request->CompletionContext)))
    {
        CompleteNow = FALSE;
    }
    else
    {
        ASSERT(Request->State == DXGK_SYNC_WAIT_STATE_INITIAL);
        CompleteNow = DxgkpSyncWaitConditionSatisfiedLocked(Request);
        Request->State = CompleteNow ? DXGK_SYNC_WAIT_STATE_COMPLETED : DXGK_SYNC_WAIT_STATE_REGISTERED;
        Request->CompletionStatus = STATUS_SUCCESS;
        if (!CompleteNow)
        {
            if (Request->TargetCount == 1)
            {
                UINT64 TargetValue = Request->Targets[0].TargetValue;
                PLIST_ENTRY Bucket = &Registry->SingleBuckets[DxgkpSyncWaitObjectBucket(Request->Targets[0].Object)];
                PLIST_ENTRY Entry = Bucket->Blink;

                while (Entry != Bucket)
                {
                    PDXGK_SYNC_WAIT_CORE_REQUEST Existing = CONTAINING_RECORD(Entry, DXGK_SYNC_WAIT_CORE_REQUEST, RegistryEntry);

                    ASSERT(Existing->TargetCount == 1);
                    if (Existing->Targets[0].TargetValue <= TargetValue)
                        break;
                    Entry = Entry->Blink;
                }
                InsertHeadList(Entry, &Request->RegistryEntry);
                Registry->SingleCount++;
            }
            else
            {
                InsertTailList(&Registry->RequestList, &Request->RegistryEntry);
            }
        }
    }
    KeReleaseSpinLock(&Registry->Lock, OldIrql);
    if (CompleteNow)
        Request->CompletionRoutine(Request, STATUS_SUCCESS, Request->CompletionContext);
    return Status;
}

NTSTATUS
DxgkSyncWaitCorePublishBatch(
    _Inout_ PDXGK_SYNC_WAIT_CORE_REGISTRY Registry,
    _In_reads_(UpdateCount) PDXGK_SYNC_WAIT_CORE_UPDATE Updates,
    _In_ ULONG UpdateCount,
    _In_ BOOLEAN AllowFenceRewind,
    _In_opt_ PDXGK_SYNC_WAIT_CORE_PUBLISH_ADMISSION AdmissionRoutine,
    _In_opt_ PVOID AdmissionContext)
{
    UINT64 ValidatedFloors[DXGK_SYNC_WAIT_CORE_MAX_BATCH];
    LIST_ENTRY CompletionList;
    KIRQL OldIrql;
    ULONG Index;
    NTSTATUS Status = STATUS_SUCCESS;

    if (Registry == NULL || Updates == NULL || UpdateCount == 0 ||
        UpdateCount > DXGK_SYNC_WAIT_CORE_MAX_BATCH)
        return STATUS_INVALID_PARAMETER;
    InitializeListHead(&CompletionList);
    KeAcquireSpinLock(&Registry->Lock, &OldIrql);
    if (Registry->ShuttingDown)
    {
        Status = Registry->ShutdownStatus;
        goto CleanupLocked;
    }
    if (AdmissionRoutine != NULL)
    {
        Status = AdmissionRoutine(AdmissionContext);
        if (!NT_SUCCESS(Status))
            goto CleanupLocked;
    }
    /*
     * A monitored fence only moves forward unless the caller says otherwise.
     * Refuse the request rather than dropping it: this used to skip the update
     * and still report success, so a caller that signalled backwards was told
     * its signal had taken effect while the value never moved -- and it has no
     * way to find out, because the fence reads back as whatever it already was.
     * Windows returns STATUS_INVALID_PARAMETER here, and that is measurably
     * what a caller needs to see.
     *
     * Checked across the whole batch before anything is written, because a
     * batch that is refused must not have applied part of itself.
     */
    if (!AllowFenceRewind)
    {
        for (Index = 0; Index < UpdateCount; ++Index)
        {
            UINT64 CachedNow;
            UINT64 EffectiveValue;

            ASSERT(Updates[Index].FenceValue != NULL);
            CachedNow = (UINT64)InterlockedCompareExchange64(Updates[Index].FenceValue, 0, 0);
            EffectiveValue = DxgkpSyncWaitReadEffectivePage(&Updates[Index]);
            if (EffectiveValue <= CachedNow)
            {
                Status = STATUS_INVALID_PARAMETER;
                goto CleanupLocked;
            }
            ASSERT(EffectiveValue > CachedNow);
            ValidatedFloors[Index] = EffectiveValue;
        }
    }

    for (Index = 0; Index < UpdateCount; ++Index)
    {
        ASSERT(Updates[Index].FenceValue != NULL);
        if (AllowFenceRewind)
        {
            InterlockedExchange64(Updates[Index].FenceValue, (LONG64)Updates[Index].NewValue);
            if (Updates[Index].PublishedValue != NULL)
                InterlockedExchange64((volatile LONG64 *)Updates[Index].PublishedValue, (LONG64)Updates[Index].NewValue);
        }
        else
        {
            UINT64 EffectiveValue = ValidatedFloors[Index];
            UINT64 PublishedFence;

            /*
             * Validation already committed EffectiveValue (> CachedNow) as the floor
             * for this entry.  If the GPU overwrote the shared page between validation
             * and publication, advance both the page and FenceValue to at least that
             * floor (or higher if the GPU progressed further) so progress never regresses
             * and satisfied waiters still complete.
             */
            if (Updates[Index].PublishedValue != NULL)
                EffectiveValue = DxgkpSyncWaitPublishMax64((volatile LONG64 *)Updates[Index].PublishedValue,
                                                           EffectiveValue);
            PublishedFence = DxgkpSyncWaitPublishMax64(Updates[Index].FenceValue, EffectiveValue);
            ASSERT(PublishedFence >= ValidatedFloors[Index]);
            UNREFERENCED_PARAMETER(PublishedFence);
        }
    }
    KeMemoryBarrier();
    if (Registry->SingleCount != 0)
    {
        for (Index = 0; Index < UpdateCount; ++Index)
        {
            PLIST_ENTRY Bucket = &Registry->SingleBuckets[DxgkpSyncWaitObjectBucket(Updates[Index].Object)];

            if (!IsListEmpty(Bucket))
            {
                DxgkpSyncWaitCollectBucketSatisfiedLocked(Registry,
                                                          Bucket,
                                                          Updates[Index].Object,
                                                          DxgkpSyncWaitReadFenceValue(Updates[Index].FenceValue),
                                                          &CompletionList);
            }
        }
    }
    if (!IsListEmpty(&Registry->RequestList))
        DxgkpSyncWaitCollectListSatisfiedLocked(Registry, &Registry->RequestList, &CompletionList);
    Status = STATUS_SUCCESS;

CleanupLocked:
    KeReleaseSpinLock(&Registry->Lock, OldIrql);
    if (NT_SUCCESS(Status))
        DxgkpSyncWaitCompleteList(&CompletionList);
    return Status;
}

/* A retired value the fence already reached was published by another processor, so it is current rather than refused. */
NTSTATUS
DxgkSyncWaitCoreRetiredStatus(
    _In_ NTSTATUS PublishStatus,
    _In_ volatile LONG64 *FenceValue,
    _In_ UINT64 RetiredValue)
{
    ASSERT(FenceValue != NULL);

    if (PublishStatus == STATUS_INVALID_PARAMETER &&
        (UINT64)InterlockedCompareExchange64(FenceValue, 0, 0) >= RetiredValue)
    {
        return STATUS_SUCCESS;
    }
    return PublishStatus;
}

/* Completes requests an update published under another registry satisfied. */
VOID
DxgkSyncWaitCoreReevaluate(
    _Inout_ PDXGK_SYNC_WAIT_CORE_REGISTRY Registry)
{
    LIST_ENTRY CompletionList;
    KIRQL OldIrql;
    ULONG BucketIndex;

    if (Registry == NULL)
        return;
    InitializeListHead(&CompletionList);
    KeAcquireSpinLock(&Registry->Lock, &OldIrql);
    if (!Registry->ShuttingDown)
    {
        KeMemoryBarrier();
        if (Registry->SingleCount != 0)
        {
            for (BucketIndex = 0; BucketIndex < DXGK_SYNC_WAIT_CORE_BUCKETS; ++BucketIndex)
            {
                if (!IsListEmpty(&Registry->SingleBuckets[BucketIndex]))
                    DxgkpSyncWaitCollectListSatisfiedLocked(Registry, &Registry->SingleBuckets[BucketIndex], &CompletionList);
            }
        }
        if (!IsListEmpty(&Registry->RequestList))
            DxgkpSyncWaitCollectListSatisfiedLocked(Registry, &Registry->RequestList, &CompletionList);
    }
    KeReleaseSpinLock(&Registry->Lock, OldIrql);
    DxgkpSyncWaitCompleteList(&CompletionList);
}

VOID
DxgkSyncWaitCoreCancelObject(
    _Inout_ PDXGK_SYNC_WAIT_CORE_REGISTRY Registry,
    _In_ PVOID Object,
    _In_ NTSTATUS Status)
{
    LIST_ENTRY CompletionList;
    PLIST_ENTRY Bucket;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    if (Registry == NULL || Object == NULL)
        return;
    InitializeListHead(&CompletionList);
    KeAcquireSpinLock(&Registry->Lock, &OldIrql);
    Bucket = &Registry->SingleBuckets[DxgkpSyncWaitObjectBucket(Object)];
    Entry = Bucket->Flink;
    while (Entry != Bucket)
    {
        PDXGK_SYNC_WAIT_CORE_REQUEST Request = CONTAINING_RECORD(Entry, DXGK_SYNC_WAIT_CORE_REQUEST, RegistryEntry);
        PLIST_ENTRY Next = Entry->Flink;

        ASSERT(Request->TargetCount == 1);
        if (Request->Targets[0].Object == Object)
            DxgkpSyncWaitMoveCompletedLocked(Registry, Request, Status, &CompletionList);
        Entry = Next;
    }
    Entry = Registry->RequestList.Flink;
    while (Entry != &Registry->RequestList)
    {
        PDXGK_SYNC_WAIT_CORE_REQUEST Request = CONTAINING_RECORD(Entry, DXGK_SYNC_WAIT_CORE_REQUEST, RegistryEntry);
        PLIST_ENTRY Next = Entry->Flink;
        ULONG Index;

        for (Index = 0; Index < Request->TargetCount; ++Index)
        {
            if (Request->Targets[Index].Object == Object)
            {
                DxgkpSyncWaitMoveCompletedLocked(Registry, Request, Status, &CompletionList);
                break;
            }
        }
        Entry = Next;
    }
    KeReleaseSpinLock(&Registry->Lock, OldIrql);
    DxgkpSyncWaitCompleteList(&CompletionList);
}

static VOID
DxgkpSyncWaitCancelAdmittedLocked(
    _Inout_ PDXGK_SYNC_WAIT_CORE_REGISTRY Registry,
    _In_ PLIST_ENTRY List,
    _In_ PDXGK_SYNC_WAIT_CORE_ADMISSION AdmissionRoutine,
    _In_ NTSTATUS Status,
    _Inout_ PLIST_ENTRY CompletionList)
{
    PLIST_ENTRY Entry = List->Flink;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    while (Entry != List)
    {
        PDXGK_SYNC_WAIT_CORE_REQUEST Request = CONTAINING_RECORD(Entry, DXGK_SYNC_WAIT_CORE_REQUEST, RegistryEntry);

        Entry = Entry->Flink;
        if (Request->AdmissionRoutine == AdmissionRoutine)
            DxgkpSyncWaitMoveCompletedLocked(Registry, Request, Status, CompletionList);
    }
}

/* Ends the waits one kind of waiter registered and leaves the registry open. */
VOID
DxgkSyncWaitCoreCancelAdmitted(
    _Inout_ PDXGK_SYNC_WAIT_CORE_REGISTRY Registry,
    _In_ PDXGK_SYNC_WAIT_CORE_ADMISSION AdmissionRoutine,
    _In_ NTSTATUS Status)
{
    LIST_ENTRY CompletionList;
    KIRQL OldIrql;
    ULONG BucketIndex;

    ASSERT(Registry != NULL);
    ASSERT(AdmissionRoutine != NULL);
    ASSERT(!NT_SUCCESS(Status));
    InitializeListHead(&CompletionList);
    KeAcquireSpinLock(&Registry->Lock, &OldIrql);
    for (BucketIndex = 0; BucketIndex < DXGK_SYNC_WAIT_CORE_BUCKETS; ++BucketIndex)
        DxgkpSyncWaitCancelAdmittedLocked(Registry, &Registry->SingleBuckets[BucketIndex], AdmissionRoutine, Status, &CompletionList);
    DxgkpSyncWaitCancelAdmittedLocked(Registry, &Registry->RequestList, AdmissionRoutine, Status, &CompletionList);
    KeReleaseSpinLock(&Registry->Lock, OldIrql);
    DxgkpSyncWaitCompleteList(&CompletionList);
}

VOID
DxgkSyncWaitCoreCancelAll(
    _Inout_ PDXGK_SYNC_WAIT_CORE_REGISTRY Registry,
    _In_ NTSTATUS Status,
    _In_ BOOLEAN ShutDown)
{
    LIST_ENTRY CompletionList;
    KIRQL OldIrql;
    ULONG BucketIndex;

    if (Registry == NULL)
        return;
    InitializeListHead(&CompletionList);
    KeAcquireSpinLock(&Registry->Lock, &OldIrql);
    if (ShutDown && !Registry->ShuttingDown)
    {
        Registry->ShuttingDown = TRUE;
        Registry->ShutdownStatus = Status;
    }
    for (BucketIndex = 0; BucketIndex < DXGK_SYNC_WAIT_CORE_BUCKETS; ++BucketIndex)
    {
        while (!IsListEmpty(&Registry->SingleBuckets[BucketIndex]))
        {
            PDXGK_SYNC_WAIT_CORE_REQUEST Request = CONTAINING_RECORD(Registry->SingleBuckets[BucketIndex].Flink, DXGK_SYNC_WAIT_CORE_REQUEST, RegistryEntry);

            DxgkpSyncWaitMoveCompletedLocked(Registry, Request, Status, &CompletionList);
        }
    }
    ASSERT(Registry->SingleCount == 0);
    while (!IsListEmpty(&Registry->RequestList))
    {
        PDXGK_SYNC_WAIT_CORE_REQUEST Request = CONTAINING_RECORD(Registry->RequestList.Flink, DXGK_SYNC_WAIT_CORE_REQUEST, RegistryEntry);

        DxgkpSyncWaitMoveCompletedLocked(Registry, Request, Status, &CompletionList);
    }
    KeReleaseSpinLock(&Registry->Lock, OldIrql);
    DxgkpSyncWaitCompleteList(&CompletionList);
}

BOOLEAN
DxgkSyncWaitCoreIsEmpty(
    _Inout_ PDXGK_SYNC_WAIT_CORE_REGISTRY Registry)
{
    KIRQL OldIrql;
    BOOLEAN Empty;

    if (Registry == NULL)
        return TRUE;
    KeAcquireSpinLock(&Registry->Lock, &OldIrql);
    Empty = IsListEmpty(&Registry->RequestList) && Registry->SingleCount == 0;
    KeReleaseSpinLock(&Registry->Lock, OldIrql);
    return Empty;
}
