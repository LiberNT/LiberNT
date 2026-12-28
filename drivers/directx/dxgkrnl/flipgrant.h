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
DxgkpFlipStop(PDXGKRNL_ADAPTER Adapter, D3DDDI_VIDEO_PRESENT_SOURCE_ID SourceId)
{
    PDXGKP_COMPOSITOR_SOURCE_OWNER Owner;
    PLIST_ENTRY Entry;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    if (InterlockedCompareExchange(&g_SourceOwnerState, 2, 2) != 2)
        return;
    ExAcquireFastMutex(&g_SourceOwnerMutex);
    for (Entry = g_CompositorSourceOwnerList.Flink; Entry != &g_CompositorSourceOwnerList; Entry = Entry->Flink)
    {
        Owner = CONTAINING_RECORD(Entry, DXGKP_COMPOSITOR_SOURCE_OWNER, Entry);
        if (RtlEqualMemory(&Owner->AdapterLuid, &Adapter->AdapterLuid, sizeof(LUID)) &&
            (SourceId == D3DDDI_ID_ALL || Owner->SourceId == SourceId))
            DxgkpWithdrawLocked(Owner, TRUE);
    }
    ExReleaseFastMutex(&g_SourceOwnerMutex);
}

/* One line for each new lasting reason: a window that stays composed asks again with every frame, before or after its flip */
static VOID
DxgkpFlipRefused(const RXGK_FLIP_REQUEST *Request, PDXGKP_COMPOSITOR_SOURCE_OWNER Owner)
{
    const ULONG Passing = 16 | 32;
    static ULONG Reported;
    PDXGKRNL_ADAPTER Adapter = Owner && Owner->Device ? Owner->Device->Adapter : NULL;
    ULONG Reason = 1u << 31 | (Request->Source & 15) << 16;

    ASSERT(g_SourceOwnerMutex.Owner == KeGetCurrentThread());
    if (!Owner || Owner->Generation != Request->Generation)
        Reason |= 1;
    else
        Reason |= (Owner->Flip.Reliable ? 0 : 2) | (Owner->Flip.Failed ? 4 : 0) | (Owner->Flip.Front ? 0 : 8) |
                  (Owner->Flip.Pending ? 16 : 0) | (Owner->Flip.Phase != DxgFlipComposed ? 32 : 0);
    if (Adapter)
        Reason |= (Adapter->FlipCaps.FlipIndependent ? 0 : 64) | (Adapter->FlipCaps.FlipOnVSyncMmIo ? 0 : 128) |
                  (DxgkDisableIndependentFlip ? 256 : 0) | (DxgkpFlipMode(Adapter, &Owner->Flip) ? 0 : 512) |
                  (DxgkpFlipPlaneAllowed(Adapter, Request->Source, Request->Frame.Set.Format) ? 0 : 1024);
    if ((Reason & ~Passing) == Reported)
        return;
    Reported = Reason & ~Passing;
    DXGKRNL_ERR("Direct display: no grant for source %u, reasons 0x%03X (1 owner changed, 2 flips not confirmed, "
                "4 a direct flip was lost, 8 nothing shown yet, 0x10 flip pending, 0x20 other state, "
                "0x40 no independent flip, 0x80 no vsync flip, 0x100 turned off, 0x200 mode or reset, 0x400 format)\n",
                Request->Source, Reason & 0xFFFF);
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
    if (Owner && Owner->Generation == Request->Generation)
    {
        DXGK_FLIP_SOURCE *Source = &Owner->Flip;

        if (Request->Action == RXGK_FLIP_WITHDRAW && Source->Revision == Request->Revision)
        {
            DxgkpWithdrawLocked(Owner, FALSE);
            Status = STATUS_SUCCESS;
        }
        else if (Request->Action == RXGK_FLIP_CHECK && Source->Revision == Request->Revision &&
                 Source->Phase == DxgFlipIndependent && Owner->Process == PsGetCurrentProcess() && Owner->Device &&
                 DxgkpFlipPlaneAllowed(Owner->Device->Adapter, Request->Source, Source->Set.Format))
            Status = STATUS_SUCCESS;
        else if (Request->Action == RXGK_FLIP_GRANT && Owner->Process == PsGetCurrentProcess() &&
                 Process && Process != Owner->Process && Wake && Request->Window && Request->Update &&
                 Request->Frame.Set.Count >= 2 && Request->Frame.Set.Count <= RTL_NUMBER_OF(Source->Set.Shares) &&
                 Request->Revision > Source->Revision && Source->Reliable && !Source->Failed && Owner->Device)
        {
            PDXGKRNL_ADAPTER Adapter = Owner->Device->Adapter;
            PDXGKP_SOURCE_OWNER_ADAPTER_STATE State = DxgkpFindSourceOwnerAdapterLocked(Adapter);

            if ((!State || !State->Owners[Request->Source].OwnerDevice) && DxgkpFlipMode(Adapter, Source) &&
                DxgkpFlipPlaneAllowed(Adapter, Request->Source, Request->Frame.Set.Format))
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
    if (Request->Action == RXGK_FLIP_GRANT && !NT_SUCCESS(Status))
        DxgkpFlipRefused(Request, Owner);
    ExReleaseFastMutex(&g_SourceOwnerMutex);
    return Status;
}

static DXGK_FLIP_SOURCE *
DxgkpFlipRequestedLocked(PDXGKRNL_ADAPTER Adapter, const RXGK_FLIP_REQUEST *Request)
{
    PDXGKP_COMPOSITOR_SOURCE_OWNER Owner;

    ASSERT(g_SourceOwnerMutex.Owner == KeGetCurrentThread());
    Owner = DxgkpFindCompositorSourceOwnerLocked(&Adapter->AdapterLuid, Request->Source);
    if (!Owner || Owner->Generation != Request->Generation || Owner->Flip.Revision != Request->Revision)
        return NULL;
    return &Owner->Flip;
}

/* The driver answers once for a grant: every buffer of the set has one format and size */
BOOLEAN
DxgkpFlipAccepted(PDXGKRNL_ADAPTER Adapter, const RXGK_FLIP_REQUEST *Request, BOOLEAN Accept)
{
    DXGK_FLIP_SOURCE *Source;
    BOOLEAN Accepted = FALSE;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    DxgkpEnsureSourceOwnerMutex();
    ExAcquireFastMutex(&g_SourceOwnerMutex);
    Source = DxgkpFlipRequestedLocked(Adapter, Request);
    if (Source)
    {
        if (Accept)
            Source->Accepted = Request->Revision;
        Accepted = Source->Accepted == Request->Revision;
    }
    ExReleaseFastMutex(&g_SourceOwnerMutex);
    return Accepted;
}

BOOLEAN
DxgkpFlipAdmit(PDXGKRNL_ADAPTER Adapter, PDXGKRNL_PRESENT_ENTRY Frame, const RXGK_FLIP_REQUEST *Request)
{
    PDXGKP_COMPOSITOR_SOURCE_OWNER Owner;
    PDXGKP_SOURCE_OWNER_ADAPTER_STATE State;
    BOOLEAN Allowed = FALSE;
    KIRQL Irql;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    if (!Request->Revision || Request->Source >= DXGKP_MAX_SOURCES || Request->Window != Frame->Window ||
        Frame->VidPnSourceId != Request->Source || !DxgkpFlipCapable(Adapter) ||
        Frame->Device->OwnerProcess != PsGetCurrentProcess() || !Frame->SourceAllocation ||
        Request->Frame.Slot >= Request->Frame.Set.Count || Request->Frame.Set.Count > RTL_NUMBER_OF(Request->Frame.Set.Allocations) ||
        Request->Frame.Set.Allocations[Request->Frame.Slot] != Frame->hSource)
        return FALSE;
    DxgkpEnsureSourceOwnerMutex();
    ExAcquireFastMutex(&g_SourceOwnerMutex);
    Owner = DxgkpFindCompositorSourceOwnerLocked(&Adapter->AdapterLuid, Request->Source);
    State = DxgkpFindSourceOwnerAdapterLocked(Adapter);
    if (Owner && Owner->Generation == Request->Generation && (!State || !State->Owners[Request->Source].OwnerDevice) &&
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

    if (!Frame->CompositorGeneration || !DxgkpFlipCapable(Adapter))
        return !App;
    ASSERT(ExIsResourceAcquiredSharedLite(&g_SourceProgrammingResource));
    ExAcquireFastMutex(&g_SourceOwnerMutex);
    Owner = DxgkpFindCompositorSourceOwnerLocked(&Adapter->AdapterLuid, Frame->VidPnSourceId);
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
            Source->Mode = InterlockedCompareExchange64(&Adapter->ScanoutModeSetGeneration[Source->SourceId], 0, 0);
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
    Owner = DxgkpFindCompositorSourceOwnerLocked(&Adapter->AdapterLuid, Frame->VidPnSourceId);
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
            if (Uncertain && Source->AppPending && DxgkpFlipMode(Adapter, Source))
                Source->Failed = TRUE;
            Source->Pending = 0;
            Source->AppPending = FALSE;
        }
        KeReleaseSpinLock(&Source->Lock, Irql);
        if (Withdraw)
            DxgkpWithdrawLocked(Owner, Uncertain || !Source->Reliable);
    }
    ExReleaseFastMutex(&g_SourceOwnerMutex);
}
