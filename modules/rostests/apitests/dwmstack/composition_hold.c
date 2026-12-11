/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a composition hold keeps the last frame on screen and DwmFlush returns under it
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <libernt/dwmframe.h>

typedef HRESULT (WINAPI *PFN_DWM_FLUSH)(VOID);
typedef HRESULT (WINAPI *PFN_DWM_IS_COMPOSITION_ENABLED)(BOOL *);

#define HOLD_OLD RGB(200, 40, 40)
#define HOLD_NEW RGB(30, 160, 60)

static PFN_DWM_FLUSH g_HoldFlush;
static HRESULT g_HoldFlushResult;

static LRESULT CALLBACK
HoldWndProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_PAINT)
    {
        PAINTSTRUCT Paint;
        HDC Dc = BeginPaint(Window, &Paint);
        HBRUSH Brush = CreateSolidBrush((COLORREF)GetWindowLongPtrW(Window, GWLP_USERDATA));

        FillRect(Dc, &Paint.rcPaint, Brush);
        DeleteObject(Brush);
        EndPaint(Window, &Paint);
        return 0;
    }
    if (Message == WM_ERASEBKGND)
        return 1;
    if (Message == WM_THEMECHANGED)
    {
        SetWindowLongPtrW(Window, GWLP_USERDATA, (LONG_PTR)HOLD_NEW);
        InvalidateRect(Window, NULL, FALSE);
        UpdateWindow(Window);
        GdiFlush();
        g_HoldFlushResult = g_HoldFlush();
        return 0;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static COLORREF
HoldRead(HWND Window)
{
    RECT Client;
    POINT Centre;
    HDC Screen;
    COLORREF Color;

    GetClientRect(Window, &Client);
    Centre.x = Client.right / 2;
    Centre.y = Client.bottom / 2;
    ClientToScreen(Window, &Centre);
    Screen = GetDC(NULL);
    Color = GetPixel(Screen, Centre.x, Centre.y);
    ReleaseDC(NULL, Screen);
    return Color;
}

START_TEST(composition_hold)
{
    HMODULE DwmApi = LoadLibraryW(L"dwmapi.dll");
    PFN_DWM_IS_COMPOSITION_ENABLED IsCompositionEnabled =
        DwmApi ? (PFN_DWM_IS_COMPOSITION_ENABLED)GetProcAddress(DwmApi, "DwmIsCompositionEnabled") : NULL;
    HWND Desktop = GetDesktopWindow(), Window;
    WNDCLASSW Class = { 0 };
    BOOL Enabled = FALSE;
    COLORREF Seen;

    g_HoldFlush = DwmApi ? (PFN_DWM_FLUSH)GetProcAddress(DwmApi, "DwmFlush") : NULL;
    if (!IsCompositionEnabled || !g_HoldFlush || FAILED(IsCompositionEnabled(&Enabled)) || !Enabled)
    {
        skip("Desktop composition is off\n");
        return;
    }
    Class.lpfnWndProc = HoldWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"DwmCompositionHold";
    RegisterClassW(&Class);
    Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"DwmCompositionHold", L"", WS_POPUP, 300, 300, 200, 120,
                             NULL, NULL, Class.hInstance, NULL);
    ok(Window != NULL, "Creating the window failed\n");
    if (!Window)
        goto Cleanup;
    SetWindowLongPtrW(Window, GWLP_USERDATA, (LONG_PTR)HOLD_OLD);
    ShowWindow(Window, SW_SHOWNOACTIVATE);
    UpdateWindow(Window);
    ok(g_HoldFlush() == S_OK, "DwmFlush failed\n");
    ok(HoldRead(Window) == HOLD_OLD, "The window does not show its first colour\n");

    /* The owner's clock can read one tick ahead of the kernel's when the hold starts */
    ok(SetPropW(Desktop, DWM_PROP_COMPOSITION_HOLD, (HANDLE)(ULONG_PTR)((GetTickCount() + 16) | 1)),
       "The composition hold could not be taken\n");
    g_HoldFlushResult = E_FAIL;
    SendMessageW(Window, WM_THEMECHANGED, 0, 0);
    ok(g_HoldFlushResult == S_OK, "DwmFlush called by a theme change handler under the hold returned 0x%lx\n",
       g_HoldFlushResult);
    Seen = HoldRead(Window);
    ok(Seen == HOLD_OLD, "Under the composition hold the screen shows 0x%06lx instead of the held frame 0x%06lx\n", Seen,
       (ULONG)HOLD_OLD);
    RemovePropW(Desktop, DWM_PROP_COMPOSITION_HOLD);
    RemovePropW(Desktop, DWM_PROP_COMPOSITION_HOLD);
    ok(g_HoldFlush() == S_OK, "DwmFlush after the hold failed\n");
    Seen = HoldRead(Window);
    ok(Seen == HOLD_NEW, "After the composition hold the screen shows 0x%06lx instead of the new frame 0x%06lx\n", Seen,
       (ULONG)HOLD_NEW);

Cleanup:
    RemovePropW(Desktop, DWM_PROP_COMPOSITION_HOLD);
    if (Window)
        DestroyWindow(Window);
    UnregisterClassW(L"DwmCompositionHold", GetModuleHandleW(NULL));
}
