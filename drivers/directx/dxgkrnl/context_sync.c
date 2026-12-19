/*
 * PROJECT:     LiberNT WDDM DirectX Graphics Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Retained scheduler-ordered synchronization batches
 */

#include "dxgkrnl_private.h"

C_ASSERT(DXGK_CONTEXT_SYNC_TYPE_MONITORED_FENCE == D3DDDI_MONITORED_FENCE);

static VOID
NTAPI
DxgkpContextSyncReleaseReference(
    _In_ PVOID Object,
    _In_ DXGK_CONTEXT_SYNC_REFERENCE_KIND Kind,
    _In_opt_ PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    switch (Kind)
    {
        case DxgkContextSyncReferenceDevice:
            DxgkDereferenceDevice(Object);
            break;
        case DxgkContextSyncReferenceOwner:
        case DxgkContextSyncReferenceEvent:
            ObDereferenceObject(Object);
            break;
        case DxgkContextSyncReferenceObject:
            DxgkpDereferenceSyncObject(Object);
            break;
        default:
            ASSERT(FALSE);
            break;
    }
}

static VOID
DxgkpContextSyncInitializeCoreObject(
    _Out_ PDXGK_CONTEXT_SYNC_CORE_OBJECT CoreObject,
    _In_ PDXGKRNL_SYNC_OBJECT SyncObject)
{
    RtlZeroMemory(CoreObject, sizeof(*CoreObject));
    CoreObject->Identity = SyncObject;
    CoreObject->Type = SyncObject->PublicType;
    CoreObject->ObjectFlags = SyncObject->Flags.Value;
    CoreObject->Destroying = &SyncObject->Destroying;
    CoreObject->FenceValue = &SyncObject->FenceValue;
    CoreObject->FenceQueuedValue = &SyncObject->FenceQueuedValue;
    CoreObject->MutexOwned = &SyncObject->MutexOwned;
    CoreObject->SemaphoreCount = &SyncObject->SemaphoreCount;
    CoreObject->SemaphoreLimit = SyncObject->SemaphoreLimit;
    CoreObject->StateEvent = &SyncObject->CpuEvent;
    CoreObject->NotificationEvent = SyncObject->CpuNotificationEvent;
    CoreObject->MutexQueuedOwner = &SyncObject->MutexQueuedOwner;
    CoreObject->SemaphoreQueuedCount = &SyncObject->SemaphoreQueuedCount;
    CoreObject->SemaphoreWaitLock = &SyncObject->SemaphoreWaitLock;
    CoreObject->SemaphoreWaitQueue = &SyncObject->SemaphoreWaitQueue;
}

static NTSTATUS
DxgkpContextSyncRetain(
    _Inout_ PDXGKRNL_CONTEXT_SYNC_CAPTURE Capture,
    _In_ PVOID Object,
    _In_ DXGK_CONTEXT_SYNC_REFERENCE_KIND Kind)
{
    NTSTATUS Status = DxgkContextSyncCoreAddReference(&Capture->Retention, Object, Kind);

    ASSERT(NT_SUCCESS(Status));
    return Status;
}

static BOOLEAN
DxgkpContextSyncWaits(
    _In_ const DXGKRNL_CONTEXT_SYNC_CAPTURE *Capture)
{
    return Capture->Operation == DxgkContextSyncOperationLegacyWait || Capture->Operation == DxgkContextSyncOperationWait2;
}

/* Runs without the locks of the batch: a wake reaches devices other than its own. */
static VOID
DxgkpContextSyncSharedFences(
    _In_ PDXGKRNL_CONTEXT_SYNC_CAPTURE Capture,
    _In_ BOOLEAN Advance)
{
    ULONG Index;

    ASSERT(!DxgkpContextSyncWaits(Capture));
    for (Index = 0; Index < Capture->ObjectCount; ++Index)
    {
        if (!DxgkSyncObjectIsSharedFence(Capture->Objects[Index]))
            continue;
        if (Advance)
        {
            DxgkContextSyncCoreAdvanceFence(&Capture->CoreObjects[Index],
                                            Capture->PerObjectValues ? Capture->PayloadValues[Index] : Capture->PayloadValue, FALSE);
        }
        DxgkSyncWakeStreamWaiters(Capture->Objects[Index]);
    }
}

NTSTATUS
DxgkContextSyncCapture(
    _In_ PDXGKRNL_DEVICE Device,
    _In_ PEPROCESS OwnerProcess,
    _In_ KPROCESSOR_MODE AccessMode,
    _In_ DXGK_CONTEXT_SYNC_OPERATION Operation,
    _In_reads_opt_(ObjectCount) CONST D3DKMT_HANDLE *ObjectHandles,
    _In_ ULONG ObjectCount,
    _In_ ULONG SignalFlags,
    _In_ UINT64 PayloadValue,
    _In_reads_opt_(ObjectCount) CONST UINT64 *PayloadValueArray,
    _Out_ PDXGKRNL_CONTEXT_SYNC_CAPTURE Capture)
{
    NTSTATUS Status;
    ULONG Index;

    PAGED_CODE();
    if (Capture == NULL)
        return STATUS_INVALID_PARAMETER;
    RtlZeroMemory(Capture, sizeof(*Capture));
    KeInitializeSpinLock(&Capture->Lock);
    DxgkContextSyncCoreInitializeRetention(&Capture->Retention, DxgkpContextSyncReleaseReference, NULL);
    if (Device == NULL || OwnerProcess == NULL || ObjectCount > D3DDDI_MAX_OBJECT_SIGNALED)
        return STATUS_INVALID_PARAMETER;
    if ((SignalFlags & DXGK_CONTEXT_SYNC_ENQUEUE_CPU_EVENT) != 0 && (ObjectCount != 0 || PayloadValue == 0))
        return STATUS_INVALID_PARAMETER;
    if ((SignalFlags & DXGK_CONTEXT_SYNC_ENQUEUE_CPU_EVENT) == 0 && ObjectCount != 0 && ObjectHandles == NULL)
        return STATUS_INVALID_PARAMETER;
    Capture->Operation = Operation;
    Capture->OwnerProcess = OwnerProcess;
    Capture->ObjectCount = ObjectCount;
    Capture->SignalFlags = SignalFlags;
    Capture->PayloadValue = PayloadValue;
    Capture->PerObjectValues = FALSE;
    if (PayloadValueArray != NULL)
    {
        if (ObjectCount > RTL_NUMBER_OF(Capture->PayloadValues))
            return STATUS_INVALID_PARAMETER;
        RtlCopyMemory(Capture->PayloadValues, PayloadValueArray, ObjectCount * sizeof(UINT64));
        Capture->PerObjectValues = TRUE;
    }
    if (!DxgkReferenceDevice(Device))
        return STATUS_DELETE_PENDING;
    Capture->Device = Device;
    Status = DxgkpContextSyncRetain(Capture, Device, DxgkContextSyncReferenceDevice);
    if (!NT_SUCCESS(Status))
        goto Failure;
    ObReferenceObject(OwnerProcess);
    Status = DxgkpContextSyncRetain(Capture, OwnerProcess, DxgkContextSyncReferenceOwner);
    if (!NT_SUCCESS(Status))
    {
        ObDereferenceObject(OwnerProcess);
        goto Failure;
    }
    if ((SignalFlags & DXGK_CONTEXT_SYNC_ENQUEUE_CPU_EVENT) != 0)
    {
        HANDLE EventHandle = (HANDLE)(ULONG_PTR)PayloadValue;

        if (OwnerProcess != PsGetCurrentProcess())
        {
            Status = STATUS_ACCESS_DENIED;
            goto Failure;
        }
        Status = ObReferenceObjectByHandle(EventHandle, EVENT_ALL_ACCESS, *ExEventObjectType, AccessMode, (PVOID *)&Capture->EnqueueEvent, NULL);
        if (!NT_SUCCESS(Status))
            goto Failure;
        Status = DxgkpContextSyncRetain(Capture, Capture->EnqueueEvent, DxgkContextSyncReferenceEvent);
        if (!NT_SUCCESS(Status))
        {
            ObDereferenceObject(Capture->EnqueueEvent);
            Capture->EnqueueEvent = NULL;
            goto Failure;
        }
    }
    for (Index = 0; Index < ObjectCount && Index < RTL_NUMBER_OF(Capture->Objects); ++Index)
    {
        D3DDDI_SYNCHRONIZATIONOBJECT_FLAGS ViewFlags;
        PDXGKRNL_DEVICE ViewDevice;

        Status = DxgkpReferenceSyncObjectView(ObjectHandles[Index], OwnerProcess, &Capture->Objects[Index], &ViewDevice, &ViewFlags);
        if (!NT_SUCCESS(Status))
            goto Failure;
        /* TODO: mutexes and semaphores opened on another device; their state changes serialize per device */
        if (!DxgkSyncObjectOnAdapter(Capture->Objects[Index], Device->Adapter) ||
            (!DxgkSyncObjectIsSharedFence(Capture->Objects[Index]) &&
             (ViewDevice != Device ||
              (Capture->Objects[Index]->PublicType != D3DDDI_MONITORED_FENCE && !DxgkSyncObjectIsHomeDevice(Capture->Objects[Index], Device)))))
        {
            DxgkpDereferenceSyncObject(Capture->Objects[Index]);
            Capture->Objects[Index] = NULL;
            Status = STATUS_INVALID_HANDLE;
            goto Failure;
        }
        Status = DxgkpContextSyncRetain(Capture, Capture->Objects[Index], DxgkContextSyncReferenceObject);
        if (!NT_SUCCESS(Status))
        {
            DxgkpDereferenceSyncObject(Capture->Objects[Index]);
            Capture->Objects[Index] = NULL;
            goto Failure;
        }
        DxgkpContextSyncInitializeCoreObject(&Capture->CoreObjects[Index], Capture->Objects[Index]);
        Capture->CoreObjects[Index].ObjectFlags = ViewFlags.Value;
    }
    Status = DxgkContextSyncCoreValidate(Operation, Capture->CoreObjects, ObjectCount, SignalFlags, (SignalFlags & DXGK_CONTEXT_SYNC_ENQUEUE_CPU_EVENT) != 0 ? 0 : PayloadValue, Capture->PerObjectValues ? Capture->PayloadValues : NULL, Capture->EnqueueEvent != NULL);
    if (!NT_SUCCESS(Status))
        goto Failure;
    for (Index = 0; DxgkpContextSyncWaits(Capture) && Index < ObjectCount; ++Index)
    {
        if (DxgkSyncObjectIsSharedFence(Capture->Objects[Index]))
            DxgkSyncLinkStreamWaiter(Capture->Objects[Index], Device, &Capture->StreamWaiters[Index]);
    }
    return STATUS_SUCCESS;

Failure:
    DxgkContextSyncCoreRelease(&Capture->Retention);
    Capture->Device = NULL;
    Capture->OwnerProcess = NULL;
    Capture->EnqueueEvent = NULL;
    Capture->ObjectCount = 0;
    return Status;
}

/*
 * A signal batch made entirely of monitored fences.  These cannot be completed
 * the way the legacy types are: their value lives in a page shared with user
 * mode, and anything blocked in WaitForSynchronizationObjectFromCpu is parked
 * in the device's wait registry.  Both are updated by DxgkSyncPublishFenceBatch,
 * which takes that registry's lock itself -- so this batch has to run outside
 * the lock DxgkContextSyncExecute otherwise holds, not merely differently under
 * it.
 */
static BOOLEAN
DxgkpContextSyncIsMonitoredFenceSignal(
    _In_ PDXGKRNL_CONTEXT_SYNC_CAPTURE Capture)
{
    ULONG Index;

    if (Capture->Operation != DxgkContextSyncOperationSignal2)
        return FALSE;
    if (Capture->ObjectCount == 0 || !Capture->PerObjectValues || Capture->EnqueueEvent != NULL)
        return FALSE;
    if ((Capture->SignalFlags & DXGK_CONTEXT_SYNC_ENQUEUE_CPU_EVENT) != 0)
        return FALSE;
    for (Index = 0; Index < Capture->ObjectCount; ++Index)
    {
        if (Capture->CoreObjects[Index].Type != DXGK_CONTEXT_SYNC_TYPE_MONITORED_FENCE)
            return FALSE;
    }
    return TRUE;
}

NTSTATUS
DxgkContextSyncExecute(
    _Inout_ PDXGKRNL_CONTEXT_SYNC_CAPTURE Capture)
{
    PDXGKRNL_DEVICE Device;
    KIRQL CaptureOldIrql;
    KIRQL OldIrql;
    NTSTATUS Status;
    ULONG Index;
    BOOLEAN Removed = FALSE;

    if (Capture == NULL)
        return STATUS_INVALID_PARAMETER;
    KeAcquireSpinLock(&Capture->Lock, &CaptureOldIrql);
    if (InterlockedCompareExchange(&Capture->Retention.ReleaseClaimed, 0, 0) != 0 || Capture->Device == NULL)
    {
        KeReleaseSpinLock(&Capture->Lock, CaptureOldIrql);
        return STATUS_DELETE_PENDING;
    }
    Device = Capture->Device;

    if (DxgkpContextSyncIsMonitoredFenceSignal(Capture))
    {
        if (Capture->Executed != 0)
        {
            KeReleaseSpinLock(&Capture->Lock, CaptureOldIrql);
            return STATUS_ALREADY_COMPLETE;
        }
        if (InterlockedCompareExchange(&Device->Destroying, 0, 0) != 0 ||
            InterlockedCompareExchange(&Device->ExecutionState, 0, 0) != D3DKMT_DEVICEEXECUTION_ACTIVE)
        {
            KeReleaseSpinLock(&Capture->Lock, CaptureOldIrql);
            return STATUS_DEVICE_REMOVED;
        }
        /* Claim the batch before dropping the lock so a second drainer cannot
         * publish the same values twice; hand it back only if the publish is
         * refused, which leaves nothing behind to have completed. */
        Capture->Executed = 1;
        KeReleaseSpinLock(&Capture->Lock, CaptureOldIrql);

        Status = STATUS_SUCCESS;
        for (Index = 0; NT_SUCCESS(Status) && Index < Capture->ObjectCount; ++Index)
        {
            Status = DxgkSyncPublishFenceBatch(&Capture->Objects[Index], &Capture->PayloadValues[Index], 1,
                                               (Capture->SignalFlags & DXGK_CONTEXT_SYNC_ALLOW_FENCE_REWIND) != 0,
                                               FALSE);
            Status = DxgkSyncWaitCoreRetiredStatus(Status, &Capture->Objects[Index]->FenceValue, Capture->PayloadValues[Index]);
        }
        if (!NT_SUCCESS(Status) && Status != STATUS_PENDING)
        {
            KeAcquireSpinLock(&Capture->Lock, &CaptureOldIrql);
            Capture->Executed = 0;
            KeReleaseSpinLock(&Capture->Lock, CaptureOldIrql);
        }
        return Status;
    }

    KeAcquireSpinLock(&Device->SyncWaitRegistry.Lock, &OldIrql);
    if (Capture->Executed != 0)
        Status = STATUS_ALREADY_COMPLETE;
    else if (InterlockedCompareExchange(&Device->Destroying, 0, 0) != 0 || InterlockedCompareExchange(&Device->ExecutionState, 0, 0) != D3DKMT_DEVICEEXECUTION_ACTIVE)
    {
        Status = STATUS_DEVICE_REMOVED;
        Removed = TRUE;
        /* Executed below also records terminal errors. Release a CPU-event
         * waiter here before marking this operation executed; the retirement
         * path then avoids signalling an auto-reset event a second time. */
        if (Capture->EnqueueEvent != NULL)
            KeSetEvent(Capture->EnqueueEvent, IO_NO_INCREMENT, FALSE);
    }
    else if (DxgkpContextSyncWaits(Capture))
        Status = DxgkContextSyncCoreExecuteWait(Capture->CoreObjects, Capture->ObjectCount, Capture->PayloadValue, Capture->PerObjectValues ? Capture->PayloadValues : NULL);
    else
        Status = DxgkContextSyncCoreExecuteSignal(Capture->CoreObjects, Capture->ObjectCount, Capture->SignalFlags, Capture->PayloadValue, Capture->PerObjectValues ? Capture->PayloadValues : NULL, Capture->EnqueueEvent);
    if (Status == STATUS_SUCCESS && Capture->WaitAdmitted)
        Capture->WaitAdmitted = FALSE;
    if (Status != STATUS_PENDING && Status != STATUS_ALREADY_COMPLETE)
        Capture->Executed = 1;
    KeReleaseSpinLock(&Device->SyncWaitRegistry.Lock, OldIrql);
    KeReleaseSpinLock(&Capture->Lock, CaptureOldIrql);
    if (!DxgkpContextSyncWaits(Capture) && (Removed || Status == STATUS_SUCCESS))
        DxgkpContextSyncSharedFences(Capture, Removed);
    return Status;
}

VOID
DxgkContextSyncAbandonSignal(
    _Inout_ PDXGKRNL_CONTEXT_SYNC_CAPTURE Capture)
{
    BOOLEAN Abandoned;
    KIRQL OldIrql;

    if (DxgkpContextSyncWaits(Capture))
        return;
    KeAcquireSpinLock(&Capture->Lock, &OldIrql);
    Abandoned = Capture->Executed == 0 && Capture->Device != NULL;
    if (Abandoned)
        Capture->Executed = 1;
    KeReleaseSpinLock(&Capture->Lock, OldIrql);
    if (Abandoned)
        DxgkpContextSyncSharedFences(Capture, TRUE);
}

NTSTATUS
DxgkContextSyncAdmitWaitState(
    _Inout_ PDXGKRNL_CONTEXT_SYNC_CAPTURE Capture)
{
    NTSTATUS Status;

    ASSERT(!Capture->WaitAdmitted);
    if (Capture->ObjectCount == 0)
        return STATUS_SUCCESS;
    Status = DxgkContextSyncCoreAdmitWait(Capture->CoreObjects, Capture->ObjectCount, Capture);
    if (NT_SUCCESS(Status))
        Capture->WaitAdmitted = TRUE;
    return Status;
}

VOID
DxgkContextSyncCancelWaitState(
    _Inout_ PDXGKRNL_CONTEXT_SYNC_CAPTURE Capture)
{
    if (Capture->ObjectCount != 0 && Capture->WaitAdmitted)
        DxgkContextSyncCoreCancelWait(Capture->CoreObjects, Capture->ObjectCount, Capture);
    Capture->WaitAdmitted = FALSE;
}

NTSTATUS
DxgkContextSyncAdmitFenceValues(
    _In_ PDXGKRNL_CONTEXT_SYNC_CAPTURE Capture)
{
    return DxgkContextSyncCoreAdmitFenceValues(Capture->CoreObjects, Capture->ObjectCount, Capture->SignalFlags,
                                               Capture->PayloadValue, Capture->PerObjectValues ? Capture->PayloadValues : NULL);
}

VOID
DxgkContextSyncAdmitSignalState(
    _Inout_ PDXGKRNL_CONTEXT_SYNC_CAPTURE Capture)
{
    DxgkContextSyncCoreAdmitSignal(Capture->CoreObjects, Capture->ObjectCount);
}

VOID
DxgkContextSyncRelease(
    _Inout_ PDXGKRNL_CONTEXT_SYNC_CAPTURE Capture)
{
    BOOLEAN Claimed;
    KIRQL OldIrql;
    ULONG Index;

    PAGED_CODE();
    if (Capture == NULL)
        return;
    KeAcquireSpinLock(&Capture->Lock, &OldIrql);
    if (Capture->WaitAdmitted)
    {
        DxgkContextSyncCoreCancelWait(Capture->CoreObjects, Capture->ObjectCount, Capture);
        Capture->WaitAdmitted = FALSE;
    }
    Claimed = DxgkContextSyncCoreClaimRelease(&Capture->Retention);
    if (Claimed)
    {
        Capture->Device = NULL;
        Capture->OwnerProcess = NULL;
        Capture->EnqueueEvent = NULL;
        Capture->ObjectCount = 0;
    }
    KeReleaseSpinLock(&Capture->Lock, OldIrql);
    if (!Claimed)
        return;
    for (Index = 0; Index < RTL_NUMBER_OF(Capture->StreamWaiters); ++Index)
    {
        if (Capture->StreamWaiters[Index].Device != NULL)
            DxgkSyncUnlinkStreamWaiter(&Capture->StreamWaiters[Index]);
    }
    DxgkContextSyncCoreReleaseClaimed(&Capture->Retention);
}
