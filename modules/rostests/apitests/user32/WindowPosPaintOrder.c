/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test when a position change paints and when an activation raises a window
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static HWND s_hwndErased, s_hwndMoved, s_hwndRaised;
static BOOL s_bRecord;
static int s_cErasedBefore, s_cErased, s_cChanged, s_cRaiseAsked, s_cRaised;

static LRESULT CALLBACK WndProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    const WINDOWPOS *Pos = (const WINDOWPOS *)lParam;

    if (s_bRecord && uMsg == WM_ERASEBKGND && hwnd == s_hwndErased)
    {
        s_cErased++;
        if (s_cChanged == 0)
            s_cErasedBefore++;
    }
    if (s_bRecord && uMsg == WM_WINDOWPOSCHANGED && hwnd == s_hwndMoved)
        s_cChanged++;
    if (s_bRecord && uMsg == WM_WINDOWPOSCHANGING && hwnd == s_hwndRaised && Pos->flags == (SWP_NOSIZE | SWP_NOMOVE))
        s_cRaiseAsked++;
    if (s_bRecord && uMsg == WM_WINDOWPOSCHANGED && hwnd == s_hwndRaised &&
        (Pos->flags & (SWP_NOSIZE | SWP_NOMOVE | SWP_NOZORDER | SWP_SHOWWINDOW)) == (SWP_NOSIZE | SWP_NOMOVE))
    {
        s_cRaised++;
    }
    return DefWindowProcW(hwnd, uMsg, wParam, lParam);
}

static void FlushMessages(void)
{
    MSG msg;

    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&msg);
}

typedef struct _PAINT_CASE
{
    const char *Name;
    UINT Flags;
    int Width;
    BOOL Dirty;
    BOOL Changed;
    BOOL Erased;
} PAINT_CASE;

#define STAY (SWP_NOSIZE | SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE)
#define SIZE_ONLY (SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE)

static const PAINT_CASE TopCases[] =
{
    { "no change", STAY, 0, TRUE, FALSE, FALSE },
    { "frame changed", STAY | SWP_FRAMECHANGED, 0, TRUE, TRUE, TRUE },
    { "move", STAY & ~SWP_NOMOVE, 0, TRUE, TRUE, TRUE },
    { "size", SIZE_ONLY, 310, FALSE, TRUE, TRUE },
    { "size of a dirty window", SIZE_ONLY, 320, TRUE, TRUE, TRUE },
    { "size, SWP_DEFERERASE", SIZE_ONLY | SWP_DEFERERASE, 330, FALSE, TRUE, FALSE },
    { "size, SWP_NOREDRAW", SIZE_ONLY | SWP_NOREDRAW, 340, FALSE, TRUE, FALSE },
    { "hide", STAY | SWP_HIDEWINDOW, 0, FALSE, TRUE, FALSE },
    { "show", STAY | SWP_SHOWWINDOW, 0, FALSE, TRUE, TRUE },
    { "hide again", STAY | SWP_HIDEWINDOW, 0, FALSE, TRUE, FALSE },
    { "show, SWP_DEFERERASE", STAY | SWP_SHOWWINDOW | SWP_DEFERERASE, 0, FALSE, TRUE, FALSE },
    { "hide once more", STAY | SWP_HIDEWINDOW, 0, FALSE, TRUE, FALSE },
    { "show, SWP_NOREDRAW", STAY | SWP_SHOWWINDOW | SWP_NOREDRAW, 0, FALSE, TRUE, FALSE },
};

/* The erased window is the parent */
static const PAINT_CASE ChildCases[] =
{
    { "no change", STAY, 0, TRUE, FALSE, FALSE },
    { "frame changed", STAY | SWP_FRAMECHANGED, 0, FALSE, TRUE, FALSE },
    { "move", STAY & ~SWP_NOMOVE, 0, FALSE, TRUE, TRUE },
    { "shrink", SIZE_ONLY, 40, FALSE, TRUE, TRUE },
    { "hide", STAY | SWP_HIDEWINDOW, 0, FALSE, TRUE, TRUE },
    { "show over a dirty parent", STAY | SWP_SHOWWINDOW, 0, TRUE, TRUE, TRUE },
    { "hide, SWP_DEFERERASE", STAY | SWP_HIDEWINDOW | SWP_DEFERERASE, 0, FALSE, TRUE, FALSE },
};

static void Test_Paint(HWND hwnd, HWND hwndErased, const PAINT_CASE *Cases, UINT Count)
{
    const PAINT_CASE *Case;
    UINT i;
    int x = 60;

    for (i = 0; i < Count; i++)
    {
        Case = &Cases[i];
        s_bRecord = FALSE;
        FlushMessages();
        UpdateWindow(hwndErased);
        if (Case->Dirty)
            InvalidateRect(hwndErased, NULL, TRUE);
        if (!(Case->Flags & SWP_NOMOVE))
            x += 10;
        s_hwndErased = hwndErased;
        s_hwndMoved = hwnd;
        s_cErased = s_cErasedBefore = s_cChanged = 0;
        s_bRecord = TRUE;
        SetWindowPos(hwnd, NULL, x, 20, Case->Width, Case->Width, Case->Flags);
        ok(s_cChanged == Case->Changed, "%s: %d WM_WINDOWPOSCHANGED\n", Case->Name, s_cChanged);
        ok(s_cErasedBefore == Case->Erased, "%s: %d WM_ERASEBKGND before the change was told\n", Case->Name,
           s_cErasedBefore);
        if (!Case->Changed)
        {
            ok(s_cErased == 0, "%s: %d WM_ERASEBKGND in the call\n", Case->Name, s_cErased);
            FlushMessages();
            ok(s_cErased == 1, "%s: %d WM_ERASEBKGND with WM_PAINT\n", Case->Name, s_cErased);
        }
    }
    s_bRecord = FALSE;
}

static void PrepareRaise(HWND hwnd, HWND hwndOther, BOOL bOnTop)
{
    s_bRecord = FALSE;
    SetActiveWindow(hwndOther);
    SetWindowPos(bOnTop ? hwnd : hwndOther, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    FlushMessages();
    ok(GetActiveWindow() == hwndOther, "Active window %p\n", GetActiveWindow());
    ok(GetForegroundWindow() == hwndOther, "Foreground window %p\n", GetForegroundWindow());
    s_hwndRaised = hwnd;
    s_cRaiseAsked = s_cRaised = 0;
    s_bRecord = TRUE;
}

static void CheckRaise(HWND hwnd, const char *Name, int cAsked, int cRaised)
{
    s_bRecord = FALSE;
    ok(GetActiveWindow() == hwnd, "%s: active window %p\n", Name, GetActiveWindow());
    ok(s_cRaiseAsked == cAsked, "%s: asked %d times, expected %d\n", Name, s_cRaiseAsked, cAsked);
    ok(s_cRaised == cRaised, "%s: told %d times, expected %d\n", Name, s_cRaised, cRaised);
}

static BOOL HasVisibleWindowAbove(HWND hwnd)
{
    while ((hwnd = GetWindow(hwnd, GW_HWNDPREV)) != NULL)
    {
        if (IsWindowVisible(hwnd))
            return TRUE;
    }
    return FALSE;
}

/* The activation raises a window that has any visible window above it, also one that is always on top */
static void Test_Raise(HWND hwnd, HWND hwndOther)
{
    int cAbove;

    SetWindowPos(hwnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    cAbove = HasVisibleWindowAbove(hwnd);
    PrepareRaise(hwnd, hwndOther, FALSE);
    SetActiveWindow(hwnd);
    CheckRaise(hwnd, "SetActiveWindow, below", 1, 1);

    PrepareRaise(hwnd, hwndOther, TRUE);
    SetActiveWindow(hwnd);
    CheckRaise(hwnd, "SetActiveWindow, on top", cAbove, 0);

    PrepareRaise(hwnd, hwndOther, FALSE);
    SetWindowPos(hwnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    CheckRaise(hwnd, "SetWindowPos, below", 1 + cAbove, 1);

    PrepareRaise(hwnd, hwndOther, TRUE);
    SetWindowPos(hwnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    CheckRaise(hwnd, "SetWindowPos, on top", 1 + cAbove, 0);

    PrepareRaise(hwnd, hwndOther, FALSE);
    SetWindowPos(hwnd, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER);
    CheckRaise(hwnd, "SWP_NOZORDER, below", 1, 1);

    PrepareRaise(hwnd, hwndOther, TRUE);
    SetWindowPos(hwnd, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER);
    CheckRaise(hwnd, "SWP_NOZORDER, on top", cAbove, 0);

    PrepareRaise(hwnd, hwndOther, TRUE);
    ShowWindow(hwnd, SW_HIDE);
    ShowWindow(hwnd, SW_SHOW);
    CheckRaise(hwnd, "SW_SHOW", cAbove, 0);
}

START_TEST(WindowPosPaintOrder)
{
    HWND hwnd, hwndOther, hwndChild, hwndTopmost;
    WNDCLASSW wc = { 0 };

    wc.lpfnWndProc = WndProc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = L"WindowPosPaintOrder";
    ok(RegisterClassW(&wc) != 0, "RegisterClassW failed\n");

    hwnd = CreateWindowW(wc.lpszClassName, L"first", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 60, 20, 300, 300, NULL, NULL,
                         wc.hInstance, NULL);
    ok(hwnd != NULL, "CreateWindowW failed\n");
    if (hwnd == NULL)
        return;
    SetForegroundWindow(hwnd);
    Test_Paint(hwnd, hwnd, TopCases, _countof(TopCases));

    hwndChild = CreateWindowW(wc.lpszClassName, NULL, WS_CHILD | WS_VISIBLE, 10, 10, 50, 50, hwnd, NULL, wc.hInstance,
                              NULL);
    ok(hwndChild != NULL, "CreateWindowW failed\n");
    Test_Paint(hwndChild, hwnd, ChildCases, _countof(ChildCases));
    DestroyWindow(hwndChild);

    hwndOther = CreateWindowW(wc.lpszClassName, L"second", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 90, 50, 300, 300, NULL,
                              NULL, wc.hInstance, NULL);
    ok(hwndOther != NULL, "CreateWindowW failed\n");
    /* Windows of a program in the background stay below the foreground window */
    if (GetForegroundWindow() == hwndOther)
    {
        Test_Raise(hwnd, hwndOther);
        hwndTopmost = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, wc.lpszClassName, NULL, WS_POPUP, -3000, -3000,
                                      50, 50, NULL, NULL, wc.hInstance, NULL);
        ok(hwndTopmost != NULL, "CreateWindowExW failed\n");
        ShowWindow(hwndTopmost, SW_SHOWNOACTIVATE);
        ok(HasVisibleWindowAbove(hwnd), "nothing is above the window\n");
        Test_Raise(hwnd, hwndOther);
        DestroyWindow(hwndTopmost);
    }
    else
    {
        skip("the test is not in the foreground\n");
    }
    DestroyWindow(hwndOther);
    DestroyWindow(hwnd);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
}
