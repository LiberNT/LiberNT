/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A page that scrolls never shows a control away from its row
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include "scrollpage.h"

#define WIDTH 200
#define HEADER 40
#define VIEW 200
#define ROW 40
#define ROWS 20
#define CONTROL_LEFT 100
#define CONTROL_SIZE 20
#define HEADER_COLOR RGB(1, 2, 3)
#define ROW_COLOR(Row) RGB(40 + (Row) * 8, (Row) == Changed ? 100 : 0, 200)
#define CONTROL_COLOR(Row) RGB(40 + (Row) * 8, 200, 0)

static HWND Window, Controls[ROWS];
static const RECT Page = { 0, HEADER, WIDTH, HEADER + VIEW };
static int Scroll, Previous, Changed = -1;
static UINT Looks, Astray, Paints[ROWS];
static RECT Painted;

static void
FillPart(HDC Dc, int Left, int Top, int Right, int Bottom, COLORREF Color)
{
    RECT Part = { Left, Top, Right, Bottom };
    HBRUSH Brush = CreateSolidBrush(Color);

    FillRect(Dc, &Part, Brush);
    DeleteObject(Brush);
}

static COLORREF
PixelOf(HWND Of, int X, int Y)
{
    HDC Dc = GetDC(Of);
    COLORREF Color = GetPixel(Dc, X, Y);

    ReleaseDC(Of, Dc);
    return Color;
}

static BOOL
IsInside(int Row, int Position)
{
    int Top = Row * ROW - Position;

    return Top >= 0 && Top + ROW <= VIEW;
}

/* What the screen would show now: rows that were in view and still are have to come with their controls */
static void
Look(void)
{
    int Row;

    for (Row = 0; Row < ROWS; Row++)
    {
        int Top = HEADER + Row * ROW - Scroll;
        COLORREF Control;

        if (!IsInside(Row, Previous) || !IsInside(Row, Scroll))
            continue;
        Looks++;
        Control = PixelOf(Controls[Row], CONTROL_SIZE / 2, 1);
        if (PixelOf(Window, 10, Top + 1) != ROW_COLOR(Row) || PixelOf(Window, 10, Top + ROW - 1) != ROW_COLOR(Row) ||
            Control != CONTROL_COLOR(Row) || PixelOf(Controls[Row], CONTROL_SIZE / 2, CONTROL_SIZE - 1) != Control)
        {
            Astray++;
        }
    }
}

static LRESULT CALLBACK
PageProc(HWND Hwnd, UINT Message, WPARAM WParam, LPARAM LParam)
{
    PAINTSTRUCT Paint;
    int Row;

    if (Message == WM_ERASEBKGND)
        return 1;
    if (Message != WM_PAINT)
        return DefWindowProcW(Hwnd, Message, WParam, LParam);
    Look();
    BeginPaint(Hwnd, &Paint);
    UnionRect(&Painted, &Painted, &Paint.rcPaint);
    for (Row = 0; Row < ROWS; Row++)
    {
        int Top = HEADER + Row * ROW - Scroll;

        if (Top + ROW > HEADER && Top < HEADER + VIEW)
            FillPart(Paint.hdc, 0, Top, WIDTH, Top + ROW, ROW_COLOR(Row));
    }
    FillPart(Paint.hdc, 0, 0, WIDTH, HEADER, HEADER_COLOR);
    EndPaint(Hwnd, &Paint);
    Look();
    return 0;
}

static LRESULT CALLBACK
ControlProc(HWND Hwnd, UINT Message, WPARAM WParam, LPARAM LParam)
{
    PAINTSTRUCT Paint;
    int Row = (int)GetWindowLongPtrW(Hwnd, GWLP_ID);

    if (Message == WM_ERASEBKGND)
        return 1;
    if (Message != WM_PAINT)
        return DefWindowProcW(Hwnd, Message, WParam, LParam);
    Look();
    BeginPaint(Hwnd, &Paint);
    FillPart(Paint.hdc, 0, 0, CONTROL_SIZE, CONTROL_SIZE, CONTROL_COLOR(Row));
    EndPaint(Hwnd, &Paint);
    Paints[Row]++;
    Look();
    return 0;
}

static void
Settle(void)
{
    MSG Message;

    RedrawWindow(Window, NULL, NULL, RDW_UPDATENOW | RDW_ALLCHILDREN);
    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
}

static void
ScrollTo(int Position)
{
    SCROLL_CHILD Children[ROWS];
    int Row;

    Previous = Scroll;
    Scroll = Position;
    Looks = Astray = 0;
    SetRectEmpty(&Painted);
    ZeroMemory(Paints, sizeof(Paints));
    for (Row = 0; Row < ROWS; Row++)
    {
        Children[Row].Window = Controls[Row];
        SetRect(&Children[Row].Place, CONTROL_LEFT, HEADER + Row * ROW + 10 - Position, CONTROL_LEFT + CONTROL_SIZE,
                HEADER + Row * ROW + 10 + CONTROL_SIZE - Position);
    }
    SettingsScrollPage(Window, &Page, Position - Previous, Children, ROWS);
    Look();
    Settle();
    Look();
}

/* The final picture, wherever it came from */
static void
CheckPicture(void)
{
    UINT Wrong = 0;
    int Row, Y;

    for (Y = 0; Y < HEADER + VIEW; Y++)
    {
        int In = Y - HEADER + Scroll;
        COLORREF Expected = Y < HEADER ? HEADER_COLOR : ROW_COLOR(In / ROW);

        if (PixelOf(Window, 10, Y) != Expected)
            Wrong++;
    }
    ok(Wrong == 0, "At %d: %u lines of the page are wrong\n", Scroll, Wrong);
    for (Row = 0; Row < ROWS; Row++)
    {
        RECT Place, Expected, Visible, Region;
        BOOL Shown;

        SetRect(&Expected, CONTROL_LEFT, HEADER + Row * ROW + 10 - Scroll, CONTROL_LEFT + CONTROL_SIZE,
                HEADER + Row * ROW + 10 + CONTROL_SIZE - Scroll);
        GetWindowRect(Controls[Row], &Place);
        MapWindowPoints(NULL, Window, (POINT *)&Place, 2);
        ok(EqualRect(&Place, &Expected), "At %d: control %d is at %s\n", Scroll, Row, wine_dbgstr_rect(&Place));
        Shown = IntersectRect(&Visible, &Expected, &Page);
        ok(!!(GetWindowLongW(Controls[Row], GWL_STYLE) & WS_VISIBLE) == Shown, "At %d: control %d shown %d\n", Scroll, Row,
           !Shown);
        if (!Shown)
            continue;
        OffsetRect(&Visible, -Expected.left, -Expected.top);
        ok(GetWindowRgnBox(Controls[Row], &Region) == SIMPLEREGION && EqualRect(&Region, &Visible),
           "At %d: control %d is clipped to %s\n", Scroll, Row, wine_dbgstr_rect(&Region));
        for (Y = Visible.top, Wrong = 0; Y < Visible.bottom; Y++)
        {
            if (PixelOf(Controls[Row], CONTROL_SIZE / 2, Y) != CONTROL_COLOR(Row))
                Wrong++;
        }
        ok(Wrong == 0, "At %d: %u lines of control %d are wrong\n", Scroll, Wrong, Row);
    }
}

START_TEST(PageScroll)
{
    static const int Steps[] = { 21, 35, 36, 80, 60, 7, 0, 160, 600, 0 };
    WNDCLASSW Class = { 0 };
    RECT Waiting;
    UINT Step;
    int Row;

    SetProcessDPIAware();
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpfnWndProc = PageProc;
    Class.lpszClassName = L"PageScrollPage";
    RegisterClassW(&Class);
    Class.lpfnWndProc = ControlProc;
    Class.lpszClassName = L"PageScrollControl";
    RegisterClassW(&Class);
    Window = CreateWindowExW(WS_EX_TOPMOST, L"PageScrollPage", L"", WS_POPUP | WS_CLIPCHILDREN, 20, 20, WIDTH, HEADER + VIEW,
                             NULL, NULL, Class.hInstance, NULL);
    ok(Window != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    for (Row = 0; Row < ROWS; Row++)
    {
        Controls[Row] = CreateWindowExW(0, L"PageScrollControl", L"", WS_CHILD | WS_CLIPSIBLINGS, 0, 0, CONTROL_SIZE,
                                        CONTROL_SIZE, Window, (HMENU)(LONG_PTR)Row, Class.hInstance, NULL);
    }
    /* The first call puts every control in its place */
    Scroll = VIEW * 2;
    ScrollTo(0);
    ShowWindow(Window, SW_SHOWNOACTIVATE);
    Settle();
    CheckPicture();

    for (Step = 0; Step < _countof(Steps); Step++)
    {
        int Distance = Steps[Step] - Scroll;
        UINT Repainted = 0;

        ScrollTo(Steps[Step]);
        if (abs(Distance) < VIEW - ROW)
            ok(Looks != 0, "To %d: nothing was looked at\n", Scroll);
        ok(Astray == 0, "To %d: %u of %u looks found a row without its control\n", Scroll, Astray, Looks);
        for (Row = 0; Row < ROWS; Row++)
        {
            if (abs(Distance) < VIEW && IsInside(Row, Previous) && IsInside(Row, Scroll) && Paints[Row])
                Repainted++;
        }
        ok(Repainted == 0, "To %d: %u controls that stayed in view were painted again\n", Scroll, Repainted);
        CheckPicture();
    }

    /* A row that waits to be painted moves on before it is */
    Changed = 2;
    SetRect(&Waiting, 0, HEADER + Changed * ROW, WIDTH, HEADER + (Changed + 1) * ROW);
    InvalidateRect(Window, &Waiting, FALSE);
    ScrollTo(55);
    CheckPicture();
    DestroyWindow(Window);
    UnregisterClassW(L"PageScrollPage", Class.hInstance);
    UnregisterClassW(L"PageScrollControl", Class.hInstance);
}
