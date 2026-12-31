/*
 * PROJECT:     LiberNT graphics kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Keep a queued present and its allocation dependencies until dispatch
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef struct _DXGK_PRESENT_DISPATCH
{
    volatile LONG References;
    LONG Epoch;
    BOOLEAN Admitted;
    BOOLEAN Show;
    BOOLEAN Demand;
    DXGKRNL_PRESENT_ENTRY Entry;
} DXGK_PRESENT_DISPATCH;

VOID DxgkpStampTrackedDmaReferencesLocked(PDXGKRNL_ADAPTER Adapter, PDXGKRNL_SUBMIT_DMA_BUFFER Entry);
VOID DxgkpForgetSharedSurface(PDXGKRNL_SHARED_SURFACE_SNAPSHOT Snapshot);
VOID DxgkQueueTrackedPresent(PDXGKRNL_SUBMIT_DMA_BUFFER Tracker);
VOID DxgkpPublishPresentDispatch(DXGK_PRESENT_DISPATCH *Dispatch, ULONG Node, ULONG Fence, BOOLEAN Shown);

static __inline DXGK_PRESENT_DISPATCH *
DxgkpPreparePresentDispatch(PDXGKRNL_PRESENT_ENTRY Entry, LONG Epoch)
{
    DXGK_PRESENT_DISPATCH *Dispatch;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Entry->Device != NULL);
    ASSERT(Entry->Context->VirtualAddressing);
    ASSERT(!Entry->SubmissionFenceId);
    Dispatch = ExAllocatePoolZero(NonPagedPool, sizeof(*Dispatch), TAG_DXGK_PRESENT);
    if (Dispatch)
    {
        Dispatch->References = 1;
        Dispatch->Epoch = Epoch;
        Dispatch->Entry = *Entry;
        Dispatch->Entry.DeviceWork = NULL;
        DxgkpForgetSharedSurface(&Dispatch->Entry.SharedSurface);
    }
    return Dispatch;
}

static __inline VOID
DxgkpReferencePresentDispatch(DXGK_PRESENT_DISPATCH *Dispatch)
{
    LONG References = InterlockedIncrement(&Dispatch->References);

    ASSERT(References == 2);
}

static __inline VOID
DxgkpReleasePresentDispatch(DXGK_PRESENT_DISPATCH *Dispatch)
{
    LONG References;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    References = InterlockedDecrement(&Dispatch->References);
    ASSERT(References >= 0);
    ASSERT(References <= 1);
    if (!References)
    {
        PDXGKRNL_PRESENT_ENTRY Entry = &Dispatch->Entry;

        ASSERT(!Entry->DeviceWork);
        if (Dispatch->Demand)
            DxgkVsyncPowerDemand(Entry->Device->Adapter);
        if (Dispatch->Show)
            DxgkPresentSetVisibilityIfDeferred(Entry->Device->Adapter, Entry->VidPnSourceId, Dispatch->Epoch);
        DxgkpReleasePresentEntry(Entry);
        ExFreePoolWithTag(Dispatch, TAG_DXGK_PRESENT);
    }
}

static __inline VOID
DxgkpSetPresentPendingLocked(PDXGKRNL_SUBMIT_DMA_BUFFER Tracker, BOOLEAN Pending)
{
    UINT Index;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(!KeTestSpinLock(&Tracker->Adapter->SubmitDmaLock));
    ASSERT(Tracker->PresentPending != Pending);
    ASSERT(!Pending || !Tracker->SubmissionFenceId);
    Tracker->PresentPending = Pending;
    for (Index = 0; Index < Tracker->AllocationReferenceCount; ++Index)
    {
        PDXGKVMM_ALLOCATION Allocation = Tracker->AllocationReferenceList[Index];
        BOOLEAN Write = !Tracker->AllocationWriteList || Tracker->AllocationWriteList[Index];

        ASSERT(Allocation != NULL);
        ASSERT(Allocation->Adapter == Tracker->Adapter);
        ASSERT(!Allocation->BackingAllocation);
        ASSERT(Allocation->PendingPresentWrites <= Allocation->PendingPresentReferences);
        if (Pending)
        {
            ASSERT(Allocation->PendingPresentReferences < MAXULONG);
            ++Allocation->PendingPresentReferences;
            if (Write)
                ++Allocation->PendingPresentWrites;
        }
        else
        {
            ASSERT(Allocation->PendingPresentReferences);
            --Allocation->PendingPresentReferences;
            if (Write)
            {
                ASSERT(Allocation->PendingPresentWrites);
                --Allocation->PendingPresentWrites;
            }
        }
        ASSERT(Allocation->PendingPresentWrites <= Allocation->PendingPresentReferences);
    }
}

static __inline VOID
VidSchpRetirePresentFence(
    PDXGKRNL_ADAPTER Adapter,
    PVIDSCH_DMA_PACKET Packet,
    const DXGMMS2_SCHEDULER_RETIREMENT_V1 *Record)
{
    ASSERT(Packet->Tracked);
    ASSERT(Packet->UnboundFence);
    ASSERT(Record->SubmissionFenceId);
    if (Packet->FenceIdentityReserved)
    {
        ASSERT(!Packet->SubmissionFenceId);
        ASSERT(Record->Reason != Dxgmms2RetireCompleted);
        if (!(Record->Flags & DXGMMS2_SCHEDULER_RETIRE_FENCE_RELEASED))
            DxgkReleaseSubmittedFenceIdentity(Adapter, Packet->NodeOrdinal, Record->SubmissionFenceId, Packet->FenceIdentityEpoch);
        Packet->FenceIdentityReserved = FALSE;
    }
    else
    {
        ASSERT(Packet->SubmissionFenceId == Record->SubmissionFenceId);
        ASSERT(Packet->TrackerOwnsDmaBuffer);
    }
}

static __inline VOID
VidSchpCancelWaitingPresent(PVIDSCH_DMA_PACKET Packet)
{
    if (!Packet->UnboundFence || !Packet->Tracked || ReadAcquire(&Packet->FencePending) ||
        Packet->TrackerOwnsDmaBuffer || !Packet->TrackerReservation)
        return;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(!Packet->SchedulerClaimToken);
    ASSERT(!Packet->TrackerReservation->SubmissionFenceId);
    ASSERT(Packet->TrackerReservation->PresentPending);
    DxgkCancelTrackedDmaBuffer(Packet->TrackerReservation);
    Packet->TrackerReservation = NULL;
    if (Packet->PresentDispatch)
    {
        DxgkpReleasePresentDispatch(Packet->PresentDispatch);
        Packet->PresentDispatch = NULL;
    }
    DxgkFreeDmaBuffer(Packet->DmaBuffer);
    Packet->DmaBuffer = NULL;
}

static __inline NTSTATUS
VidSchpReserveTrackedFence(PDXGKRNL_ADAPTER Adapter, PVIDSCH_DMA_PACKET Packet, PULONG Slot)
{
    DPT_SCOPE Trace;
    BOOLEAN Reserved;
    ULONG Fence;

    ASSERT(Packet->Tracked);
    ASSERT(!Packet->SubmissionFenceId);
    ASSERT(!Packet->FenceIdentityReserved);
    Fence = DxgkAllocateSubmissionFenceId(Adapter);
    if (!Fence)
        return STATUS_INTEGER_OVERFLOW;
    Trace = DptBegin(&g_DxgPresentTrace, DPT_KERNEL_FENCE_RESERVE);
    Reserved = DxgkReserveSubmissionFenceIdentity(Adapter, Packet->NodeOrdinal, Fence, &Packet->FenceIdentityEpoch);
    DptEnd(&g_DxgPresentTrace, Trace, Reserved, 0);
    if (!Reserved)
    {
        DxgkReturnSubmissionFenceId(Adapter, Fence);
        return STATUS_DEVICE_BUSY;
    }
    *Slot = Fence;
    Packet->FenceIdentityReserved = TRUE;
    return STATUS_SUCCESS;
}

static __inline VOID
VidSchpTakeVirtualTrackerLocked(PVIDSCH_ENGINE Engine, PVIDSCH_DMA_PACKET Packet, ULONG Fence)
{
    PDXGKRNL_SUBMIT_DMA_BUFFER Tracker = Packet->TrackerReservation;
    PDXGKRNL_ADAPTER Adapter = Engine->Adapter;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(!KeTestSpinLock(&Engine->QueueLock));
    ASSERT(Packet->OwnerEngine == Engine);
    ASSERT(Packet->SchedulerClaimToken);
    ASSERT(Packet->Kicked);
    ASSERT(Packet->VirtualAddressing);
    ASSERT(Packet->Tracked);
    ASSERT(Packet->FenceIdentityReserved);
    ASSERT(!Packet->TrackerOwnsDmaBuffer);
    ASSERT(!ReadAcquire(&Packet->FencePending));
    ASSERT(Tracker != NULL);
    ASSERT(Tracker->Adapter == Engine->Adapter);
    ASSERT(Tracker->NodeOrdinal == Packet->NodeOrdinal);
    ASSERT(Tracker->NodeOrdinal < DXGK_MAX_TRACKED_NODES);
    ASSERT(!Tracker->FenceIdentityOwned);
    ASSERT(Fence != 0);
    if (Packet->UnboundFence)
    {
        ULONG Previous;

        KeAcquireSpinLockAtDpcLevel(&Adapter->SubmitDmaLock);
        ASSERT(Tracker->PresentPending);
        ASSERT(!Packet->SubmissionFenceId);
        ASSERT(!Tracker->SubmissionFenceId);
        Previous = (ULONG)ReadAcquire((volatile LONG *)&Adapter->NodeLastSubmittedFenceId[Packet->NodeOrdinal]);
        ASSERT(!Previous || (LONG)(Fence - Previous) > 0);
        Packet->SubmissionFenceId = Fence;
        Tracker->SubmissionFenceId = Fence;
        DxgkpStampTrackedDmaReferencesLocked(Adapter, Tracker);
        DxgkpSetPresentPendingLocked(Tracker, FALSE);
    }
    ASSERT(Tracker->SubmissionFenceId == Fence);
    Packet->TrackerOwnsDmaBuffer = TRUE;
    Tracker->FenceIdentityOwned = TRUE;
    Tracker->FenceIdentityEpoch = Packet->FenceIdentityEpoch;
    Packet->FenceIdentityReserved = FALSE;
    if (Packet->UnboundFence)
        KeReleaseSpinLockFromDpcLevel(&Adapter->SubmitDmaLock);
}
