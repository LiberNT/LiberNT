/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests DwmFlush with a drawn layered window that has no picture yet
 * COPYRIGHT:   Copyright 2026 Sabaoon <sabaoongfx@gmail.com>
 */

#include <apitest.h>
#include <windows.h>
#include <dwmapi.h>

static const WCHAR FlushClass[] = L"DwmStackLayeredFlush";

static void
FlushDraw(HWND Window, COLORREF Color)
{
    HBRUSH Brush = CreateSolidBrush(Color);
    RECT Client;
    HDC Dc = GetDC(Window);

    ok(Dc != NULL, "GetDC failed, error %lu\n", GetLastError());
    GetClientRect(Window, &Client);
    ok(FillRect(Dc, &Client, Brush) != 0, "FillRect failed, error %lu\n", GetLastError());
    GdiFlush();
    ReleaseDC(Window, Dc);
    DeleteObject(Brush);
}

START_TEST(layered_flush)
{
    WNDCLASSW Class = {0};
    HWND Window;
    HRESULT Hr;

    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = FlushClass;
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed, error %lu\n", GetLastError());

    Hr = DwmFlush();
    if (Hr == DWM_E_COMPOSITIONDISABLED)
    {
        skip("Composition is disabled\n");
        UnregisterClassW(FlushClass, Class.hInstance);
        return;
    }

    Window = CreateWindowExW(WS_EX_LAYERED, FlushClass, L"layered flush", WS_POPUP | WS_VISIBLE,
                             80, 80, 200, 150, NULL, NULL, Class.hInstance, NULL);
    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (Window != NULL)
    {
        FlushDraw(Window, RGB(255, 0, 0));
        Hr = DwmFlush();
        ok(Hr == S_OK, "DwmFlush without layered attributes returned %#lx\n", Hr);

        ok(SetLayeredWindowAttributes(Window, 0, 255, LWA_ALPHA),
           "SetLayeredWindowAttributes failed, error %lu\n", GetLastError());
        FlushDraw(Window, RGB(0, 0, 255));
        Hr = DwmFlush();
        ok(Hr == S_OK, "DwmFlush with layered attributes returned %#lx\n", Hr);

        DestroyWindow(Window);
    }
    UnregisterClassW(FlushClass, Class.hInstance);
}
