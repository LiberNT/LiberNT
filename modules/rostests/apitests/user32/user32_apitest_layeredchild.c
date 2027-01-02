/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a layered child window blends with what its siblings and its parent show beneath it
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define STANDALONE
#include <apitest.h>
#include <wingdi.h>
#include <winuser.h>

#define PARENT_COLOR RGB(0, 160, 0)
#define PLAIN_COLOR RGB(0, 0, 160)
#define GREEN_COLOR RGB(0, 200, 0)
#define HALF_RED 0x80800000
#define HALF_BLUE 0x80000080

static COLORREF
Blend(
    _In_ ULONG Pixel,
    _In_ COLORREF Beneath)
{
    return RGB(((Pixel >> 16) & 0xff) + GetRValue(Beneath) / 2, ((Pixel >> 8) & 0xff) + GetGValue(Beneath) / 2,
               (Pixel & 0xff) + GetBValue(Beneath) / 2);
}

static BOOL
IsNear(
    _In_ INT Left,
    _In_ INT Right)
{
    return abs(Left - Right) <= 8;
}

static void
CheckPixel(
    _In_ HWND Parent,
    _In_ LONG X,
    _In_ LONG Y,
    _In_ COLORREF Expected,
    _In_ PCSTR Step)
{
    HRESULT (WINAPI *pDwmFlush)(VOID);
    HMODULE Dwm = LoadLibraryW(L"dwmapi.dll");
    POINT Point = {X, Y};
    COLORREF Color;
    MSG Message;
    HDC Screen;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
    pDwmFlush = Dwm ? (PVOID)GetProcAddress(Dwm, "DwmFlush") : NULL;
    if (pDwmFlush)
        pDwmFlush();
    if (Dwm)
        FreeLibrary(Dwm);
    ClientToScreen(Parent, &Point);
    Screen = GetDC(NULL);
    Color = GetPixel(Screen, Point.x, Point.y);
    ReleaseDC(NULL, Screen);
    ok(IsNear(GetRValue(Color), GetRValue(Expected)) && IsNear(GetGValue(Color), GetGValue(Expected)) &&
       IsNear(GetBValue(Color), GetBValue(Expected)), "%s: the pixel at %ld,%ld is %#lx instead of %#lx\n", Step, X, Y,
       Color, Expected);
}

static BOOL
PaintWindow(
    _In_ HWND Window,
    _In_ COLORREF Color)
{
    HBRUSH Brush;
    PAINTSTRUCT Paint;
    RECT Rect;

    InvalidateRect(Window, NULL, FALSE);
    if (!BeginPaint(Window, &Paint))
    {
        ok(FALSE, "BeginPaint failed, error %lu\n", GetLastError());
        return FALSE;
    }
    Brush = CreateSolidBrush(Color);
    GetClientRect(Window, &Rect);
    FillRect(Paint.hdc, &Rect, Brush);
    EndPaint(Window, &Paint);
    DeleteObject(Brush);
    return TRUE;
}

static void
UpdateLayer(
    _In_ HWND Window,
    _In_ ULONG Pixel)
{
    BITMAPINFO Info = {{sizeof(Info.bmiHeader), 100, -80, 1, 32, BI_RGB}};
    BLENDFUNCTION Function = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    HDC Memory = CreateCompatibleDC(NULL);
    POINT Source = {0, 0};
    SIZE Size = {100, 80};
    PULONG Bits = NULL;
    HBITMAP Bitmap = CreateDIBSection(Memory, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
    HGDIOBJ Old;
    LONG i;

    ok(Bitmap != NULL && Bits != NULL, "CreateDIBSection failed\n");
    if (Bitmap && Bits)
    {
        for (i = 0; i < Size.cx * Size.cy; i++)
            Bits[i] = Pixel;
        Old = SelectObject(Memory, Bitmap);
        ok(UpdateLayeredWindow(Window, NULL, NULL, &Size, Memory, &Source, 0, &Function, ULW_ALPHA),
           "UpdateLayeredWindow failed, error %lu\n", GetLastError());
        SelectObject(Memory, Old);
    }
    if (Bitmap)
        DeleteObject(Bitmap);
    DeleteDC(Memory);
}

static HWND
CreateChild(
    _In_ HWND Parent,
    _In_ DWORD ExStyle,
    _In_ LONG X,
    _In_ LONG Y,
    _In_ LONG Width,
    _In_ LONG Height)
{
    HWND Window = CreateWindowExW(ExStyle, L"LayeredChildPlain", NULL, WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, X, Y,
                                  Width, Height, Parent, NULL, GetModuleHandleW(NULL), NULL);

    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (!Window)
        return NULL;
    ok((GetWindowLongW(Window, GWL_EXSTYLE) & WS_EX_LAYERED) == (ExStyle & WS_EX_LAYERED),
       "The child window has extended style %#lx\n", GetWindowLongW(Window, GWL_EXSTYLE));
    SetWindowPos(Window, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    return Window;
}

static void
TestChildren(
    _In_ HWND Parent)
{
    HWND Plain = CreateChild(Parent, 0, 20, 20, 100, 100);
    HWND Inner = Plain ? CreateChild(Plain, 0, 50, 50, 50, 50) : NULL;
    HWND Layer = CreateChild(Parent, WS_EX_LAYERED, 40, 40, 100, 80);
    HWND Upper;
    PAINTSTRUCT Paint;

    if (!Plain || !Inner || !Layer)
        return;

    if (!PaintWindow(Plain, PLAIN_COLOR))
        return;
    if (!PaintWindow(Inner, PLAIN_COLOR))
        return;
    UpdateLayer(Layer, HALF_RED);
    CheckPixel(Parent, 30, 30, PLAIN_COLOR, "first update, beside the layer");
    CheckPixel(Parent, 50, 50, Blend(HALF_RED, PLAIN_COLOR), "first update, above the sibling");
    CheckPixel(Parent, 130, 60, Blend(HALF_RED, PARENT_COLOR), "first update, above the parent");

    if (!PaintWindow(Plain, GREEN_COLOR))
        return;
    CheckPixel(Parent, 30, 30, GREEN_COLOR, "sibling painted, beside the layer");
    CheckPixel(Parent, 50, 50, Blend(HALF_RED, GREEN_COLOR), "sibling painted");

    if (!PaintWindow(Inner, GREEN_COLOR))
        return;
    CheckPixel(Parent, 90, 90, Blend(HALF_RED, GREEN_COLOR), "child of the sibling painted");

    if (!PaintWindow(Parent, PLAIN_COLOR))
        return;
    CheckPixel(Parent, 130, 130, PLAIN_COLOR, "parent painted, beside the layer");
    CheckPixel(Parent, 130, 60, Blend(HALF_RED, PLAIN_COLOR), "parent painted");
    if (!PaintWindow(Parent, PARENT_COLOR))
        return;
    CheckPixel(Parent, 130, 60, Blend(HALF_RED, PARENT_COLOR), "parent painted again");

    InvalidateRect(Plain, NULL, FALSE);
    if (!BeginPaint(Plain, &Paint))
    {
        ok(FALSE, "BeginPaint failed, error %lu\n", GetLastError());
        return;
    }
    UpdateLayer(Layer, HALF_BLUE);
    EndPaint(Plain, &Paint);
    CheckPixel(Parent, 50, 50, Blend(HALF_BLUE, GREEN_COLOR), "layer updated during a paint beneath");
    UpdateLayer(Layer, HALF_RED);

    Upper = CreateChild(Parent, WS_EX_LAYERED, 40, 80, 100, 80);
    if (!Upper)
        return;
    UpdateLayer(Upper, HALF_BLUE);
    CheckPixel(Parent, 50, 100, Blend(HALF_BLUE, Blend(HALF_RED, GREEN_COLOR)), "two layers");
    if (!PaintWindow(Plain, PLAIN_COLOR))
        return;
    CheckPixel(Parent, 50, 100, Blend(HALF_BLUE, Blend(HALF_RED, PLAIN_COLOR)), "sibling painted beneath two layers");
    DestroyWindow(Upper);
    CheckPixel(Parent, 50, 100, Blend(HALF_RED, PLAIN_COLOR), "upper layer destroyed");

    SetWindowPos(Layer, NULL, 160, 40, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    CheckPixel(Parent, 50, 50, PLAIN_COLOR, "layer moved, old place");
    CheckPixel(Parent, 200, 60, Blend(HALF_RED, PARENT_COLOR), "layer moved, new place");
    SetWindowPos(Layer, NULL, 40, 40, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    CheckPixel(Parent, 50, 50, Blend(HALF_RED, PLAIN_COLOR), "layer moved back");
    CheckPixel(Parent, 200, 60, PARENT_COLOR, "layer moved back, other place");

    SetWindowPos(Parent, NULL, 170, 130, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    CheckPixel(Parent, 50, 50, Blend(HALF_RED, PLAIN_COLOR), "parent moved, above the sibling");
    CheckPixel(Parent, 130, 60, Blend(HALF_RED, PARENT_COLOR), "parent moved, above the parent");
    CheckPixel(Parent, 145, 60, PARENT_COLOR, "parent moved, beside the layer");

    ShowWindow(Layer, SW_HIDE);
    CheckPixel(Parent, 50, 50, PLAIN_COLOR, "layer hidden");
    ShowWindow(Layer, SW_SHOWNOACTIVATE);
    CheckPixel(Parent, 50, 50, Blend(HALF_RED, PLAIN_COLOR), "layer shown again");
    DestroyWindow(Layer);
    CheckPixel(Parent, 50, 50, PLAIN_COLOR, "layer destroyed");
    DestroyWindow(Plain);
}

static BOOL
DrawsAt(
    _In_ HWND Window,
    _In_ const POINT *Point)
{
    HDC Dc = GetDC(Window);
    HRGN Region = CreateRectRgn(0, 0, 0, 0);
    BOOL Result;

    ok(Dc != NULL, "GetDC failed\n");
    ok(GetRandomRgn(Dc, Region, SYSRGN) == 1, "GetRandomRgn failed\n");
    Result = PtInRegion(Region, Point->x, Point->y);
    DeleteObject(Region);
    ReleaseDC(Window, Dc);
    return Result;
}

/* A layered child cuts nothing out of the windows beneath it, and draws only once it has attributes and a bitmap */
static void
TestVisibleRegion(
    _In_ HWND Parent)
{
    static const struct
    {
        DWORD ExStyle;
        BOOL Attributes;
        BOOL Beneath;
        BOOL Own;
        PCSTR Name;
    } Tests[] =
    {
        {0, FALSE, FALSE, TRUE, "plain"},
        {WS_EX_TRANSPARENT, FALSE, TRUE, TRUE, "transparent"},
        {WS_EX_NOREDIRECTIONBITMAP, FALSE, FALSE, TRUE, "no bitmap"},
        {WS_EX_LAYERED, FALSE, TRUE, FALSE, "layered"},
        {WS_EX_LAYERED | WS_EX_NOREDIRECTIONBITMAP, FALSE, TRUE, FALSE, "layered, no bitmap"},
        {WS_EX_LAYERED | WS_EX_NOREDIRECTIONBITMAP, TRUE, TRUE, FALSE, "layered, no bitmap, attributes"},
    };
    POINT Point = {60, 60};
    HWND Lower, Child;
    ULONG i;

    ClientToScreen(Parent, &Point);
    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        Child = CreateChild(Parent, Tests[i].ExStyle, 40, 40, 100, 80);
        if (!Child)
            return;
        if (Tests[i].Attributes)
            ok(SetLayeredWindowAttributes(Child, 0, 128, LWA_ALPHA), "%s: no attributes\n", Tests[i].Name);
        ok(DrawsAt(Parent, &Point) == Tests[i].Beneath, "%s: the parent is wrongly clipped\n", Tests[i].Name);
        ok(DrawsAt(Child, &Point) == Tests[i].Own, "%s: the child has a wrong region\n", Tests[i].Name);
        ok((WindowFromPoint(Point) == Child) == (!(Tests[i].ExStyle & WS_EX_LAYERED) || Tests[i].Attributes),
           "%s: the child is wrongly hit\n", Tests[i].Name);
        Lower = CreateChild(Parent, 0, 20, 20, 100, 100);
        if (Lower)
        {
            SetWindowPos(Lower, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            ok(DrawsAt(Lower, &Point) == Tests[i].Beneath, "%s: the sibling is wrongly clipped\n", Tests[i].Name);
            DestroyWindow(Lower);
        }
        DestroyWindow(Child);
        ok(DrawsAt(Parent, &Point), "%s: the parent stays clipped\n", Tests[i].Name);
    }
}

START_TEST(LayeredChild)
{
    WNDCLASSW Class = {0};
    HWND Parent;

    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"LayeredChildPlain";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed, error %lu\n", GetLastError());
    Class.lpszClassName = L"LayeredChildParent";
    Class.hbrBackground = CreateSolidBrush(PARENT_COLOR);
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed, error %lu\n", GetLastError());
    Parent = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, Class.lpszClassName, NULL,
                             WS_POPUP | WS_CLIPCHILDREN, 140, 100, 300, 240, NULL, NULL, Class.hInstance, NULL);
    ok(Parent != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (Parent)
    {
        ShowWindow(Parent, SW_SHOWNOACTIVATE);
        UpdateWindow(Parent);
        TestVisibleRegion(Parent);
        TestChildren(Parent);
        DestroyWindow(Parent);
    }
    UnregisterClassW(L"LayeredChildPlain", Class.hInstance);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
    DeleteObject(Class.hbrBackground);
}
