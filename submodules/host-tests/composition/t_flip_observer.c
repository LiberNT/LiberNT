/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise the compositor nomination and win32k confirmation boundary
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include <win32k.h>
#include <hostrt.h>

static UCHAR Owner, Client;
static PEPROCESS Caller;
#undef KeQueryInterruptTime
#define KeQueryInterruptTime() 1
#undef PsGetCurrentProcess
#define PsGetCurrentProcess() Caller
#include "subsystems/win/win32k/user/ntuser/composition.c"

static WND Desktop, Window, Other;
static THREADINFO Thread;
static PROCESSINFO Process;
static USER_MESSAGE_QUEUE Queue;
PUSER_MESSAGE_QUEUE gpqForeground = &Queue;
static DWM_FRAME_HEADER Frame;
static DWM_DX_SURFACE_EXCHANGE Nomination;
static ULONGLONG Serial;
static ULONG Requests, Disconnects, Releases, Resets;
static KEVENT ReadyEvent;
HDC ScreenDeviceContext;

VOID IntDCompositionDisconnectProcess(PEPROCESS Process)
{
    HOST_CHECK(Process == (PEPROCESS)&Owner && !g_Flip.Stats.Window && !g_Flip.Nominated);
    ++Disconnects;
}

LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object)
{
    if (Object == &ReadyEvent)
    {
        HOST_CHECK(!g_Flip.Stats.Window && g_DxPublications[0].Retired);
        return 1;
    }
    HOST_CHECK(Object == &Owner && Disconnects == Releases + 1);
    ++Releases;
    return 0;
}

BOOL FASTCALL UserIsEnteredExclusive(VOID) { return TRUE; }
PWND FASTCALL UserGetInputDesktopWindow(VOID) { return &Desktop; }
BOOL FASTCALL IntIsWindowCloaked(PWND Wnd) { return FALSE; }

VOID FASTCALL DceResetActiveDCEs(PWND Wnd)
{
    HOST_CHECK(Wnd == &Window && !g_Flip.Stats.Window && !g_Flip.Snapshot);
    ++Resets;
}

static DWORD_PTR
ObserveCall(DWORD_PTR Param, DWORD Routine)
{
    HOST_CHECK(Routine == DWM_ROUTINE_DXSURFACE);
    Nomination = *(DWM_DX_SURFACE_EXCHANGE *)Param;
    HOST_CHECK(Nomination.Action == DWM_DX_SURFACE_NOMINATE);
    ++Requests;
    return IntFlipNominate(&Nomination, Serial);
}

static ULONG Refusals, RefusedFormat, RefusedWidth, RefusedHeight;
static RECT RefusedBounds;
static PCSTR RefusedReason;

static ULONG __cdecl
ObserveLog(ULONG Component, ULONG Level, PCSTR Format, ...)
{
    va_list Args;
    va_start(Args, Format);
    RefusedReason = va_arg(Args, PCSTR);
    RefusedFormat = va_arg(Args, ULONG);
    (void)va_arg(Args, ULONG);
    RefusedWidth = va_arg(Args, ULONG);
    RefusedHeight = va_arg(Args, ULONG);
    RefusedBounds.left = va_arg(Args, LONG);
    RefusedBounds.top = va_arg(Args, LONG);
    RefusedBounds.right = va_arg(Args, LONG);
    RefusedBounds.bottom = va_arg(Args, LONG);
    va_end(Args);
    ++Refusals;
    return 0;
}

#define DbgPrintEx ObserveLog
#define NtUserCallOneParam ObserveCall
#include "base/system/dwm/flipobserve.h"
#undef DbgPrintEx

static VOID
Prepare(VOID)
{
    DWM_WIN *Top = &g_DwmFrameWindows[0];
    PWND_REDIRECT Redirect = &g_Redirects[0].Redirect;
    DWM_DX_PUBLICATION *Publication = &g_DxPublications[0];

    Caller = g_DwmProcess = (PEPROCESS)&Owner;
    g_DwmAttached = TRUE;
    g_RedirectHighWater = 1;
    g_Redirects[0].Wnd = Queue.spwndActive = &Window;
    Window.head.h = (HANDLE)23;
    Window.head.pti = &Thread;
    Window.style = WS_POPUP | WS_VISIBLE;
    Window.spwndParent = &Desktop;
    Window.spwndChild = NULL;
    Window.state2 = 0;
    Redirect->FrontHeld = FALSE;
    Other.head.h = (HANDLE)24;
    Other.style = WS_VISIBLE;
    Other.spwndParent = &Desktop;
    Other.spwndPrev = NULL;
    Thread.ppi = &Process;
    Process.peProcess = Redirect->DxProcess = (PEPROCESS)&Client;
    Redirect->DxWindow = Top->WindowHandle = 23;
    Redirect->DxFlags = DWM_DX_PUBLISH_RETAINED | DWM_DX_PUBLISH_FLIP;
    Redirect->DxPublication = 1;
    Redirect->DxGeneration = Top->DxGeneration = Publication->Generation = 42;
    Redirect->DxPublishedUpdateId = Top->DxUpdateId = Publication->UpdateId = 87;
    Publication->ReadyEvent = (PKEVENT)&Owner;
    Publication->Compositor = Caller;
    Publication->Retained = Publication->Delivered = TRUE;
    Top->DxGlobalShare = 5;
    Top->DxFormat = DWM_DX_FORMAT_B8G8R8A8_UNORM;
    Top->LayerFlags = DWM_WINDOW_ACTIVE | DWM_WINDOW_DX_RETAINED;
    Top->Alpha = 255;
    Frame.Count = Frame.Displays = 1;
    Frame.ScreenW = Top->cx = Top->ClientWidth = Top->DxWidth = Top->DxDrawWidth = Top->DxSourceWidth = 640;
    Frame.ScreenH = Top->cy = Top->ClientHeight = Top->DxHeight = Top->DxDrawHeight = Top->DxSourceHeight = 480;
}

static VOID
TestInterleavings(VOID)
{
    for (ULONG i = 0; i < 15; ++i)
    {
        ULONGLONG Grants = g_Flip.Stats.Grants;
        Prepare();
        IntFlipSnapshot(&Frame, ++Serial);
        DwmObserveFlip(&Frame, g_DwmFrameWindows, FALSE, FALSE);
        HOST_CHECK(g_Flip.Phase == FlipCandidate && !g_Flip.Stats.Window);
        HOST_CHECK(IntFlipNominate(&Nomination, Serial) == STATUS_INVALID_PARAMETER);
        switch (i)
        {
            case 0: IntFlipCapture(); break;
            case 1: IntFlipWindowChanged(&Window); break;
            case 2: ++g_Redirects[0].Redirect.DxGeneration; break;
            case 3: ++g_Redirects[0].Redirect.DxPublishedUpdateId; break;
            case 4: g_Redirects[0].Wnd = NULL; break;
            case 5: g_DxPublications[0].Delivered = FALSE; break;
            case 6: Queue.spwndActive = NULL; break;
            case 7: g_Redirects[0].Redirect.DxFlags |= DWM_DX_PUBLISH_SOURCE_REGION; break;
            case 8: g_DxPublications[0].Compositor = NULL; break;
            case 9: IntFlipSnapshot(&Frame, ++Serial); break;
            case 10: Window.spwndChild = &Other; break;
            case 11: Window.state2 |= WNDS2_INDESTROY; break;
            case 12: g_Redirects[0].Redirect.FrontHeld = TRUE; break;
            case 13: IntFlipWindowChanged(&Other); break;
            case 14:
                Other.spwndParent = &Window;
                IntFlipWindowChanged(&Other);
                break;
            default: HOST_CHECK(FALSE); break;
        }
        IntFlipPresented(Serial);
        HOST_CHECK(g_Flip.Stats.Grants == Grants && !g_Flip.Stats.Window);
        HOST_CHECK(IntFlipNominate(&Nomination, Serial) == STATUS_INVALID_PARAMETER);
    }
}

static VOID
TestRundown(VOID)
{
    for (ULONG i = 0; i < 3; ++i)
    {
        ULONGLONG Grants = g_Flip.Stats.Grants;
        ULONGLONG Revokes = g_Flip.Stats.EventRevocations;

        Prepare();
        g_DwmFrameIssued = ++Serial;
        IntFlipSnapshot(&Frame, Serial);
        DwmObserveFlip(&Frame, g_DwmFrameWindows, FALSE, FALSE);
        HOST_CHECK(g_Flip.Phase == FlipCandidate);
        if (i != 1)
        {
            HOST_CHECK(IntCompositionDwmPresented(DWM_PRESENTED_FRAME) == STATUS_SUCCESS);
            HOST_CHECK(g_Flip.Stats.Window == 23);
        }
        if (!i)
        {
            HOST_CHECK(IntCompositionDwmPresented(DWM_PRESENTED_OCCLUDED) == STATUS_SUCCESS);
            HOST_CHECK(g_DwmOutputOccluded && g_Flip.Phase == FlipLeaving);
        }
        else
        {
            IntCompositionDwmTeardown();
            HOST_CHECK(!g_DwmAttached && !g_DwmProcess && Releases == i);
            HOST_CHECK(IntCompositionDwmPresented(DWM_PRESENTED_FRAME) == STATUS_ACCESS_DENIED);
            HOST_CHECK(IntFlipNominate(&Nomination, Serial) == STATUS_ACCESS_DENIED);
        }
        HOST_CHECK(!g_Flip.Stats.Window && !g_Flip.Snapshot && !g_Flip.Nominated);
        HOST_CHECK(g_Flip.Stats.Grants == Grants + (i != 1));
        HOST_CHECK(g_Flip.Stats.EventRevocations == Revokes + (i != 1));
    }
}

static VOID
TestDisplayChange(VOID)
{
    ULONGLONG Before = g_Flip.Stats.EventRevocations;

    Prepare();
    gbCompositionEnabled = TRUE;
    g_Redirects[0].Redirect.DxReadyEvent = g_DxPublications[0].ReadyEvent = &ReadyEvent;
    IntFlipSnapshot(&Frame, ++Serial);
    DwmObserveFlip(&Frame, g_DwmFrameWindows, FALSE, FALSE);
    IntFlipPresented(Serial);
    HOST_CHECK(g_Flip.Phase == FlipIndependent);
    IntCompositionOnDisplayChangeBegin();
    HOST_CHECK(Resets == 1 && g_Flip.Stats.EventRevocations == Before + 1);
    HOST_CHECK(!g_Redirects[0].Redirect.DxWindow && g_DxPublications[0].Retired);
    HOST_CHECK(g_CompositionDamaged && g_CompositionFullDamage);
    HOST_CHECK(IntFlipNominate(&Nomination, Serial) == STATUS_INVALID_PARAMETER);
}

int main(void)
{
    DWM_WIN *Top = &g_DwmFrameWindows[0];
    const ULONG Excluded[] = {DWM_WINDOW_DX_CLIPPED, DWM_WINDOW_DX_UNSCALED, DWM_WINDOW_SHAPED,
                              DWM_WINDOW_DX_PREMULTIPLIED_ALPHA, DWM_WINDOW_NC_SHADOW};

    Prepare();
    for (ULONG i = 0; i < ARRAYSIZE(Excluded); ++i)
    {
        Top->LayerFlags |= Excluded[i];
        DwmObserveFlip(&Frame, Top, FALSE, FALSE);
        HOST_CHECK(!Requests);
        Top->LayerFlags &= ~Excluded[i];
    }
    DwmObserveFlip(&Frame, Top, TRUE, FALSE);
    Frame.Count = 2;
    DwmObserveFlip(&Frame, Top, FALSE, FALSE);
    Frame.Count = 1;
    --Top->DxSourceWidth;
    DwmObserveFlip(&Frame, Top, FALSE, FALSE);
    ++Top->DxSourceWidth;
    HOST_CHECK(!Requests);
    ULONG Before = Refusals;
    DwmObserveFlip(&Frame, Top, FALSE, TRUE);
    DwmObserveFlip(&Frame, Top, FALSE, TRUE);
    HOST_CHECK(!Requests && Refusals == Before + 1);
    Top->x = -2;
    Top->y = 3;
    DwmObserveFlip(&Frame, Top, FALSE, FALSE);
    HOST_CHECK(RefusedReason && !strcmp(RefusedReason, "window bounds"));
    HOST_CHECK(RefusedFormat == Top->DxFormat && RefusedWidth == 640 && RefusedHeight == 480);
    HOST_CHECK(RefusedBounds.left == -2 && RefusedBounds.top == 3 && RefusedBounds.right == 638 && RefusedBounds.bottom == 483);
    Top->x = Top->y = 0;
    Before = Refusals;
    Top->DxFormat = DWM_DX_FORMAT_R16G16B16A16_FLOAT;
    DwmObserveFlip(&Frame, Top, FALSE, FALSE);
    DwmObserveFlip(&Frame, Top, FALSE, FALSE);
    HOST_CHECK(!Requests && Refusals == Before + 1);
    Top->DxFormat = DWM_DX_FORMAT_R10G10B10A2_UNORM;
    Top->DxColorSpace = D3DDDI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
    DwmObserveFlip(&Frame, Top, FALSE, FALSE);
    DwmObserveFlip(&Frame, Top, FALSE, FALSE);
    HOST_CHECK(!Requests && Refusals == Before + 2);
    Top->DxColorSpace = D3DDDI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;
    IntFlipSnapshot(&Frame, ++Serial);
    DwmObserveFlip(&Frame, Top, FALSE, FALSE);
    HOST_CHECK(Requests == 1 && g_Flip.Nominated && Refusals == Before + 2);
    Top->DxFormat = DWM_DX_FORMAT_R8G8B8A8_UNORM;
    IntFlipSnapshot(&Frame, ++Serial);
    DwmObserveFlip(&Frame, Top, FALSE, FALSE);
    HOST_CHECK(Requests == 2 && g_Flip.Nominated && Refusals == Before + 2);
    Top->DxColorSpace = D3DDDI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
    DwmObserveFlip(&Frame, Top, FALSE, FALSE);
    HOST_CHECK(Requests == 2 && Refusals == Before + 3);
    Top->DxColorSpace = 0;
    TestInterleavings();
    Prepare();
    IntFlipSnapshot(&Frame, ++Serial);
    Caller = (PEPROCESS)&Client;
    HOST_CHECK(IntFlipNominate(&Nomination, Serial) == STATUS_ACCESS_DENIED);
    Caller = g_DwmProcess;
    HOST_CHECK(IntFlipNominate(&Nomination, Serial - 1) == STATUS_INVALID_PARAMETER);
    for (ULONG i = 0; i < 2; ++i)
    {
        IntFlipSnapshot(&Frame, ++Serial);
        DwmObserveFlip(&Frame, Top, FALSE, FALSE);
        IntFlipPresented(Serial);
        HOST_CHECK(g_Flip.Phase == FlipIndependent && g_Flip.Stats.Window == 23);
        HOST_CHECK(g_Flip.Stats.Grants == 1 && g_Flip.Stats.Revocations == 0);
    }
    Other.spwndPrev = &Window;
    IntFlipWindowChanged(&Other);
    HOST_CHECK(g_Flip.Phase == FlipIndependent && !g_Flip.Stats.EventRevocations);
    IntFlipCapture();
    HOST_CHECK(g_Flip.Stats.EventRevocations == 1);
    IntFlipRevoke();
    HOST_CHECK(g_Flip.Phase == FlipLeaving && !g_Flip.Stats.Window && g_Flip.Stats.Revocations == 1);
    IntFlipPresented(Serial);
    HOST_CHECK(g_Flip.Phase == FlipComposed && g_Flip.Stats.RevokedAt < g_Flip.Stats.Presented);
    TestRundown();
    TestDisplayChange();
    return HOST_CHECK_DONE();
}
