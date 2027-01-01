/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that themed radio buttons and check boxes show their whole box, centered in the control
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wine/test.h"

#include <windows.h>
#include <commctrl.h>
#include <uxtheme.h>
#include <vssym32.h>

#define WIDTH 100
#define MAX_HEIGHT 40

typedef struct _PICTURE
{
    HDC Dc;
    HBITMAP Bitmap;
    HGDIOBJ Old;
    ULONG *Bits;
} PICTURE;

static void
ClosePicture(PICTURE *Picture)
{
    if (Picture->Old)
        SelectObject(Picture->Dc, Picture->Old);
    if (Picture->Bitmap)
        DeleteObject(Picture->Bitmap);
    if (Picture->Dc)
        DeleteDC(Picture->Dc);
    ZeroMemory(Picture, sizeof(*Picture));
}

static BOOL
OpenPicture(PICTURE *Picture)
{
    BITMAPINFO Info = { { sizeof(Info.bmiHeader), WIDTH, -MAX_HEIGHT, 1, 32 } };

    ZeroMemory(Picture, sizeof(*Picture));
    Picture->Dc = CreateCompatibleDC(NULL);
    if (Picture->Dc)
        Picture->Bitmap = CreateDIBSection(Picture->Dc, &Info, DIB_RGB_COLORS, (PVOID *)&Picture->Bits, NULL, 0);
    if (!Picture->Bitmap || !Picture->Bits)
    {
        ClosePicture(Picture);
        return FALSE;
    }
    Picture->Old = SelectObject(Picture->Dc, Picture->Bitmap);
    return TRUE;
}

static BOOL
IsInk(const PICTURE *Picture, int x, int y)
{
    return (Picture->Bits[y * WIDTH + x] & 0xFFFFFF) != 0xFF00FF;
}

static int
FirstInkRow(const PICTURE *Picture, int Columns)
{
    int x, y;

    for (y = 0; y < MAX_HEIGHT; y++)
    {
        for (x = 0; x < Columns; x++)
        {
            if (IsInk(Picture, x, y))
                return y;
        }
    }
    return -1;
}

static int
LastInkRow(const PICTURE *Picture, int Columns)
{
    int x, y;

    for (y = MAX_HEIGHT - 1; y >= 0; y--)
    {
        for (x = 0; x < Columns; x++)
        {
            if (IsInk(Picture, x, y))
                return y;
        }
    }
    return -1;
}

static int
MissingPixels(const PICTURE *Whole, const PICTURE *Shown, SIZE Size, int Top)
{
    int x, y, Missing = 0;

    for (y = 0; y < Size.cy; y++)
    {
        for (x = 0; x < Size.cx; x++)
        {
            if (IsInk(Whole, x, y) && (y + Top < 0 || y + Top >= MAX_HEIGHT || !IsInk(Shown, x, y + Top)))
                Missing++;
        }
    }
    return Missing;
}

static void
FillPicture(PICTURE *Picture)
{
    RECT Rect = { 0, 0, WIDTH, MAX_HEIGHT };
    HBRUSH Brush = CreateSolidBrush(RGB(255, 0, 255));

    FillRect(Picture->Dc, &Rect, Brush);
    DeleteObject(Brush);
}

static LRESULT CALLBACK
ParentProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    static HBRUSH Brush;
    RECT Rect;

    if (!Brush)
        Brush = CreateSolidBrush(RGB(255, 0, 255));
    if (Msg == WM_ERASEBKGND)
    {
        GetClientRect(hWnd, &Rect);
        FillRect((HDC)wParam, &Rect, Brush);
        return 1;
    }
    if (Msg == WM_CTLCOLORSTATIC || Msg == WM_CTLCOLORBTN)
    {
        SetBkMode((HDC)wParam, TRANSPARENT);
        return (LRESULT)Brush;
    }
    return DefWindowProcW(hWnd, Msg, wParam, lParam);
}

static void
ShowButton(HWND Button, PICTURE *Picture, int Height)
{
    SetWindowPos(Button, NULL, 0, 0, WIDTH, Height, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    FillPicture(Picture);
    SaveDC(Picture->Dc);
    SendMessageW(Button, WM_PRINTCLIENT, (WPARAM)Picture->Dc, PRF_CLIENT);
    RestoreDC(Picture->Dc, -1);
    GdiFlush();
}

static void
TestBox(HWND Parent, HFONT Font, PCWSTR Text, DWORD Style, int Part)
{
    DWORD Align = Style & BS_VCENTER;
    BOOL Centered = Align != BS_TOP && Align != BS_BOTTOM;
    RECT Rect = { 0, 0, WIDTH, MAX_HEIGHT };
    PICTURE Whole, Shown;
    HTHEME Theme;
    HWND Button = NULL;
    SIZE Size = { 0, 0 };
    int Height, Top, ClassicBox, Edge = -1;

    if (!OpenPicture(&Whole))
    {
        skip("No picture\n");
        return;
    }
    if (!OpenPicture(&Shown))
    {
        skip("No picture\n");
        goto Cleanup;
    }
    Button = CreateWindowW(WC_BUTTONW, Text, WS_CHILD | WS_VISIBLE | Style, 0, 0, WIDTH, MAX_HEIGHT, Parent, NULL, NULL,
                           NULL);
    ok(Button != NULL, "CreateWindowW failed, error %lu\n", GetLastError());
    if (!Button)
        goto Cleanup;
    SendMessageW(Button, WM_SETFONT, (WPARAM)Font, FALSE);
    Theme = GetWindowTheme(Button);
    ok(Theme != NULL, "No theme\n");
    if (!Theme)
        goto Cleanup;
    ok(GetThemePartSize(Theme, NULL, Part, RBS_UNCHECKEDNORMAL, &Rect, TS_DRAW, &Size) == S_OK, "No part size\n");
    ok(Size.cx > 0 && Size.cx <= WIDTH && Size.cy > 0 && Size.cy <= 24, "Part size %ldx%ld\n", Size.cx, Size.cy);
    if (Size.cx <= 0 || Size.cx > WIDTH || Size.cy <= 0 || Size.cy > 24)
        goto Cleanup;

    FillPicture(&Whole);
    SetRect(&Rect, 0, 0, Size.cx, Size.cy);
    ok(DrawThemeBackground(Theme, Whole.Dc, Part, RBS_UNCHECKEDNORMAL, &Rect, NULL) == S_OK, "No box\n");
    GdiFlush();

    for (Height = Size.cy; Height <= 32; Height++)
    {
        winetest_push_context("style %#lx height %d", Style, Height);
        ShowButton(Button, &Shown, Height);
        Top = FirstInkRow(&Shown, Size.cx);
        if (Centered)
        {
            ok(Top == (Height - Size.cy) / 2, "The %ld rows of the box start at %d\n", Size.cy, Top);
        }
        else
        {
            int Position = Align == BS_TOP ? Top : Height - LastInkRow(&Shown, Size.cx);

            if (Edge < 0)
                Edge = Position;
            else if (Align == BS_TOP)
                ok(Position == Edge, "The box starts at %d, not at %d\n", Position, Edge);
            else
                ok(Position == Edge, "The box ends %d rows above the bottom, not %d\n", Position, Edge);
        }
        if (Centered || Height >= 24)
            ok(MissingPixels(&Whole, &Shown, Size, Top) == 0, "The box at %d has %d missing pixels\n", Top,
               MissingPixels(&Whole, &Shown, Size, Top));
        winetest_pop_context();
    }

    SetWindowTheme(Button, L"", L"");
    ClassicBox = 12 * GetDpiForWindow(Button) / 96 + 1;
    if (Centered && ClassicBox <= 24)
    {
        for (Height = ClassicBox; Height <= 32; Height++)
        {
            ShowButton(Button, &Shown, Height);
            Top = FirstInkRow(&Shown, ClassicBox);
            ok(Top == (Height - ClassicBox) / 2, "style %#lx height %d: the classic box starts at %d\n", Style, Height,
               Top);
        }
    }

Cleanup:
    if (Button)
        DestroyWindow(Button);
    ClosePicture(&Shown);
    ClosePicture(&Whole);
}

START_TEST(ButtonBoxPlacement)
{
    static const struct
    {
        PCWSTR Name;
        int Height;
    } Fonts[] = { { L"Tahoma", -11 }, { L"Segoe UI", -12 } };
    static const DWORD Aligns[] = { 0, BS_VCENTER, BS_TOP, BS_BOTTOM };
    INITCOMMONCONTROLSEX Icc = { sizeof(Icc), ICC_STANDARD_CLASSES };
    WNDCLASSW Class = { 0 };
    HWND Parent;
    HFONT Font;
    ULONG i, j;

    if (!IsThemeActive())
    {
        skip("Theming is inactive\n");
        return;
    }

    ok(InitCommonControlsEx(&Icc), "InitCommonControlsEx failed\n");
    Class.lpfnWndProc = ParentProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"BoxPlacementParent";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed\n");
    Parent = CreateWindowW(Class.lpszClassName, L"", WS_POPUP | WS_VISIBLE, 100, 100, 200, 200, NULL, NULL, NULL, NULL);
    ok(Parent != NULL, "CreateWindowW failed, error %lu\n", GetLastError());

    for (i = 0; i < ARRAYSIZE(Fonts); i++)
    {
        Font = CreateFontW(Fonts[i].Height, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, 0, 0, Fonts[i].Name);
        for (j = 0; j < ARRAYSIZE(Aligns); j++)
        {
            winetest_push_context("%ls", Fonts[i].Name);
            TestBox(Parent, Font, L"Time", BS_RADIOBUTTON | Aligns[j], BP_RADIOBUTTON);
            TestBox(Parent, Font, L"Time", BS_CHECKBOX | Aligns[j], BP_CHECKBOX);
            TestBox(Parent, Font, L"", BS_RADIOBUTTON | Aligns[j], BP_RADIOBUTTON);
            TestBox(Parent, Font, L"Two\nlines", BS_RADIOBUTTON | BS_MULTILINE | Aligns[j], BP_RADIOBUTTON);
            winetest_pop_context();
        }
        DeleteObject(Font);
    }

    DestroyWindow(Parent);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
