/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a theme without scroll arrows gives the whole bar to the track and keeps its minimum thumb
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <libernt/lntspi.h>

static UINT s_LastScroll;

static LRESULT CALLBACK
ScrollParentProc(HWND hwnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    if ((Msg == WM_VSCROLL || Msg == WM_HSCROLL) && LOWORD(wParam) != SB_ENDSCROLL)
        s_LastScroll = LOWORD(wParam);
    return DefWindowProcW(hwnd, Msg, wParam, lParam);
}

/* The button-up is queued first, so the tracking loop the button-down enters ends at once */
static UINT
ClickControl(HWND Control, INT X, INT Y)
{
    s_LastScroll = (UINT)-1;
    PostMessageW(Control, WM_LBUTTONUP, 0, MAKELPARAM(X, Y));
    SendMessageW(Control, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(X, Y));
    return s_LastScroll;
}

static UINT
ClickNonClientBar(HWND Window, INT X, INT Y)
{
    POINT Client, Screen;
    RECT Rect;

    GetWindowRect(Window, &Rect);
    Screen.x = Rect.left + X;
    Screen.y = Rect.top + Y;
    Client = Screen;
    ScreenToClient(Window, &Client);
    s_LastScroll = (UINT)-1;
    PostMessageW(Window, WM_LBUTTONUP, 0, MAKELPARAM(Client.x, Client.y));
    SendMessageW(Window, WM_NCLBUTTONDOWN, HTVSCROLL, MAKELPARAM(Screen.x, Screen.y));
    return s_LastScroll;
}

static VOID
SetRange(HWND Window, INT Bar, INT Pos)
{
    SCROLLINFO Info = { sizeof(Info), SIF_ALL, 0, 999, 10, Pos };

    SetScrollInfo(Window, Bar, &Info, TRUE);
}

START_TEST(LntScrollMetrics)
{
    WNDCLASSW Class = { 0, ScrollParentProc, 0, 0, GetModuleHandleW(NULL), NULL, NULL, NULL, NULL, L"LntScrollParent" };
    LNTSCROLLMETRICS Saved = { sizeof(Saved) }, Metrics = { sizeof(Metrics) };
    SCROLLBARINFO Info = { sizeof(Info) };
    HWND Window = NULL, Control = NULL;
    INT MinThumb = MulDiv(36, GetDpiForSystem(), 96), Length, Edge;
    BOOL HaveSaved;
    RECT Frame, Bar;

    HaveSaved = SystemParametersInfoW(SPI_GETLNTSCROLLMETRICS, 0, &Saved, 0);
    ok(HaveSaved, "SPI_GETLNTSCROLLMETRICS failed, error %lu\n", GetLastError());
    ok(SystemParametersInfoW(SPI_SETLNTSCROLLMETRICS, 0, &Metrics, 0), "Clearing the scroll metrics failed, error %lu\n",
       GetLastError());
    RegisterClassW(&Class);
    Window = CreateWindowExW(0, Class.lpszClassName, L"Scroll", WS_OVERLAPPEDWINDOW | WS_VSCROLL | WS_VISIBLE, 40, 40,
                             320, 320, NULL, NULL, Class.hInstance, NULL);
    Control = CreateWindowExW(0, L"SCROLLBAR", L"", WS_CHILD | WS_VISIBLE | SBS_VERT, 10, 10, 20, 200, Window, NULL,
                              Class.hInstance, NULL);
    ok(Window && Control, "The test windows could not be created\n");
    if (!Window || !Control)
        goto Done;
    SetRange(Window, SB_VERT, 500);
    SetRange(Control, SB_CTL, 500);

    ok(GetScrollBarInfo(Window, OBJID_VSCROLL, &Info) && Info.dxyLineButton == GetSystemMetrics(SM_CYVSCROLL),
       "The system scroll bar has %d px arrows instead of %d\n", Info.dxyLineButton, GetSystemMetrics(SM_CYVSCROLL));
    ok(ClickControl(Control, 10, 2) == SB_LINEUP, "A click on the system bar's top arrow sends %u instead of SB_LINEUP\n",
       s_LastScroll);
    ok(GetScrollBarInfo(Control, OBJID_CLIENT, &Info) && Info.cbSize == sizeof(Info),
       "GetScrollBarInfo on a scroll bar control leaves cbSize %lu instead of %u\n", Info.cbSize, (UINT)sizeof(Info));
    Info.cbSize = sizeof(Info);

    Metrics.bNoArrows = TRUE;
    Metrics.iMinThumb = 36;
    ok(SystemParametersInfoW(SPI_SETLNTSCROLLMETRICS, 0, &Metrics, 0), "SPI_SETLNTSCROLLMETRICS failed, error %lu\n",
       GetLastError());
    SetRange(Window, SB_VERT, 0);
    ok(GetScrollBarInfo(Window, OBJID_VSCROLL, &Info), "GetScrollBarInfo failed, error %lu\n", GetLastError());
    Length = Info.rcScrollBar.bottom - Info.rcScrollBar.top;
    ok(Info.dxyLineButton == 0 && Info.xyThumbTop == 0 && Info.xyThumbBottom == MinThumb,
       "At its first position the arrowless bar has %d px arrows and a thumb at %d-%d instead of none and 0-%d\n",
       Info.dxyLineButton, Info.xyThumbTop, Info.xyThumbBottom, MinThumb);
    SetRange(Window, SB_VERT, 990);
    ok(GetScrollBarInfo(Window, OBJID_VSCROLL, &Info) && Info.xyThumbBottom == Length &&
           Info.xyThumbTop == Length - MinThumb,
       "At its last position the arrowless thumb is at %d-%d instead of ending with the %d px bar\n", Info.xyThumbTop,
       Info.xyThumbBottom, Length);
    ok(GetScrollBarInfo(Control, OBJID_CLIENT, &Info) && Info.dxyLineButton == 0 &&
           Info.xyThumbBottom - Info.xyThumbTop == MinThumb,
       "The arrowless scroll bar control has %d px arrows and a %d px thumb instead of none and %d px\n",
       Info.dxyLineButton, Info.xyThumbBottom - Info.xyThumbTop, MinThumb);

    ok(ClickControl(Control, 10, 2) == SB_PAGEUP, "A click at the top of the arrowless control sends %u, not SB_PAGEUP\n",
       s_LastScroll);
    ok(ClickControl(Control, 10, 197) == SB_PAGEDOWN,
       "A click at the bottom of the arrowless control sends %u, not SB_PAGEDOWN\n", s_LastScroll);
    SetRange(Control, SB_CTL, 0);
    ok(ClickControl(Control, 10, 2) == SB_THUMBPOSITION || s_LastScroll == SB_THUMBTRACK,
       "A click on the thumb at the top of the arrowless control sends %u instead of moving the thumb\n", s_LastScroll);

    SetRange(Window, SB_VERT, 500);
    GetWindowRect(Window, &Frame);
    ok(GetScrollBarInfo(Window, OBJID_VSCROLL, &Info), "GetScrollBarInfo failed, error %lu\n", GetLastError());
    Bar = Info.rcScrollBar;
    OffsetRect(&Bar, -Frame.left, -Frame.top);
    Edge = (Bar.left + Bar.right) / 2;
    ok(ClickNonClientBar(Window, Edge, Bar.top + 2) == SB_PAGEUP,
       "A click at the top of the arrowless window bar sends %u, not SB_PAGEUP\n", s_LastScroll);
    ok(ClickNonClientBar(Window, Edge, Bar.bottom - 3) == SB_PAGEDOWN,
       "A click at the bottom of the arrowless window bar sends %u, not SB_PAGEDOWN\n", s_LastScroll);

    Metrics.iMinThumb = LNT_SCROLL_THUMB_MAX + 1;
    SetLastError(0xdeadbeef);
    ok(!SystemParametersInfoW(SPI_SETLNTSCROLLMETRICS, 0, &Metrics, 0) && GetLastError() == ERROR_INVALID_PARAMETER,
       "A minimum thumb over %d px was accepted, error %lu\n", LNT_SCROLL_THUMB_MAX, GetLastError());

    ZeroMemory(&Metrics, sizeof(Metrics));
    Metrics.cbSize = sizeof(Metrics);
    ok(SystemParametersInfoW(SPI_SETLNTSCROLLMETRICS, 0, &Metrics, 0), "Clearing the scroll metrics failed\n");
    SetRange(Control, SB_CTL, 500);
    ok(GetScrollBarInfo(Window, OBJID_VSCROLL, &Info) && Info.dxyLineButton == GetSystemMetrics(SM_CYVSCROLL) &&
           ClickControl(Control, 10, 2) == SB_LINEUP,
       "Without the theme metrics the arrows are not back: %d px, the top click sends %u\n", Info.dxyLineButton,
       s_LastScroll);

Done:
    if (Window)
        DestroyWindow(Window);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
    if (HaveSaved)
        SystemParametersInfoW(SPI_SETLNTSCROLLMETRICS, 0, &Saved, 0);
}
