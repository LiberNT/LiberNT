/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A compositor that draws only the reported parts of a client layer shows every published pixel
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include "subsystems/win/win32k/user/ntuser/composition.c"
#include "subsystems/win/win32k/gdi/ntgdi/rect.c"
#include <hostrt.h>
#include "drivers/directx/dxgkrnl/fliprequest.h"

#define SIDE 32
#define STEPS 200000

static WND Window, DesktopWindow;
static THREADINFO Thread;
static PROCESSINFO Process;
static KEVENT ReadyEvent, Buffers[3];
static ULONG Releases[3];
static USER_MESSAGE_QUEUE Foreground;
PUSER_MESSAGE_QUEUE gpqForeground = &Foreground;
static BOOL Entered = TRUE;
static ULONG Client[SIDE][SIDE], Screen[SIDE][SIDE], Color, Seed = 1;
static ULONGLONG LastId, ShownId;

PMDEVOBJ gpmdev;
HDC ScreenDeviceContext;
HDC hSystemBM;

static POBJECT_TYPE EventType;
POBJECT_TYPE *ExEventObjectType = &EventType;

PVOID NTAPI PsGetCurrentProcessWin32Process(VOID) { return &Process; }
PVOID NTAPI PsGetCurrentThreadWin32Thread(VOID) { return &Thread; }
BOOL FASTCALL UserIsEntered(VOID) { return Entered; }
BOOL FASTCALL UserIsEnteredExclusive(VOID) { return Entered; }
VOID FASTCALL UserEnterExclusive(VOID) { HOST_CHECK(!Entered); Entered = TRUE; }
VOID FASTCALL UserLeave(VOID) { HOST_CHECK(Entered); Entered = FALSE; }
BOOL UserDpiIsVirtualWindow(PWND Wnd) { return FALSE; }
PWND FASTCALL UserGetWindowObject(HWND hWnd) { return hWnd == (HWND)&Window ? &Window : NULL; }
PWND FASTCALL co_GetDesktopWindow(PWND pWnd) { return &DesktopWindow; }
NTSTATUS NTAPI WddmBridgeValidateSharedResourceOwner(const LUID *Luid, ULONG Share) { return STATUS_SUCCESS; }

NTSTATUS
WddmBridgeSendIoctl(ULONG Code, PVOID Input, ULONG Size, PVOID Output, ULONG Capacity)
{
    RXGK_FLIP_REQUEST *Request = Input;
    D3DKMT_PRESENT Present = {0};

    HOST_CHECK(Code == IOCTL_RXGK_FLIPGRANT && Size == sizeof(*Request));
    if (Request->Action == RXGK_FLIP_WITHDRAW)
    {
        HOST_CHECK(Entered);
        return STATUS_SUCCESS;
    }
    HOST_CHECK(!Entered && Request->Action == RXGK_FLIP_SUBMIT);
    HOST_CHECK(DxgkpBuildIndependentPresent(Request, &Present) == STATUS_SUCCESS);
    return STATUS_GRAPHICS_PRESENT_OCCLUDED;
}

LONG NTAPI KeSetEvent(PRKEVENT Event, KPRIORITY Increment, BOOLEAN Wait)
{
    for (ULONG i = 0; i < ARRAYSIZE(Buffers); ++i)
        if (Event == &Buffers[i])
            ++Releases[i];
    return 0;
}

VOID NTAPI KeClearEvent(PRKEVENT Event) { }

NTSTATUS NTAPI
ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK Access, POBJECT_TYPE Type, KPROCESSOR_MODE Mode, PVOID *Object,
                          POBJECT_HANDLE_INFORMATION Information)
{
    *Object = Handle;
    return STATUS_SUCCESS;
}

static ULONG
Random(ULONG Limit)
{
    Seed = Seed * 1664525u + 1013904223u;
    return (Seed >> 8) % Limit;
}

static NTSTATUS
Publish(const DWM_DX_DIRTY *Dirty, ULONGLONG Previous)
{
    DWM_DX_SURFACE_EXCHANGE Request;
    NTSTATUS Status;

    RtlZeroMemory(&Request, sizeof(Request));
    Request.StructSize = sizeof(Request);
    Request.Action = DWM_DX_SURFACE_PUBLISH;
    Request.Window = (ULONG_PTR)&Window;
    Request.GlobalShare = 5 + Random(3);
    Request.ReadyEvent = (ULONG_PTR)&ReadyEvent;
    Request.Flags = DWM_DX_PUBLISH_RETAINED;
    Request.Info.Magic = DWM_DX_SURFACE_INFO_MAGIC;
    Request.Info.Version = DWM_DX_SURFACE_INFO_VERSION_GPU;
    Request.Info.Width = Request.Info.Height = SIDE;
    Request.Info.Format = DWM_DX_FORMAT_B8G8R8A8_UNORM;
    Request.UpdateRect.right = Request.UpdateRect.bottom = SIDE;
    Request.UpdateId = Previous;
    Request.Dirty = *Dirty;
    Status = IntCompositionDwmDxSurface(&Request);
    if (NT_SUCCESS(Status))
        LastId = Request.UpdateId;
    return Status;
}

static VOID
Fill(const RECTL *Rect)
{
    ++Color;
    for (LONG Y = Rect->top; Y < Rect->bottom; ++Y)
        for (LONG X = Rect->left; X < Rect->right; ++X)
            Client[Y][X] = Color;
}

static VOID
Copy(const RECTL *Rect)
{
    HOST_CHECK(Rect->left >= 0 && Rect->top >= 0 && Rect->right <= SIDE && Rect->bottom <= SIDE);
    HOST_CHECK(Rect->left < Rect->right && Rect->top < Rect->bottom);
    for (LONG Y = Rect->top; Y < Rect->bottom; ++Y)
        for (LONG X = Rect->left; X < Rect->right; ++X)
            Screen[Y][X] = Client[Y][X];
}

static DWM_WIN
Frame(VOID)
{
    PWND_REDIRECT Redirect = &g_Redirects[0].Redirect;
    DWM_DX_PUBLICATION *Publication = IntCompositionCurrentDxPublication(&g_Redirects[0]);
    DWM_WIN Reported = {0};

    if (Publication != NULL)
        Publication->Delivered = TRUE;
    Reported.DxUpdateId = IntCompositionFrameHidden(Redirect) ? 0 : Redirect->DxPublishedUpdateId;
    Reported.DxGeneration = Redirect->DxGeneration;
    Reported.DxDrawWidth = Reported.DxDrawHeight = Reported.DxSourceWidth = Reported.DxSourceHeight = SIDE;
    IntCompositionExportDxDirty(Redirect, TRUE, &Reported);
    return Reported;
}

static VOID
Draw(const DWM_WIN *Reported)
{
    const RECTL Whole = {0, 0, SIDE, SIDE};

    if (Reported->DxPreviousUpdateId == 0 || Reported->DxPreviousUpdateId > ShownId)
    {
        Copy(&Whole);
    }
    else
    {
        for (ULONG Index = 0; Index < Reported->DxDirty.Count; ++Index)
            Copy(&Reported->DxDirty.Rects[Index]);
    }
    ShownId = Reported->DxUpdateId;
}

static NTSTATUS
Tell(ULONG Action, const DWM_WIN *Reported)
{
    DWM_DX_SURFACE_EXCHANGE Request;

    RtlZeroMemory(&Request, sizeof(Request));
    Request.StructSize = sizeof(Request);
    Request.Action = Action;
    Request.Generation = Reported->DxGeneration;
    Request.UpdateId = Reported->DxUpdateId;
    return IntCompositionDwmDxSurface(&Request);
}

static VOID
TestReplacement(VOID)
{
    DWM_PRIMARY_PUBLICATION Packet = {0};
    DWM_DX_SURFACE_EXCHANGE *Request = &Packet.Exchange;
    RXGK_PRIMARY_FRAME *Primary = &Packet.Frame;
    ULONG Expected[3] = {0};
    DWM_WIN Latest = {0};

    Request->StructSize = sizeof(*Request);
    Request->Window = (ULONG_PTR)&Window;
    Request->Flags = DWM_DX_PUBLISH_RETAINED | DWM_DX_PUBLISH_FLIP;
    Request->Info.Magic = DWM_DX_SURFACE_INFO_MAGIC;
    Request->Info.Version = DWM_DX_SURFACE_INFO_VERSION_GPU;
    Request->Info.Width = Request->Info.Height = SIDE;
    Request->Info.Format = DWM_DX_FORMAT_B8G8R8A8_UNORM;
    Request->UpdateRect.right = Request->UpdateRect.bottom = SIDE;
    Primary->Interval = 0;
    Primary->Set.Device = 7;
    Primary->Set.Count = ARRAYSIZE(Buffers);
    for (ULONG i = 0; i < ARRAYSIZE(Buffers); ++i)
    {
        Buffers[i].Header.Type = NotificationEvent;
        Primary->Set.Shares[i] = 5 + i;
        Primary->Set.Allocations[i] = 10 + i;
    }
    Foreground.spwndActive = &Window;
    g_Flip.Phase = FlipIndependent;
    g_Flip.Stats.Nominations = g_Flip.Stats.Grants = 1;
    g_Flip.Stats.Window = g_Flip.Window = g_Flip.Grant.Window = Request->Window;
    g_Flip.Stats.Scanout = TRUE;
    g_Flip.Grant.Frame.Set = Primary->Set;
    for (ULONG i = 0; i < 9; ++i)
    {
        ULONG Slot = i % ARRAYSIZE(Buffers);
        Request->Action = DWM_DX_SURFACE_PRIMARY;
        Request->GlobalShare = Primary->Set.Shares[Slot];
        Request->ReadyEvent = (ULONG_PTR)&Buffers[Slot];
        Primary->Slot = Slot;
        Primary->Released = 20 + Slot;
        HOST_CHECK(IntCompositionDwmDxSurface(&Packet) == STATUS_SUCCESS);
        if (i && i < 8)
            ++Expected[(i - 1) % ARRAYSIZE(Buffers)];
        HOST_CHECK(RtlEqualMemory(Expected, Releases, sizeof(Expected)));
        HOST_CHECK(!g_Flip.Stats.Scanout && !g_Flip.Stats.Latches && g_Flip.Stats.Fallbacks == 1);
        if (i == 7)
        {
            Latest = Frame();
            HOST_CHECK(Latest.DxUpdateId == Request->UpdateId && Latest.DxGeneration == Request->Generation);
            HOST_CHECK(Tell(DWM_DX_SURFACE_CONSUMED, &Latest) == STATUS_SUCCESS);
        }
    }
    Request->Action = DWM_DX_SURFACE_UNREGISTER;
    HOST_CHECK(IntCompositionDwmDxSurface(&Packet) == STATUS_SUCCESS);
    HOST_CHECK(Releases[0] == 3 && Releases[1] == 2 && Releases[2] == 3);
    HOST_CHECK(Tell(DWM_DX_SURFACE_RELEASE, &Latest) == STATUS_SUCCESS);
    HOST_CHECK(Tell(DWM_DX_SURFACE_RELEASE, &Latest) == STATUS_NOT_FOUND);
    HOST_CHECK(Releases[0] == 3 && Releases[1] == 3 && Releases[2] == 3);
}

static VOID
TestBadRects(VOID)
{
    static const RECTL Bad[] = {{-1, 0, 4, 4}, {0, -1, 4, 4}, {0, 0, SIDE + 1, 4}, {0, 0, 4, SIDE + 1}, {4, 4, 4, 8},
                                {4, 8, 8, 4}, {MINLONG, MINLONG, MAXLONG, MAXLONG}};
    DWM_DX_DIRTY Dirty = {1};

    for (ULONG Index = 0; Index < ARRAYSIZE(Bad); ++Index)
    {
        Dirty.Rects[0] = Bad[Index];
        HOST_CHECK_MSG(Publish(&Dirty, LastId) == STATUS_INVALID_PARAMETER, "bad rectangle %u is accepted", Index);
    }
    Dirty.Count = DWM_MAX_DX_DIRTY_RECTS + 1;
    HOST_CHECK(Publish(&Dirty, LastId) == STATUS_INVALID_PARAMETER);
    Dirty.Count = MAXULONG;
    HOST_CHECK(Publish(&Dirty, LastId) == STATUS_INVALID_PARAMETER);
}

static VOID
TestExactRects(VOID)
{
    const DWM_DX_DIRTY None = {0}, First = {1, {{1, 1, 3, 3}}}, Second = {1, {{20, 20, 24, 22}}};
    DWM_WIN Reported;

    HOST_CHECK(Publish(&None, 0) == STATUS_SUCCESS);
    Reported = Frame();
    HOST_CHECK(Reported.DxPreviousUpdateId == 0);
    HOST_CHECK(Tell(DWM_DX_SURFACE_CONSUMED, &Reported) == STATUS_SUCCESS);
    HOST_CHECK(Publish(&First, LastId) == STATUS_SUCCESS);
    HOST_CHECK(Publish(&Second, LastId) == STATUS_SUCCESS);
    Reported = Frame();
    HOST_CHECK(Reported.DxPreviousUpdateId != 0 && Reported.DxDirty.Count == 2);
    HOST_CHECK(RtlEqualMemory(&Reported.DxDirty.Rects[0], &First.Rects[0], sizeof(RECTL)));
    HOST_CHECK(RtlEqualMemory(&Reported.DxDirty.Rects[1], &Second.Rects[0], sizeof(RECTL)));
    HOST_CHECK(Publish(&First, LastId) == STATUS_SUCCESS);
    HOST_CHECK(Tell(DWM_DX_SURFACE_CONSUMED, &Reported) == STATUS_SUCCESS);
    Reported = Frame();
    HOST_CHECK(Reported.DxPreviousUpdateId != 0 && Reported.DxDirty.Count == 1);
    HOST_CHECK(RtlEqualMemory(&Reported.DxDirty.Rects[0], &First.Rects[0], sizeof(RECTL)));
    HOST_CHECK(Publish(&First, LastId - 1) == STATUS_SUCCESS);
    HOST_CHECK(Frame().DxPreviousUpdateId == 0);
}

static VOID
TestHiddenFrame(VOID)
{
    const DWM_DX_DIRTY None = {0}, Part = {1, {{1, 1, 3, 3}}};
    PWND_REDIRECT Redirect = &g_Redirects[0].Redirect;
    DWM_WIN Shown, Reported;

    HOST_CHECK(Publish(&None, 0) == STATUS_SUCCESS);
    Shown = Frame();
    HOST_CHECK(Tell(DWM_DX_SURFACE_CONSUMED, &Shown) == STATUS_SUCCESS);
    HOST_CHECK(Publish(&Part, LastId) == STATUS_SUCCESS);
    Shown = Frame();
    HOST_CHECK(Shown.DxPreviousUpdateId != 0);
    Redirect->DxMergedUpdateId = Redirect->DxHiddenUpdateId = Redirect->DxPublishedUpdateId;
    Reported = Frame();
    HOST_CHECK(Reported.DxUpdateId == 0 && Reported.DxPreviousUpdateId == 0);
    HOST_CHECK(Tell(DWM_DX_SURFACE_CONSUMED, &Shown) == STATUS_SUCCESS);
    HOST_CHECK(Publish(&Part, LastId) == STATUS_SUCCESS);
    Reported = Frame();
    HOST_CHECK(Reported.DxUpdateId == LastId);
    HOST_CHECK_MSG(Reported.DxPreviousUpdateId == 0, "only a part of a layer that was hidden is drawn");
    HOST_CHECK(Tell(DWM_DX_SURFACE_CONSUMED, &Reported) == STATUS_SUCCESS);
    HOST_CHECK(Publish(&Part, LastId) == STATUS_SUCCESS);
    HOST_CHECK(Frame().DxPreviousUpdateId != 0);
}

static VOID
TestEveryPixel(VOID)
{
    const RECTL Whole = {0, 0, SIDE, SIDE};
    const DWM_DX_DIRTY None = {0};
    DWM_WIN Held = {0}, Reported = {0};
    ULONG Partial = 0, Frames = 0;

    Fill(&Whole);
    HOST_CHECK(Publish(&None, 0) == STATUS_SUCCESS);
    ShownId = 0;
    for (ULONG Step = 0; Step < STEPS; ++Step)
    {
        const ULONG Choice = Random(16);

        if (Choice < 8)
        {
            DWM_DX_DIRTY Dirty = {0};

            for (ULONG Count = 1 + Random(12); Count != 0; --Count)
            {
                RECTL Rect = {Random(SIDE), Random(SIDE)};

                Rect.right = Rect.left + 1 + (LONG)Random(6);
                Rect.bottom = Rect.top + 1 + (LONG)Random(6);
                Rect.right = min(Rect.right, SIDE);
                Rect.bottom = min(Rect.bottom, SIDE);
                Fill(&Rect);
                DwmDxDirtyAdd(&Dirty, &Rect);
            }
            HOST_CHECK(Publish(&Dirty, LastId) == STATUS_SUCCESS);
        }
        else if (Choice == 8)
        {
            Fill(&Whole);
            HOST_CHECK(Publish(&None, Random(2) ? LastId : 0) == STATUS_SUCCESS);
        }
        else if (Choice == 9)
        {
            const DWM_DX_DIRTY Corner = {1, {{0, 0, 1, 1}}};

            Fill(&Whole);
            HOST_CHECK(Publish(&Corner, LastId - 1) == STATUS_SUCCESS);
        }
        else if (Choice < 14)
        {
            Reported = Frame();
            Partial += Reported.DxPreviousUpdateId != 0 && Reported.DxPreviousUpdateId <= ShownId;
            ++Frames;
            Draw(&Reported);
            HOST_CHECK_MSG(RtlEqualMemory(Client, Screen, sizeof(Client)), "step %u: the screen misses a change", Step);
            if (Held.DxUpdateId != 0 && Held.DxUpdateId != Reported.DxUpdateId)
                (VOID)Tell(DWM_DX_SURFACE_RELEASE, &Held);
            Held = Reported;
        }
        else if (Reported.DxUpdateId != 0)
        {
            (VOID)Tell(DWM_DX_SURFACE_CONSUMED, &Reported);
        }
    }
    HOST_CHECK_MSG(Partial > Frames / 4, "only %u of %u frames were partial", Partial, Frames);
}

int main(void)
{
    REDIRECT_ENTRY *Entry = &g_Redirects[0];

    ReadyEvent.Header.Type = NotificationEvent;
    Process.peProcess = PsGetCurrentProcess();
    Thread.ppi = &Process;
    Window.head.pti = &Thread;
    Window.spwndParent = &DesktopWindow;
    RECTL_vSetRect(&Window.rcWindow, 40, 40, 40 + SIDE, 40 + SIDE);
    Window.rcClient = Window.rcWindow;
    gbCompositionEnabled = TRUE;
    g_DwmAttached = TRUE;
    g_DwmProcess = PsGetCurrentProcess();
    Entry->Wnd = g_RedirectWnds[0] = &Window;
    g_RedirectHighWater = 1;

    TestReplacement();
    TestBadRects();
    TestExactRects();
    TestHiddenFrame();
    TestEveryPixel();
    return HOST_CHECK_DONE();
}
