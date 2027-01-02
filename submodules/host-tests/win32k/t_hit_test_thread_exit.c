/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A thread that dies answering WM_NCHITTEST during WindowFromPoint frees the window list of the lookup
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/hittest.c"
#include <hostrt.h>
#include <setjmp.h>

static LONG LockDepth;
static LONG References;
static ULONG ListFrees;
static ULONG HitTests;
static BOOLEAN DieInHitTest;
static jmp_buf ThreadDeath;

static W32K_THREAD Thread;
static W32K_WINDOW Window;
static W32K_WINDOW Carrier;

#define WINDOW_HANDLE ((HWND)(ULONG_PTR)0x10020)

VOID NTAPI W32kEnterUserExclusive(VOID) { LockDepth++; }
VOID NTAPI W32kLeaveUser(VOID)
{
    HOST_CHECK_MSG(LockDepth > 0, "the user lock is released while not held");
    LockDepth--;
}
BOOLEAN NTAPI W32kIsUserLocked(VOID) { return LockDepth > 0; }
BOOLEAN NTAPI W32kIsUserLockedExclusive(VOID) { return LockDepth > 0; }
PW32K_THREAD NTAPI W32kGetCurrentThread(VOID) { return &Thread; }
static BOOLEAN TransparentPoint;

BOOLEAN W32kIsLayerTransparentAt(PW32K_WINDOW Target, POINT Point)
{
    HOST_CHECK(LockDepth > 0 && (Target == &Window || Target == &Carrier) && Point.x == 30 && Point.y == 40);
    return TransparentPoint;
}

BOOLEAN W32kWindowAlive(PW32K_WINDOW Target) { return Target == &Window; }
PW32K_WINDOW W32kValidateWindow(HWND Handle) { return Handle == WINDOW_HANDLE ? &Window : NULL; }

VOID NTAPI W32kReferenceUserObject(PVOID Object)
{
    HOST_CHECK(Object == &Window);
    References++;
}

VOID NTAPI W32kDereferenceUserObject(PVOID Object)
{
    HOST_CHECK(Object == &Window);
    HOST_CHECK_MSG(References > 0, "the window is dereferenced below zero");
    References--;
}

VOID NTAPI ExFreePoolWithTag(PVOID P, ULONG Tag)
{
    if (Tag == W32K_TAG_HWND_LIST)
        ListFrees++;
    ExFreePool(P);
}

LRESULT W32kSendMessage(PW32K_WINDOW Target, UINT Message, WPARAM WParam, LPARAM LParam, BOOLEAN KernelLParam)
{
    (VOID)WParam;
    HOST_CHECK(Target == &Window && Message == WM_NCHITTEST && !KernelLParam);
    HOST_CHECK(LOWORD(LParam) == 30 && HIWORD(LParam) == 40);
    HitTests++;
    if (DieInHitTest)
    {
        DieInHitTest = FALSE;
        longjmp(ThreadDeath, 1);
    }
    return HTCAPTION;
}

static VOID TestReturningHitTest(VOID)
{
    POINT Point = { 30, 40 };
    LONG HitTest;

    W32kEnterUserExclusive();
    HOST_CHECK(W32kWindowFromPointLocked(&Window, Point, &HitTest, TRUE) == WINDOW_HANDLE);
    W32kLeaveUser();
    HOST_CHECK(HitTest == HTCAPTION);
    HOST_CHECK(HitTests == 1);
    HOST_CHECK(ListFrees == 1);
    HOST_CHECK(References == 0);
}

BOOLEAN W32kIsCompositorOwned(PW32K_WINDOW Target)
{
    HOST_CHECK(LockDepth > 0);
    return Target == &Carrier;
}

/* The full-screen output window of the compositor lies over everything and takes no input */
static VOID TestCompositorWindow(VOID)
{
    POINT Point = { 30, 40 };

    Carrier = Window;
    W32kEnterUserExclusive();
    HOST_CHECK(W32kIsPointInWindow(&Window, Point));
    HOST_CHECK_MSG(!W32kIsPointInWindow(&Carrier, Point), "the output window of the compositor takes the mouse");
    W32kLeaveUser();
}

static VOID TestTransparentPoint(VOID)
{
    POINT Point = { 30, 40 };
    LONG HitTest;

    HitTests = 0;
    TransparentPoint = TRUE;
    W32kEnterUserExclusive();
    HOST_CHECK_MSG(W32kWindowFromPointLocked(&Window, Point, &HitTest, TRUE) != WINDOW_HANDLE && HitTests == 0,
                   "a transparent pixel of a layered window takes the mouse");
    TransparentPoint = FALSE;
    Window.Flags |= W32K_WINDOW_CLOAKED;
    HOST_CHECK_MSG(W32kWindowFromPointLocked(&Window, Point, &HitTest, TRUE) != WINDOW_HANDLE && HitTests == 0,
                   "a cloaked window takes the mouse");
    Window.Flags &= ~W32K_WINDOW_CLOAKED;
    W32kLeaveUser();
    HitTests = 0;
    ListFrees = 0;
}

/* The pad keeps the frames of the dead call below the stack the cleanup runs on, as a dead kernel stack stays */
static DECLSPEC_NOINLINE VOID HitTestBelowPad(VOID)
{
    volatile UCHAR Pad[64 * 1024];
    POINT Point = { 30, 40 };
    LONG HitTest;

    Pad[0] = 0;
    W32kWindowFromPointLocked(&Window, Point, &HitTest, TRUE);
    HOST_CHECK_MSG(FALSE, "the hit test returned from a dead thread");
}

static VOID TestThreadDeathInHitTest(VOID)
{
    HitTests = 0;
    ListFrees = 0;
    DieInHitTest = TRUE;
    W32kEnterUserExclusive();
    if (!setjmp(ThreadDeath))
        HitTestBelowPad();
    HOST_CHECK(!DieInHitTest);
    HOST_CHECK(HitTests == 1);
    HOST_CHECK(ListFrees == 0);

    LockDepth = 0;
    W32kEnterUserExclusive();
    W32kCleanupThreadLocks(&Thread);
    W32kLeaveUser();
    HOST_CHECK_MSG(Thread.ThreadLocks == NULL && Thread.PoolLocks == NULL, "the thread cleanup leaves locks behind");
    HOST_CHECK_MSG(ListFrees == 1, "a thread that dies answering WM_NCHITTEST leaks the window list of the lookup");
    HOST_CHECK(References == 0);
}

int main(void)
{
    Window.Header.Handle = (HANDLE)WINDOW_HANDLE;
    Window.Thread = &Thread;
    Window.Style = WS_VISIBLE | WS_POPUP;
    Window.WindowRect.right = 100;
    Window.WindowRect.bottom = 100;
    Window.ClientRect = Window.WindowRect;
    InitializeListHead(&Window.Children);

    TestReturningHitTest();
    TestTransparentPoint();
    TestCompositorWindow();
    TestThreadDeathInHitTest();
    return HOST_CHECK_DONE();
}
