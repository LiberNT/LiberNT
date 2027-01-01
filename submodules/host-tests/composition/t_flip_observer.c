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
static ULONGLONG InterruptTime = 1;
#define KeQueryInterruptTime() InterruptTime
#undef PsGetCurrentProcess
#define PsGetCurrentProcess() Caller
#include "subsystems/win/win32k/gdi/ntgdi/rect.c"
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
static SERVERINFO Server;
PSERVERINFO gpsi = &Server;
static CURICON_OBJECT Arrow;
static SYSTEM_CURSORINFO Cursor = {.CurrentCursorObject = &Arrow};
PSYSTEM_CURSORINFO IntGetSysCursorInfo(VOID) { return &Cursor; }
HDC ScreenDeviceContext;
PMDEVOBJ gpmdev;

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
BOOL FASTCALL UserIsEntered(VOID) { return TRUE; }
PWND FASTCALL co_GetDesktopWindow(PWND pWnd) { return &Desktop; }
BOOL UserDpiIsVirtualWindow(PWND Wnd) { return FALSE; }
VOID FASTCALL UserEnterExclusive(VOID) { }
VOID FASTCALL UserLeave(VOID) { }
PVOID NTAPI PsGetCurrentProcessWin32Process(VOID) { return NULL; }
PVOID NTAPI PsGetCurrentThreadWin32Thread(VOID) { return NULL; }
HANDLE NTAPI PsGetProcessId(PEPROCESS Process) { return NULL; }
PWND FASTCALL UserGetWindowObject(HWND hWnd) { return NULL; }

NTSTATUS WddmBridgeSetCompositorSourceOwner(const LUID *Luid, ULONG Source, HANDLE ProcessId, ULONG_PTR Wnd,
                                            ULONGLONG Generation, ULONG Width, ULONG Height, BOOLEAN Own)
{
    HOST_CHECK(!g_Flip.Stats.Scanout && !Own);
    return STATUS_SUCCESS;
}

static SURFACE Picture;
static UCHAR PicturePixels[10 * 10 * sizeof(ULONG)];
POBJECT_TYPE MmSectionObjectType;

PGDIOBJ NTAPI GDIOBJ_ShareLockObj(HGDIOBJ hobj, DWORD ObjectType) { return hobj; }
BOOL NTAPI GreSetBitmapOwner(HBITMAP hbmp, ULONG ulOwner) { return TRUE; }
NTSTATUS NTAPI ZwClose(HANDLE Handle) { return STATUS_SUCCESS; }

HBITMAP NTAPI GreCreateBitmapEx(ULONG nWidth, ULONG nHeight, ULONG cjWidthBytes, ULONG iFormat, USHORT fjBitmap,
                                ULONG cjSizeImage, PVOID pvBits, FLONG flags)
{
    HOST_CHECK(cjSizeImage <= sizeof(PicturePixels));
    return (HBITMAP)&Picture;
}

NTSTATUS NTAPI ZwCreateSection(PHANDLE SectionHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes,
                               PLARGE_INTEGER MaximumSize, ULONG Protection, ULONG Attributes, HANDLE FileHandle)
{
    *SectionHandle = &Picture;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK DesiredAccess, POBJECT_TYPE ObjectType,
                                         KPROCESSOR_MODE AccessMode, PVOID *Object, POBJECT_HANDLE_INFORMATION HandleInformation)
{
    *Object = Handle;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI MmMapViewInSystemSpace(PVOID SectionObject, PVOID *MappedBase, PSIZE_T ViewSize)
{
    HOST_CHECK(*ViewSize <= sizeof(PicturePixels));
    *MappedBase = PicturePixels;
    return STATUS_SUCCESS;
}

static ULONG Calls[RXGK_FLIP_SUBMIT + 1];
static RXGK_FLIP_REQUEST Asked;
static NTSTATUS Answers[RXGK_FLIP_SUBMIT + 1];

NTSTATUS WddmBridgeSendIoctl(ULONG Code, PVOID Input, ULONG Size, PVOID Output, ULONG Capacity)
{
    HOST_CHECK(Code == IOCTL_RXGK_FLIPGRANT && Size == sizeof(Asked));
    Asked = *(RXGK_FLIP_REQUEST *)Input;
    HOST_CHECK(Asked.Action <= RXGK_FLIP_SUBMIT);
    ++Calls[Asked.Action];
    return Answers[Asked.Action];
}
PWND FASTCALL UserGetInputDesktopWindow(VOID) { return &Desktop; }
static PWND Cloaked, Target;
BOOL FASTCALL IntIsWindowCloaked(PWND Wnd) { return Wnd == Cloaked; }
ULONG IntDCompositionQueryWindowTargets(PWND Wnd) { return Wnd == Target; }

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

static VOID
Choose(VOID)
{
    PWND Windows[] = {&Other, &Window};

    IntFlipChoose(&Frame, Windows, ARRAYSIZE(Windows));
}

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
    g_RedirectHighWater = 2;
    g_RedirectWnds[0] = &Window;
    g_RedirectWnds[1] = &Other;
    Redirect->cx = Window.rcWindow.right = 640;
    Redirect->cy = Window.rcWindow.bottom = 480;
    Window.rcWindow.left = 0;
    g_Redirects[1].Redirect.cx = g_Redirects[1].Redirect.cy = 0;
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
    Other.rcWindow.right = Other.rcWindow.bottom = 10;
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
    Top->x = 0;
    Top->DxGlobalShare = 5;
    Top->DxFormat = DWM_DX_FORMAT_B8G8R8A8_UNORM;
    Top->LayerFlags = DWM_WINDOW_ACTIVE | DWM_WINDOW_DX_RETAINED;
    Top->Alpha = 255;
    Frame.Count = Frame.Displays = 1;
    Frame.ScreenW = Top->cx = Top->ClientWidth = Top->DxWidth = Top->DxDrawWidth = Top->DxSourceWidth = 640;
    Frame.ScreenH = Top->cy = Top->ClientHeight = Top->DxHeight = Top->DxDrawHeight = Top->DxSourceHeight = 480;
    g_DwmGpuOutputs[0].Window = &Desktop;
    g_DwmGpuOutputs[0].Width = 640;
    g_DwmGpuOutputs[0].Height = 480;
    g_DwmGpuOutputs[0].Owner.Generation = 1;
    Choose();
    HOST_CHECK(Frame.FlipWindow == 1 && Frame.FlipR == 640 && Frame.FlipB == 480);
    g_Redirects[1].Redirect.cx = g_Redirects[1].Redirect.cy = 10;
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
            case 3: --g_Redirects[0].Redirect.DxPublishedUpdateId; break;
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
    ULONG Changes = Resets;

    Prepare();
    gbCompositionEnabled = TRUE;
    g_Redirects[0].Redirect.DxReadyEvent = g_DxPublications[0].ReadyEvent = &ReadyEvent;
    IntFlipSnapshot(&Frame, ++Serial);
    DwmObserveFlip(&Frame, g_DwmFrameWindows, FALSE, FALSE);
    IntFlipPresented(Serial);
    HOST_CHECK(g_Flip.Phase == FlipIndependent);
    IntCompositionOnDisplayChangeBegin();
    HOST_CHECK(Resets == Changes + 1 && g_Flip.Stats.EventRevocations == Before + 1);
    HOST_CHECK(g_Flip.Phase == FlipLeaving);
    HOST_CHECK(g_Redirects[0].Redirect.DxWindow && !g_DxPublications[0].Retired);
    HOST_CHECK(g_CompositionDamaged && g_CompositionFullDamage);
    HOST_CHECK(IntFlipNominate(&Nomination, Serial) == STATUS_INVALID_PARAMETER);
    g_DisplayChange = CompositionDisplayStable;
}

static KEVENT Wake;
static DWM_FRAME_HEADER Next;

static VOID
Place(ULONG Output, ULONG Source, LONG X)
{
    g_DwmGpuOutputs[Output].Window = &Desktop;
    g_DwmGpuOutputs[Output].X = X;
    g_DwmGpuOutputs[Output].Width = 640;
    g_DwmGpuOutputs[Output].Height = 480;
    g_DwmGpuOutputs[Output].Owner.Generation = 100 + Output;
    g_DwmGpuOutputs[Output].Owner.VidPnSourceId = Source;
}

/* A rotated monitor takes no direct picture, and covers the turned size of its mode */
static VOID
TestTurnedMonitor(VOID)
{
    for (ULONG Turn = DMDO_DEFAULT; Turn <= DMDO_270; ++Turn)
    {
        const LONG Width = Turn % 2 ? 480 : 640, Height = Turn % 2 ? 640 : 480;

        for (ULONG Output = 0; Output < 2; ++Output)
        {
            RtlZeroMemory(g_DwmGpuOutputs, sizeof(g_DwmGpuOutputs));
            Prepare();
            Place(0, 1, 0);
            Place(1, 0, Width);
            g_DwmGpuOutputs[0].Orientation = Turn;
            Other.style = 0;
            Window.rcWindow.left = Output ? Width : 0;
            Window.rcWindow.right = Window.rcWindow.left + (Output ? 640 : Width);
            Window.rcWindow.bottom = Output ? 480 : Height;
            Frame.Count = Frame.Displays = 2;
            Choose();
            HOST_CHECK_MSG((Frame.FlipWindow == 1) == (Output == 1 || Turn == DMDO_DEFAULT), "turn %u, monitor %u: window %u is nominated", Turn, Output,
                           Frame.FlipWindow);
            HOST_CHECK(!Frame.FlipWindow || (Frame.FlipL == Window.rcWindow.left && Frame.FlipR == Window.rcWindow.right));
        }
    }
    RtlZeroMemory(g_DwmGpuOutputs, sizeof(g_DwmGpuOutputs));
}

static ULONG Newer, Age;

/* The game delivers a picture dwm has not read yet, in its next buffer */
static VOID
Publish(ULONGLONG Update)
{
    g_Redirects[0].Redirect.DxPublishedUpdateId = g_DxPublications[0].UpdateId = Update;
    ++g_Redirects[0].Redirect.DxGeneration;
    ++g_DxPublications[0].Generation;
    g_DxPublications[0].Delivered = g_DxPublications[0].Idle = FALSE;
    g_DxPublications[0].Published = InterruptTime;
    g_CompositionDamaged = TRUE;
}

/* The game covers one of two monitors; a small window lies above it on the other one */
static VOID
Compose(ULONG Output)
{
    DWM_WIN *Game = &g_DwmFrameWindows[0], *Small = &g_DwmFrameWindows[1];
    DWM_DX_PUBLICATION *Publication = &g_DxPublications[0];

    Place(0, 1, 0);
    Place(1, 0, 640);
    Prepare();
    g_DwmGpuOutputs[0].Owner.VidPnSourceId = 1;
    g_DwmGpuOutputs[0].Owner.Generation = 100;
    g_DwmWakeEvent = &Wake;
    Publication->Primaries.Count = 2;
    Publication->Primaries.Device = 1;
    Publication->Primaries.Shares[0] = 5;
    Publication->Primaries.Shares[1] = 6;
    Publication->Primaries.Allocations[0] = 7;
    Publication->Primaries.Allocations[1] = 8;
    Publication->Idle = TRUE;
    Game->x = Window.rcWindow.left = Output * 640;
    Window.rcWindow.right = Window.rcWindow.left + 640;
    Window.rcWindow.bottom = 480;
    Small->cx = Small->cy = 10;
    Other.rcWindow.bottom = 10;
    Small->x = Other.rcWindow.left = !Output * 640 + 20;
    Other.rcWindow.right = Other.rcWindow.left + 10;
    Frame.Count = Frame.Displays = 2;
    Choose();
    HOST_CHECK(Frame.FlipWindow == 1 && Frame.FlipL == (LONG)Output * 640 && Frame.FlipR == (LONG)Output * 640 + 640);
    IntFlipSnapshot(&Frame, ++Serial);
    if (Newer == 1)
        Publish(88);
    DwmObserveFlip(&Frame, g_DwmFrameWindows, FALSE, FALSE);
    if (Newer == 2)
        Publish(88);
    InterruptTime += Age * 10000;
    IntFlipPresented(Serial);
}

static BOOLEAN
Changed(PWND First, PWND Second)
{
    PWND Windows[] = {First, Second};

    RtlZeroMemory(&Next, sizeof(Next));
    g_CompositionDamaged = TRUE;
    IntFlipRecheck();
    return IntFlipStays(&Next, Windows, 2);
}

/* The end of a direct display redraws the monitor it was on and no other */
static BOOLEAN
RedrawsOnly(ULONG Output)
{
    return g_CompositionDamaged && !g_CompositionFullDamage && g_CompositionPositionDamageValid &&
           g_CompositionPositionDamage.left == (LONG)Output * 640 && g_CompositionPositionDamage.top == 0 &&
           g_CompositionPositionDamage.right == (LONG)Output * 640 + 640 && g_CompositionPositionDamage.bottom == 480;
}

/* A game faster than dwm always has a newer picture waiting, which must not keep it composed for ever */
static VOID
TestFastGame(VOID)
{
    for (Newer = 1; Newer <= 2; ++Newer)
    {
        for (ULONG Stops = 0; Stops < 2; ++Stops)
        {
            DWM_DX_SURFACE_EXCHANGE Request = {0};
            RXGK_PRIMARY_FRAME Primary = {0};
            NTSTATUS Result = STATUS_PENDING;
            ULONGLONG Events;

            RtlZeroMemory(&g_Flip, sizeof(g_Flip));
            g_CompositionFullDamage = FALSE;
            g_CompositionPositionDamageValid = FALSE;
            InterruptTime = 1000 * 10000;
            Compose(0);
            Events = g_Flip.Stats.EventRevocations;
            HOST_CHECK(g_Flip.Stats.Scanout && Asked.Update == 87);
            HOST_CHECK(Changed(&Other, &Window) && Next.FlipDirect);
            HOST_CHECK(IntFlipRetry() == 100);
            InterruptTime += 60 * 10000;
            IntFlipRecheck();
            HOST_CHECK(g_Flip.Stats.Scanout && IntFlipRetry() == 40);
            if (Stops)
            {
                /* The game stopped: dwm shows the picture that waited. */
                InterruptTime += 40 * 10000;
                IntFlipRecheck();
                HOST_CHECK(!g_Flip.Stats.Scanout && g_Flip.Stats.EventRevocations == Events + 1);
                HOST_CHECK(Asked.Action == RXGK_FLIP_WITHDRAW && RedrawsOnly(0) && !IntFlipRetry());
                continue;
            }
            /* The time runs out after the recheck of a frame: that frame still asks dwm to come back. */
            InterruptTime += 39 * 10000;
            IntFlipRecheck();
            InterruptTime += 10 * 10000;
            HOST_CHECK(g_Flip.Stats.Scanout && IntFlipRetry() == 1);
            Publish(89);
            Request.Window = 23;
            Request.Generation = g_Redirects[0].Redirect.DxGeneration;
            Request.UpdateId = 89;
            HOST_CHECK(IntFlipPublish(&g_Redirects[0], &g_DxPublications[0], &Request, &Primary, &Result));
            HOST_CHECK(g_Flip.Stats.Scanout && Result == DWM_PRIMARY_LATCHED && g_Flip.Stats.Latches == 1);
            InterruptTime += 1000 * 10000;
            IntFlipRecheck();
            HOST_CHECK(g_Flip.Stats.Scanout && !IntFlipRetry() && g_Flip.Stats.EventRevocations == Events);
        }
    }
    Newer = 0;
}

/* A picture that waits is on the screen 100 ms after its delivery at the latest, or dwm composes it first */
static VOID
TestStoppedGame(VOID)
{
    static const ULONG Ages[] = {0, 1, 60, 99, 100, 101, 1000};

    for (Newer = 1; Newer <= 2; ++Newer)
    {
        for (ULONG Index = 0; Index < RTL_NUMBER_OF(Ages); ++Index)
        {
            BOOLEAN Stopped = Ages[Index] >= 100;
            ULONG Before = Calls[RXGK_FLIP_GRANT];

            RtlZeroMemory(&g_Flip, sizeof(g_Flip));
            g_CompositionFullDamage = FALSE;
            g_CompositionPositionDamageValid = FALSE;
            InterruptTime = 1000 * 10000;
            Age = Ages[Index];
            Compose(0);
            HOST_CHECK_MSG(g_Flip.Stats.Scanout == !Stopped, "a picture that waited %u ms: direct %d", Age, g_Flip.Stats.Scanout);
            HOST_CHECK(Calls[RXGK_FLIP_GRANT] == Before + !Stopped);
            HOST_CHECK(g_CompositionDamaged);
            if (g_Flip.Stats.Scanout == Stopped)
                continue;
            if (!Stopped)
            {
                HOST_CHECK_MSG(IntFlipRetry() == 100 - Age, "a picture that waited %u ms: asked again after %u", Age, IntFlipRetry());
                InterruptTime += (99 - Age) * 10000;
                IntFlipRecheck();
                HOST_CHECK(g_Flip.Stats.Scanout && IntFlipRetry() == 1);
                InterruptTime += 10000;
                IntFlipRecheck();
                HOST_CHECK_MSG(!g_Flip.Stats.Scanout && RedrawsOnly(0), "a picture that waited %u ms still waits after 100", Age);
                continue;
            }
            HOST_CHECK(!IntFlipRetry());
            g_DwmFrameWindows[0].DxUpdateId = 88;
            g_DwmFrameWindows[0].DxGeneration = g_Redirects[0].Redirect.DxGeneration;
            g_DxPublications[0].Delivered = TRUE;
            IntFlipSnapshot(&Frame, ++Serial);
            DwmObserveFlip(&Frame, g_DwmFrameWindows, FALSE, FALSE);
            g_DxPublications[0].Idle = TRUE;
            IntFlipPresented(Serial);
            HOST_CHECK(g_Flip.Stats.Scanout && Asked.Update == 88 && !IntFlipRetry());
        }
    }
    Newer = Age = 0;
}

/* dwm draws the pointer: moving it over the other monitor says nothing about the game, moving it over the game does */
static VOID
TestPointer(VOID)
{
    for (ULONG Over = 0; Over < 2; ++Over)
    {
        for (ULONG Nominated = 0; Nominated < 2; ++Nominated)
        {
            RtlZeroMemory(&g_Flip, sizeof(g_Flip));
            Compose(0);
            IntFlipRevoke();
            Choose();
            g_DwmPointerComposed = TRUE;
            Server.ptCursor.x = Over ? 300 : 1200;
            Server.ptCursor.y = 300;
            IntFlipSnapshot(&Frame, ++Serial);
            if (!Nominated)
                IntCompositionPointerChanged();
            DwmObserveFlip(&Frame, g_DwmFrameWindows, NULL, FALSE);
            if (Nominated)
                IntCompositionPointerChanged();
            IntFlipPresented(Serial);
            HOST_CHECK_MSG(g_Flip.Stats.Scanout == !Over, "pointer %s the game, %s: direct %d", Over ? "over" : "beside",
                           Nominated ? "after the nomination" : "before it", g_Flip.Stats.Scanout);
            g_DwmPointerComposed = FALSE;
        }
    }
}

static VOID
TestTwoMonitors(VOID)
{
    for (ULONG Output = 0; Output < 2; ++Output)
    {
        DWM_DX_SURFACE_EXCHANGE Publish = {0};
        RXGK_PRIMARY_FRAME Primary = {0};
        NTSTATUS Result = STATUS_PENDING;
        ULONGLONG Events;
        ULONG Before;

        RtlZeroMemory(&g_Flip, sizeof(g_Flip));
        Before = Calls[RXGK_FLIP_GRANT];
        Compose(Output);
        HOST_CHECK(g_Flip.Stats.Scanout && Calls[RXGK_FLIP_GRANT] == Before + 1);
        HOST_CHECK(Asked.Source == !Output && Asked.Generation == 100 + Output);
        Events = g_Flip.Stats.EventRevocations;
        g_CompositionDamaged = g_CompositionFullDamage = FALSE;
        g_CompositionPositionDamageValid = FALSE;
        IntFlipRecheck();
        HOST_CHECK(g_Flip.Stats.Scanout);

        /* dwm asks without damage, for a tree of its own: it gets a frame of the other monitor. */
        RtlZeroMemory(&Next, sizeof(Next));
        HOST_CHECK(IntFlipStays(&Next, (PWND[]){&Other, &Window}, 2) && Next.FlipDirect);

        /* A change on the other monitor is composed beside the window and ends nothing. */
        for (ULONG Round = 0; Round < 3; ++Round)
        {
            ULONGLONG Drawn = g_Flip.Stats.Presented;

            IntFlipWindowChanged(&Other);
            HOST_CHECK(Changed(&Other, &Window));
            HOST_CHECK(Next.FlipDirect && !Next.FlipWindow && Next.FlipL == (LONG)Output * 640 && Next.FlipB == 480);
            IntFlipSnapshot(&Next, ++Serial);
            DwmObserveFlip(&Next, g_DwmFrameWindows, FALSE, FALSE);
            IntFlipPresented(Serial);
            HOST_CHECK(g_Flip.Stats.Scanout && g_Flip.Stats.EventRevocations == Events);
            HOST_CHECK_MSG(g_Flip.Stats.Presented == Drawn, "a frame beside the game counts as one of the game's monitor");
        }

        /* The game's pictures go on, and those of a window on the other monitor are left to dwm. */
        Publish.SurfaceId = 1;
        Publish.Window = 24;
        HOST_CHECK(!IntFlipPublish(&g_Redirects[1], &g_DxPublications[1], &Publish, &Primary, &Result));
        HOST_CHECK(g_Flip.Stats.Scanout && Result == STATUS_PENDING);
        Publish.SurfaceId = 0;
        Publish.Window = 23;
        Publish.Generation = 42;
        Publish.UpdateId = g_Redirects[0].Redirect.DxPublishedUpdateId = 88;
        g_CompositionDamaged = TRUE;
        HOST_CHECK(IntFlipPublish(&g_Redirects[0], &g_DxPublications[0], &Publish, &Primary, &Result));
        HOST_CHECK(g_Flip.Stats.Scanout && Result == DWM_PRIMARY_LATCHED && g_Flip.Stats.Latches == 1);

        /* A window over the game ends it, moved there or found there. */
        Other.rcWindow.left -= 640 * (Output ? -1 : 1);
        Other.rcWindow.right -= 640 * (Output ? -1 : 1);
        if (Output)
            IntFlipWindowChanged(&Other);
        else
            HOST_CHECK(!Changed(&Other, &Window) && !Next.FlipDirect);
        HOST_CHECK(!g_Flip.Stats.Scanout && g_Flip.Stats.EventRevocations == Events + 1);
        HOST_CHECK(Asked.Action == RXGK_FLIP_WITHDRAW && RedrawsOnly(Output));

        /* A window over the game that dwm never draws neither prevents nor ends it. */
        for (ULONG Way = 0; Way < 2; ++Way)
        {
            Compose(Output);
            Events = g_Flip.Stats.EventRevocations;
            Other.rcWindow.left = Output * 640 + 20;
            Other.rcWindow.right = Other.rcWindow.left + 10;
            if (Way)
                Cloaked = &Other;
            else
                g_Redirects[1].Redirect.cx = 0;
            IntFlipWindowChanged(&Other);
            HOST_CHECK(Changed(&Other, &Window) && g_Flip.Stats.Scanout && g_Flip.Stats.EventRevocations == Events);
            RtlZeroMemory(&Next, sizeof(Next));
            Next.Count = 2;
            IntFlipChoose(&Next, (PWND[]){&Other, &Window}, 2);
            HOST_CHECK(Next.FlipWindow == 1);
            Cloaked = NULL;
            g_Redirects[1].Redirect.cx = 10;
            HOST_CHECK(!Changed(&Other, &Window) && !g_Flip.Stats.Scanout);
        }

        /* The user goes to a window on the other monitor and the game delivers nothing more. */
        Compose(Output);
        Queue.spwndActive = &Other;
        HOST_CHECK(!Changed(&Other, &Window) && !g_Flip.Stats.Scanout);

        /* The game gets a composition target. */
        Compose(Output);
        Target = &Window;
        HOST_CHECK(!Changed(&Other, &Window) && !g_Flip.Stats.Scanout);
        Target = NULL;

        /* The game closed. */
        Compose(Output);
        HOST_CHECK(g_Flip.Stats.Scanout);
        HOST_CHECK(!Changed(&Other, &Other) && !g_Flip.Stats.Scanout);

        /* A screenshot. */
        Compose(Output);
        ++g_ScreenReadRequest;
        IntFlipRecheck();
        HOST_CHECK(!g_Flip.Stats.Scanout);
        g_ScreenReadServed = g_ScreenReadRequest;

        /* The kernel gave the monitor back by itself. */
        Compose(Output);
        Answers[RXGK_FLIP_CHECK] = STATUS_GRAPHICS_PRESENT_OCCLUDED;
        IntFlipRecheck();
        HOST_CHECK(!g_Flip.Stats.Scanout);
        Answers[RXGK_FLIP_CHECK] = STATUS_SUCCESS;

        /* A monitor that appears over the game's, or goes, leaves nothing to grant. */
        IntFlipEvent();
        g_DwmGpuOutputs[!Output].X = Output * 640;
        Choose();
        HOST_CHECK(!Frame.FlipWindow);
        g_DwmGpuOutputs[!Output].X = !Output * 640;
        g_DwmGpuOutputs[Output].Window = NULL;
        Choose();
        HOST_CHECK(!Frame.FlipWindow);

        /* Buffers the display refuses once are not offered again. */
        Compose(Output);
        g_CompositionDamaged = FALSE;
        Answers[RXGK_FLIP_SUBMIT] = STATUS_NOT_SUPPORTED;
        Primary.Set = g_DxPublications[0].Primaries;
        Publish.UpdateId = ++g_Redirects[0].Redirect.DxPublishedUpdateId;
        HOST_CHECK(IntFlipPublish(&g_Redirects[0], &g_DxPublications[0], &Publish, &Primary, &Result));
        HOST_CHECK(!g_Flip.Stats.Scanout);
        Answers[RXGK_FLIP_SUBMIT] = STATUS_SUCCESS;
        Before = Calls[RXGK_FLIP_GRANT];
        Compose(Output);
        HOST_CHECK(!g_Flip.Stats.Scanout && Calls[RXGK_FLIP_GRANT] == Before);
        gbCompositionEnabled = TRUE;
        IntCompositionOnDisplayChangeBegin();
        HOST_CHECK(!g_Flip.Refused.Count);
        g_DisplayChange = CompositionDisplayStable;
        IntFlipRevoke();
        g_DxPublications[0].Primaries.Count = 0;
    }
}

/* A window that dropped its frame keeps the frame's material, which lies under none of its pixels */
static VOID
TestFrameMaterial(VOID)
{
    DWM_WIN *Top = &g_DwmFrameWindows[0];

    for (ULONG i = 0; i < 4; ++i)
    {
        ULONG Asked = Requests;

        Prepare();
        Top->BackdropType = DWM_BACKDROP_TRANSIENT;
        Top->BackdropRegion = i == 1 ? DWM_BACKDROP_REGION_WINDOW : DWM_BACKDROP_REGION_NONCLIENT;
        Top->BackdropNcExtend = i == 2;
        Top->ClientHeight -= i == 3;
        IntFlipSnapshot(&Frame, ++Serial);
        DwmObserveFlip(&Frame, Top, NULL, FALSE);
        HOST_CHECK_MSG(Requests == Asked + !i, "material %u: %u requests", i, Requests - Asked);
        IntFlipPresented(Serial);
        Top->ClientHeight += i == 3;
        Top->BackdropType = Top->BackdropRegion = Top->BackdropNcExtend = 0;
    }
    IntFlipRevoke();
}

/* A window gets its picture when it is shown: over the game it ends the direct display at once */
static VOID
TestNewWindow(VOID)
{
    for (ULONG Case = 0; Case < 4; ++Case)
    {
        BOOL Over = Case & 1, Shown = Case & 2;
        ULONGLONG Events;

        RtlZeroMemory(&g_Flip, sizeof(g_Flip));
        Compose(0);
        RtlZeroMemory(&g_Redirects[1], sizeof(g_Redirects[1]));
        g_RedirectWnds[1] = NULL;
        Other.head.pti = &Thread;
        Other.rcWindow.left = Over ? 20 : 660;
        Other.rcWindow.right = Other.rcWindow.left + 10;
        Events = g_Flip.Stats.EventRevocations;
        gbCompositionEnabled = TRUE;
        if (Shown)
            IntCompositionOnWindowResize(&Other);
        else
            IntCompositionOnWindowCreate(&Other);
        gbCompositionEnabled = FALSE;
        HOST_CHECK(g_Redirects[1].Wnd == &Other && g_Redirects[1].Redirect.cx == 10);
        HOST_CHECK_MSG(g_Flip.Stats.Scanout == !Over && g_Flip.Stats.EventRevocations == Events + Over,
                       "a new window %s the game, %s: direct %d", Over ? "over" : "beside",
                       Shown ? "shown" : "created", g_Flip.Stats.Scanout);
        RtlZeroMemory(&g_Redirects[1], sizeof(g_Redirects[1]));
        g_RedirectWnds[1] = &Other;
        Other.head.pti = NULL;
    }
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
        DwmObserveFlip(&Frame, Top, NULL, FALSE);
        HOST_CHECK(!Requests);
        Top->LayerFlags &= ~Excluded[i];
    }
    const RECT Over = {639, 479, 671, 511}, Beside = {640, 0, 672, 32}, Below = {0, 480, 32, 512};
    DwmObserveFlip(&Frame, Top, &Over, FALSE);
    HOST_CHECK(!Requests && RefusedReason && !strcmp(RefusedReason, "composed pointer"));
    Frame.Count = 2;
    Top[1].cx = Top[1].cy = 10;
    Choose();
    DwmObserveFlip(&Frame, Top, NULL, FALSE);
    Other.rcWindow.left = 640;
    Other.rcWindow.right = 650;
    Choose();
    HOST_CHECK(Frame.FlipWindow == 1);
    Top[1].cx = Top[1].cy = 0;
    Other.rcWindow.left = 0;
    Other.rcWindow.right = 10;
    Frame.Count = 1;
    --Top->DxSourceWidth;
    DwmObserveFlip(&Frame, Top, NULL, FALSE);
    ++Top->DxSourceWidth;
    HOST_CHECK(!Requests);
    ULONG Before = Refusals;
    DwmObserveFlip(&Frame, Top, NULL, TRUE);
    DwmObserveFlip(&Frame, Top, NULL, TRUE);
    HOST_CHECK(!Requests && Refusals == Before + 1);
    Top->x = -2;
    Top->y = 3;
    DwmObserveFlip(&Frame, Top, NULL, FALSE);
    HOST_CHECK(RefusedReason && !strcmp(RefusedReason, "window bounds"));
    HOST_CHECK(RefusedFormat == Top->DxFormat && RefusedWidth == 640 && RefusedHeight == 480);
    HOST_CHECK(RefusedBounds.left == -2 && RefusedBounds.top == 3 && RefusedBounds.right == 638 && RefusedBounds.bottom == 483);
    Top->x = Top->y = 0;
    Before = Refusals;
    Top->DxFormat = DWM_DX_FORMAT_R16G16B16A16_FLOAT;
    DwmObserveFlip(&Frame, Top, NULL, FALSE);
    DwmObserveFlip(&Frame, Top, NULL, FALSE);
    HOST_CHECK(!Requests && Refusals == Before + 1);
    Top->DxFormat = DWM_DX_FORMAT_R10G10B10A2_UNORM;
    Top->DxColorSpace = D3DDDI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
    DwmObserveFlip(&Frame, Top, NULL, FALSE);
    DwmObserveFlip(&Frame, Top, NULL, FALSE);
    HOST_CHECK(!Requests && Refusals == Before + 2);
    Top->DxColorSpace = D3DDDI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;
    IntFlipSnapshot(&Frame, ++Serial);
    DwmObserveFlip(&Frame, Top, NULL, FALSE);
    HOST_CHECK(Requests == 1 && g_Flip.Nominated && Refusals == Before + 2);
    Top->DxFormat = DWM_DX_FORMAT_R8G8B8A8_UNORM;
    IntFlipSnapshot(&Frame, ++Serial);
    DwmObserveFlip(&Frame, Top, NULL, FALSE);
    HOST_CHECK(Requests == 2 && g_Flip.Nominated && Refusals == Before + 2);
    Top->DxColorSpace = D3DDDI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
    DwmObserveFlip(&Frame, Top, NULL, FALSE);
    HOST_CHECK(Requests == 2 && Refusals == Before + 3);
    Top->DxColorSpace = 0;
    TestInterleavings();
    Prepare();
    for (ULONG i = 0; i < 2; ++i)
    {
        ULONG Asked = Requests;

        IntFlipSnapshot(&Frame, ++Serial);
        DwmObserveFlip(&Frame, Top, i ? &Below : &Beside, FALSE);
        HOST_CHECK(Requests == Asked + 1 && g_Flip.Nominated);
    }
    IntFlipSnapshot(&Frame, ++Serial);
    Caller = (PEPROCESS)&Client;
    HOST_CHECK(IntFlipNominate(&Nomination, Serial) == STATUS_ACCESS_DENIED);
    Caller = g_DwmProcess;
    HOST_CHECK(IntFlipNominate(&Nomination, Serial - 1) == STATUS_INVALID_PARAMETER);
    for (ULONG i = 0; i < 2; ++i)
    {
        IntFlipSnapshot(&Frame, ++Serial);
        DwmObserveFlip(&Frame, Top, NULL, FALSE);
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
    TestFrameMaterial();
    TestFastGame();
    TestStoppedGame();
    TestPointer();
    TestTwoMonitors();
    TestTurnedMonitor();
    TestNewWindow();
    RtlZeroMemory(&g_Flip, sizeof(g_Flip));
    RtlZeroMemory(g_DwmGpuOutputs, sizeof(g_DwmGpuOutputs));
    RtlZeroMemory(&Frame, sizeof(Frame));
    g_DwmWakeEvent = NULL;
    TestRundown();
    TestDisplayChange();
    return HOST_CHECK_DONE();
}
