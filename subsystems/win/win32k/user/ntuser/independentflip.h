/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Observe independent flip eligibility under the exclusive USER lock
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once
#include <libernt/dwmflip.h>

/* A game that delivers nothing for this long shows its last picture through dwm */
#define FLIP_BEHIND_MS 100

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
    BOOL Beside;
    ULONG Output;
    RECTL Monitor;
    PCSTR Reason;
    ULONGLONG BehindSince;
    RXGK_PRIMARY_SET Refused;
    RXGK_FLIP_REQUEST Grant;
} FLIP_OBSERVER;

static FLIP_OBSERVER g_Flip;

static VOID IntCompositionMarkDamage(BOOL Full);
static BOOL IntCompositionAccumulatePositionDamage(_In_ const RECTL *Rect);
static BOOL IntCompositionHasVisibleChild(_In_ PWND Wnd);
static REDIRECT_ENTRY *IntCompositionFind(_In_ PWND Wnd);
static BOOL IntCompositionHasPicture(_In_opt_ REDIRECT_ENTRY *Entry, _In_ PWND Wnd);

static VOID
IntFlipReason(PCSTR Reason)
{
    ASSERT(UserIsEnteredExclusive());
    if (g_Flip.Reason == Reason)
        return;
    g_Flip.Reason = Reason;
    ERR("Direct display: %s (window %p, grants %I64u, shown %I64u, composed instead %I64u)\n", Reason,
        (PVOID)(ULONG_PTR)g_Flip.Window, g_Flip.Stats.Grants, g_Flip.Stats.Latches, g_Flip.Stats.Fallbacks);
}

/* One line for each new reason, and few for one window: it asks again with every frame */
static VOID
IntFlipRefused(PCSTR Reason)
{
    static ULONGLONG Window;
    static PCSTR Last;
    static ULONG Lines;

    ASSERT(UserIsEnteredExclusive());
    ASSERT(Reason);
    if (Window != g_Flip.Window)
    {
        Window = g_Flip.Window;
        Last = NULL;
        Lines = 0;
    }
    if (Reason == Last || Lines >= 32)
        return;
    Last = Reason;
    ++Lines;
    ERR("Direct display: window %p stays composed: %s\n", (PVOID)(ULONG_PTR)Window, Reason);
}

static BOOL
IntFlipOverlaps(const RECTL *First, const RECTL *Second)
{
    return First->left < Second->right && Second->left < First->right &&
           First->top < Second->bottom && Second->top < First->bottom;
}

static BOOL
IntFlipMonitor(ULONG Output, RECTL *Monitor)
{
    const DWM_GPU_OUTPUT_SLOT *Slot = &g_DwmGpuOutputs[Output];
    SIZEL Size = {Slot->Width, Slot->Height};

    if (!Slot->Window || !Slot->Owner.Generation)
        return FALSE;
    DisplayTurnSize(Slot->Orientation, &Size, &Size);
    Monitor->left = Slot->X;
    Monitor->top = Slot->Y;
    Monitor->right = Slot->X + Size.cx;
    Monitor->bottom = Slot->Y + Size.cy;
    return TRUE;
}

static BOOL
IntFlipPointerOver(const RECTL *Monitor)
{
    RECTL Pointer;

    if (!g_DwmPointerComposed)
        return FALSE;
    Pointer.left = gpsi->ptCursor.x - 256;
    Pointer.top = gpsi->ptCursor.y - 256;
    Pointer.right = gpsi->ptCursor.x + 256;
    Pointer.bottom = gpsi->ptCursor.y + 256;
    return IntFlipOverlaps(&Pointer, Monitor);
}

static BOOL
IntFlipShown(PWND Wnd)
{
    return Wnd->rcWindow.right > Wnd->rcWindow.left && Wnd->rcWindow.bottom > Wnd->rcWindow.top &&
           !IntIsWindowCloaked(Wnd) && IntCompositionHasPicture(IntCompositionFind(Wnd), Wnd);
}

static PWND
IntFlipTop(PWND const *Windows, ULONG Count, const RECTL *Monitor)
{
    ULONG Index;

    for (Index = 0; Index < Count; ++Index)
        if (IntFlipOverlaps((PRECTL)&Windows[Index]->rcWindow, Monitor) && IntFlipShown(Windows[Index]))
            return Windows[Index];
    return NULL;
}

/* The window dwm may nominate: the topmost one on a monitor no other display shares */
static VOID
IntFlipChoose(DWM_FRAME_HEADER *Frame, PWND const *Windows, ULONG Count)
{
    RECTL Monitor, Other;
    ULONG Output, Index;
    PWND Top;

    ASSERT(!Frame->FlipDirect);
    Frame->FlipWindow = 0;
    for (Output = 0; Output < DWM_MAX_GPU_OUTPUTS; ++Output)
    {
        /* A rotated display shows only what dwm turns for it */
        if (!IntFlipMonitor(Output, &Monitor) || g_DwmGpuOutputs[Output].Orientation != DMDO_DEFAULT)
            continue;
        for (Index = 0; Index < DWM_MAX_GPU_OUTPUTS; ++Index)
            if (Index != Output && IntFlipMonitor(Index, &Other) && IntFlipOverlaps(&Monitor, &Other))
                break;
        if (Index != DWM_MAX_GPU_OUTPUTS)
            continue;
        Top = IntFlipTop(Windows, Count, &Monitor);
        if (!Top || !gpqForeground || gpqForeground->spwndActive != Top)
            continue;
        for (Index = Frame->Count; Index > 0; --Index)
            if (g_DwmFrameWindows[Index - 1].WindowHandle == (ULONG_PTR)UserHMGetHandle(Top))
                break;
        if (!Index || !g_DwmFrameWindows[Index - 1].DxUpdateId ||
            !(g_DwmFrameWindows[Index - 1].LayerFlags & DWM_WINDOW_DX_RETAINED))
            continue;
        Frame->FlipWindow = Index;
        Frame->FlipL = Monitor.left;
        Frame->FlipT = Monitor.top;
        Frame->FlipR = Monitor.right;
        Frame->FlipB = Monitor.bottom;
        g_Flip.Output = Output;
        return;
    }
}

static NTSTATUS
IntFlipControl(RXGK_FLIP_REQUEST *Request, ULONG Action)
{
    Request->Action = Action;
    return WddmBridgeSendIoctl(IOCTL_RXGK_FLIPGRANT, Request, sizeof(*Request), NULL, 0);
}

/* The game delivered a newer picture than the one dwm composed */
static BOOLEAN
IntFlipBehind(VOID)
{
    ASSERT(UserIsEnteredExclusive());
    ASSERT(g_Flip.Surface < g_RedirectHighWater);
    return g_Redirects[g_Flip.Surface].Redirect.DxPublishedUpdateId > g_Flip.Update;
}

static VOID
IntFlipGrant(VOID)
{
    DWM_GPU_OUTPUT_SLOT *Slot = &g_DwmGpuOutputs[g_Flip.Output];
    REDIRECT_ENTRY *Entry = &g_Redirects[g_Flip.Surface];
    DWM_DX_PUBLICATION *Publication = IntCompositionCurrentDxPublication(Entry);
    RXGK_FLIP_REQUEST Request = {0};
    BOOLEAN Behind;

    ASSERT(UserIsEnteredExclusive());
    ASSERT(g_Flip.Phase == FlipIndependent);
    ASSERT(!g_Flip.Stats.Scanout);
    ASSERT(g_Flip.Output < DWM_MAX_GPU_OUTPUTS);
    if (!Publication || !Publication->Primaries.Count)
    {
        IntFlipReason("the window's buffers were not made for a display");
        return;
    }
    if (!Slot->Owner.Generation || !g_DwmWakeEvent ||
        !RtlEqualMemory(&Slot->Owner.AdapterLuid, &Entry->Redirect.DxAdapterLuid, sizeof(LUID)))
    {
        IntFlipReason("the monitor is on another adapter");
        return;
    }
    if (RtlEqualMemory(&g_Flip.Refused, &Publication->Primaries, sizeof(g_Flip.Refused)))
    {
        IntFlipReason("the display refused these buffers");
        return;
    }
    Behind = IntFlipBehind();
    if (Behind ? KeQueryInterruptTime() - Publication->Published >= FLIP_BEHIND_MS * 10000ULL : !Publication->Idle)
        return;

    Request.Adapter = Slot->Owner.AdapterLuid;
    Request.Source = Slot->Owner.VidPnSourceId;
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
        ASSERT(!Behind || Publication->Published);
        g_Flip.BehindSince = Behind ? Publication->Published : 0;
        IntFlipReason(Behind ? "granted, a newer picture waits" : "granted");
    }
    else
        IntFlipReason("the graphics kernel gave no grant");
}

static BOOL IntCompositionIsDying(_In_ PWND Wnd);

static VOID
IntFlipCheck(VOID)
{
    ASSERT(UserIsEnteredExclusive());
    ASSERT(g_Flip.Phase <= FlipLeaving);
    ASSERT(!g_Flip.Stats.Scanout || g_Flip.Phase == FlipIndependent);
    ASSERT(!g_Flip.BehindSince || g_Flip.Stats.Scanout);
    ASSERT((g_Flip.Phase == FlipIndependent) == (g_Flip.Stats.Window != 0));
    ASSERT(g_Flip.Phase != FlipCandidate || g_Flip.Nominated);
    ASSERT(!g_Flip.Nominated || g_Flip.Snapshot != 0);
    ASSERT(g_Flip.Stats.EventRevocations <= g_Flip.Stats.Revocations);
    ASSERT(g_Flip.Stats.Revocations <= g_Flip.Stats.Grants);
    ASSERT(g_Flip.Stats.Grants <= g_Flip.Stats.Nominations);
    ASSERT(!g_Flip.Beside || !g_Flip.Nominated);
}

static VOID
IntFlipRevoke(VOID)
{
    IntFlipCheck();
    if (g_Flip.Stats.Scanout)
    {
        g_Flip.Stats.Scanout = FALSE;
        g_Flip.BehindSince = 0;
        (void)IntFlipControl(&g_Flip.Grant, RXGK_FLIP_WITHDRAW);
        IntCompositionMarkDamage(!IntCompositionAccumulatePositionDamage(&g_Flip.Monitor));
    }
    if (g_Flip.Phase == FlipIndependent)
    {
        IntFlipReason("ended");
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
        if (Wnd->spwndParent == UserGetInputDesktopWindow() &&
            (!IntFlipOverlaps((PRECTL)&Wnd->rcWindow, &g_Flip.Monitor) || !IntFlipShown(Wnd)))
            return;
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
    g_Flip.Beside = Frame->FlipDirect != 0;
    if (g_Flip.Beside)
    {
        ASSERT(g_Flip.Stats.Scanout);
        return;
    }
    ASSERT(!g_Flip.Stats.Scanout);
    if (!Frame->FlipWindow || Frame->ScreenReadRequest)
    {
        IntFlipRevoke();
        return;
    }
    ASSERT(Frame->FlipWindow <= Frame->Count);
    ASSERT(Frame->Count <= DWM_MAX_WINDOWS);
    IntFlipMonitor(g_Flip.Output, &g_Flip.Monitor);
    if (Frame->PointerHandle && IntFlipPointerOver(&g_Flip.Monitor))
    {
        IntFlipRefused("dwm draws the pointer over it");
        IntFlipRevoke();
        return;
    }
    Top = &g_DwmFrameWindows[Frame->FlipWindow - 1];
    if (g_Flip.Stats.Window && (Top->WindowHandle != g_Flip.Window || Top->SurfaceId != g_Flip.Surface))
        IntFlipRevoke();
    g_Flip.Snapshot = Serial;
    g_Flip.Window = Top->WindowHandle;
    g_Flip.Surface = Top->SurfaceId;
    g_Flip.Generation = Top->DxGeneration;
    g_Flip.Update = Top->DxUpdateId;
    IntFlipCheck();
}

static PCSTR
IntFlipRefusal(VOID)
{
    REDIRECT_ENTRY *Entry;
    DWM_DX_PUBLICATION *Publication;
    PWND Wnd;

    ASSERT(UserIsEnteredExclusive());
    if (!g_Flip.Snapshot || g_Flip.Surface >= g_RedirectHighWater)
        return "the desktop changed";
    Entry = &g_Redirects[g_Flip.Surface];
    Wnd = Entry->Wnd;
    if (!Wnd || !Wnd->head.pti || !Wnd->head.pti->ppi || (ULONG_PTR)UserHMGetHandle(Wnd) != g_Flip.Window ||
        IntCompositionIsDying(Wnd))
        return "the window is gone";
    if (!gpqForeground || gpqForeground->spwndActive != Wnd)
        return "the window is not active";
    if (Wnd->spwndParent != UserGetInputDesktopWindow() || !(Wnd->style & WS_VISIBLE) ||
        (Wnd->style & (WS_CHILD | WS_MINIMIZE | WS_CAPTION | WS_THICKFRAME)) || (Wnd->ExStyle & WS_EX_LAYERED) ||
        Wnd->hrgnClip || IntIsWindowCloaked(Wnd))
        return "the window's style";
    if (IntCompositionHasVisibleChild(Wnd))
        return "the window has a child window";
    if (Entry->Redirect.FrontHeld || IntCompositionFrameHidden(&Entry->Redirect))
        return "the window's picture is held back";
    if (Entry->Redirect.DxProcess != Wnd->head.pti->ppi->peProcess || Entry->Redirect.DxWindow != g_Flip.Window ||
        Entry->Redirect.DxFlags != (DWM_DX_PUBLISH_RETAINED | DWM_DX_PUBLISH_FLIP))
        return "the window's pictures are not of a flip swap chain";
    if (Entry->Redirect.DxPublishedUpdateId < g_Flip.Update ||
        (Entry->Redirect.DxGeneration != g_Flip.Generation && !IntFlipBehind()))
        return "the window's buffers changed";

    Publication = IntCompositionCurrentDxPublication(Entry);
    if (!Publication || !Publication->Retained || Publication->Compositor != g_DwmProcess ||
        (!Publication->Delivered && !IntFlipBehind()))
        return "dwm has not read the window's picture";
    return NULL;
}

static BOOLEAN
IntFlipCurrent(VOID)
{
    PCSTR Reason = IntFlipRefusal();

    if (Reason)
        IntFlipRefused(Reason);
    return !Reason;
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
    if (g_Flip.Beside)
    {
        g_Flip.Beside = FALSE;
        return;
    }
    if (g_Flip.Nominated && g_Flip.Snapshot == Serial && IntFlipCurrent())
    {
        ASSERT(g_Flip.Phase == FlipCandidate || g_Flip.Phase == FlipIndependent);
        if (g_Flip.Phase == FlipCandidate)
        {
            ++g_Flip.Stats.Grants;
            g_Flip.Stats.Window = g_Flip.Window;
            g_Flip.Phase = FlipIndependent;
        }
        if (!g_Flip.Stats.Scanout)
            IntFlipGrant();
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

/* The time in ms after which dwm asks again whether the waiting picture was followed by a direct one, 0 when none waits */
static ULONG
IntFlipRetry(VOID)
{
    ULONGLONG Passed;

    ASSERT(UserIsEnteredExclusive());
    if (!g_Flip.BehindSince)
        return 0;
    Passed = (KeQueryInterruptTime() - g_Flip.BehindSince) / 10000;
    return Passed < FLIP_BEHIND_MS ? FLIP_BEHIND_MS - (ULONG)Passed : 1;
}

/* dwm asks for a frame: a screen reader, or a grant the graphics kernel took back, ends the direct display */
static VOID
IntFlipRecheck(VOID)
{
    ASSERT(UserIsEnteredExclusive());
    if (!g_Flip.Stats.Scanout)
        return;
    if ((g_Flip.BehindSince && KeQueryInterruptTime() - g_Flip.BehindSince >= FLIP_BEHIND_MS * 10000ULL) ||
        g_ScreenReadRequest != g_ScreenReadServed || !IsListEmpty(&g_ChromeReads) ||
        IntFlipControl(&g_Flip.Grant, RXGK_FLIP_CHECK) != STATUS_SUCCESS)
        IntFlipEvent();
}

/* Something changed while a window is shown directly: it stays so unless the change is over it */
static BOOLEAN
IntFlipStays(DWM_FRAME_HEADER *Frame, PWND const *Windows, ULONG Count)
{
    PWND Top;

    ASSERT(UserIsEnteredExclusive());
    if (!g_Flip.Stats.Scanout)
        return FALSE;
    Top = IntFlipTop(Windows, Count, &g_Flip.Monitor);
    if (!Top || (ULONG_PTR)UserHMGetHandle(Top) != g_Flip.Window || !gpqForeground ||
        gpqForeground->spwndActive != Top || IntDCompositionQueryWindowTargets(Top) ||
        g_DwmClosedCount || Frame->ScreenReadRequest || (Frame->PointerHandle && IntFlipPointerOver(&g_Flip.Monitor)))
    {
        IntFlipEvent();
        return FALSE;
    }
    Frame->FlipDirect = 1;
    Frame->FlipL = g_Flip.Monitor.left;
    Frame->FlipT = g_Flip.Monitor.top;
    Frame->FlipR = g_Flip.Monitor.right;
    Frame->FlipB = g_Flip.Monitor.bottom;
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

    if (!g_Flip.Stats.Scanout || (g_Flip.Surface != Request->SurfaceId && g_Flip.Window != Request->Window))
        return FALSE;
    if (g_Flip.Surface != Request->SurfaceId || g_Flip.Window != Request->Window ||
        !gpqForeground || gpqForeground->spwndActive != Entry->Wnd ||
        !RtlEqualMemory(&g_Flip.Grant.Adapter, &Request->AdapterLuid, sizeof(LUID)) ||
        !RtlEqualMemory(&g_Flip.Grant.Frame.Set, &Publication->Primaries, sizeof(Primary->Set)))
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
    {
        ++g_Flip.Stats.Latches;
        g_Flip.BehindSince = 0;
    }
    else
        ++g_Flip.Stats.Fallbacks;
    if (Status == STATUS_NOT_SUPPORTED)
        g_Flip.Refused = Submit.Frame.Set;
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
