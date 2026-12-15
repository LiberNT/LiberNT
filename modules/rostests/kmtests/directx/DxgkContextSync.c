/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Scheduler-ordered synchronization state contract tests
 */

#include <kmt_test.h>
#include "context_sync_core.h"
#include "context_create_core.h"

typedef struct _DXGK_CONTEXT_SYNC_TEST_OBJECT
{
    DXGK_CONTEXT_SYNC_CORE_OBJECT Core;
    volatile LONG Destroying;
    volatile LONG64 FenceValue;
    volatile LONG64 FenceQueuedValue;
    volatile LONG MutexOwned;
    volatile LONG64 SemaphoreCount;
    PVOID volatile MutexQueuedOwner;
    volatile LONG64 SemaphoreQueuedCount;
    KSPIN_LOCK SemaphoreWaitLock;
    LIST_ENTRY SemaphoreWaitQueue;
    KEVENT StateEvent;
    KEVENT NotificationEvent;
} DXGK_CONTEXT_SYNC_TEST_OBJECT, *PDXGK_CONTEXT_SYNC_TEST_OBJECT;

typedef struct _DXGK_CONTEXT_SYNC_RELEASE_TEST
{
    LONG TotalCount;
    LONG KindCounts[DxgkContextSyncReferenceEvent + 1];
} DXGK_CONTEXT_SYNC_RELEASE_TEST, *PDXGK_CONTEXT_SYNC_RELEASE_TEST;

static VOID
DxgkContextSyncTestInitializeObject(
    _Out_ PDXGK_CONTEXT_SYNC_TEST_OBJECT Object,
    _In_ D3DDDI_SYNCHRONIZATIONOBJECT_TYPE Type,
    _In_ LONG64 InitialValue,
    _In_ ULONG SemaphoreLimit)
{
    RtlZeroMemory(Object, sizeof(*Object));
    Object->FenceValue = InitialValue;
    Object->MutexOwned = Type == D3DDDI_SYNCHRONIZATION_MUTEX && InitialValue == 0;
    Object->SemaphoreCount = InitialValue;
    Object->MutexQueuedOwner = Object->MutexOwned ? DXGK_CONTEXT_SYNC_MUTEX_CREATOR_OWNER : NULL;
    Object->SemaphoreQueuedCount = InitialValue;
    KeInitializeEvent(&Object->StateEvent, NotificationEvent, InitialValue != 0);
    KeInitializeEvent(&Object->NotificationEvent, NotificationEvent, FALSE);
    Object->Core.Identity = Object;
    Object->Core.Type = Type;
    Object->Core.Destroying = &Object->Destroying;
    Object->Core.FenceValue = &Object->FenceValue;
    Object->Core.FenceQueuedValue = &Object->FenceQueuedValue;
    Object->Core.MutexOwned = &Object->MutexOwned;
    Object->Core.SemaphoreCount = &Object->SemaphoreCount;
    Object->Core.SemaphoreLimit = SemaphoreLimit;
    Object->Core.StateEvent = &Object->StateEvent;
    Object->Core.NotificationEvent = Type == D3DDDI_CPU_NOTIFICATION ? &Object->NotificationEvent : NULL;
    Object->Core.MutexQueuedOwner = &Object->MutexQueuedOwner;
    Object->Core.SemaphoreQueuedCount = &Object->SemaphoreQueuedCount;
    KeInitializeSpinLock(&Object->SemaphoreWaitLock);
    InitializeListHead(&Object->SemaphoreWaitQueue);
    Object->Core.SemaphoreWaitLock = &Object->SemaphoreWaitLock;
    Object->Core.SemaphoreWaitQueue = &Object->SemaphoreWaitQueue;
}

/* A value below one already reached or queued is refused, and a refused batch raises nothing. */
static VOID
DxgkContextSyncTestFenceAdmission(VOID)
{
    DXGK_CONTEXT_SYNC_TEST_OBJECT First, Second;
    DXGK_CONTEXT_SYNC_CORE_OBJECT Batch[2];
    UINT64 Values[2];

    DxgkContextSyncTestInitializeObject(&First, DXGK_CONTEXT_SYNC_TYPE_MONITORED_FENCE, 3, 0);
    DxgkContextSyncTestInitializeObject(&Second, DXGK_CONTEXT_SYNC_TYPE_MONITORED_FENCE, 0, 0);
    Batch[0] = First.Core;
    Batch[1] = Second.Core;
    Values[0] = 2;
    Values[1] = 9;
    ok_eq_hex(DxgkContextSyncCoreAdmitFenceValues(Batch, 1, 0, 0, Values), STATUS_INVALID_PARAMETER);
    ok_eq_hex(DxgkContextSyncCoreAdmitFenceValues(&Batch[1], 1, 0, 0, &Values[1]), STATUS_SUCCESS);
    ok(Second.FenceQueuedValue == 9, "queued value %I64d\n", Second.FenceQueuedValue);
    Values[0] = 5;
    Values[1] = 8;
    ok_eq_hex(DxgkContextSyncCoreAdmitFenceValues(Batch, 2, 0, 0, Values), STATUS_INVALID_PARAMETER);
    ok(First.FenceQueuedValue == 0, "a refused batch queued %I64d\n", First.FenceQueuedValue);
    Values[1] = 9;
    ok_eq_hex(DxgkContextSyncCoreAdmitFenceValues(Batch, 2, 0, 0, Values), STATUS_SUCCESS);
    ok(First.FenceQueuedValue == 5 && Second.FenceQueuedValue == 9, "queued values %I64d and %I64d\n", First.FenceQueuedValue, Second.FenceQueuedValue);
    Values[1] = 4;
    ok_eq_hex(DxgkContextSyncCoreAdmitFenceValues(Batch, 2, DXGK_CONTEXT_SYNC_ALLOW_FENCE_REWIND, 0, Values), STATUS_SUCCESS);
    ok(Second.FenceQueuedValue == 4, "a rewind queued %I64d\n", Second.FenceQueuedValue);
    ok(First.FenceValue == 3 && Second.FenceValue == 0, "admission published a value\n");
}

/* Two contexts wait on one semaphore: each wait takes the release it claimed at admission, not the first one to run. */
static VOID
DxgkContextSyncTestSemaphoreAdmissionOrder(VOID)
{
    DXGK_CONTEXT_SYNC_TEST_OBJECT Semaphore;
    DXGK_CONTEXT_SYNC_CORE_OBJECT First;
    DXGK_CONTEXT_SYNC_CORE_OBJECT Second;
    DXGK_CONTEXT_SYNC_CORE_OBJECT Third;
    ULONG Waiters[3];
    NTSTATUS Status;

    DxgkContextSyncTestInitializeObject(&Semaphore, D3DDDI_SEMAPHORE, 0, 4);
    First = Semaphore.Core;
    Second = Semaphore.Core;
    DxgkContextSyncCoreAdmitSignal(&Semaphore.Core, 1);
    Status = DxgkContextSyncCoreAdmitWait(&First, 1, &Waiters[0]);
    ok_eq_hex(Status, STATUS_SUCCESS);
    DxgkContextSyncCoreAdmitSignal(&Semaphore.Core, 1);
    Status = DxgkContextSyncCoreAdmitWait(&Second, 1, &Waiters[1]);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(Semaphore.SemaphoreQueuedCount == 0, "two waits left queued releases\n");

    Status = DxgkContextSyncCoreExecuteWait(&First, 1, 0, NULL);
    ok_eq_hex(Status, STATUS_PENDING);
    Status = DxgkContextSyncCoreExecuteWait(&Second, 1, 0, NULL);
    ok_eq_hex(Status, STATUS_PENDING);
    Status = DxgkContextSyncCoreExecuteSignal(&Semaphore.Core, 1, 0, 0, NULL, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(Semaphore.SemaphoreCount == 1, "release did not raise the count\n");
    Status = DxgkContextSyncCoreExecuteWait(&Second, 1, 0, NULL);
    ok_eq_hex(Status, STATUS_PENDING);
    ok(Semaphore.SemaphoreCount == 1, "a later wait took the count of an earlier one\n");
    Status = DxgkContextSyncCoreExecuteWait(&First, 1, 0, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(Semaphore.SemaphoreCount == 0, "the first wait did not take the count\n");
    Status = DxgkContextSyncCoreExecuteWait(&Second, 1, 0, NULL);
    ok_eq_hex(Status, STATUS_PENDING);
    Status = DxgkContextSyncCoreExecuteSignal(&Semaphore.Core, 1, 0, 0, NULL, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    Status = DxgkContextSyncCoreExecuteWait(&Second, 1, 0, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(Semaphore.SemaphoreCount == 0, "the second wait did not take its release\n");
    ok(IsListEmpty(&Semaphore.SemaphoreWaitQueue), "completed waits stayed queued\n");

    /* A cancelled wait leaves the queue and returns its claim, so the next wait can run. */
    DxgkContextSyncCoreAdmitSignal(&Semaphore.Core, 1);
    DxgkContextSyncCoreAdmitSignal(&Semaphore.Core, 1);
    First = Semaphore.Core;
    Third = Semaphore.Core;
    Status = DxgkContextSyncCoreAdmitWait(&First, 1, &Waiters[0]);
    ok_eq_hex(Status, STATUS_SUCCESS);
    Status = DxgkContextSyncCoreAdmitWait(&Third, 1, &Waiters[2]);
    ok_eq_hex(Status, STATUS_SUCCESS);
    Status = DxgkContextSyncCoreExecuteSignal(&Semaphore.Core, 1, 0, 0, NULL, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    Status = DxgkContextSyncCoreExecuteWait(&Third, 1, 0, NULL);
    ok_eq_hex(Status, STATUS_PENDING);
    DxgkContextSyncCoreCancelWait(&First, 1, &Waiters[0]);
    ok(Semaphore.SemaphoreQueuedCount == 1, "cancelled wait kept its claim\n");
    ok(First.SemaphoreWaitLink.Flink == NULL, "cancelled wait stayed queued\n");
    Status = DxgkContextSyncCoreExecuteWait(&Third, 1, 0, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(Semaphore.SemaphoreCount == 0, "the wait after a cancelled one did not run\n");
    ok(IsListEmpty(&Semaphore.SemaphoreWaitQueue), "queue not empty after the last wait\n");
}

static VOID
NTAPI
DxgkContextSyncTestRelease(
    _In_ PVOID Object,
    _In_ DXGK_CONTEXT_SYNC_REFERENCE_KIND Kind,
    _In_opt_ PVOID Context)
{
    PDXGK_CONTEXT_SYNC_RELEASE_TEST Test = Context;

    ok(Object != NULL, "released a null reference\n");
    ok(Kind > DxgkContextSyncReferenceInvalid && Kind <= DxgkContextSyncReferenceEvent, "invalid release kind %lu\n", Kind);
    InterlockedIncrement(&Test->TotalCount);
    InterlockedIncrement(&Test->KindCounts[Kind]);
}

static VOID
DxgkContextSyncTestValidation(VOID)
{
    DXGK_CONTEXT_SYNC_TEST_OBJECT Mutex;
    DXGK_CONTEXT_SYNC_TEST_OBJECT Semaphore;
    DXGK_CONTEXT_SYNC_TEST_OBJECT Fence;
    DXGK_CONTEXT_SYNC_TEST_OBJECT CpuNotification;
    DXGK_CONTEXT_SYNC_TEST_OBJECT MonitoredFence;
    DXGK_CONTEXT_SYNC_CORE_OBJECT Batch[2];
    NTSTATUS Status;
    UINT64 MonitoredValues[1];

    DxgkContextSyncTestInitializeObject(&Mutex, D3DDDI_SYNCHRONIZATION_MUTEX, 1, 0);
    DxgkContextSyncTestInitializeObject(&Semaphore, D3DDDI_SEMAPHORE, 1, 3);
    DxgkContextSyncTestInitializeObject(&Fence, D3DDDI_FENCE, 7, 0);
    DxgkContextSyncTestInitializeObject(&CpuNotification, D3DDDI_CPU_NOTIFICATION, 0, 0);
    DxgkContextSyncTestInitializeObject(&MonitoredFence, DXGK_CONTEXT_SYNC_TYPE_MONITORED_FENCE, 7, 0);
    Batch[0] = Mutex.Core;
    Batch[1] = Semaphore.Core;
    Status = DxgkContextSyncCoreValidate(DxgkContextSyncOperationLegacyWait, Batch, RTL_NUMBER_OF(Batch), 0, 0, NULL, FALSE);
    ok_eq_hex(Status, STATUS_SUCCESS);
    Status = DxgkContextSyncCoreValidate(DxgkContextSyncOperationWait2, &Fence.Core, 1, 0, 7, NULL, FALSE);
    ok_eq_hex(Status, STATUS_SUCCESS);
    Status = DxgkContextSyncCoreValidate(DxgkContextSyncOperationWait2, &Fence.Core, 1, 0, 8, NULL, FALSE);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    ok_eq_hex(DxgkContextSyncCoreAdmitFenceValues(&Fence.Core, 1, 0, 9, NULL), STATUS_SUCCESS);
    ok(Fence.FenceQueuedValue == 9, "queued value %I64d\n", Fence.FenceQueuedValue);
    Status = DxgkContextSyncCoreValidate(DxgkContextSyncOperationWait2, &Fence.Core, 1, 0, 9, NULL, FALSE);
    ok_eq_hex(Status, STATUS_SUCCESS);
    Status = DxgkContextSyncCoreValidate(DxgkContextSyncOperationWait2, &Fence.Core, 1, 0, 10, NULL, FALSE);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    Batch[0] = Fence.Core;
    Batch[1] = Fence.Core;
    Status = DxgkContextSyncCoreValidate(DxgkContextSyncOperationWait2, Batch, RTL_NUMBER_OF(Batch), 0, 7, NULL, FALSE);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    Status = DxgkContextSyncCoreValidate(DxgkContextSyncOperationLegacyWait, &Fence.Core, 1, 0, 0, NULL, FALSE);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    Status = DxgkContextSyncCoreValidate(DxgkContextSyncOperationWait2, &CpuNotification.Core, 1, 0, 0, NULL, FALSE);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    /*
     * A monitored fence used to be refused outright here.  It is now accepted,
     * because the GPU-side entry points exist to batch them -- but only with a
     * per-object value array: every monitored fence in a batch has its own
     * target, so a single shared value has nothing to say about which object it
     * belongs to.  Without the array the request is malformed, not unsupported.
     */
    Status = DxgkContextSyncCoreValidate(DxgkContextSyncOperationWait2, &MonitoredFence.Core, 1, 0, 7, NULL, FALSE);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    MonitoredValues[0] = 7;
    Status = DxgkContextSyncCoreValidate(DxgkContextSyncOperationWait2, &MonitoredFence.Core, 1, 0, 0, MonitoredValues, FALSE);
    ok_eq_hex(Status, STATUS_SUCCESS);
    /* The legacy operation has no per-object values at all, so a monitored
     * fence remains out of reach from it however it is called. */
    Status = DxgkContextSyncCoreValidate(DxgkContextSyncOperationLegacyWait, &MonitoredFence.Core, 1, 0, 0, MonitoredValues, FALSE);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    Status = DxgkContextSyncCoreValidate(DxgkContextSyncOperationSignal2, NULL, 0, DXGK_CONTEXT_SYNC_ENQUEUE_CPU_EVENT, 0, NULL, TRUE);
    ok_eq_hex(Status, STATUS_SUCCESS);
    Status = DxgkContextSyncCoreValidate(DxgkContextSyncOperationSignal2, NULL, 0, DXGK_CONTEXT_SYNC_ENQUEUE_CPU_EVENT, 0, NULL, FALSE);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    Status = DxgkContextSyncCoreValidate(DxgkContextSyncOperationSignal2, &Mutex.Core, 1, DXGK_CONTEXT_SYNC_ENQUEUE_CPU_EVENT, 0, NULL, TRUE);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    Status = DxgkContextSyncCoreValidate(DxgkContextSyncOperationSignal2, &Fence.Core, 1, DXGK_CONTEXT_SYNC_ALLOW_FENCE_REWIND, 5, NULL, FALSE);
    ok_eq_hex(Status, STATUS_SUCCESS);
    Status = DxgkContextSyncCoreValidate(DxgkContextSyncOperationSignal2, &Mutex.Core, 1, DXGK_CONTEXT_SYNC_ALLOW_FENCE_REWIND, 0, NULL, FALSE);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    Status = DxgkContextSyncCoreValidate(DxgkContextSyncOperationSignal2, &Mutex.Core, 1, 0x00000008UL, 0, NULL, FALSE);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    Status = DxgkContextSyncCoreValidate(DxgkContextSyncOperationSignal2, &Mutex.Core, 1, 0x80000000UL, 0, NULL, FALSE);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    Status = DxgkContextSyncCoreValidate(DxgkContextSyncOperationLegacySignal, &Mutex.Core, 1, DXGK_CONTEXT_SYNC_ENQUEUE_CPU_EVENT, 0, NULL, FALSE);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    Status = DxgkContextSyncCoreValidate(DxgkContextSyncOperationSignal2, &Semaphore.Core, 1, 0, 1, NULL, FALSE);
    ok_eq_hex(Status, STATUS_SUCCESS);
    Status = DxgkContextSyncCoreValidate(DxgkContextSyncOperationSignal2, &CpuNotification.Core, 1, 0, 1, NULL, FALSE);
    ok_eq_hex(Status, STATUS_SUCCESS);
    Status = DxgkContextSyncCoreValidate(DxgkContextSyncOperationSignal2, &MonitoredFence.Core, 1, 0, 0, NULL, FALSE);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    MonitoredValues[0] = 12;
    Status = DxgkContextSyncCoreValidate(DxgkContextSyncOperationSignal2, &MonitoredFence.Core, 1, 0, 0, MonitoredValues, FALSE);
    ok_eq_hex(Status, STATUS_SUCCESS);
    CpuNotification.Core.ObjectFlags = DXGK_CONTEXT_SYNC_OBJECT_SIGNAL_BY_KMD;
    Status = DxgkContextSyncCoreValidate(DxgkContextSyncOperationSignal2, &CpuNotification.Core, 1, 0, 0, NULL, FALSE);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
}

static VOID
DxgkContextSyncTestWaitAtomicity(VOID)
{
    DXGK_CONTEXT_SYNC_TEST_OBJECT Mutex;
    DXGK_CONTEXT_SYNC_TEST_OBJECT Semaphore;
    DXGK_CONTEXT_SYNC_CORE_OBJECT Batch[2];
    NTSTATUS Status;

    DxgkContextSyncTestInitializeObject(&Mutex, D3DDDI_SYNCHRONIZATION_MUTEX, 1, 0);
    DxgkContextSyncTestInitializeObject(&Semaphore, D3DDDI_SEMAPHORE, 1, 3);
    Batch[0] = Mutex.Core;
    Batch[1] = Semaphore.Core;
    Status = DxgkContextSyncCoreExecuteWait(Batch, RTL_NUMBER_OF(Batch), 0, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_long(Mutex.MutexOwned, 1);
    ok(Mutex.FenceValue == 0, "mutex state was not consumed\n");
    ok(Semaphore.SemaphoreCount == 0 && Semaphore.FenceValue == 0, "semaphore state was not consumed atomically\n");
    ok_eq_long(KeReadStateEvent(&Mutex.StateEvent), 0);
    ok_eq_long(KeReadStateEvent(&Semaphore.StateEvent), 0);

    Mutex.MutexOwned = 1;
    Mutex.FenceValue = 0;
    Semaphore.SemaphoreCount = 1;
    Semaphore.FenceValue = 1;
    Status = DxgkContextSyncCoreExecuteWait(Batch, RTL_NUMBER_OF(Batch), 0, NULL);
    ok_eq_hex(Status, STATUS_PENDING);
    ok(Semaphore.SemaphoreCount == 1 && Semaphore.FenceValue == 1, "pending batch partially consumed its semaphore\n");

    Batch[0] = Semaphore.Core;
    Batch[1] = Semaphore.Core;
    Status = DxgkContextSyncCoreExecuteWait(Batch, RTL_NUMBER_OF(Batch), 0, NULL);
    ok_eq_hex(Status, STATUS_PENDING);
    ok(Semaphore.SemaphoreCount == 1, "duplicate pending wait consumed a token\n");
    Semaphore.SemaphoreCount = 2;
    Semaphore.FenceValue = 2;
    Status = DxgkContextSyncCoreExecuteWait(Batch, RTL_NUMBER_OF(Batch), 0, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(Semaphore.SemaphoreCount == 0, "duplicate semaphore wait did not consume both tokens\n");
}

static VOID
DxgkContextSyncTestSignalAtomicity(VOID)
{
    DXGK_CONTEXT_SYNC_TEST_OBJECT Mutex;
    DXGK_CONTEXT_SYNC_TEST_OBJECT Semaphore;
    DXGK_CONTEXT_SYNC_TEST_OBJECT Fence;
    DXGK_CONTEXT_SYNC_TEST_OBJECT CpuNotification;
    DXGK_CONTEXT_SYNC_CORE_OBJECT Batch[2];
    KEVENT EnqueueEvent;
    NTSTATUS Status;

    DxgkContextSyncTestInitializeObject(&Mutex, D3DDDI_SYNCHRONIZATION_MUTEX, 0, 0);
    DxgkContextSyncTestInitializeObject(&Semaphore, D3DDDI_SEMAPHORE, 2, 2);
    Batch[0] = Mutex.Core;
    Batch[1] = Semaphore.Core;
    Status = DxgkContextSyncCoreExecuteSignal(Batch, RTL_NUMBER_OF(Batch), 0, 0, NULL, NULL);
    ok_eq_hex(Status, STATUS_SEMAPHORE_LIMIT_EXCEEDED);
    ok_eq_long(Mutex.MutexOwned, 1);
    ok(Mutex.FenceValue == 0, "overflowing signal batch partially released mutex\n");
    Semaphore.SemaphoreCount = 1;
    Semaphore.FenceValue = 1;
    Status = DxgkContextSyncCoreExecuteSignal(Batch, RTL_NUMBER_OF(Batch), 0, 0, NULL, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_long(Mutex.MutexOwned, 0);
    ok(Mutex.FenceValue == 1 && Semaphore.SemaphoreCount == 2, "successful signal did not publish all state\n");

    DxgkContextSyncTestInitializeObject(&Fence, D3DDDI_FENCE, 10, 0);
    Status = DxgkContextSyncCoreExecuteSignal(&Fence.Core, 1, 0, 5, NULL, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(Fence.FenceValue == 10, "fence rewound without AllowFenceRewind\n");
    Status = DxgkContextSyncCoreExecuteSignal(&Fence.Core, 1, DXGK_CONTEXT_SYNC_ALLOW_FENCE_REWIND, 5, NULL, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(Fence.FenceValue == 5, "AllowFenceRewind did not publish lower value\n");
    Status = DxgkContextSyncCoreExecuteSignal(&Fence.Core, 1, 0, 15, NULL, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(Fence.FenceValue == 15, "monotonic fence signal did not advance\n");

    DxgkContextSyncTestInitializeObject(&CpuNotification, D3DDDI_CPU_NOTIFICATION, 0, 0);
    ok_eq_long(KeReadStateEvent(&CpuNotification.NotificationEvent), 0);
    Status = DxgkContextSyncCoreExecuteSignal(&CpuNotification.Core, 1, 0, 0, NULL, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_long(KeReadStateEvent(&CpuNotification.NotificationEvent), 1);
    KeInitializeEvent(&EnqueueEvent, NotificationEvent, FALSE);
    ok_eq_long(KeReadStateEvent(&EnqueueEvent), 0);
    Status = DxgkContextSyncCoreExecuteSignal(NULL, 0, DXGK_CONTEXT_SYNC_ENQUEUE_CPU_EVENT, 0, NULL, &EnqueueEvent);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_long(KeReadStateEvent(&EnqueueEvent), 1);
}

static VOID
DxgkContextSyncTestQueuedOwnership(VOID)
{
    DXGK_CONTEXT_SYNC_TEST_OBJECT Owned;
    DXGK_CONTEXT_SYNC_TEST_OBJECT Free;
    DXGK_CONTEXT_SYNC_TEST_OBJECT Semaphore;
    DXGK_CONTEXT_SYNC_CORE_OBJECT Batch[2];
    ULONG Waiters[2];
    NTSTATUS Status;

    DxgkContextSyncTestInitializeObject(&Owned, D3DDDI_SYNCHRONIZATION_MUTEX, 0, 0);
    DxgkContextSyncTestInitializeObject(&Free, D3DDDI_SYNCHRONIZATION_MUTEX, 1, 0);
    Status = DxgkContextSyncCoreAdmitWait(&Owned.Core, 1, &Waiters[0]);
    ok_eq_hex(Status, STATUS_UNSUCCESSFUL);
    ok(Owned.MutexQueuedOwner == DXGK_CONTEXT_SYNC_MUTEX_CREATOR_OWNER, "refused wait changed the queued owner\n");
    DxgkContextSyncCoreAdmitSignal(&Owned.Core, 1);
    ok(Owned.MutexQueuedOwner == NULL, "queued release kept the owner\n");
    Status = DxgkContextSyncCoreAdmitWait(&Owned.Core, 1, &Waiters[0]);
    ok_eq_hex(Status, STATUS_SUCCESS);
    Status = DxgkContextSyncCoreAdmitWait(&Owned.Core, 1, &Waiters[1]);
    ok_eq_hex(Status, STATUS_UNSUCCESSFUL);
    ok(Owned.MutexQueuedOwner == &Waiters[0], "second wait replaced the queued owner\n");
    DxgkContextSyncCoreAdmitSignal(&Owned.Core, 1);
    DxgkContextSyncCoreAdmitSignal(&Owned.Core, 1);
    ok(Owned.MutexQueuedOwner == NULL, "repeated release left an owner\n");

    Batch[0] = Free.Core;
    Batch[1] = Free.Core;
    Status = DxgkContextSyncCoreAdmitWait(Batch, RTL_NUMBER_OF(Batch), &Waiters[0]);
    ok_eq_hex(Status, STATUS_UNSUCCESSFUL);
    ok(Free.MutexQueuedOwner == NULL, "refused batch kept its first claim\n");
    Batch[1] = Owned.Core;
    Owned.MutexQueuedOwner = &Waiters[1];
    Status = DxgkContextSyncCoreAdmitWait(Batch, RTL_NUMBER_OF(Batch), &Waiters[0]);
    ok_eq_hex(Status, STATUS_UNSUCCESSFUL);
    ok(Free.MutexQueuedOwner == NULL, "batch refused on its second mutex kept the first\n");
    Status = DxgkContextSyncCoreAdmitWait(&Free.Core, 1, &Waiters[0]);
    ok_eq_hex(Status, STATUS_SUCCESS);
    DxgkContextSyncCoreCancelWait(&Free.Core, 1, &Waiters[1]);
    ok(Free.MutexQueuedOwner == &Waiters[0], "cancel by another waiter dropped the claim\n");
    DxgkContextSyncCoreCancelWait(&Free.Core, 1, &Waiters[0]);
    ok(Free.MutexQueuedOwner == NULL, "cancelled wait kept its claim\n");

    DxgkContextSyncTestInitializeObject(&Semaphore, D3DDDI_SEMAPHORE, 1, 2);
    Status = DxgkContextSyncCoreAdmitWait(&Semaphore.Core, 1, &Waiters[0]);
    ok_eq_hex(Status, STATUS_SUCCESS);
    Status = DxgkContextSyncCoreAdmitWait(&Semaphore.Core, 1, &Waiters[0]);
    ok_eq_hex(Status, STATUS_UNSUCCESSFUL);
    ok(Semaphore.SemaphoreQueuedCount == 0, "refused semaphore wait changed the queued count\n");
    DxgkContextSyncCoreAdmitSignal(&Semaphore.Core, 1);
    DxgkContextSyncCoreAdmitSignal(&Semaphore.Core, 1);
    DxgkContextSyncCoreAdmitSignal(&Semaphore.Core, 1);
    ok(Semaphore.SemaphoreQueuedCount == 2, "queued releases passed the semaphore limit\n");
    ok(Semaphore.SemaphoreCount == 1, "admission touched the executed semaphore count\n");
}

static VOID
DxgkContextSyncTestDestroyAndRelease(VOID)
{
    DXGK_CONTEXT_SYNC_TEST_OBJECT Semaphore;
    DXGK_CONTEXT_SYNC_CORE_RETENTION Retention;
    DXGK_CONTEXT_SYNC_RELEASE_TEST ReleaseTest;
    ULONG References[3] = { 1, 2, 3 };
    NTSTATUS Status;

    DxgkContextSyncTestInitializeObject(&Semaphore, D3DDDI_SEMAPHORE, 1, 2);
    Semaphore.Destroying = 1;
    Status = DxgkContextSyncCoreValidate(DxgkContextSyncOperationLegacyWait, &Semaphore.Core, 1, 0, 0, NULL, FALSE);
    ok_eq_hex(Status, STATUS_DELETE_PENDING);
    ok(Semaphore.SemaphoreCount == 1, "destroying wait object was consumed\n");
    RtlZeroMemory(&ReleaseTest, sizeof(ReleaseTest));
    DxgkContextSyncCoreInitializeRetention(&Retention, DxgkContextSyncTestRelease, &ReleaseTest);
    Status = DxgkContextSyncCoreAddReference(&Retention, &References[0], DxgkContextSyncReferenceDevice);
    ok_eq_hex(Status, STATUS_SUCCESS);
    Status = DxgkContextSyncCoreAddReference(&Retention, &References[1], DxgkContextSyncReferenceObject);
    ok_eq_hex(Status, STATUS_SUCCESS);
    Status = DxgkContextSyncCoreAddReference(&Retention, &References[2], DxgkContextSyncReferenceEvent);
    ok_eq_hex(Status, STATUS_SUCCESS);
    DxgkContextSyncCoreRelease(&Retention);
    DxgkContextSyncCoreRelease(&Retention);
    ok_eq_long(ReleaseTest.TotalCount, 3);
    ok_eq_long(ReleaseTest.KindCounts[DxgkContextSyncReferenceDevice], 1);
    ok_eq_long(ReleaseTest.KindCounts[DxgkContextSyncReferenceObject], 1);
    ok_eq_long(ReleaseTest.KindCounts[DxgkContextSyncReferenceEvent], 1);
    Status = DxgkContextSyncCoreAddReference(&Retention, &References[0], DxgkContextSyncReferenceDevice);
    ok_eq_hex(Status, STATUS_DELETE_PENDING);
}

static VOID
DxgkContextSyncTestCreateRollback(VOID)
{
    ok(!DxgkContextCreateCoreRollbackDestroysMiniport(STATUS_NO_MEMORY), "a failed create must not reach DxgkDdiDestroyContext\n");
    ok(!DxgkContextCreateCoreRollbackDestroysMiniport(STATUS_INVALID_PARAMETER), "a refused create must not reach DxgkDdiDestroyContext\n");
    ok(!DxgkContextCreateCoreRollbackDestroysMiniport(STATUS_GRAPHICS_NO_VIDEO_MEMORY), "an out-of-memory create must not reach DxgkDdiDestroyContext\n");
    ok(DxgkContextCreateCoreRollbackDestroysMiniport(STATUS_SUCCESS), "a created context is destroyed through the miniport\n");
    ok(!DxgkContextCreateCoreCddUsesVirtualAddressing(FALSE, FALSE, TRUE, TRUE, TRUE), "CDD without GpuMmu or IoMmu must use physical context\n");
    ok(!DxgkContextCreateCoreCddUsesVirtualAddressing(TRUE, FALSE, FALSE, TRUE, TRUE), "CDD without valid GpuMmu caps must use physical context\n");
    ok(!DxgkContextCreateCoreCddUsesVirtualAddressing(TRUE, FALSE, TRUE, FALSE, TRUE), "CDD without valid page table levels must use physical context\n");
    ok(!DxgkContextCreateCoreCddUsesVirtualAddressing(TRUE, FALSE, TRUE, TRUE, FALSE), "CDD without an aperture segment for virtual DMA backing must use physical context\n");
    ok(DxgkContextCreateCoreCddUsesVirtualAddressing(TRUE, FALSE, TRUE, TRUE, TRUE), "CDD with GpuMmu, page tables and aperture segment uses virtual context\n");
    ok(DxgkContextCreateCoreCddUsesVirtualAddressing(FALSE, TRUE, TRUE, TRUE, TRUE), "CDD with IoMmu, page tables and aperture segment uses virtual context\n");
}

START_TEST(DxgkContextSync)
{
    DxgkContextSyncTestFenceAdmission();
    DxgkContextSyncTestCreateRollback();
    DxgkContextSyncTestSemaphoreAdmissionOrder();
    DxgkContextSyncTestValidation();
    DxgkContextSyncTestWaitAtomicity();
    DxgkContextSyncTestSignalAtomicity();
    DxgkContextSyncTestQueuedOwnership();
    DxgkContextSyncTestDestroyAndRelease();
}
