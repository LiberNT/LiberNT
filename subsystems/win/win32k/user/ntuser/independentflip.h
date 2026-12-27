/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Observe independent flip eligibility under the exclusive USER lock
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once
#include <libernt/dwmflip.h>

typedef enum
{
    FlipComposed,
    FlipCandidate,
    FlipIndependent,
    FlipLeaving
} FLIP_PHASE;

typedef struct
{
    FLIP_PHASE Phase;
    DWM_FLIP_STATS Stats;
    ULONGLONG Snapshot;
    ULONGLONG Window;
    ULONGLONG Update;
    ULONG Surface;
    ULONG Generation;
    BOOL Nominated;
    RXGK_FLIP_REQUEST Grant;
} FLIP_OBSERVER;

static FLIP_OBSERVER g_Flip;

static VOID IntCompositionMarkDamage(BOOL Full);

static NTSTATUS
IntFlipControl(RXGK_FLIP_REQUEST *Request, ULONG Action)
{
    Request->Action = Action;
    return WddmBridgeSendIoctl(IOCTL_RXGK_FLIPGRANT, Request, sizeof(*Request), NULL, 0);
}

static VOID
IntFlipGrant(VOID)
{
    DWM_GPU_OUTPUT_SLOT *Slot = &g_DwmGpuOutputs[0];
    REDIRECT_ENTRY *Entry = &g_Redirects[g_Flip.Surface];
    DWM_DX_PUBLICATION *Publication = IntCompositionCurrentDxPublication(Entry);
    RXGK_FLIP_REQUEST Request = {0};

    ASSERT(UserIsEnteredExclusive());
    ASSERT(g_Flip.Phase == FlipIndependent);
    ASSERT(!g_Flip.Stats.Scanout);
    if (!Publication || !Publication->Primaries.Count || !Publication->Idle ||
        !Slot->Owner.Generation || Slot->Owner.VidPnSourceId || !g_DwmWakeEvent ||
        !RtlEqualMemory(&Slot->Owner.AdapterLuid, &Entry->Redirect.DxAdapterLuid, sizeof(LUID)) ||
        InterlockedCompareExchange(&g_CompositionDamaged, 0, 0) || g_CompositionPositionDamageValid)
        return;

    Request.Adapter = Slot->Owner.AdapterLuid;
    Request.Generation = Slot->Owner.Generation;
    Request.Revision = g_Flip.Snapshot;
    Request.Update = g_Flip.Update;
    Request.Window = g_Flip.Window;
    Request.Process = (ULONG_PTR)Entry->Redirect.DxProcess;
    Request.Wake = (ULONG_PTR)g_DwmWakeEvent;
    Request.Frame.Set = Publication->Primaries;
    if (IntFlipControl(&Request, RXGK_FLIP_GRANT) == STATUS_SUCCESS)
    {
        Request.Process = Request.Wake = 0;
        g_Flip.Grant = Request;
        g_Flip.Stats.Scanout = TRUE;
    }
}

static BOOL IntCompositionHasVisibleChild(_In_ PWND Wnd);
static BOOL IntCompositionIsDying(_In_ PWND Wnd);

static VOID
IntFlipCheck(VOID)
{
    ASSERT(UserIsEnteredExclusive());
    ASSERT(g_Flip.Phase <= FlipLeaving);
    ASSERT(!g_Flip.Stats.Scanout || g_Flip.Phase == FlipIndependent);
    ASSERT((g_Flip.Phase == FlipIndependent) == (g_Flip.Stats.Window != 0));
    ASSERT(g_Flip.Phase != FlipCandidate || g_Flip.Nominated);
    ASSERT(!g_Flip.Nominated || g_Flip.Snapshot != 0);
    ASSERT(g_Flip.Stats.EventRevocations <= g_Flip.Stats.Revocations);
    ASSERT(g_Flip.Stats.Revocations <= g_Flip.Stats.Grants);
    ASSERT(g_Flip.Stats.Grants <= g_Flip.Stats.Nominations);
}

static VOID
IntFlipRevoke(VOID)
{
    IntFlipCheck();
    if (g_Flip.Stats.Scanout)
    {
        g_Flip.Stats.Scanout = FALSE;
        (void)IntFlipControl(&g_Flip.Grant, RXGK_FLIP_WITHDRAW);
        IntCompositionMarkDamage(TRUE);
    }
    if (g_Flip.Phase == FlipIndependent)
    {
        ++g_Flip.Stats.Revocations;
        g_Flip.Stats.RevokedAt = g_Flip.Stats.Presented;
        g_Flip.Stats.Window = 0;
    }
    if (g_Flip.Phase != FlipComposed)
        g_Flip.Phase = FlipLeaving;
    g_Flip.Snapshot = 0;
    g_Flip.Nominated = FALSE;
    IntFlipCheck();
}

static VOID
IntFlipEvent(VOID)
{
    ASSERT(UserIsEnteredExclusive());
    BOOLEAN Granted = g_Flip.Phase == FlipIndependent;
    IntFlipRevoke();
    if (Granted)
        ++g_Flip.Stats.EventRevocations;
    IntFlipCheck();
}

static VOID
IntFlipWindowChanged(PWND Wnd)
{
    PWND Above;

    ASSERT(UserIsEnteredExclusive());
    if ((!g_Flip.Snapshot && !g_Flip.Stats.Window) || !Wnd)
        return;
    if ((ULONG_PTR)UserHMGetHandle(Wnd) != g_Flip.Window)
    {
        if (!(Wnd->style & WS_VISIBLE) || !Wnd->spwndParent)
            return;
        if (Wnd->spwndParent != UserGetInputDesktopWindow())
        {
            if ((ULONG_PTR)UserHMGetHandle(Wnd->spwndParent) != g_Flip.Window)
                return;
        }
        else
        {
            for (Above = Wnd->spwndPrev; Above; Above = Above->spwndPrev)
            {
                if ((ULONG_PTR)UserHMGetHandle(Above) == g_Flip.Window)
                    return;
            }
        }
    }
    IntFlipEvent();
}

static VOID
IntFlipCapture(VOID)
{
    ASSERT(UserIsEnteredExclusive());
    ++g_Flip.Stats.Captures;
    IntFlipEvent();
}

static VOID
IntFlipSnapshot(const DWM_FRAME_HEADER *Frame, ULONGLONG Serial)
{
    const DWM_WIN *Top;
    IntFlipCheck();
    g_Flip.Stats.SoftwarePointer = g_DwmPointerComposed;
    if (g_Flip.Phase == FlipCandidate)
        IntFlipRevoke();
    g_Flip.Nominated = FALSE;
    if (!Frame->Count || Frame->Displays != 1 || Frame->ScreenReadRequest ||
        (g_DwmPointerComposed && Frame->PointerHandle))
    {
        IntFlipRevoke();
        return;
    }
    ASSERT(Frame->Count <= DWM_MAX_WINDOWS);
    Top = &g_DwmFrameWindows[Frame->Count - 1];
    if (!Top->DxUpdateId || !(Top->LayerFlags & DWM_WINDOW_DX_RETAINED))
    {
        IntFlipRevoke();
        return;
    }
    if (g_Flip.Stats.Window && (Top->WindowHandle != g_Flip.Window || Top->SurfaceId != g_Flip.Surface))
        IntFlipRevoke();
    g_Flip.Snapshot = Serial;
    g_Flip.Window = Top->WindowHandle;
    g_Flip.Surface = Top->SurfaceId;
    g_Flip.Generation = Top->DxGeneration;
    g_Flip.Update = Top->DxUpdateId;
    IntFlipCheck();
}

static BOOLEAN
IntFlipCurrent(VOID)
{
    REDIRECT_ENTRY *Entry;
    DWM_DX_PUBLICATION *Publication;
    PWND Wnd;

    ASSERT(UserIsEnteredExclusive());
    if (!g_Flip.Snapshot || g_Flip.Surface >= g_RedirectHighWater)
        return FALSE;
    Entry = &g_Redirects[g_Flip.Surface];
    Wnd = Entry->Wnd;
    if (!Wnd || !Wnd->head.pti || !Wnd->head.pti->ppi || !gpqForeground || gpqForeground->spwndActive != Wnd ||
        Wnd->spwndParent != UserGetInputDesktopWindow() || (ULONG_PTR)UserHMGetHandle(Wnd) != g_Flip.Window ||
        !(Wnd->style & WS_VISIBLE) || (Wnd->style & (WS_CHILD | WS_MINIMIZE | WS_CAPTION | WS_THICKFRAME)) ||
        (Wnd->ExStyle & WS_EX_LAYERED) || Wnd->hrgnClip || IntIsWindowCloaked(Wnd) ||
        IntCompositionIsDying(Wnd) || IntCompositionHasVisibleChild(Wnd) || Entry->Redirect.FrontHeld ||
        Entry->Redirect.DxProcess != Wnd->head.pti->ppi->peProcess || Entry->Redirect.DxWindow != g_Flip.Window ||
        Entry->Redirect.DxFlags != (DWM_DX_PUBLISH_RETAINED | DWM_DX_PUBLISH_FLIP) ||
        Entry->Redirect.DxGeneration != g_Flip.Generation || Entry->Redirect.DxPublishedUpdateId != g_Flip.Update ||
        IntCompositionFrameHidden(&Entry->Redirect))
        return FALSE;

    Publication = IntCompositionCurrentDxPublication(Entry);
    return Publication && Publication->Delivered && Publication->Retained && Publication->Compositor == g_DwmProcess;
}

static NTSTATUS
IntFlipNominate(const DWM_DX_SURFACE_EXCHANGE *Request, ULONGLONG Serial)
{
    IntFlipCheck();
    if (!g_DwmAttached || PsGetCurrentProcess() != g_DwmProcess)
        return STATUS_ACCESS_DENIED;
    if (g_Flip.Nominated || Serial != g_Flip.Snapshot || Request->Window != g_Flip.Window ||
        Request->SurfaceId != g_Flip.Surface || Request->Generation != g_Flip.Generation ||
        Request->UpdateId != g_Flip.Update || !IntFlipCurrent())
        return STATUS_INVALID_PARAMETER;
    g_Flip.Nominated = TRUE;
    if (g_Flip.Phase != FlipIndependent)
    {
        ++g_Flip.Stats.Nominations;
        g_Flip.Phase = FlipCandidate;
    }
    IntFlipCheck();
    return STATUS_SUCCESS;
}

static VOID
IntFlipPresented(ULONGLONG Serial)
{
    IntFlipCheck();
    if (g_Flip.Nominated && g_Flip.Snapshot == Serial && IntFlipCurrent())
    {
        ASSERT(g_Flip.Phase == FlipCandidate || g_Flip.Phase == FlipIndependent);
        if (g_Flip.Phase == FlipCandidate)
        {
            ++g_Flip.Stats.Grants;
            g_Flip.Stats.Window = g_Flip.Window;
            g_Flip.Phase = FlipIndependent;
            IntFlipGrant();
        }
    }
    else
    {
        IntFlipRevoke();
        g_Flip.Phase = FlipComposed;
    }
    ++g_Flip.Stats.Presented;
    g_Flip.Snapshot = 0;
    g_Flip.Nominated = FALSE;
    IntFlipCheck();
}

static BOOLEAN
IntFlipSleeping(VOID)
{
    ASSERT(UserIsEnteredExclusive());
    if (!g_Flip.Stats.Scanout)
        return FALSE;
    if (InterlockedCompareExchange(&g_CompositionDamaged, 0, 0) || g_CompositionPositionDamageValid ||
        g_ScreenReadRequest != g_ScreenReadServed ||
        IntFlipControl(&g_Flip.Grant, RXGK_FLIP_CHECK) != STATUS_SUCCESS)
    {
        IntFlipEvent();
        return FALSE;
    }
    InterlockedExchange64(&g_DwmWakePendingTime, 0);
    return TRUE;
}

static VOID
IntFlipResolveShares(RXGK_PRIMARY_FRAME *Frame, ULONG Handle, ULONG Share)
{
    ULONG Index;
    if (Frame->Set.Count > RTL_NUMBER_OF(Frame->Set.Shares) || Frame->Slot >= Frame->Set.Count ||
        Frame->Set.Shares[Frame->Slot] != Handle)
    {
        Frame->Set.Count = 0;
        return;
    }
    for (Index = 0; Index < Frame->Set.Count; ++Index)
    {
        ULONG *Value = &Frame->Set.Shares[Index];
        if (Index == Frame->Slot)
            *Value = Share;
        else if (!NT_SUCCESS(WddmBridgeResolveSharedResourceNtHandle(ULongToHandle(*Value), Value)))
        {
            Frame->Set.Count = 0;
            return;
        }
    }
}

static BOOLEAN
IntFlipPublish(REDIRECT_ENTRY *Entry, DWM_DX_PUBLICATION *Publication,
               const DWM_DX_SURFACE_EXCHANGE *Request, const RXGK_PRIMARY_FRAME *Primary, NTSTATUS *Result)
{
    RXGK_FLIP_REQUEST Submit;
    NTSTATUS Status;
    ULONG Index;

    ASSERT(UserIsEnteredExclusive());
    if (Primary->Set.Count >= 2 && Primary->Set.Count <= RTL_NUMBER_OF(Primary->Set.Shares) &&
        Primary->Slot < Primary->Set.Count && Primary->Set.Device && Primary->Released && Primary->Released != Request->ReadyEvent &&
        Primary->Set.Shares[Primary->Slot] == Request->GlobalShare &&
        Request->Flags == (DWM_DX_PUBLISH_RETAINED | DWM_DX_PUBLISH_FLIP) &&
        Request->Rotation <= DWM_DX_ROTATION_IDENTITY && !Request->ColorSpace &&
        Entry->Redirect.DxDrawWidth == Request->Info.Width && Entry->Redirect.DxDrawHeight == Request->Info.Height)
    {
        for (Index = 0; Index < Primary->Set.Count; ++Index)
        {
            ULONG Other;
            if (!Primary->Set.Allocations[Index] || !Primary->Set.Shares[Index])
                break;
            for (Other = 0; Other < Index; ++Other)
                if (Primary->Set.Allocations[Other] == Primary->Set.Allocations[Index] ||
                    Primary->Set.Shares[Other] == Primary->Set.Shares[Index])
                    break;
            if (Other != Index)
                break;
        }
        if (Index == Primary->Set.Count)
            Publication->Primaries = Primary->Set;
    }

    if (!g_Flip.Stats.Scanout)
        return FALSE;
    if (g_Flip.Surface != Request->SurfaceId || g_Flip.Window != Request->Window ||
        !gpqForeground || gpqForeground->spwndActive != Entry->Wnd ||
        !RtlEqualMemory(&g_Flip.Grant.Adapter, &Request->AdapterLuid, sizeof(LUID)) ||
        !RtlEqualMemory(&g_Flip.Grant.Frame.Set, &Publication->Primaries, sizeof(Primary->Set)) ||
        InterlockedCompareExchange(&g_CompositionDamaged, 0, 0) || g_CompositionPositionDamageValid)
    {
        IntFlipEvent();
        return FALSE;
    }
    Submit = g_Flip.Grant;
    Submit.Frame = *Primary;
    Submit.Update = Request->UpdateId;
    g_Flip.Update = Request->UpdateId;
    g_Flip.Generation = Request->Generation;
    UserLeave();
    Status = IntFlipControl(&Submit, RXGK_FLIP_SUBMIT);
    UserEnterExclusive();
    if (Status == STATUS_SUCCESS)
        ++g_Flip.Stats.Latches;
    else
        ++g_Flip.Stats.Fallbacks;
    if (g_Flip.Stats.Scanout && g_Flip.Grant.Generation == Submit.Generation &&
        g_Flip.Grant.Revision == Submit.Revision && g_Flip.Update == Submit.Update)
    {
        if (Status == STATUS_SUCCESS && g_Flip.Surface < g_RedirectHighWater)
        {
            PWND_REDIRECT Redirect = &g_Redirects[g_Flip.Surface].Redirect;
            if (Redirect->DxPublishedUpdateId == Submit.Update && Redirect->DxGeneration == g_Flip.Generation)
            {
                Redirect->DxConsumedUpdateId = Submit.Update;
                *Result = DWM_PRIMARY_LATCHED;
                return TRUE;
            }
        }
        IntFlipEvent();
    }
    return TRUE;
}
