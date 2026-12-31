/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the element states GetScrollBarInfo reports for healthy and collapsed ranges
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

/* rgstate[] indexes, win32k SBRG_* order */
#define SBIDX_SCROLLBAR     0
#define SBIDX_TOPRIGHTBTN   1
#define SBIDX_PAGEUPRIGHT   2
#define SBIDX_SCROLLBOX     3
#define SBIDX_PAGEDOWNLEFT  4
#define SBIDX_BOTTOMLEFTBTN 5

static VOID
SetRangePos(HWND Bar, INT SBType, INT Min, INT Max, UINT Page, INT Pos)
{
    SCROLLINFO Scroll;

    ZeroMemory(&Scroll, sizeof(Scroll));
    Scroll.cbSize = sizeof(Scroll);
    Scroll.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    Scroll.nMin = Min;
    Scroll.nMax = Max;
    Scroll.nPage = Page;
    Scroll.nPos = Pos;
    SetScrollInfo(Bar, SBType, &Scroll, TRUE);
}

START_TEST(ScrollBarInfoState)
{
    WNDCLASSW Class = { 0 };
    SCROLLBARINFO Info;
    HWND Window, Control;

    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hCursor = LoadCursorW(NULL, (PCWSTR)IDC_ARROW);
    Class.hbrBackground = (HBRUSH)(COLOR_3DFACE + 1);
    Class.lpszClassName = L"ScrollBarInfoState";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed: %lu\n", GetLastError());

    Window = CreateWindowExW(0, Class.lpszClassName, L"States", WS_OVERLAPPEDWINDOW | WS_VSCROLL | WS_VISIBLE,
                             60, 60, 320, 300, NULL, NULL, Class.hInstance, NULL);
    Control = CreateWindowExW(0, L"SCROLLBAR", L"", WS_CHILD | WS_VISIBLE | SBS_VERT,
                              10, 10, 20, 250, Window, NULL, Class.hInstance, NULL);
    ok(Window != NULL && Control != NULL, "The test windows could not be created: %lu\n", GetLastError());
    if (!Window || !Control)
    {
        skip("No test windows\n");
        return;
    }

    /* A healthy range reports no state bits in the middle... */
    SetRangePos(Window, SB_VERT, 0, 99, 10, 45);
    ZeroMemory(&Info, sizeof(Info));
    Info.cbSize = sizeof(Info);
    ok(GetScrollBarInfo(Window, OBJID_VSCROLL, &Info), "GetScrollBarInfo failed: %lu\n", GetLastError());
    ok(Info.rgstate[SBIDX_SCROLLBAR] == 0, "healthy nc bar state %#lx instead of 0\n", Info.rgstate[SBIDX_SCROLLBAR]);
    ok(Info.rgstate[SBIDX_PAGEUPRIGHT] == 0, "healthy nc page up state %#lx instead of 0\n", Info.rgstate[SBIDX_PAGEUPRIGHT]);

    /* ...but the page region the thumb covers completely does not exist */
    SetRangePos(Window, SB_VERT, 0, 99, 10, 0);
    ZeroMemory(&Info, sizeof(Info));
    Info.cbSize = sizeof(Info);
    ok(GetScrollBarInfo(Window, OBJID_VSCROLL, &Info), "GetScrollBarInfo failed: %lu\n", GetLastError());
    ok((Info.rgstate[SBIDX_PAGEUPRIGHT] & STATE_SYSTEM_INVISIBLE) != 0,
       "at the top the nc page up region state is %#lx instead of invisible\n", Info.rgstate[SBIDX_PAGEUPRIGHT]);
    ok((Info.rgstate[SBIDX_PAGEDOWNLEFT] & STATE_SYSTEM_INVISIBLE) == 0,
       "at the top the nc page down region state is %#lx instead of visible\n", Info.rgstate[SBIDX_PAGEDOWNLEFT]);

    SetRangePos(Control, SB_CTL, 0, 99, 10, 0);
    ZeroMemory(&Info, sizeof(Info));
    Info.cbSize = sizeof(Info);
    ok(GetScrollBarInfo(Control, OBJID_CLIENT, &Info), "GetScrollBarInfo failed: %lu\n", GetLastError());
    ok((Info.rgstate[SBIDX_PAGEUPRIGHT] & STATE_SYSTEM_INVISIBLE) != 0,
       "at the top the control page up region state is %#lx instead of invisible\n", Info.rgstate[SBIDX_PAGEUPRIGHT]);

    /* A collapsed non-client range makes the whole bar cease to exist */
    SetRangePos(Window, SB_VERT, 0, 0, 0, 0);
    ZeroMemory(&Info, sizeof(Info));
    Info.cbSize = sizeof(Info);
    ok(GetScrollBarInfo(Window, OBJID_VSCROLL, &Info), "GetScrollBarInfo failed: %lu\n", GetLastError());
    ok((Info.rgstate[SBIDX_SCROLLBAR] & STATE_SYSTEM_INVISIBLE) != 0,
       "a collapsed nc bar state is %#lx instead of invisible\n", Info.rgstate[SBIDX_SCROLLBAR]);
    ok((Info.rgstate[SBIDX_SCROLLBAR] & STATE_SYSTEM_OFFSCREEN) == 0,
       "a collapsed nc bar state is %#lx; OFFSCREEN means clipped out of view, not nonexistent\n",
       Info.rgstate[SBIDX_SCROLLBAR]);
    ok((Info.rgstate[SBIDX_SCROLLBAR] & STATE_SYSTEM_UNAVAILABLE) == 0,
       "a collapsed nc bar state is %#lx instead of plain invisible\n", Info.rgstate[SBIDX_SCROLLBAR]);
    ok(Info.rcScrollBar.left == 0 && Info.rcScrollBar.top == 0 && Info.rcScrollBar.right == 0 &&
       Info.rcScrollBar.bottom == 0,
       "a collapsed nc bar still has geometry %ld,%ld,%ld,%ld\n",
       Info.rcScrollBar.left, Info.rcScrollBar.top, Info.rcScrollBar.right, Info.rcScrollBar.bottom);
    ok(Info.xyThumbTop == 0 && Info.xyThumbBottom == 0 && Info.dxyLineButton == 0,
       "a collapsed nc bar still has thumb %d-%d and %d px buttons\n",
       Info.xyThumbTop, Info.xyThumbBottom, Info.dxyLineButton);

    /* A collapsed scroll bar control keeps its geometry and reports no state bits */
    SetRangePos(Control, SB_CTL, 0, 0, 0, 0);
    ZeroMemory(&Info, sizeof(Info));
    Info.cbSize = sizeof(Info);
    ok(GetScrollBarInfo(Control, OBJID_CLIENT, &Info), "GetScrollBarInfo failed: %lu\n", GetLastError());
    ok(Info.rgstate[SBIDX_SCROLLBAR] == 0, "a collapsed control bar state is %#lx instead of 0\n",
       Info.rgstate[SBIDX_SCROLLBAR]);
    ok(!(Info.rcScrollBar.right == 0 && Info.rcScrollBar.bottom == 0),
       "a collapsed control bar loses its geometry\n");

    /* A disabled control marks every element unavailable except the scroll box */
    SetRangePos(Control, SB_CTL, 0, 99, 10, 5);
    EnableWindow(Control, FALSE);
    ZeroMemory(&Info, sizeof(Info));
    Info.cbSize = sizeof(Info);
    ok(GetScrollBarInfo(Control, OBJID_CLIENT, &Info), "GetScrollBarInfo failed: %lu\n", GetLastError());
    ok((Info.rgstate[SBIDX_SCROLLBAR] & STATE_SYSTEM_UNAVAILABLE) != 0,
       "a disabled control bar state is %#lx instead of unavailable\n", Info.rgstate[SBIDX_SCROLLBAR]);
    ok((Info.rgstate[SBIDX_TOPRIGHTBTN] & STATE_SYSTEM_UNAVAILABLE) != 0,
       "a disabled control top button state is %#lx instead of unavailable\n", Info.rgstate[SBIDX_TOPRIGHTBTN]);
    ok((Info.rgstate[SBIDX_PAGEUPRIGHT] & STATE_SYSTEM_UNAVAILABLE) != 0,
       "a disabled control page up state is %#lx instead of unavailable\n", Info.rgstate[SBIDX_PAGEUPRIGHT]);
    ok((Info.rgstate[SBIDX_SCROLLBOX] & STATE_SYSTEM_UNAVAILABLE) == 0,
       "a disabled control scroll box state is %#lx instead of available\n", Info.rgstate[SBIDX_SCROLLBOX]);
    ok((Info.rgstate[SBIDX_PAGEDOWNLEFT] & STATE_SYSTEM_UNAVAILABLE) != 0,
       "a disabled control page down state is %#lx instead of unavailable\n", Info.rgstate[SBIDX_PAGEDOWNLEFT]);
    ok((Info.rgstate[SBIDX_BOTTOMLEFTBTN] & STATE_SYSTEM_UNAVAILABLE) != 0,
       "a disabled control bottom button state is %#lx instead of unavailable\n", Info.rgstate[SBIDX_BOTTOMLEFTBTN]);
    EnableWindow(Control, TRUE);

    DestroyWindow(Window);
}
