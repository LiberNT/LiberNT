/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A click on a scroll bar sends the scroll codes of the part it hit and releases the mouse
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define MAX_CODES 16

static WORD Codes[MAX_CODES];
static WORD Positions[MAX_CODES];
static HWND Controls[MAX_CODES];
static UINT CodeCount;

static LRESULT CALLBACK
TrackWndProc(HWND hwnd, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_VSCROLL)
    {
        if (CodeCount < MAX_CODES)
        {
            Codes[CodeCount] = LOWORD(wParam);
            Positions[CodeCount] = HIWORD(wParam);
            Controls[CodeCount] = (HWND)lParam;
            CodeCount++;
        }
        return 0;
    }
    return DefWindowProcW(hwnd, Message, wParam, lParam);
}

static VOID
DrainMessages(VOID)
{
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Msg);
}

static VOID
CheckCodes(PCSTR What, const WORD *Expected, UINT Count, HWND Control)
{
    UINT Index;

    ok(CodeCount == Count, "%s: %u scroll codes, expected %u\n", What, CodeCount, Count);
    for (Index = 0; Index < min(CodeCount, Count); Index++)
    {
        ok(Codes[Index] == Expected[Index], "%s: code %u is %u, expected %u\n", What, Index, Codes[Index], Expected[Index]);
        ok(Controls[Index] == Control, "%s: code %u names %p, expected %p\n", What, Index, Controls[Index], Control);
    }
    ok(GetCapture() == NULL, "%s: the capture stays on %p\n", What, GetCapture());
}

static POINT
BarPoint(const SCROLLBARINFO *Info, INT Offset)
{
    POINT Point;

    Point.x = (Info->rcScrollBar.left + Info->rcScrollBar.right) / 2;
    Point.y = Info->rcScrollBar.top + Offset;
    return Point;
}

static VOID
ClickFrameBar(HWND hwnd, POINT Screen, PCSTR What, const WORD *Expected, UINT Count)
{
    POINT Client = Screen;

    DrainMessages();
    CodeCount = 0;
    ScreenToClient(hwnd, &Client);
    ok(PostMessageW(hwnd, WM_LBUTTONUP, 0, MAKELPARAM(Client.x, Client.y)), "%s: PostMessageW failed %lu\n", What, GetLastError());
    SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTVSCROLL, MAKELPARAM(Screen.x, Screen.y));
    CheckCodes(What, Expected, Count, NULL);
}

static VOID
ClickControl(HWND Control, POINT Screen, PCSTR What, const WORD *Expected, UINT Count)
{
    POINT Client = Screen;

    DrainMessages();
    CodeCount = 0;
    ScreenToClient(Control, &Client);
    ok(PostMessageW(Control, WM_LBUTTONUP, 0, MAKELPARAM(Client.x, Client.y)), "%s: PostMessageW failed %lu\n", What, GetLastError());
    SendMessageW(Control, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(Client.x, Client.y));
    CheckCodes(What, Expected, Count, Control);
}

START_TEST(ScrollBarTracking)
{
    static const WORD Line[] = { SB_LINEDOWN, SB_ENDSCROLL };
    static const WORD LineUp[] = { SB_LINEUP, SB_ENDSCROLL };
    static const WORD Page[] = { SB_PAGEDOWN, SB_ENDSCROLL };
    static const WORD Thumb[] = { SB_THUMBTRACK, SB_THUMBPOSITION, SB_ENDSCROLL };
    WNDCLASSW WndClass = { 0 };
    SCROLLINFO Scroll = { sizeof(Scroll), SIF_RANGE | SIF_PAGE | SIF_POS, 0, 100, 10, 0 };
    SCROLLBARINFO Info = { sizeof(Info) };
    HMODULE UxTheme = LoadLibraryW(L"uxtheme.dll");
    BOOL (WINAPI *pIsAppThemed)(VOID) = UxTheme ? (PVOID)GetProcAddress(UxTheme, "IsAppThemed") : NULL;
    HWND hwnd, Control;
    UINT Index;

    trace("themed %d\n", pIsAppThemed ? pIsAppThemed() : -1);

    WndClass.lpfnWndProc = TrackWndProc;
    WndClass.hInstance = GetModuleHandleW(NULL);
    WndClass.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    WndClass.lpszClassName = L"ScrollBarTracking";
    ok(RegisterClassW(&WndClass) != 0, "RegisterClassW failed %lu\n", GetLastError());
    hwnd = CreateWindowExW(0, L"ScrollBarTracking", L"ScrollBarTracking", WS_OVERLAPPEDWINDOW | WS_VSCROLL | WS_VISIBLE,
                           40, 40, 300, 300, NULL, NULL, WndClass.hInstance, NULL);
    ok(hwnd != NULL, "CreateWindowExW failed %lu\n", GetLastError());
    if (hwnd == NULL)
        return;
    SetScrollInfo(hwnd, SB_VERT, &Scroll, TRUE);
    UpdateWindow(hwnd);
    DrainMessages();

    ok(GetScrollBarInfo(hwnd, OBJID_VSCROLL, &Info), "GetScrollBarInfo failed %lu\n", GetLastError());
    ok(Info.dxyLineButton > 0 && Info.xyThumbBottom > Info.xyThumbTop, "bar: button %d, thumb %d-%d\n",
       Info.dxyLineButton, Info.xyThumbTop, Info.xyThumbBottom);
    ok(Info.rgstate[3] == 0, "the thumb is %#lx\n", Info.rgstate[3]);
    if (Info.dxyLineButton > 0 && Info.xyThumbBottom > Info.xyThumbTop)
    {
        INT Length = Info.rcScrollBar.bottom - Info.rcScrollBar.top;

        ClickFrameBar(hwnd, BarPoint(&Info, Length - Info.dxyLineButton / 2), "frame down arrow", Line, ARRAYSIZE(Line));
        ClickFrameBar(hwnd, BarPoint(&Info, Info.dxyLineButton / 2), "frame up arrow", LineUp, ARRAYSIZE(LineUp));
        ClickFrameBar(hwnd, BarPoint(&Info, (Info.xyThumbBottom + Length - Info.dxyLineButton) / 2), "frame page below the thumb",
                      Page, ARRAYSIZE(Page));
        ClickFrameBar(hwnd, BarPoint(&Info, (Info.xyThumbTop + Info.xyThumbBottom) / 2), "frame thumb", Thumb, ARRAYSIZE(Thumb));
        for (Index = 0; Index < min(CodeCount, ARRAYSIZE(Thumb)); Index++)
            ok(Positions[Index] == 0, "frame thumb: code %u carries position %u\n", Index, Positions[Index]);
    }

    Control = CreateWindowExW(0, L"SCROLLBAR", NULL, WS_CHILD | WS_VISIBLE | SBS_VERT, 10, 10, 20, 200, hwnd, NULL,
                              WndClass.hInstance, NULL);
    ok(Control != NULL, "the scroll bar control was not created %lu\n", GetLastError());
    if (Control != NULL)
    {
        SetScrollInfo(Control, SB_CTL, &Scroll, TRUE);
        UpdateWindow(Control);
        DrainMessages();
        Info.cbSize = sizeof(Info);
        ok(GetScrollBarInfo(Control, OBJID_CLIENT, &Info), "GetScrollBarInfo of the control failed %lu\n", GetLastError());
        if (Info.dxyLineButton > 0 && Info.xyThumbBottom > Info.xyThumbTop)
        {
            INT Length = Info.rcScrollBar.bottom - Info.rcScrollBar.top;

            ClickControl(Control, BarPoint(&Info, Length - Info.dxyLineButton / 2), "control down arrow", Line, ARRAYSIZE(Line));
            ClickControl(Control, BarPoint(&Info, (Info.xyThumbBottom + Length - Info.dxyLineButton) / 2),
                         "control page below the thumb", Page, ARRAYSIZE(Page));
            ClickControl(Control, BarPoint(&Info, (Info.xyThumbTop + Info.xyThumbBottom) / 2), "control thumb", Thumb,
                         ARRAYSIZE(Thumb));
        }
        else
        {
            ok(0, "control bar: button %d, thumb %d-%d\n", Info.dxyLineButton, Info.xyThumbTop, Info.xyThumbBottom);
        }
    }

    DestroyWindow(hwnd);
    UnregisterClassW(L"ScrollBarTracking", WndClass.hInstance);
    if (UxTheme)
        FreeLibrary(UxTheme);
}
