/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that no frame of the compositor waits for the code of an effect it uses for the first time
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <windows.h>
#include <dwmapi.h>

#define COMPOSITION_KEY L"Software\\LiberNT\\DWM\\Composition"

static LRESULT CALLBACK
FirstUseProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_ERASEBKGND)
    {
        RECT Client;

        GetClientRect(Window, &Client);
        FillRect((HDC)wParam, &Client, (HBRUSH)GetWindowLongPtrW(Window, GWLP_USERDATA));
        return 1;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static HWND
ShowBrushWindow(DWORD ExStyle, DWORD Style, LONG Left, LONG Width, LONG Height, int Brush)
{
    HWND Window = CreateWindowExW(ExStyle | WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"DwmFirstUse", L"first use", Style, Left, 150,
                                  Width, Height, NULL, NULL, GetModuleHandleW(NULL), NULL);

    ok(Window != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (Window != NULL)
        SetWindowLongPtrW(Window, GWLP_USERDATA, (LONG_PTR)GetStockObject(Brush));
    return Window;
}

static VOID
Present(HWND Window, PCWSTR Effect)
{
    if (Window == NULL)
        return;
    ShowWindow(Window, SW_SHOWNOACTIVATE);
    RedrawWindow(Window, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    ok(DwmFlush() == S_OK, "DwmFlush failed with %ls shown\n", Effect);
}

static VOID
SetPremultipliedPicture(HWND Window, LONG Width, LONG Height)
{
    BITMAPINFO Info = { { sizeof(Info.bmiHeader), Width, -Height, 1, 32, BI_RGB } };
    BLENDFUNCTION Blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    SIZE Size = { Width, Height };
    POINT Origin = { 0, 0 };
    HDC Dc = CreateCompatibleDC(NULL);
    HBITMAP Bitmap, Old;
    DWORD *Bits = NULL;
    LONG i;

    Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
    ok(Bitmap != NULL, "CreateDIBSection failed: %lu\n", GetLastError());
    if (Bitmap != NULL)
    {
        for (i = 0; i < Width * Height; i++)
            Bits[i] = 0x80400000;
        Old = SelectObject(Dc, Bitmap);
        ok(UpdateLayeredWindow(Window, NULL, NULL, &Size, Dc, &Origin, 0, &Blend, ULW_ALPHA),
           "UpdateLayeredWindow failed: %lu\n", GetLastError());
        SelectObject(Dc, Old);
        DeleteObject(Bitmap);
    }
    DeleteDC(Dc);
}

START_TEST(first_use)
{
    static const MARGINS Sheet = { -1, -1, -1, -1 };
    DWORD Late = MAXDWORD, Size = sizeof(Late), Backdrop = DWMSBT_TRANSIENTWINDOW, Corners = DWMWCP_ROUND, i;
    HWND Windows[6] = { NULL };
    WNDCLASSW Class = { 0 };
    BOOL Enabled = FALSE;
    LONG Error;
    HKEY Key;

    if (FAILED(DwmIsCompositionEnabled(&Enabled)) || !Enabled ||
        RegOpenKeyExW(HKEY_CURRENT_USER, COMPOSITION_KEY, 0, KEY_QUERY_VALUE, &Key) != ERROR_SUCCESS)
    {
        skip("no Direct3D compositor that publishes its state\n");
        return;
    }
    Class.lpfnWndProc = FirstUseProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"DwmFirstUse";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed: %lu\n", GetLastError());

    Windows[0] = ShowBrushWindow(0, WS_POPUP, 100, 601, 301, WHITE_BRUSH);
    Present(Windows[0], L"an opaque window");
    Windows[1] = ShowBrushWindow(WS_EX_LAYERED, WS_POPUP, 120, 101, 101, BLACK_BRUSH);
    ok(SetLayeredWindowAttributes(Windows[1], 0, 128, LWA_ALPHA), "constant alpha failed: %lu\n", GetLastError());
    Present(Windows[1], L"a window with constant alpha");
    Windows[2] = ShowBrushWindow(WS_EX_LAYERED, WS_POPUP, 240, 101, 101, BLACK_BRUSH);
    ok(SetLayeredWindowAttributes(Windows[2], 0, 0, LWA_COLORKEY), "the color key failed: %lu\n", GetLastError());
    Present(Windows[2], L"a window with a color key");
    Windows[3] = ShowBrushWindow(WS_EX_LAYERED, WS_POPUP, 360, 101, 101, BLACK_BRUSH);
    SetPremultipliedPicture(Windows[3], 101, 101);
    Present(Windows[3], L"a window with alpha per pixel");
    Windows[4] = ShowBrushWindow(0, WS_OVERLAPPEDWINDOW, 480, 301, 201, GRAY_BRUSH);
    DwmSetWindowAttribute(Windows[4], DWMWA_WINDOW_CORNER_PREFERENCE, &Corners, sizeof(Corners));
    Present(Windows[4], L"a window with a frame, round corners and a shadow");
    Windows[5] = ShowBrushWindow(0, WS_POPUP, 300, 201, 151, BLACK_BRUSH);
    ok(DwmExtendFrameIntoClientArea(Windows[5], &Sheet) == S_OK, "extending the frame failed\n");
    ok(DwmSetWindowAttribute(Windows[5], DWMWA_SYSTEMBACKDROP_TYPE, &Backdrop, sizeof(Backdrop)) == S_OK,
       "the blurred backdrop failed\n");
    Present(Windows[5], L"a window with a blurred backdrop");

    Error = RegQueryValueExW(Key, L"LatePipelines", NULL, NULL, (BYTE *)&Late, &Size);
    ok(Error == ERROR_SUCCESS, "the compositor does not count late effects: %ld\n", Error);
    ok(Error != ERROR_SUCCESS || Late == 0, "%lu effects made a frame wait for their code\n", Late);

    for (i = 0; i < ARRAYSIZE(Windows); i++)
    {
        if (Windows[i] != NULL)
            DestroyWindow(Windows[i]);
    }
    RegCloseKey(Key);
}
