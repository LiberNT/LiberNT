/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that the compositor shows a top-level window only inside its window region
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>

typedef HRESULT (WINAPI *PFN_DWM_FLUSH)(VOID);
typedef HRESULT (WINAPI *PFN_DWM_IS_COMPOSITION_ENABLED)(BOOL *);

#define REGION_BACK_COLOR  RGB(0, 0, 255)
#define REGION_FRONT_COLOR RGB(255, 0, 0)

static LRESULT CALLBACK
RegionWndProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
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
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static HWND
RegionCreateWindow(INT X, INT Y, INT Size, COLORREF Color)
{
    HWND Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"DwmWindowRegion", L"", WS_POPUP, X, Y, Size,
                                  Size, NULL, NULL, GetModuleHandleW(NULL), NULL);

    if (Window != NULL)
    {
        SetWindowLongPtrW(Window, GWLP_USERDATA, (LONG_PTR)Color);
        ShowWindow(Window, SW_SHOWNOACTIVATE);
        UpdateWindow(Window);
    }
    return Window;
}

static COLORREF
RegionScreenPixel(INT X, INT Y)
{
    HDC Screen = GetDC(NULL);
    COLORREF Pixel = GetPixel(Screen, X, Y);

    ReleaseDC(NULL, Screen);
    return Pixel;
}

START_TEST(window_region)
{
    PFN_DWM_IS_COMPOSITION_ENABLED IsCompositionEnabled;
    PFN_DWM_FLUSH Flush;
    WNDCLASSW Class = { 0 };
    HMODULE DwmApi;
    HWND Back, Front;
    HRGN Region, Leg;
    BOOL Enabled = FALSE;
    HRESULT Hr;

    DwmApi = LoadLibraryW(L"dwmapi.dll");
    IsCompositionEnabled =
        DwmApi ? (PFN_DWM_IS_COMPOSITION_ENABLED)GetProcAddress(DwmApi, "DwmIsCompositionEnabled") : NULL;
    Flush = DwmApi ? (PFN_DWM_FLUSH)GetProcAddress(DwmApi, "DwmFlush") : NULL;
    if (!IsCompositionEnabled || !Flush || FAILED(IsCompositionEnabled(&Enabled)) || !Enabled)
    {
        skip("Desktop composition is off\n");
        return;
    }

    Class.lpfnWndProc = RegionWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"DwmWindowRegion";
    RegisterClassW(&Class);

    Back = RegionCreateWindow(100, 100, 200, REGION_BACK_COLOR);
    Front = RegionCreateWindow(150, 150, 100, REGION_FRONT_COLOR);
    ok(Back != NULL && Front != NULL, "Creating the windows failed\n");
    if (Back == NULL || Front == NULL)
        goto Cleanup;

    Region = CreateRectRgn(0, 0, 100, 30);
    Leg = CreateRectRgn(0, 30, 30, 100);
    CombineRgn(Region, Region, Leg, RGN_OR);
    DeleteObject(Leg);
    ok(SetWindowRgn(Front, Region, TRUE) != 0, "SetWindowRgn failed\n");
    InvalidateRect(Front, NULL, FALSE);
    UpdateWindow(Front);
    Hr = Flush();
    ok(Hr == S_OK, "DwmFlush returned 0x%08lx\n", Hr);

    ok(RegionScreenPixel(160, 160) == REGION_FRONT_COLOR, "Inside the region the screen shows 0x%06lx\n",
       RegionScreenPixel(160, 160));
    ok(RegionScreenPixel(160, 230) == REGION_FRONT_COLOR, "Inside the region leg the screen shows 0x%06lx\n",
       RegionScreenPixel(160, 230));
    ok(RegionScreenPixel(220, 220) == REGION_BACK_COLOR,
       "Outside the region the screen shows 0x%06lx instead of the window below\n", RegionScreenPixel(220, 220));
    ok(RegionScreenPixel(249, 249) == REGION_BACK_COLOR,
       "The excluded window corner shows 0x%06lx instead of the window below\n", RegionScreenPixel(249, 249));

    ok(SetWindowRgn(Front, NULL, TRUE) != 0, "Clearing the region failed\n");
    InvalidateRect(Front, NULL, FALSE);
    UpdateWindow(Front);
    Hr = Flush();
    ok(Hr == S_OK, "DwmFlush returned 0x%08lx\n", Hr);
    ok(RegionScreenPixel(220, 220) == REGION_FRONT_COLOR, "Without a region the window shows 0x%06lx\n",
       RegionScreenPixel(220, 220));

Cleanup:
    if (Front)
        DestroyWindow(Front);
    if (Back)
        DestroyWindow(Back);
    UnregisterClassW(L"DwmWindowRegion", GetModuleHandleW(NULL));
}
