/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A window frame that was never sent is handed out again instead of blocking the window
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <ntifs.h>
#include "subsystems/win/win32k/user/ntuser/composition.c"
#include <hostrt.h>

#define SHARE 77

static WND Window, DesktopWindow;
static THREADINFO Thread;
static PROCESSINFO Process;
static SURFACE Surface;
static UCHAR Owner;

PMDEVOBJ gpmdev;
HDC ScreenDeviceContext;
HDC hSystemBM;

PVOID NTAPI PsGetCurrentProcessWin32Process(VOID) { return NULL; }
BOOL FASTCALL UserIsEntered(VOID) { return TRUE; }
BOOL FASTCALL UserIsEnteredExclusive(VOID) { return TRUE; }
BOOL UserDpiIsVirtualWindow(PWND Wnd) { return FALSE; }
PWND FASTCALL UserGetWindowObject(HWND hWnd) { return hWnd == (HWND)&Window ? &Window : NULL; }
PWND FASTCALL co_GetDesktopWindow(PWND pWnd) { return &DesktopWindow; }

int main(void)
{
    REDIRECT_ENTRY *Entry = &g_Redirects[0];
    DXGKRNL_REDIRECTED_BLT_PRESENT Present = {0};
    ULONGLONG First = 0, Again = 0, Next = 0;
    NTSTATUS Status;

    Process.peProcess = (PEPROCESS)&Owner;
    Thread.ppi = &Process;
    Window.head.pti = &Thread;
    Window.spwndParent = &DesktopWindow;
    RECTL_vSetRect(&Window.rcWindow, 0, 0, 320, 240);
    Window.rcClient = Window.rcWindow;
    Entry->Wnd = g_RedirectWnds[0] = &Window;
    g_RedirectHighWater = 1;
    Entry->Redirect.psurf = &Surface;
    Entry->Redirect.hbmp = (HBITMAP)&Surface;
    Entry->Redirect.cx = 320;
    Entry->Redirect.cy = 240;
    Entry->Redirect.BackGlobalShare = SHARE;

    Status = IntCompositionIssueGdiUpdate(Entry, &Window, FALSE, &First);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && First != 0, "first frame: %x, id %llu", Status, First);

    Present.Size = sizeof(Present);
    Present.SurfaceHandle = (ULONG_PTR)&Surface;
    Present.WindowHandle = (ULONG_PTR)&Window;
    Present.OwnerProcess = &Owner;
    Present.GlobalShare = SHARE;
    Present.UpdateId = First;

    /* The present is refused: its rectangle is larger than the client area */
    RECTL_vSetRect((RECTL *)&Present.DestinationRect, 0, 0, 400, 240);
    Status = IntCompositionAdmitRedirectedBltPresent(&Present);
    HOST_CHECK_MSG(Status == STATUS_INVALID_PARAMETER, "a frame larger than the window: %x", Status);
    Status = IntCompositionIssueGdiUpdate(Entry, &Window, FALSE, &Again);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Again == First, "asking again after a refused frame: %x, id %llu after %llu", Status, Again, First);

    /* A frame on its way to the GPU still holds the surface */
    Present.DestinationRect.right = 320;
    Status = IntCompositionAdmitRedirectedBltPresent(&Present);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "the frame sent again: %x", Status);
    Status = IntCompositionIssueGdiUpdate(Entry, &Window, FALSE, &Next);
    HOST_CHECK_MSG(Status == STATUS_DEVICE_BUSY, "asking while the GPU draws: %x", Status);
    Status = IntCompositionCancelGdiUpdate(Entry, First);
    HOST_CHECK_MSG(Status == STATUS_DEVICE_BUSY, "cancel while the GPU draws: %x", Status);

    Status = IntCompositionCancelRedirectedBltPresent(&Present);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "the GPU drops the frame: %x", Status);
    Status = IntCompositionIssueGdiUpdate(Entry, &Window, FALSE, &Next);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Next > First, "a frame after a dropped one: %x, id %llu after %llu", Status, Next, First);

    Status = IntCompositionCancelGdiUpdate(Entry, Next);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "cancel: %x", Status);
    First = Next;
    Status = IntCompositionIssueGdiUpdate(Entry, &Window, FALSE, &Next);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Next == First, "a frame after a cancelled one: %x, id %llu after %llu", Status, Next, First);

    /* A present that brings its own target replaces a frame that was never sent */
    First = Next;
    Status = IntCompositionIssueGdiUpdate(Entry, &Window, TRUE, &Next);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Next > First, "a replacing frame: %x, id %llu after %llu", Status, Next, First);
    return HOST_CHECK_DONE();
}
