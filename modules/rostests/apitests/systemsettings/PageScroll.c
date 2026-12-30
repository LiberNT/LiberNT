/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A page that scrolls never shows a control away from its row
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>

static BOOL RefuseScroll;

static int
ScrollOrRefuse(HWND Hwnd, int X, int Y, const RECT *Scrolled, const RECT *Clip, HRGN Region, RECT *Update, UINT Flags)
{
    return RefuseScroll ? ERROR : ScrollWindowEx(Hwnd, X, Y, Scrolled, Clip, Region, Update, Flags);
}

#define ScrollWindowEx ScrollOrRefuse
#include "scrollpage.c"
#undef ScrollWindowEx

#define WIDTH 200
#define HEADER 40
#define VIEW 200
#define ROW 40
#define ROWS 20
#define CONTROL_LEFT 100
#define CONTROL_TOP 10
#define CONTROL_SIZE 20
#define HEADER_COLOR RGB(1, 2, 3)
#define ROW_COLOR(Row) RGB(40 + (Row) * 8, (Row) == Changed ? 100 : 0, 200)
#define CONTROL_COLOR(Row) RGB(40 + (Row) * 8, 200, 0)

static HWND Window, Controls[ROWS];
static const RECT Page = { 0, HEADER, WIDTH, HEADER + VIEW };
static int Scroll, Previous, Changed = -1;
static UINT Looks, Astray, Paints[ROWS], Moves[ROWS];
static RECT Painted;
static HDC PictureDc;
static DWORD *Picture;

static void
FillPart(HDC Dc, int Left, int Top, int Right, int Bottom, COLORREF Color)
{
    RECT Part = { Left, Top, Right, Bottom };
    HBRUSH Brush = CreateSolidBrush(Color);

    FillRect(Dc, &Part, Brush);
    DeleteObject(Brush);
}

static BOOL
IsInside(int Row, int Position)
{
    int Top = Row * ROW - Position;

    return Top >= 0 && Top + ROW <= VIEW;
}

/* What the window shows, its controls included, wherever they are */
static void
TakePicture(void)
{
    HDC Dc = GetDCEx(Window, NULL, DCX_CACHE);

    GdiFlush();
    ZeroMemory(Picture, WIDTH * (HEADER + VIEW) * sizeof(*Picture));
    if (!Dc || !BitBlt(PictureDc, 0, 0, WIDTH, HEADER + VIEW, Dc, 0, 0, SRCCOPY))
        ok(FALSE, "At %d: no picture could be taken of the window: %lu\n", Scroll, GetLastError());
    GdiFlush();
    if (Dc)
        ReleaseDC(Window, Dc);
}

static BOOL
IsShown(int X, int Y, COLORREF Color)
{
    return (Picture[Y * WIDTH + X] & 0xFFFFFF) == (DWORD)(GetRValue(Color) << 16 | GetGValue(Color) << 8 | GetBValue(Color));
}

static BOOL
IsLineRight(int Y)
{
    int Line = Y - HEADER + Scroll, Row = Line / ROW, In = Line % ROW;
    BOOL Control = In >= CONTROL_TOP && In < CONTROL_TOP + CONTROL_SIZE;

    if (Y < HEADER)
        return IsShown(10, Y, HEADER_COLOR) && IsShown(CONTROL_LEFT + CONTROL_SIZE / 2, Y, HEADER_COLOR);
    return IsShown(10, Y, ROW_COLOR(Row)) &&
           IsShown(CONTROL_LEFT + CONTROL_SIZE / 2, Y, Control ? CONTROL_COLOR(Row) : ROW_COLOR(Row));
}

/* What was in view and still is has to be in its new place at every moment, a row and its control together */
static void
Look(void)
{
    int Y;

    TakePicture();
    for (Y = 0; Y < HEADER + VIEW; Y++)
    {
        int Before = Y + Scroll - Previous;

        if (Y >= HEADER && (Before < HEADER || Before >= HEADER + VIEW))
            continue;
        Looks += Y >= HEADER;
        if (!IsLineRight(Y))
            Astray++;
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
    if (Message == WM_WINDOWPOSCHANGING)
        Moves[Row]++;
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

static SCROLL_CHILD Children[ROWS];

static void
ScrollTo(int Position)
{
    int Row;

    Previous = Scroll;
    Scroll = Position;
    Looks = Astray = 0;
    SetRectEmpty(&Painted);
    ZeroMemory(Paints, sizeof(Paints));
    for (Row = 0; Row < ROWS; Row++)
    {
        Children[Row].Window = Controls[Row];
        SetRect(&Children[Row].Place, CONTROL_LEFT, HEADER + Row * ROW + CONTROL_TOP - Position, CONTROL_LEFT + CONTROL_SIZE,
                HEADER + Row * ROW + CONTROL_TOP + CONTROL_SIZE - Position);
    }
    SettingsScrollPage(Window, &Page, Position - Previous, Children, ROWS, TRUE);
    Look();
    Settle();
    Look();
}

/* The final picture, wherever it came from */
static void
CheckPicture(BOOL Stopped)
{
    UINT Wrong = 0;
    int Row, Y;

    TakePicture();
    for (Y = 0; Y < HEADER + VIEW; Y++)
    {
        if (!IsLineRight(Y))
            Wrong++;
    }
    ok(Wrong == 0, "At %d: %u lines of the window are wrong\n", Scroll, Wrong);
    for (Row = 0; Row < ROWS; Row++)
    {
        RECT Place, Expected, Visible, Region;
        BOOL Shown;

        SetRect(&Expected, CONTROL_LEFT, HEADER + Row * ROW + CONTROL_TOP - Scroll, CONTROL_LEFT + CONTROL_SIZE,
                HEADER + Row * ROW + CONTROL_TOP + CONTROL_SIZE - Scroll);
        GetWindowRect(Controls[Row], &Place);
        MapWindowPoints(NULL, Window, (POINT *)&Place, 2);
        Shown = IntersectRect(&Visible, &Expected, &Page);
        ok(!!(GetWindowLongW(Controls[Row], GWL_STYLE) & WS_VISIBLE) == Shown, "At %d: control %d shown %d\n", Scroll, Row,
           !Shown);
        if (Shown || Stopped)
            ok(EqualRect(&Place, &Expected), "At %d: control %d is at %s\n", Scroll, Row, wine_dbgstr_rect(&Place));
        if (!Shown)
            continue;
        OffsetRect(&Visible, -Expected.left, -Expected.top);
        ok(GetWindowRgnBox(Controls[Row], &Region) == SIMPLEREGION && EqualRect(&Region, &Visible),
           "At %d: control %d is clipped to %s\n", Scroll, Row, wine_dbgstr_rect(&Region));
    }
}

START_TEST(PageScroll)
{
    static const int Steps[] = { 21, 35, 36, 80, 60, 7, 0, 160, 600, 0 };
    BITMAPINFO Bits = { { sizeof(BITMAPINFOHEADER), WIDTH, -(HEADER + VIEW), 1, 32, BI_RGB } };
    WNDCLASSW Class = { 0 };
    HBITMAP Bitmap;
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
    PictureDc = CreateCompatibleDC(NULL);
    Bitmap = CreateDIBSection(PictureDc, &Bits, DIB_RGB_COLORS, (void **)&Picture, NULL, 0);
    ok(Bitmap != NULL, "CreateDIBSection failed: %lu\n", GetLastError());
    if (!Bitmap)
        return;
    SelectObject(PictureDc, Bitmap);

    /* The first call puts every control in its place */
    Scroll = VIEW * 2;
    ScrollTo(0);
    ShowWindow(Window, SW_SHOWNOACTIVATE);
    Settle();
    CheckPicture(FALSE);

    for (Step = 0; Step < _countof(Steps); Step++)
    {
        int Distance = Steps[Step] - Scroll;
        UINT Repainted = 0, Moved = 0;
        BOOL Hidden[ROWS];

        for (Row = 0; Row < ROWS; Row++)
            Hidden[Row] = !(GetWindowLongW(Controls[Row], GWL_STYLE) & WS_VISIBLE);
        ZeroMemory(Moves, sizeof(Moves));
        ScrollTo(Steps[Step]);
        for (Row = 0; Row < ROWS; Row++)
        {
            if (Hidden[Row] && !(GetWindowLongW(Controls[Row], GWL_STYLE) & WS_VISIBLE) && Moves[Row])
                Moved++;
        }
        ok(Moved == 0, "To %d: %u controls that stayed out of view were moved\n", Scroll, Moved);
        if (abs(Distance) < VIEW)
        {
            RECT Fresh = { 0, HEADER, WIDTH, HEADER + abs(Distance) };

            if (Distance > 0)
                OffsetRect(&Fresh, 0, VIEW - Distance);
            ok(EqualRect(&Painted, &Fresh), "To %d: painted %s instead of %s\n", Scroll, wine_dbgstr_rect(&Painted),
               wine_dbgstr_rect(&Fresh));
        }
        if (abs(Distance) < VIEW - ROW)
            ok(Looks != 0, "To %d: nothing was looked at\n", Scroll);
        ok(Astray == 0, "To %d: %u of %u looks found a line of a row or its control out of place\n", Scroll, Astray, Looks);
        for (Row = 0; Row < ROWS; Row++)
        {
            if (abs(Distance) < VIEW && IsInside(Row, Previous) && IsInside(Row, Scroll) && Paints[Row])
                Repainted++;
        }
        ok(Repainted == 0, "To %d: %u controls that stayed in view were painted again\n", Scroll, Repainted);
        CheckPicture(FALSE);

        SetRectEmpty(&Painted);
        SettingsScrollPage(Window, &Page, 0, Children, ROWS, FALSE);
        Settle();
        ok(IsRectEmpty(&Painted), "At %d: painted %s when the page stopped\n", Scroll, wine_dbgstr_rect(&Painted));
        CheckPicture(TRUE);
    }

    /* A row that waits to be painted moves on before it is */
    Changed = 2;
    SetRect(&Waiting, 0, HEADER + Changed * ROW, WIDTH, HEADER + (Changed + 1) * ROW);
    InvalidateRect(Window, &Waiting, FALSE);
    ScrollTo(55);
    CheckPicture(FALSE);

    RefuseScroll = TRUE;
    ScrollTo(76);
    CheckPicture(FALSE);
    ScrollTo(33);
    CheckPicture(FALSE);
    RefuseScroll = FALSE;
    DeleteDC(PictureDc);
    DeleteObject(Bitmap);
    DestroyWindow(Window);
    UnregisterClassW(L"PageScrollPage", Class.hInstance);
    UnregisterClassW(L"PageScrollControl", Class.hInstance);
}
