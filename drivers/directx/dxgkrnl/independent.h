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
    BOOLEAN Failed;
    D3DDDI_VIDEO_PRESENT_SOURCE_ID SourceId;
    ULONGLONG Serial, Revision, Accepted, Latest, Pending, Front;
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
    ASSERT(Source->SourceId < RTL_NUMBER_OF(((PDXGKRNL_ADAPTER)NULL)->ScanoutModeSetGeneration));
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
DxgkpFlipPlaneAllowed(PDXGKRNL_ADAPTER Adapter, D3DDDI_VIDEO_PRESENT_SOURCE_ID SourceId, ULONG Format)
{
    D3DDDIFORMAT Mode = (D3DDDIFORMAT)InterlockedCompareExchange(&Adapter->ScanoutSourceFormat[SourceId], 0, 0);
    BOOLEAN Matches;

    ASSERT(SourceId < RTL_NUMBER_OF(Adapter->ScanoutSourceFormat));
    switch (Format)
    {
        case DWM_DX_FORMAT_B8G8R8A8_UNORM:
            Matches = Mode == D3DDDIFMT_X8R8G8B8 || Mode == D3DDDIFMT_A8R8G8B8;
            break;
        case DWM_DX_FORMAT_R8G8B8A8_UNORM:
            Matches = Mode == D3DDDIFMT_X8B8G8R8 || Mode == D3DDDIFMT_A8B8G8R8;
            break;
        case DWM_DX_FORMAT_R10G10B10A2_UNORM:
            Matches = Mode == D3DDDIFMT_A2B10G10R10;
            break;
        default:
            return FALSE;
    }
    if (!Adapter->SupportMultiPlaneOverlay || !Adapter->MaxOverlayPlanes || !DxgkMpo3Supported(Adapter))
        return Matches;
    return Mode != D3DDDIFMT_UNKNOWN && !(InterlockedCompareExchange(&Adapter->MpoDisabledSources, 0, 0) & (1UL << SourceId));
}

static inline BOOLEAN
DxgkpFlipMode(PDXGKRNL_ADAPTER Adapter, const DXGK_FLIP_SOURCE *Source)
{
    return DxgkpFlipCapable(Adapter) &&
           !InterlockedCompareExchange(&Adapter->PresentQueueStopping, 0, 0) &&
           !InterlockedCompareExchange(&Adapter->VBlankResetActive, 0, 0) &&
           Source->Reset == InterlockedCompareExchange64(&Adapter->VBlankResetGeneration, 0, 0) &&
           Source->Mode == InterlockedCompareExchange64(&Adapter->ScanoutModeSetGeneration[Source->SourceId], 0, 0);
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
        !DxgkpFlipPlaneAllowed(Adapter, Source->SourceId, Source->Set.Format) ||
        !Allocation || Allocation->Device != Frame->Device || !Allocation->Resource ||
        Allocation->PrimaryVidPnSourceId == D3DDDI_ID_UNINITIALIZED || Frame->VidPnSourceId != Source->SourceId || !DxgkpFlipMode(Adapter, Source))
        return FALSE;
    for (Index = 0; Index < Source->Set.Count; ++Index)
        if (Frame->hSource == Source->Set.Allocations[Index])
            return Source->Set.Shares[Index] == Allocation->Resource->GlobalShareHandle;
    return FALSE;
}
