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

/* Fills the client area. Returns FALSE when the fixture could not draw, so
 * the caller does not report a setup failure as a compositor result. */
static BOOL
FlushDraw(HWND Window, COLORREF Color)
{
    HBRUSH Brush;
    RECT Client;
    HDC Dc;
    BOOL Drawn = FALSE;

    Brush = CreateSolidBrush(Color);
    ok(Brush != NULL, "CreateSolidBrush failed, error %lu\n", GetLastError());
    if (Brush == NULL)
        return FALSE;

    if (!GetClientRect(Window, &Client))
    {
        ok(FALSE, "GetClientRect failed, error %lu\n", GetLastError());
        DeleteObject(Brush);
        return FALSE;
    }

    Dc = GetDC(Window);
    ok(Dc != NULL, "GetDC failed, error %lu\n", GetLastError());
    if (Dc != NULL)
    {
        Drawn = FillRect(Dc, &Client, Brush) != 0;
        ok(Drawn, "FillRect failed, error %lu\n", GetLastError());
        GdiFlush();
        ReleaseDC(Window, Dc);
    }
    DeleteObject(Brush);
    return Drawn;
}

START_TEST(layered_flush)
{
    WNDCLASSW Class = {0};
    HWND Window;
    HRESULT Hr;

    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = FlushClass;
    if (!RegisterClassW(&Class))
    {
        ok(FALSE, "RegisterClassW failed, error %lu\n", GetLastError());
        return;
    }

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
        if (!FlushDraw(Window, RGB(255, 0, 0)))
        {
            skip("Could not draw the window without layered attributes\n");
        }
        else
        {
            Hr = DwmFlush();
            ok(Hr == S_OK, "DwmFlush without layered attributes returned %#lx\n", Hr);
        }

        if (!SetLayeredWindowAttributes(Window, 0, 255, LWA_ALPHA))
        {
            ok(FALSE, "SetLayeredWindowAttributes failed, error %lu\n", GetLastError());
            skip("No layered attributes, so DwmFlush with them is not checked\n");
        }
        else if (!FlushDraw(Window, RGB(0, 0, 255)))
        {
            skip("Could not draw the window with layered attributes\n");
        }
        else
        {
            Hr = DwmFlush();
            ok(Hr == S_OK, "DwmFlush with layered attributes returned %#lx\n", Hr);
        }

        DestroyWindow(Window);
    }
    UnregisterClassW(FlushClass, Class.hInstance);
}
