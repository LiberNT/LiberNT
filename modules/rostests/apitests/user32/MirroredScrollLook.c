/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the look of scroll bars in mirrored windows against those in plain ones
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define CX 200
#define CY 200

typedef HRESULT (WINAPI *SET_WINDOW_THEME)(HWND, LPCWSTR, LPCWSTR);

static HDC MemoryDc;
static DWORD *Bits, Shots[2][CX * CY];
static RECT Bars[2];

static LRESULT CALLBACK
Procedure(HWND Window, UINT Message, WPARAM Wide, LPARAM Long)
{
    /* the bar looks the same wherever the mouse is */
    if (Message == WM_NCMOUSEMOVE || Message == WM_NCHITTEST)
        return 0;
    return DefWindowProcW(Window, Message, Wide, Long);
}

static void
Shoot(int Index, HWND Window, int Bar)
{
    SCROLLBARINFO Info = { sizeof(Info) };
    HDC Dc = GetWindowDC(Window);
    RECT Frame;

    SetLayout(Dc, 0);
    ok(BitBlt(MemoryDc, 0, 0, CX, CY, Dc, 0, 0, SRCCOPY), "no copy, error %lu\n", GetLastError());
    ReleaseDC(Window, Dc);
    GdiFlush();
    memcpy(Shots[Index], Bits, sizeof(Shots[Index]));
    ok(GetScrollBarInfo(Window, Bar == SB_VERT ? OBJID_VSCROLL : OBJID_HSCROLL, &Info), "no scroll bar\n");
    GetWindowRect(Window, &Frame);
    OffsetRect(&Info.rcScrollBar, -Frame.left, -Frame.top);
    Bars[Index] = Info.rcScrollBar;
}

static void
Compare(const char *Name, const char *Step, int Bar, BOOL Themed, BOOL Even)
{
    int x, y, Width = Bars[0].right - Bars[0].left, Same = 0, Turned = 0;

    ok(Width == Bars[1].right - Bars[1].left && Bars[0].top == Bars[1].top && Bars[0].bottom == Bars[1].bottom,
       "%s, %s: the bar is %s, not %s\n", Name, Step, wine_dbgstr_rect(&Bars[1]), wine_dbgstr_rect(&Bars[0]));
    if (Width != Bars[1].right - Bars[1].left)
        return;
    for (y = Bars[0].top; y < Bars[0].bottom; y++)
    {
        for (x = 0; x < Width; x++)
        {
            DWORD Pixel = Shots[1][y * CX + Bars[1].left + x];

            Same += ((Pixel ^ Shots[0][y * CX + Bars[0].left + x]) & 0xffffff) != 0;
            Turned += ((Pixel ^ Shots[0][y * CX + Bars[0].right - 1 - x]) & 0xffffff) != 0;
        }
    }
    trace("%s, %s: %d pixels differ from the bar as it is, %d from the bar turned around\n", Name, Step, Same, Turned);
    /* the classic track is a pattern that starts elsewhere */
    if (!Themed)
        return;
    if (Bar == SB_VERT)
        ok(Same == 0, "%s, %s: %d pixels are not those of the bar of a plain window\n", Name, Step, Same);
    else if (!Even)
        ok(Turned < Same, "%s, %s: the bar is not turned around, %d and %d pixels differ\n", Name, Step, Turned, Same);
}

START_TEST(MirroredScrollLook)
{
    static const struct { const char *Name; int Max; UINT Page; int Position; } Steps[] =
    {
        { "start", 100, 10, 0 }, { "middle", 100, 30, 35 }, { "end", 100, 10, 91 }, { "disabled", 0, 0, 0 },
    };
    BITMAPINFO Info = { { sizeof(Info.bmiHeader), CX, -CY, 1, 32, BI_RGB } };
    SET_WINDOW_THEME SetTheme = (SET_WINDOW_THEME)GetProcAddress(LoadLibraryW(L"uxtheme.dll"), "SetWindowTheme");
    WNDCLASSW Class = { 0 };
    HBITMAP Bitmap = CreateDIBSection(NULL, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
    HGDIOBJ Old;
    unsigned i, j, k;

    ok(Bitmap != NULL && SetTheme != NULL, "no bitmap or theme function\n");
    if (!Bitmap || !SetTheme)
        return;
    MemoryDc = CreateCompatibleDC(NULL);
    Old = SelectObject(MemoryDc, Bitmap);
    Class.lpfnWndProc = Procedure;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hbrBackground = GetStockObject(WHITE_BRUSH);
    Class.lpszClassName = L"MirroredScrollLook";
    ok(RegisterClassW(&Class), "no class, error %lu\n", GetLastError());
    for (i = 0; i < 8; i++)
    {
        int Bar = (i & 1) ? SB_VERT : SB_HORZ;

        for (j = 0; j < _countof(Steps); j++)
        {
            char Name[40];

            for (k = 0; k < 2; k++)
            {
                SCROLLINFO Scroll = { sizeof(Scroll), SIF_ALL | SIF_DISABLENOSCROLL, 0, Steps[j].Max, Steps[j].Page, Steps[j].Position };
                HWND Window = CreateWindowExW((k ? WS_EX_LAYOUTRTL : 0) | WS_EX_CLIENTEDGE | WS_EX_TOPMOST | WS_EX_NOACTIVATE, Class.lpszClassName, NULL,
                                              WS_POPUP | ((i & 4) ? WS_HSCROLL | WS_VSCROLL : Bar == SB_VERT ? WS_VSCROLL : WS_HSCROLL), 50, 50, CX, CY, NULL, NULL, NULL, NULL);

                if (i & 2)
                    SetTheme(Window, L"", L"");
                if (i & 4)
                    SetScrollInfo(Window, SB_HORZ + SB_VERT - Bar, &Scroll, FALSE);
                SetScrollInfo(Window, Bar, &Scroll, FALSE);
                ShowWindow(Window, SW_SHOWNOACTIVATE);
                RedrawWindow(Window, NULL, NULL, RDW_INVALIDATE | RDW_FRAME | RDW_ERASE | RDW_UPDATENOW);
                Shoot(k, Window, Bar);
                DestroyWindow(Window);
            }
            sprintf(Name, "%s, %s bar%s", (i & 2) ? "classic" : "themed", Bar == SB_VERT ? "vertical" : "horizontal", (i & 4) ? " of two" : "");
            Compare(Name, Steps[j].Name, Bar, !(i & 2), Steps[j].Max == 0);
        }
    }
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
    SelectObject(MemoryDc, Old);
    DeleteDC(MemoryDc);
    DeleteObject(Bitmap);
}
