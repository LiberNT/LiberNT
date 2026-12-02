/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for the redraw of a window scroll bar whose values change
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define MAX_ROW 400

#define DRAG_TIMER 1
#define DRAG_END_POSITION 151

static int PaintMessages;
static BOOL Dragging;
static int DragPositions;

static LRESULT CALLBACK ScrollWndProc(HWND Wnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    if (Msg == WM_PAINT || Msg == WM_NCPAINT || Msg == WM_ERASEBKGND)
        PaintMessages++;

    if (Dragging && Msg == WM_HSCROLL)
    {
        if (LOWORD(wParam) == SB_THUMBPOSITION)
        {
            SetScrollPos(Wnd, SB_HORZ, DRAG_END_POSITION, TRUE);
            DragPositions++;
        }
        return 0;
    }

    if (Msg == WM_TIMER && wParam == DRAG_TIMER)
    {
        KillTimer(Wnd, DRAG_TIMER);
        SendMessageA(Wnd, WM_CANCELMODE, 0, 0);
        return 0;
    }

    return DefWindowProcA(Wnd, Msg, wParam, lParam);
}

static void Pump(void)
{
    MSG Msg;

    while (PeekMessageA(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageA(&Msg);
}

static int ReadBar(HWND Wnd, int Bar, COLORREF *Row)
{
    SCROLLBARINFO Info = { sizeof(Info) };
    RECT Window;
    HDC Dc;
    int i, Count;

    if (!GetScrollBarInfo(Wnd, Bar == SB_HORZ ? OBJID_HSCROLL : OBJID_VSCROLL, &Info))
        return 0;

    GetWindowRect(Wnd, &Window);
    OffsetRect(&Info.rcScrollBar, -Window.left, -Window.top);
    Dc = GetWindowDC(Wnd);
    if (Bar == SB_HORZ)
    {
        Count = min(Info.rcScrollBar.right - Info.rcScrollBar.left, MAX_ROW);
        for (i = 0; i < Count; i++)
            Row[i] = GetPixel(Dc, Info.rcScrollBar.left + i, (Info.rcScrollBar.top + Info.rcScrollBar.bottom) / 2);
    }
    else
    {
        Count = min(Info.rcScrollBar.bottom - Info.rcScrollBar.top, MAX_ROW);
        for (i = 0; i < Count; i++)
            Row[i] = GetPixel(Dc, (Info.rcScrollBar.left + Info.rcScrollBar.right) / 2, Info.rcScrollBar.top + i);
    }
    ReleaseDC(Wnd, Dc);
    return Count;
}

static void CheckQuiet_(int Line, HWND Wnd, const char *Step)
{
    ok_(__FILE__, Line)(PaintMessages == 0, "%s: %d paint messages during the call\n", Step, PaintMessages);
    ok_(__FILE__, Line)(!GetUpdateRect(Wnd, NULL, FALSE), "%s: the window has an update region\n", Step);
    Pump();
    ok_(__FILE__, Line)(PaintMessages == 0, "%s: %d paint messages afterwards\n", Step, PaintMessages);
    PaintMessages = 0;
}
#define CheckQuiet(Wnd, Step) CheckQuiet_(__LINE__, Wnd, Step)

static void SetInfo(HWND Wnd, int Bar, int Max, UINT Page, int Pos)
{
    SCROLLINFO Info = { sizeof(Info), SIF_ALL };

    Info.nMax = Max;
    Info.nPage = Page;
    Info.nPos = Pos;
    SetScrollInfo(Wnd, Bar, &Info, TRUE);
}

static void TestBar(const char *Name, DWORD Style, DWORD ExStyle, HWND Parent, int Bar)
{
    static COLORREF Before[MAX_ROW], After[MAX_ROW];
    HWND Wnd;
    int Count, CountAfter;

    Wnd = CreateWindowExA(ExStyle, "ScrollBarValueRedrawTest", Name, Style | WS_VISIBLE, 40, 40, 260, 220, Parent, NULL, NULL, NULL);
    ok(Wnd != NULL, "%s: CreateWindowExA failed, error %lu\n", Name, GetLastError());
    if (!Wnd)
        return;

    SetInfo(Wnd, Bar, 100, 10, 0);
    Pump();
    PaintMessages = 0;
    ok((GetWindowLongA(Wnd, GWL_STYLE) & (Bar == SB_HORZ ? WS_HSCROLL : WS_VSCROLL)) != 0, "%s: the bar is not shown\n", Name);

    SetInfo(Wnd, Bar, 200, 10, 0);
    CheckQuiet(Wnd, "range");
    SetInfo(Wnd, Bar, 200, 50, 0);
    CheckQuiet(Wnd, "page");
    SetInfo(Wnd, Bar, 200, 50, 0);
    CheckQuiet(Wnd, "same values");

    Count = ReadBar(Wnd, Bar, Before);
    ok(Count > 40, "%s: the bar is %d pixels long\n", Name, Count);
    SetInfo(Wnd, Bar, 200, 50, 151);
    CountAfter = ReadBar(Wnd, Bar, After);
    ok(CountAfter == Count, "%s: the bar is %d pixels long, was %d\n", Name, CountAfter, Count);
    ok(memcmp(Before, After, Count * sizeof(COLORREF)) != 0, "%s: the bar looks the same after its position changed\n", Name);
    CheckQuiet(Wnd, "position");

    SetScrollPos(Wnd, Bar, 0, TRUE);
    Count = ReadBar(Wnd, Bar, After);
    ok(memcmp(Before, After, Count * sizeof(COLORREF)) == 0, "%s: the bar does not look as it did at position 0\n", Name);
    CheckQuiet(Wnd, "SetScrollPos");

    SetScrollRange(Wnd, Bar, 0, 400, TRUE);
    CheckQuiet(Wnd, "SetScrollRange");

    DestroyWindow(Wnd);
    Pump();
    PaintMessages = 0;
}

static void TestThumbDrag(void)
{
    static COLORREF AtStart[MAX_ROW], AtEnd[MAX_ROW], AfterDrag[MAX_ROW];
    SCROLLBARINFO Info = { sizeof(Info) };
    POINT Thumb, Target;
    HWND Wnd;
    int Count, Pos;

    Wnd = CreateWindowExA(WS_EX_TOPMOST, "ScrollBarValueRedrawTest", "drag", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 40, 40, 260, 220, NULL, NULL, NULL, NULL);
    ok(Wnd != NULL, "CreateWindowExA failed, error %lu\n", GetLastError());
    if (!Wnd)
        return;

    SetInfo(Wnd, SB_HORZ, 200, 50, DRAG_END_POSITION);
    Pump();
    Count = ReadBar(Wnd, SB_HORZ, AtEnd);
    SetScrollPos(Wnd, SB_HORZ, 0, TRUE);
    Pump();
    ReadBar(Wnd, SB_HORZ, AtStart);
    ok(memcmp(AtStart, AtEnd, Count * sizeof(COLORREF)) != 0, "The bar looks the same at both ends\n");

    ok(GetScrollBarInfo(Wnd, OBJID_HSCROLL, &Info), "GetScrollBarInfo failed, error %lu\n", GetLastError());
    Thumb.x = Info.rcScrollBar.left + (Info.xyThumbTop + Info.xyThumbBottom) / 2;
    Thumb.y = (Info.rcScrollBar.top + Info.rcScrollBar.bottom) / 2;
    Target.x = Info.rcScrollBar.right + 40;
    Target.y = Thumb.y;
    ScreenToClient(Wnd, &Target);

    /* The owner sets the position only when the drag ends, and to a place of its own choice */
    PostMessageA(Wnd, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(Target.x, Target.y));
    PostMessageA(Wnd, WM_LBUTTONUP, 0, MAKELPARAM(Target.x, Target.y));
    SetTimer(Wnd, DRAG_TIMER, 3000, NULL);
    DragPositions = 0;
    Dragging = TRUE;
    SendMessageA(Wnd, WM_NCLBUTTONDOWN, HTHSCROLL, MAKELPARAM(Thumb.x, Thumb.y));
    Dragging = FALSE;
    KillTimer(Wnd, DRAG_TIMER);

    Pos = GetScrollPos(Wnd, SB_HORZ);
    ok(DragPositions == 1, "%d SB_THUMBPOSITION\n", DragPositions);
    ok(Pos == DRAG_END_POSITION, "Position %d after the drag\n", Pos);
    ReadBar(Wnd, SB_HORZ, AfterDrag);
    ok(memcmp(AfterDrag, AtEnd, Count * sizeof(COLORREF)) == 0, "The bar does not show the position set at the end of the drag\n");

    DestroyWindow(Wnd);
    Pump();
    PaintMessages = 0;
}

START_TEST(ScrollBarValueRedraw)
{
    WNDCLASSA Class = { 0 };
    HWND Parent;

    Class.lpfnWndProc = ScrollWndProc;
    Class.lpszClassName = "ScrollBarValueRedrawTest";
    Class.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    Class.hInstance = GetModuleHandleA(NULL);
    ok(RegisterClassA(&Class) != 0, "RegisterClassA failed, error %lu\n", GetLastError());

    TestBar("top-level horizontal", WS_OVERLAPPEDWINDOW, WS_EX_TOPMOST, NULL, SB_HORZ);
    TestBar("top-level vertical", WS_OVERLAPPEDWINDOW, WS_EX_TOPMOST, NULL, SB_VERT);
    TestThumbDrag();

    Parent = CreateWindowExA(WS_EX_TOPMOST, "static", "parent", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 20, 20, 420, 380, NULL, NULL, NULL, NULL);
    ok(Parent != NULL, "CreateWindowExA failed, error %lu\n", GetLastError());
    Pump();
    TestBar("child horizontal", WS_CHILD | WS_BORDER, 0, Parent, SB_HORZ);
    TestBar("child vertical", WS_CHILD | WS_BORDER, 0, Parent, SB_VERT);
    DestroyWindow(Parent);

    UnregisterClassA("ScrollBarValueRedrawTest", GetModuleHandleA(NULL));
}
