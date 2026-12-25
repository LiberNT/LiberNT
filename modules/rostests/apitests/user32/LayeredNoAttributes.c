/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a shown layered window is not drawn before SetLayeredWindowAttributes
 *              or UpdateLayeredWindow gives it a picture, and that a window which becomes layered stays drawn
 * COPYRIGHT:   Copyright 2026 Sabaoon <sabaoongfx@gmail.com>
 */

#include "precomp.h"

#define LN_BACK_CLASS  L"LayeredNoAttributesBack"
#define LN_LAYER_CLASS L"LayeredNoAttributesLayer"

static HRESULT (WINAPI *pDwmFlush)(void);

static void Settle(HWND hWnd)
{
    MSG Msg;
    int i;

    UpdateWindow(hWnd);
    for (i = 0; i < 2; i++)
    {
        pDwmFlush();
        while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Msg);
    }
}

static COLORREF ScreenPixel(int x, int y)
{
    HDC hdc = GetDC(NULL);
    COLORREF Color = GetPixel(hdc, x, y);
    ReleaseDC(NULL, hdc);
    return Color;
}

static BOOL IsWhite(COLORREF Color)
{
    return Color != CLR_INVALID && GetRValue(Color) > 200 && GetGValue(Color) > 200 && GetBValue(Color) > 200;
}

static BOOL IsBlack(COLORREF Color)
{
    return Color != CLR_INVALID && GetRValue(Color) < 40 && GetGValue(Color) < 40 && GetBValue(Color) < 40;
}

static void Recompose(HWND Back)
{
    HWND Cover;

    Cover = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, LN_BACK_CLASS, L"",
                            WS_POPUP | WS_VISIBLE, 120, 120, 100, 100, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Cover != NULL, "CreateWindowExW failed with %lu\n", GetLastError());
    if (Cover)
    {
        Settle(Cover);
        DestroyWindow(Cover);
    }
    RedrawWindow(Back, NULL, NULL, RDW_ERASE | RDW_INVALIDATE | RDW_FRAME);
    Settle(Back);
}

static void FillCenter(HWND hWnd, COLORREF Color)
{
    HDC hdc = GetDC(hWnd);
    int i, j;

    for (i = 20; i < 45; i++)
        for (j = 20; j < 45; j++)
            SetPixel(hdc, i, j, Color);
    ReleaseDC(hWnd, hdc);
}

START_TEST(LayeredNoAttributes)
{
    WNDCLASSW Class;
    HWND Back, Layer;
    COLORREF Color, Key = 0;
    BYTE Alpha = 0;
    DWORD Flags = 0;
    int x = 150, y = 150;
    HMODULE hDwmapi = LoadLibraryW(L"dwmapi.dll");

    pDwmFlush = hDwmapi ? (PVOID)GetProcAddress(hDwmapi, "DwmFlush") : NULL;
    if (!pDwmFlush)
    {
        skip("DwmFlush is not available\n");
        return;
    }

    ZeroMemory(&Class, sizeof(Class));
    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hbrBackground = (HBRUSH)GetStockObject(WHITE_BRUSH);
    Class.lpszClassName = LN_BACK_CLASS;
    RegisterClassW(&Class);
    Class.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    Class.lpszClassName = LN_LAYER_CLASS;
    RegisterClassW(&Class);

    Back = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, LN_BACK_CLASS, L"", WS_POPUP | WS_VISIBLE,
                           100, 100, 200, 200, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Back != NULL, "CreateWindowExW failed with %lu\n", GetLastError());
    if (!Back)
        return;
    UpdateWindow(Back);
    Settle(Back);

    Color = ScreenPixel(x, y);
    if (!IsWhite(Color))
    {
        skip("The screen cannot be read back here (pixel %06lx over a white window)\n", Color);
        DestroyWindow(Back);
        return;
    }

    Layer = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                            LN_LAYER_CLASS, L"", WS_POPUP, 120, 120, 100, 100,
                            NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Layer != NULL, "CreateWindowExW failed with %lu\n", GetLastError());
    if (!Layer)
    {
        DestroyWindow(Back);
        return;
    }

    ShowWindow(Layer, SW_SHOWNA);
    UpdateWindow(Layer);
    Settle(Back);
    ok(IsWindowVisible(Layer), "The layered window is not visible\n");
    ok(!GetLayeredWindowAttributes(Layer, &Key, &Alpha, &Flags),
       "GetLayeredWindowAttributes succeeded before any attributes were set\n");
    Color = ScreenPixel(x, y);
    ok(IsWhite(Color), "The layered window without attributes was drawn (pixel %06lx)\n", Color);

    ok(SetLayeredWindowAttributes(Layer, 0, 255, LWA_ALPHA), "SetLayeredWindowAttributes failed with %lu\n",
       GetLastError());
    Settle(Back);
    Color = ScreenPixel(x, y);
    ok(IsBlack(Color), "The layered window with alpha 255 was not drawn (pixel %06lx)\n", Color);
    DestroyWindow(Layer);

    Layer = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                            LN_LAYER_CLASS, L"", WS_POPUP | WS_VISIBLE, 120, 120, 100, 100,
                            NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Layer != NULL, "CreateWindowExW failed with %lu\n", GetLastError());
    if (Layer)
    {
        UpdateWindow(Layer);
        Settle(Back);
        Color = ScreenPixel(x, y);
        ok(IsBlack(Color), "The plain window was not drawn (pixel %06lx)\n", Color);

        SetWindowLongW(Layer, GWL_EXSTYLE, GetWindowLongW(Layer, GWL_EXSTYLE) | WS_EX_LAYERED);
        Settle(Back);
        Color = ScreenPixel(x, y);
        ok(IsBlack(Color), "The window that became layered without attributes is not drawn (pixel %06lx)\n", Color);
        Recompose(Back);
        Color = ScreenPixel(x, y);
        ok(IsBlack(Color), "The window that became layered is lost on recomposition (pixel %06lx)\n", Color);
        FillCenter(Layer, RGB(0, 255, 0));
        Settle(Back);
        Color = ScreenPixel(x, y);
        ok(Color == RGB(0, 255, 0), "New painting of the window that became layered is not drawn (pixel %06lx)\n",
           Color);
        ShowWindow(Layer, SW_HIDE);
        Settle(Back);
        ShowWindow(Layer, SW_SHOWNA);
        UpdateWindow(Layer);
        Recompose(Back);
        Color = ScreenPixel(x, y);
        ok(IsBlack(Color), "The window that became layered is not drawn after it was shown again (pixel %06lx)\n",
           Color);

        SetWindowLongW(Layer, GWL_EXSTYLE, GetWindowLongW(Layer, GWL_EXSTYLE) & ~WS_EX_LAYERED);
        Settle(Back);
        Color = ScreenPixel(x, y);
        ok(IsBlack(Color), "The window is not drawn again after it stopped being layered (pixel %06lx)\n", Color);
        DestroyWindow(Layer);
    }

    Layer = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                            LN_LAYER_CLASS, L"", WS_POPUP | WS_VISIBLE, 120, 120, 100, 100,
                            NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Layer != NULL, "CreateWindowExW failed with %lu\n", GetLastError());
    if (Layer)
    {
        SetWindowLongW(Layer, GWL_EXSTYLE, GetWindowLongW(Layer, GWL_EXSTYLE) & ~WS_EX_LAYERED);
        RedrawWindow(Layer, NULL, NULL, RDW_ERASE | RDW_INVALIDATE | RDW_FRAME | RDW_ALLCHILDREN);
        UpdateWindow(Layer);
        Settle(Back);
        Color = ScreenPixel(x, y);
        ok(IsBlack(Color), "The redrawn window is not drawn after it stopped being layered (pixel %06lx)\n", Color);
        DestroyWindow(Layer);
    }

    DestroyWindow(Back);
    FreeLibrary(hDwmapi);
    UnregisterClassW(LN_BACK_CLASS, GetModuleHandleW(NULL));
    UnregisterClassW(LN_LAYER_CLASS, GetModuleHandleW(NULL));
}
