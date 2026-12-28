/*
 * PROJECT:     LiberNT graphics kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Apply kernel compositor grants and account for committed flips
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

static VOID
DxgkpWithdrawLocked(PDXGKP_COMPOSITOR_SOURCE_OWNER Owner, BOOLEAN Offline)
{
    DXGK_FLIP_SOURCE *Source = &Owner->Flip;
    PEPROCESS Process;
    PKEVENT Wake;
    KIRQL Irql;

    ASSERT(g_SourceOwnerMutex.Owner == KeGetCurrentThread());
    KeAcquireSpinLock(&Source->Lock, &Irql);
    DxgkpFlipInvariant(Source);
    Process = Source->Producer;
    Wake = Source->Wake;
    Source->Producer = NULL;
    Source->Wake = NULL;
    if (Offline)
    {
        Source->Reliable = FALSE;
        Source->Phase = DxgFlipOffline;
    }
    else if (Source->Phase == DxgFlipIndependent || Source->Phase == DxgFlipCandidate)
        Source->Phase = DxgFlipLeaving;
    DxgkpFlipInvariant(Source);
    KeReleaseSpinLock(&Source->Lock, Irql);
    if (Wake)
    {
        KeSetEvent(Wake, IO_NO_INCREMENT, FALSE);
        ObDereferenceObject(Wake);
    }
    if (Process)
        ObDereferenceObject(Process);
}

VOID
DxgkpFlipStop(PDXGKRNL_ADAPTER Adapter)
{
    PDXGKP_COMPOSITOR_SOURCE_OWNER Owner;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    if (InterlockedCompareExchange(&g_SourceOwnerState, 2, 2) != 2)
        return;
    ExAcquireFastMutex(&g_SourceOwnerMutex);
    Owner = DxgkpFindCompositorSourceOwnerLocked(&Adapter->AdapterLuid, 0);
    if (Owner)
        DxgkpWithdrawLocked(Owner, TRUE);
    ExReleaseFastMutex(&g_SourceOwnerMutex);
}

NTSTATUS
DxgkpFlipControl(const RXGK_FLIP_REQUEST *Request)
{
    PDXGKP_COMPOSITOR_SOURCE_OWNER Owner;
    PEPROCESS Process = (PEPROCESS)(ULONG_PTR)Request->Process;
    PKEVENT Wake = (PKEVENT)(ULONG_PTR)Request->Wake;
    NTSTATUS Status = STATUS_GRAPHICS_PRESENT_OCCLUDED;
    KIRQL Irql;

    PAGED_CODE();
    DxgkpEnsureSourceOwnerMutex();
    ExAcquireFastMutex(&g_SourceOwnerMutex);
    Owner = DxgkpFindCompositorSourceOwnerLocked(&Request->Adapter, Request->Source);
    if (Owner && Owner->Generation == Request->Generation && !Request->Source)
    {
        DXGK_FLIP_SOURCE *Source = &Owner->Flip;

        if (Request->Action == RXGK_FLIP_WITHDRAW && Source->Revision == Request->Revision)
        {
            DxgkpWithdrawLocked(Owner, FALSE);
            Status = STATUS_SUCCESS;
        }
        else if (Request->Action == RXGK_FLIP_CHECK && Source->Revision == Request->Revision &&
                 Source->Phase == DxgFlipIndependent && Owner->Process == PsGetCurrentProcess() && Owner->Device &&
                 DxgkpFlipPlaneAllowed(Owner->Device->Adapter, Source->Set.Format))
            Status = STATUS_SUCCESS;
        else if (Request->Action == RXGK_FLIP_GRANT && Owner->Process == PsGetCurrentProcess() &&
                 Process && Process != Owner->Process && Wake && Request->Window && Request->Update &&
                 Request->Frame.Set.Count >= 2 && Request->Frame.Set.Count <= RTL_NUMBER_OF(Source->Set.Shares) &&
                 Request->Revision > Source->Revision && Source->Reliable && Owner->Device)
        {
            PDXGKRNL_ADAPTER Adapter = Owner->Device->Adapter;
            PDXGKP_SOURCE_OWNER_ADAPTER_STATE State = DxgkpFindSourceOwnerAdapterLocked(Adapter);

            if ((!State || !State->Owners[0].OwnerDevice) && DxgkpFlipMode(Adapter, Source) &&
                DxgkpFlipPlaneAllowed(Adapter, Request->Frame.Set.Format))
            {
                ObReferenceObject(Process);
                ObReferenceObject(Wake);
                KeAcquireSpinLock(&Source->Lock, &Irql);
                DxgkpFlipInvariant(Source);
                if (Source->Phase == DxgFlipComposed && !Source->Pending && Source->Front)
                {
                    Source->Phase = DxgFlipCandidate;
                    Source->Set = Request->Frame.Set;
                    Source->Window = Request->Window;
                    Source->Revision = Request->Revision;
                    Source->Latest = Request->Update;
                    Source->Producer = Process;
                    Source->Wake = Wake;
                    Source->Phase = DxgFlipIndependent;
                    Status = STATUS_SUCCESS;
                }
                DxgkpFlipInvariant(Source);
                KeReleaseSpinLock(&Source->Lock, Irql);
                if (!NT_SUCCESS(Status))
                {
                    ObDereferenceObject(Wake);
                    ObDereferenceObject(Process);
                }
            }
        }
    }
    ExReleaseFastMutex(&g_SourceOwnerMutex);
    return Status;
}

BOOLEAN
DxgkpFlipAdmit(PDXGKRNL_ADAPTER Adapter, PDXGKRNL_PRESENT_ENTRY Frame, const RXGK_FLIP_REQUEST *Request)
{
    PDXGKP_COMPOSITOR_SOURCE_OWNER Owner;
    PDXGKP_SOURCE_OWNER_ADAPTER_STATE State;
    BOOLEAN Allowed = FALSE;
    KIRQL Irql;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    if (!Request->Revision || Request->Source || Request->Window != Frame->Window ||
        Frame->VidPnSourceId || !DxgkpFlipCapable(Adapter) ||
        Frame->Device->OwnerProcess != PsGetCurrentProcess() || !Frame->SourceAllocation ||
        Request->Frame.Slot >= Request->Frame.Set.Count || Request->Frame.Set.Count > RTL_NUMBER_OF(Request->Frame.Set.Allocations) ||
        Request->Frame.Set.Allocations[Request->Frame.Slot] != Frame->hSource)
        return FALSE;
    DxgkpEnsureSourceOwnerMutex();
    ExAcquireFastMutex(&g_SourceOwnerMutex);
    Owner = DxgkpFindCompositorSourceOwnerLocked(&Adapter->AdapterLuid, 0);
    State = DxgkpFindSourceOwnerAdapterLocked(Adapter);
    if (Owner && Owner->Generation == Request->Generation && (!State || !State->Owners[0].OwnerDevice) &&
        RtlEqualMemory(&Request->Adapter, &Adapter->AdapterLuid, sizeof(LUID)))
    {
        DXGK_FLIP_SOURCE *Source = &Owner->Flip;
        KeAcquireSpinLock(&Source->Lock, &Irql);
        Frame->FlipRevision = Request->Revision;
        Frame->FlipUpdate = Source->Latest;
        if (!Source->Pending && Request->Update > Source->Latest &&
            RtlEqualMemory(&Request->Frame.Set, &Source->Set, sizeof(Source->Set)) &&
            DxgkpFlipMatches(Source, Adapter, Frame))
        {
            Source->Latest = Frame->FlipUpdate = Request->Update;
            Frame->CompositorGeneration = Owner->Generation;
            Allowed = TRUE;
        }
        KeReleaseSpinLock(&Source->Lock, Irql);
    }
    ExReleaseFastMutex(&g_SourceOwnerMutex);
    return Allowed;
}

BOOLEAN
DxgkpFlipReserve(PDXGKRNL_ADAPTER Adapter, PDXGKRNL_PRESENT_ENTRY Frame)
{
    PDXGKP_COMPOSITOR_SOURCE_OWNER Owner;
    BOOLEAN App = Frame->FlipRevision != 0;
    BOOLEAN Allowed = FALSE;
    KIRQL Irql;

    if (!Frame->CompositorGeneration || Frame->VidPnSourceId || !DxgkpFlipCapable(Adapter))
        return !App;
    ASSERT(ExIsResourceAcquiredSharedLite(&g_SourceProgrammingResource));
    ExAcquireFastMutex(&g_SourceOwnerMutex);
    Owner = DxgkpFindCompositorSourceOwnerLocked(&Adapter->AdapterLuid, 0);
    if (Owner && Owner->Generation == Frame->CompositorGeneration)
    {
        DXGK_FLIP_SOURCE *Source = &Owner->Flip;
        KeAcquireSpinLock(&Source->Lock, &Irql);
        DxgkpFlipInvariant(Source);
        if (!Source->Pending && Source->Serial != MAXULONGLONG &&
            (App ? DxgkpFlipMatches(Source, Adapter, Frame) :
             Source->Phase != DxgFlipIndependent && Owner->Device == Frame->Device))
        {
            Source->Pending = Frame->FlipTicket = ++Source->Serial;
            Source->AppPending = App;
            Source->Mode = InterlockedCompareExchange64(&Adapter->ScanoutModeSetGeneration[0], 0, 0);
            Source->Reset = InterlockedCompareExchange64(&Adapter->VBlankResetGeneration, 0, 0);
            Allowed = TRUE;
        }
        DxgkpFlipInvariant(Source);
        KeReleaseSpinLock(&Source->Lock, Irql);
    }
    ExReleaseFastMutex(&g_SourceOwnerMutex);
    return Allowed;
}

VOID
DxgkpFlipComplete(PDXGKRNL_ADAPTER Adapter, PDXGKRNL_PRESENT_ENTRY Frame, BOOLEAN Latched, BOOLEAN Uncertain, BOOLEAN Reliable)
{
    PDXGKP_COMPOSITOR_SOURCE_OWNER Owner;
    KIRQL Irql;

    ASSERT(Frame->FlipTicket);
    ExAcquireFastMutex(&g_SourceOwnerMutex);
    Owner = DxgkpFindCompositorSourceOwnerLocked(&Adapter->AdapterLuid, 0);
    if (Owner && Owner->Generation == Frame->CompositorGeneration)
    {
        DXGK_FLIP_SOURCE *Source = &Owner->Flip;
        BOOLEAN Withdraw = FALSE;
        KeAcquireSpinLock(&Source->Lock, &Irql);
        DxgkpFlipInvariant(Source);
        if (Source->Pending == Frame->FlipTicket)
        {
            if (Latched)
            {
                Source->Front = Source->Pending;
                Source->Reliable = Reliable && DxgkpFlipMode(Adapter, Source);
                if (!Source->Reliable)
                    Source->Phase = DxgFlipOffline;
                else if (!Source->AppPending)
                    Source->Phase = DxgFlipComposed;
            }
            Withdraw = !Latched || !Source->Reliable;
            Source->Pending = 0;
            Source->AppPending = FALSE;
        }
        KeReleaseSpinLock(&Source->Lock, Irql);
        if (Withdraw)
            DxgkpWithdrawLocked(Owner, Uncertain || !Source->Reliable);
    }
    ExReleaseFastMutex(&g_SourceOwnerMutex);
}
