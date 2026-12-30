/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Showing the compositor's output window leaves the boot screen up; a window shown for the user ends it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/user/ntuser/winpos.c"
#include <hostrt.h>

static WINSTATION_OBJECT InputStation, OtherStation;
static DESKTOP Default, ServiceDesktop;
static THREADINFO Thread;
static WND Desktop, GpuOutput;
static int Released;

PWINSTATION_OBJECT UserGetDisplayInputWindowStation(VOID)
{
    return &InputStation;
}

BOOL IntCompositionOwnsWindow(PWND Window)
{
    return Window == &GpuOutput;
}

VOID UserReleaseBootDisplay(VOID)
{
    Released++;
}

PVOID NTAPI PsGetCurrentProcessWin32Process(VOID)
{
    return NULL;
}

/* The rest of a window change this check is not about */
VOID IntLayeredChangeBegin(PWND pWnd) {}
VOID IntLayeredChangeEnd(PWND pWnd) {}
VOID IntLayeredStepAside(VOID) {}
VOID DceResetActiveDCEs(PWND Window) {}
VOID IntCompositionOnWindowResize(PWND Wnd) {}
PSURFACE IntCompositionGetRedirectSurface(PWND Wnd) { return NULL; }
VOID IntNotifyWinEvent(DWORD Event, PWND pWnd, LONG idObject, LONG idChild, DWORD flags) {}
VOID IntUpdatePaintCountVisibility(PWND Window, BOOL Visible) {}
BOOL IntIsTrayWindow(PWND Window) { return FALSE; }

static int Shown(PWND Window)
{
    WINPOS_ENTRY Entry;

    RtlZeroMemory(&Entry, sizeof(Entry));
    Window->head.pti = &Thread;
    Window->head.h = (HANDLE)Window;
    Entry.Window = Window;
    Entry.WinPos.hwnd = (HWND)Window;
    Entry.WinPos.flags = SWP_SHOWWINDOW | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW;
    Entry.Flags = Entry.WinPos.flags;
    Entry.NewWindowRect = Window->rcWindow;
    Entry.NewClientRect = Window->rcClient;
    Released = 0;
    co_WinPosBatchApply(&Entry, TRUE);
    return Released;
}

static VOID Init(PWND Window, DWORD Style, PWND Parent, PDESKTOP Desk)
{
    RtlZeroMemory(Window, sizeof(*Window));
    Window->style = Style;
    Window->spwndParent = Parent;
    Window->head.rpdesk = Desk;
}

int main(void)
{
    static WND App, Minimized, Child, OtherStationWindow;
    static USER_MESSAGE_QUEUE Queue;

    Thread.MessageQueue = &Queue;
    Default.rpwinstaParent = &InputStation;
    ServiceDesktop.rpwinstaParent = &OtherStation;
    Init(&Desktop, 0, NULL, &Default);
    Desktop.fnid = FNID_DESKTOP;
    Init(&GpuOutput, WS_POPUP, &Desktop, &Default);
    Init(&App, WS_OVERLAPPEDWINDOW, &Desktop, &Default);
    Init(&Minimized, WS_OVERLAPPEDWINDOW | WS_MINIMIZE, &Desktop, &Default);
    Init(&Child, WS_CHILD, &App, &Default);
    Init(&OtherStationWindow, WS_OVERLAPPEDWINDOW, &Desktop, &ServiceDesktop);
    HOST_CHECK_MSG(!Shown(&GpuOutput), "the compositor's output window took the boot screen down");
    HOST_CHECK_MSG(Shown(&App), "a top-level window shown for the user left the boot screen up");
    HOST_CHECK_MSG(!Shown(&Minimized), "a minimized window took the boot screen down");
    HOST_CHECK_MSG(!Shown(&Child), "a child window took the boot screen down");
    HOST_CHECK_MSG(!Shown(&OtherStationWindow), "a window of another window station took the boot screen down");
    return HOST_CHECK_DONE();
}
