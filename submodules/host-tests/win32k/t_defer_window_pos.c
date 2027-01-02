/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     BeginDeferWindowPos, DeferWindowPos and EndDeferWindowPos services, and the monitor a window is placed on
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/winpos.c"
#include <hostrt.h>
#include "unscaled.h"
#include <stdlib.h>
#include <string.h>

#define MAX_OBJECTS 32
#define FAKE_LAST_ERROR_UNSET 0xDEADBEEF

static PW32K_USER_OBJECT Objects[MAX_OBJECTS];
static W32K_USER_TYPE ObjectTypes[MAX_OBJECTS];
static PW32K_USER_CLEANUP Cleanups[W32kUserTypeCount];
static ULONG ObjectCount;
static LONG LockDepth;
static ULONG LastError;
static ULONG Messages;
static ULONG PositionChanges;
static ULONG DceUpdates;
static ULONG Exposures;
static UCHAR ProcessA, ProcessB;
static PEPROCESS CurrentProcess = (PEPROCESS)&ProcessA;
static UCHAR ThreadA;
static W32K_THREAD W32Thread = { (PETHREAD)&ThreadA };
static W32K_WINDOW Desktop;
static W32K_WINDOW Windows[4];

VOID NTAPI W32kEnterUserExclusive(VOID) { LockDepth++; }
VOID NTAPI W32kLeaveUser(VOID)
{
    HOST_CHECK_MSG(LockDepth > 0, "the user lock is released while not held");
    LockDepth--;
}
BOOLEAN NTAPI W32kIsUserLockedExclusive(VOID) { return LockDepth > 0; }
VOID W32kCompositionPlacementChanged(PW32K_WINDOW Window, const RECT *OldWindow, const RECT *OldClient, BOOLEAN WasShown)
{
    (VOID)Window; (VOID)OldWindow; (VOID)OldClient; (VOID)WasShown;
}
VOID W32kCompositionWindowHiding(PW32K_WINDOW Window) { (VOID)Window; }
BOOLEAN W32kIsInCompositedWindow(PW32K_WINDOW Window) { (VOID)Window; return FALSE; }
VOID W32kReleaseBootDisplayToWindow(PW32K_WINDOW Window) { (VOID)Window; }
VOID W32kShowWindowCaret(PW32K_WINDOW Window) { (VOID)Window; }
VOID W32kImeFollowsPlacement(PW32K_WINDOW Window) { (VOID)Window; }
VOID W32kFollowRestoredDpi(PW32K_WINDOW Window) { (VOID)Window; }
BOOLEAN W32kHideWindowCaret(PW32K_WINDOW Window)
{
    (VOID)Window;
    return FALSE;
}
BOOLEAN W32kIsTaskWindow(PW32K_WINDOW Window)
{
    (VOID)Window;
    return FALSE;
}
VOID W32kEraseNow(PW32K_WINDOW Window, ULONG RdwFlags)
{
    (VOID)Window;
    (VOID)RdwFlags;
}
VOID W32kNotifyStillMouse(PW32K_DESKTOP Desktop) { (VOID)Desktop; }
ULONG W32kPlacementDpi(PW32K_WINDOW Window, const RECT *Rect)
{
    (VOID)Window;
    (VOID)Rect;
    return 0;
}
VOID NTAPI W32kSetLastError(ULONG Error) { LastError = Error; }
VOID W32kNotifyWinEvent(DWORD Event, PW32K_WINDOW Window, LONG Object, LONG Child)
{
    (VOID)Event;
    (VOID)Window;
    (VOID)Object;
    (VOID)Child;
}
PW32K_THREAD NTAPI W32kGetCurrentThread(VOID) { return &W32Thread; }
PEPROCESS NTAPI PsGetThreadProcess(PETHREAD Thread)
{
    HOST_CHECK(Thread == (PETHREAD)&ThreadA);
    return (PEPROCESS)&ProcessA;
}
PEPROCESS NTAPI IoGetCurrentProcess(VOID) { return CurrentProcess; }

VOID NTAPI W32kRegisterUserCleanup(W32K_USER_TYPE Type, PW32K_USER_CLEANUP Cleanup)
{
    HOST_CHECK(LockDepth > 0);
    Cleanups[Type] = Cleanup;
}

static HANDLE MakeHandle(ULONG Index)
{
    return (HANDLE)(ULONG_PTR)(0x10000 | (Index + 1) * 4);
}

static ULONG AddObject(PW32K_USER_OBJECT Object, W32K_USER_TYPE Type)
{
    ULONG Index = ObjectCount++;

    HOST_CHECK(Index < MAX_OBJECTS);
    Objects[Index] = Object;
    ObjectTypes[Index] = Type;
    Object->Handle = MakeHandle(Index);
    Object->References = 1;
    return Index;
}

PVOID NTAPI W32kCreateUserObject(W32K_USER_TYPE Type, SIZE_T Size, PVOID Owner, PHANDLE Handle)
{
    PW32K_USER_OBJECT Object = calloc(1, Size);

    HOST_CHECK(LockDepth > 0);
    HOST_CHECK(Type == W32kUserWindowPos);
    HOST_CHECK(Owner == &W32Thread);
    Object->Owner = Owner;
    AddObject(Object, Type);
    *Handle = Object->Handle;
    return Object;
}

PVOID NTAPI W32kValidateUserHandle(HANDLE Handle, W32K_USER_TYPE Type)
{
    ULONG Index;

    HOST_CHECK(LockDepth > 0);
    for (Index = 0; Index < ObjectCount; Index++)
    {
        if (Objects[Index] != NULL && Objects[Index]->Handle == Handle && ObjectTypes[Index] == Type &&
            !(Objects[Index]->Flags & W32K_USER_OBJECT_DESTROYED))
        {
            return Objects[Index];
        }
    }
    return NULL;
}

VOID NTAPI W32kReferenceUserObject(PVOID Object)
{
    ((PW32K_USER_OBJECT)Object)->References++;
}

VOID NTAPI W32kDereferenceUserObject(PVOID Object)
{
    PW32K_USER_OBJECT Header = Object;
    ULONG Index;

    HOST_CHECK(Header->References > 0);
    if (--Header->References != 0)
        return;
    for (Index = 0; Index < ObjectCount; Index++)
    {
        if (Objects[Index] != Header)
            continue;
        if (Cleanups[ObjectTypes[Index]] != NULL)
            Cleanups[ObjectTypes[Index]](Header);
        if (ObjectTypes[Index] == W32kUserWindowPos)
        {
            memset(Header, 0xDD, sizeof(W32K_DEFER_POS));
            free(Header);
        }
        Objects[Index] = NULL;
        return;
    }
    HOST_CHECK_MSG(FALSE, "a dereference of an object the table does not hold");
}

VOID NTAPI W32kDestroyUserObject(PVOID Object)
{
    PW32K_USER_OBJECT Header = Object;

    HOST_CHECK(LockDepth > 0);
    HOST_CHECK(!(Header->Flags & W32K_USER_OBJECT_DESTROYED));
    Header->Flags |= W32K_USER_OBJECT_DESTROYED;
    W32kDereferenceUserObject(Header);
}

PW32K_WINDOW W32kValidateWindow(HWND Handle)
{
    PW32K_WINDOW Window = W32kValidateUserHandle(Handle, W32kUserWindow);

    if (Window != NULL && (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED))
        return NULL;
    return Window;
}

LRESULT W32kSendMessage(PW32K_WINDOW Window, UINT Message, WPARAM WParam, LPARAM LParam, BOOLEAN KernelLParam)
{
    (VOID)WParam;
    (VOID)LParam;
    (VOID)KernelLParam;
    HOST_CHECK_MSG(LockDepth > 0, "a message is sent without the user lock");
    HOST_CHECK(Window >= &Windows[0] && Window < &Windows[RTL_NUMBER_OF(Windows)]);
    Messages++;
    if (Message == WM_WINDOWPOSCHANGED)
        PositionChanges++;
    return Message == WM_QUERYOPEN;
}

VOID W32kLinkWindow(PW32K_WINDOW Window, PW32K_WINDOW Parent, HWND InsertAfter)
{
    (VOID)Window;
    (VOID)Parent;
    (VOID)InsertAfter;
}

VOID W32kUpdateWindowView(PW32K_WINDOW Window) { (VOID)Window; }
BOOLEAN W32kUpdateLayer(PW32K_WINDOW Window) { (VOID)Window; return FALSE; }
VOID W32kInvalidateDces(VOID) { DceUpdates++; }
VOID W32kValidateWindowTree(PW32K_WINDOW Window) { (VOID)Window; }

BOOLEAN W32kGetWindowVisibleRegion(PW32K_WINDOW Window, ULONG Flags, PW32K_RGN Region)
{
    (VOID)Window;
    (VOID)Flags;
    W32kRgnInitialize(Region);
    return TRUE;
}

VOID W32kExposeWindowPos(PW32K_WINDOW Window, const RECT *OldWindow, const RECT *OldClient, const W32K_RGN *OldVisible,
                         UINT Flags, const RECT *Valid)
{
    (VOID)Valid;
    (VOID)Window;
    (VOID)OldWindow;
    (VOID)OldClient;
    (VOID)OldVisible;
    (VOID)Flags;
    Exposures++;
}

static const RECT Monitors[] = { { 0, 0, 1280, 800 }, { 1280, 0, 2560, 800 } };
static RECT Works[] = { { 0, 0, 1280, 752 }, { 1280, 0, 2560, 752 } };

BOOLEAN NTAPI W32kIsUserLocked(VOID) { return LockDepth > 0; }
VOID W32kInflate(PRECT Rect, LONG X, LONG Y)
{
    Rect->left -= X;
    Rect->top -= Y;
    Rect->right += X;
    Rect->bottom += Y;
}
INT NTAPI W32kGetSystemMetric(INT Index) { (VOID)Index; return 1; }
VOID W32kQueryMinimizeRect(PW32K_WINDOW Window) { (VOID)Window; }
PW32K_WINDOW W32kGetDesktopWindow(PW32K_DESKTOP Object) { (VOID)Object; return &Desktop; }
ULONG W32kSnapshotChildren(PW32K_WINDOW Parent, HWND **Handles, PW32K_POOL_LOCK Lock) { HOST_CHECK(Parent == &Desktop); (VOID)Lock; *Handles = NULL; return 0; }
BOOLEAN W32kIsHooked(INT Id) { (VOID)Id; return FALSE; }
BOOLEAN W32kGetDepartedRect(PW32K_WINDOW Window, PRECT Rect) { (VOID)Window; (VOID)Rect; return FALSE; }
BOOLEAN W32kIsWindowArranged(PW32K_WINDOW Window) { (VOID)Window; return FALSE; }
VOID W32kForgetArrangement(PW32K_WINDOW Window) { (VOID)Window; }

BOOLEAN NTAPI W32kGetMonitorRectsLocked(const RECT *Rect, ULONG Flags, PRECT Monitor, PRECT Work)
{
    ULONG Index = Rect->left >= 1280;

    HOST_CHECK(Flags == MONITOR_DEFAULTTOPRIMARY || Flags == MONITOR_DEFAULTTONEAREST);
    *Monitor = Monitors[Index];
    *Work = Works[Index];
    return TRUE;
}

static VOID SetupWindows(VOID)
{
    ULONG Index;

    memset(&Desktop, 0, sizeof(Desktop));
    AddObject(&Desktop.Header, W32kUserWindow);
    Desktop.Flags = W32K_WINDOW_DESKTOP;
    for (Index = 0; Index < RTL_NUMBER_OF(Windows); Index++)
    {
        memset(&Windows[Index], 0, sizeof(Windows[Index]));
        AddObject(&Windows[Index].Header, W32kUserWindow);
        Windows[Index].Thread = &W32Thread;
        Windows[Index].Style = WS_POPUP;
        InitializeListHead(&Windows[Index].Children);
        Windows[Index].WindowRect.right = 10;
        Windows[Index].WindowRect.bottom = 10;
        Windows[Index].ClientRect = Windows[Index].WindowRect;
    }
}

static BOOLEAN RectIs(const RECT *Rect, LONG Left, LONG Top, LONG Right, LONG Bottom)
{
    return Rect->left == Left && Rect->top == Top && Rect->right == Right && Rect->bottom == Bottom;
}

static VOID TestInvalidHandles(VOID)
{
    HDWP Defer, Result;

    Defer = NtUserBeginDeferWindowPos(0);
    HOST_CHECK_MSG(Defer != NULL, "BeginDeferWindowPos(0) fails");
    HOST_CHECK(LockDepth == 0);

    LastError = FAKE_LAST_ERROR_UNSET;
    HOST_CHECK(!NtUserEndDeferWindowPosEx(NULL, FALSE));
    HOST_CHECK_MSG(LastError == ERROR_INVALID_DWP_HANDLE, "EndDeferWindowPos(NULL) error %lu", (unsigned long)LastError);

    LastError = FAKE_LAST_ERROR_UNSET;
    Result = NtUserDeferWindowPosAndBand(NULL, NULL, NULL, 0, 0, 10, 10, 0, 0, 0);
    HOST_CHECK_MSG(Result == NULL && LastError == ERROR_INVALID_DWP_HANDLE,
                   "a NULL HDWP gives %p, error %lu", (void *)Result, (unsigned long)LastError);
    LastError = FAKE_LAST_ERROR_UNSET;
    Result = NtUserDeferWindowPosAndBand((HDWP)(ULONG_PTR)0xDEAD, (HWND)Desktop.Header.Handle, NULL, 0, 0, 10, 10, 0, 0, 0);
    HOST_CHECK_MSG(Result == NULL && LastError == ERROR_INVALID_DWP_HANDLE,
                   "a bad HDWP with the desktop gives %p, error %lu", (void *)Result, (unsigned long)LastError);

    LastError = FAKE_LAST_ERROR_UNSET;
    Result = NtUserDeferWindowPosAndBand(Defer, NULL, NULL, 0, 0, 10, 10, 0, 0, 0);
    HOST_CHECK(Result == NULL && LastError == ERROR_INVALID_WINDOW_HANDLE);
    LastError = FAKE_LAST_ERROR_UNSET;
    Result = NtUserDeferWindowPosAndBand(Defer, (HWND)Desktop.Header.Handle, NULL, 0, 0, 10, 10, 0, 0, 0);
    HOST_CHECK_MSG(Result == NULL && LastError == ERROR_INVALID_WINDOW_HANDLE, "the desktop window is deferred");
    LastError = FAKE_LAST_ERROR_UNSET;
    Result = NtUserDeferWindowPosAndBand(Defer, (HWND)(ULONG_PTR)0xDEAD, NULL, 0, 0, 10, 10, 0, 0, 0);
    HOST_CHECK(Result == NULL && LastError == ERROR_INVALID_WINDOW_HANDLE);

    LastError = FAKE_LAST_ERROR_UNSET;
    HOST_CHECK_MSG(NtUserEndDeferWindowPosEx(Defer, FALSE), "a failed DeferWindowPos destroys the HDWP");
    HOST_CHECK_MSG(LastError == FAKE_LAST_ERROR_UNSET, "EndDeferWindowPos sets the last error on success");
    HOST_CHECK_MSG(!NtUserEndDeferWindowPosEx(Defer, FALSE) && LastError == ERROR_INVALID_DWP_HANDLE,
                   "an ended HDWP can be ended again");
    HOST_CHECK(LockDepth == 0);

    HOST_CHECK(NtUserBeginDeferWindowPos(-1) == NULL && LastError == ERROR_INVALID_PARAMETER);
}

static VOID TestFlags(VOID)
{
    static const UINT Rejected[] = { SWP_ASYNCWINDOWPOS, SWP_DEFERERASE, SWP_NOSENDCHANGING, 0x10000 };
    HWND Window = (HWND)Windows[0].Header.Handle;
    HDWP Defer = NtUserBeginDeferWindowPos(1);
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Rejected); Index++)
    {
        LastError = FAKE_LAST_ERROR_UNSET;
        HOST_CHECK_MSG(NtUserDeferWindowPosAndBand(Defer, Window, NULL, 0, 0, 1, 1, Rejected[Index], 0, 0) == NULL &&
                       LastError == ERROR_INVALID_PARAMETER, "flag 0x%x is deferred", Rejected[Index]);
    }
    HOST_CHECK(NtUserDeferWindowPosAndBand(Defer, Window, NULL, 0, 0, 1, 1,
                                           SWP_DRAWFRAME | SWP_FRAMECHANGED | SWP_NOACTIVATE | SWP_NOCOPYBITS |
                                           SWP_NOOWNERZORDER | SWP_NOREDRAW | SWP_NOZORDER, 0, 0) == Defer);
    HOST_CHECK(NtUserEndDeferWindowPosEx(Defer, FALSE));
    HOST_CHECK(RectIs(&Windows[0].WindowRect, 0, 0, 1, 1));
}

static VOID TestApplyAndMerge(VOID)
{
    HWND First = (HWND)Windows[1].Header.Handle;
    HWND Second = (HWND)Windows[2].Header.Handle;
    HWND Third = (HWND)Windows[3].Header.Handle;
    HDWP Defer = NtUserBeginDeferWindowPos(1);
    ULONG Before;

    PositionChanges = 0;
    HOST_CHECK(NtUserDeferWindowPosAndBand(Defer, First, NULL, 100, 110, 50, 60, SWP_NOZORDER | SWP_NOACTIVATE, 0, 0) == Defer);
    HOST_CHECK(NtUserDeferWindowPosAndBand(Defer, Second, NULL, 200, 210, 30, 40, SWP_NOZORDER | SWP_NOACTIVATE, 0, 0) == Defer);
    HOST_CHECK(NtUserDeferWindowPosAndBand(Defer, Third, NULL, 300, 310, 20, 20, SWP_NOZORDER | SWP_NOACTIVATE, 0, 0) == Defer);
    HOST_CHECK(NtUserDeferWindowPosAndBand(Defer, First, NULL, 1, 2, 70, 80, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE, 0, 0) == Defer);
    HOST_CHECK(RectIs(&Windows[1].WindowRect, 0, 0, 10, 10));
    HOST_CHECK_MSG(PositionChanges == 0, "DeferWindowPos moves a window before EndDeferWindowPos");

    Windows[3].Flags |= W32K_WINDOW_KERNEL_DESTROYED;
    Before = Messages;
    PositionChanges = 0;
    HOST_CHECK(NtUserEndDeferWindowPosEx(Defer, FALSE));
    HOST_CHECK(LockDepth == 0);
    HOST_CHECK_MSG(RectIs(&Windows[1].WindowRect, 100, 110, 170, 190), "merged position %ld,%ld-%ld,%ld",
                   (long)Windows[1].WindowRect.left, (long)Windows[1].WindowRect.top,
                   (long)Windows[1].WindowRect.right, (long)Windows[1].WindowRect.bottom);
    HOST_CHECK(RectIs(&Windows[2].WindowRect, 200, 210, 230, 250));
    HOST_CHECK_MSG(RectIs(&Windows[3].WindowRect, 0, 0, 10, 10), "a destroyed window is moved");
    HOST_CHECK_MSG(PositionChanges == 2, "%lu WM_WINDOWPOSCHANGED for two live windows", (unsigned long)PositionChanges);
    HOST_CHECK_MSG(DceUpdates >= 2, "the window DCs are not revalidated after the deferred moves");
    HOST_CHECK_MSG(Exposures >= 2, "the deferred moves expose nothing to repaint");
    HOST_CHECK(Messages > Before);
}

static VOID TestOtherProcess(VOID)
{
    HDWP Defer = NtUserBeginDeferWindowPos(2);

    CurrentProcess = (PEPROCESS)&ProcessB;
    LastError = FAKE_LAST_ERROR_UNSET;
    HOST_CHECK(NtUserDeferWindowPosAndBand(Defer, (HWND)Windows[0].Header.Handle, NULL, 0, 0, 1, 1, 0, 0, 0) == NULL);
    HOST_CHECK(LastError == ERROR_INVALID_DWP_HANDLE);
    HOST_CHECK(!NtUserEndDeferWindowPosEx(Defer, FALSE));
    CurrentProcess = (PEPROCESS)&ProcessA;
    HOST_CHECK(NtUserEndDeferWindowPosEx(Defer, FALSE));
}

static VOID CheckRestored(LONG NormalLeft, LONG MonitorLeft)
{
    PW32K_WINDOW Window = &Windows[0];
    W32K_WINDOW Saved = *Window;
    RECT NewPos = { 0, 0, 0, 0 };

    Window->Parent = &Desktop;
    Window->Thread = NULL;
    Window->Style = WS_POPUP | WS_VISIBLE | WS_MINIMIZE | WS_MAXIMIZEBOX | WS_MINIMIZEBOX;
    Window->Flags |= W32K_WINDOW_RESTORE_MAX;
    Window->MinPosition.x = Window->MinPosition.y = -1;
    Window->MaxPosition = Window->MinPosition;
    Window->NormalRect = (RECT){ NormalLeft, 50, NormalLeft + 300, 250 };
    Window->WindowRect = (RECT){ -32000, -32000, -31840, -31973 };
    W32kEnterUserExclusive();
    W32kMinMaximize(Window, SW_RESTORE, &NewPos);
    W32kLeaveUser();
    HOST_CHECK_MSG((Window->Style & (WS_MINIMIZE | WS_MAXIMIZE)) == WS_MAXIMIZE, "the window is not maximized again");
    HOST_CHECK_MSG(NewPos.left == MonitorLeft, "a window with its normal place at %ld is maximized at %ld, expected %ld",
                   (long)NormalLeft, (long)NewPos.left, (long)MonitorLeft);
    *Window = Saved;
}

/* A maximized window that was minimized comes back on the monitor of its normal place */
static VOID TestRestoreMaximized(VOID)
{
    Desktop.WindowRect = Desktop.ClientRect = Monitors[0];
    CheckRestored(100, 0);
    CheckRestored(1380, 1280);
}

static VOID CheckWorkOrigin(LONG NormalLeft, LONG X, LONG Y)
{
    RECT Normal = { NormalLeft, 50, NormalLeft + 300, 250 };
    POINT Origin = { 1, 1 };

    W32kEnterUserExclusive();
    HOST_CHECK(W32kPlacementWorkOrigin(&Windows[0], &Normal, &Origin));
    W32kLeaveUser();
    HOST_CHECK_MSG(Origin.x == X && Origin.y == Y, "a placement at %ld leaves out %ld,%ld, expected %ld,%ld", (long)NormalLeft,
                   (long)Origin.x, (long)Origin.y, (long)X, (long)Y);
}

/* A placement leaves out what the taskbar takes on its monitor, not where that monitor is */
static VOID TestPlacementOrigin(VOID)
{
    const RECT Saved = Works[1];

    CheckWorkOrigin(100, 0, 0);
    CheckWorkOrigin(1380, 0, 0);
    Works[1] = (RECT){ 1340, 40, 2560, 800 };
    CheckWorkOrigin(1380, 60, 40);
    Works[1] = Saved;
}

int main(void)
{
    W32kEnterUserExclusive();
    W32kInitializeWindowPositions();
    W32kLeaveUser();
    HOST_CHECK(Cleanups[W32kUserWindowPos] != NULL);
    SetupWindows();

    TestInvalidHandles();
    TestFlags();
    TestApplyAndMerge();
    TestOtherProcess();
    TestRestoreMaximized();
    TestPlacementOrigin();
    return HOST_CHECK_DONE();
}
