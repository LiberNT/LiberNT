/*
 * PROJECT:     LiberNT graphics kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Serialize the single-plane writer and its latch on one compositor source
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef enum
{
    DxgFlipComposed, DxgFlipCandidate, DxgFlipIndependent, DxgFlipLeaving, DxgFlipOffline
} DXGK_FLIP_PHASE;

typedef struct
{
    KSPIN_LOCK Lock;
    DXGK_FLIP_PHASE Phase;
    BOOLEAN Reliable;
    BOOLEAN AppPending;
    ULONGLONG Serial, Revision, Latest, Pending, Front;
    LONG64 Mode, Reset;
    ULONG_PTR Window;
    PEPROCESS Producer;
    PKEVENT Wake;
    RXGK_PRIMARY_SET Set;
} DXGK_FLIP_SOURCE;

static inline VOID
DxgkpFlipInvariant(const DXGK_FLIP_SOURCE *Source)
{
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(Source->Phase <= DxgFlipOffline);
    ASSERT(!Source->Pending || Source->Pending > Source->Front);
    ASSERT(Source->Pending <= Source->Serial);
    ASSERT(!Source->AppPending || Source->Pending);
    ASSERT(Source->Phase != DxgFlipIndependent || Source->Reliable);
    ASSERT(Source->Phase != DxgFlipIndependent || Source->Producer);
    ASSERT(Source->Phase != DxgFlipIndependent || Source->Revision);
    ASSERT(Source->Phase != DxgFlipIndependent || Source->Wake);
}

static inline BOOLEAN
DxgkpFlipCapable(PDXGKRNL_ADAPTER Adapter)
{
    return Adapter->FlipCaps.FlipIndependent && Adapter->FlipCaps.FlipOnVSyncMmIo && !DxgkDisableIndependentFlip &&
           Adapter->MiniportContext && !Adapter->MiniportContext->IsDisplayOnlyDriver &&
           !Adapter->MiniportContext->IsBasicRenderAdapter;
}

static inline BOOLEAN
DxgkpFlipMode(PDXGKRNL_ADAPTER Adapter, const DXGK_FLIP_SOURCE *Source)
{
    return DxgkpFlipCapable(Adapter) &&
           !InterlockedCompareExchange(&Adapter->PresentQueueStopping, 0, 0) &&
           !InterlockedCompareExchange(&Adapter->VBlankResetActive, 0, 0) &&
           Source->Reset == InterlockedCompareExchange64(&Adapter->VBlankResetGeneration, 0, 0) &&
           Source->Mode == InterlockedCompareExchange64(&Adapter->ScanoutModeSetGeneration[0], 0, 0);
}

static inline BOOLEAN
DxgkpFlipMatches(const DXGK_FLIP_SOURCE *Source, PDXGKRNL_ADAPTER Adapter, const DXGKRNL_PRESENT_ENTRY *Frame)
{
    const DXGKVMM_ALLOCATION *Allocation = Frame->SourceAllocation;
    ULONG Index;

    DxgkpFlipInvariant(Source);
    if (Source->Phase != DxgFlipIndependent || Source->Revision != Frame->FlipRevision ||
        Source->Latest != Frame->FlipUpdate || Source->Window != Frame->Window ||
        Source->Producer != Frame->Device->OwnerProcess || Source->Set.Device != Frame->Device->Handle ||
        !Allocation || Allocation->Device != Frame->Device || !Allocation->Resource ||
        Allocation->PrimaryVidPnSourceId != 0 || Frame->VidPnSourceId || !DxgkpFlipMode(Adapter, Source))
        return FALSE;
    for (Index = 0; Index < Source->Set.Count; ++Index)
        if (Frame->hSource == Source->Set.Allocations[Index])
            return Source->Set.Shares[Index] == Allocation->Resource->GlobalShareHandle;
    return FALSE;
}
