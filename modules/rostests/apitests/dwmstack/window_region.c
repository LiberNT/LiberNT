/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that the compositor shows a top-level window only inside its window region
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <dwmapi.h>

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

static BOOL
RegionSet(HWND Window, HRGN Region)
{
    BOOL Set = SetWindowRgn(Window, Region, TRUE) != 0;

    ok(Set, "SetWindowRgn failed\n");
    if (!Set)
        DeleteObject(Region);
    return Set;
}

static COLORREF
RegionScreenPixel(INT X, INT Y)
{
    HDC Screen = GetDC(NULL);
    COLORREF Pixel = GetPixel(Screen, X, Y);

    ReleaseDC(NULL, Screen);
    return Pixel;
}

static void
CheckScreen(PCSTR Name, INT X, INT Y, COLORREF Expected)
{
    COLORREF Pixel = RegionScreenPixel(X, Y);

    ok(Pixel == Expected, "%s: the screen shows 0x%06lx at %d,%d instead of 0x%06lx\n", Name, Pixel, X, Y, Expected);
}

static LRESULT CALLBACK
RegionClientFrameProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_NCCALCSIZE && wParam)
        return 0;
    return RegionWndProc(Window, Message, wParam, lParam);
}

static LRESULT CALLBACK
RegionClientCaptionProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_NCCALCSIZE && wParam)
    {
        NCCALCSIZE_PARAMS *Params = (NCCALCSIZE_PARAMS *)lParam;
        LONG Top = Params->rgrc[0].top;
        LRESULT Result = DefWindowProcW(Window, Message, wParam, lParam);

        Params->rgrc[0].top = Top;
        return Result;
    }
    return RegionWndProc(Window, Message, wParam, lParam);
}

static HWND
RegionCreateFramed(WNDPROC Proc, INT X, INT Y)
{
    HRESULT (WINAPI *SetAttribute)(HWND, DWORD, LPCVOID, DWORD) =
        (void *)GetProcAddress(GetModuleHandleW(L"dwmapi.dll"), "DwmSetWindowAttribute");
    HWND Window = CreateWindowExW(WS_EX_TOPMOST, L"DwmWindowRegion", L"region", WS_OVERLAPPEDWINDOW, X, Y, 300, 220,
                                  NULL, NULL, GetModuleHandleW(NULL), NULL);
    BOOL Disabled = TRUE;

    ok(Window != NULL, "The framed window could not be created: %lu\n", GetLastError());
    ok(SetAttribute != NULL, "DwmSetWindowAttribute is missing\n");
    if (Window == NULL)
        return NULL;
    SetWindowLongPtrW(Window, GWLP_USERDATA, (LONG_PTR)REGION_FRONT_COLOR);
    ok(SetWindowLongPtrW(Window, GWLP_WNDPROC, (LONG_PTR)Proc) != 0, "The window procedure could not be set: %lu\n", GetLastError());
    ok(SetWindowPos(Window, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED),
       "The frame could not be calculated again: %lu\n", GetLastError());
    if (SetAttribute != NULL)
    {
        HRESULT Hr = SetAttribute(Window, DWMWA_TRANSITIONS_FORCEDISABLED, &Disabled, sizeof(Disabled));

        ok(Hr == S_OK, "The transitions could not be turned off: 0x%08lx\n", Hr);
    }
    return Window;
}

static void
RegionShow(HWND Window, INT Command, PFN_DWM_FLUSH Flush)
{
    HRESULT Hr;

    ShowWindow(Window, Command);
    InvalidateRect(Window, NULL, FALSE);
    UpdateWindow(Window);
    Flush();
    Hr = Flush();
    ok(Hr == S_OK, "DwmFlush returned 0x%08lx\n", Hr);
}

/* The region counts from the corner of the window, also when the frame has an invisible border to resize it */
static void
TestFramed(PCSTR Name, WNDPROC Proc, PFN_DWM_FLUSH Flush)
{
    HWND Back = RegionCreateWindow(80, 80, 400, REGION_BACK_COLOR);
    HWND Window = RegionCreateFramed(Proc, 120, 120);
    POINT Client = { 0, 0 };
    BOOL HaveClient, HavePlace;
    RECT Place;
    HRGN Region;

    ok(Back != NULL, "%s: the window behind could not be created: %lu\n", Name, GetLastError());
    if (Back == NULL || Window == NULL)
        goto Cleanup;
    HaveClient = ClientToScreen(Window, &Client);
    ok(HaveClient, "%s: ClientToScreen failed: %lu\n", Name, GetLastError());
    HavePlace = GetWindowRect(Window, &Place);
    ok(HavePlace, "%s: GetWindowRect failed: %lu\n", Name, GetLastError());
    if (!HaveClient || !HavePlace)
        goto Cleanup;
    OffsetRect(&Place, -Client.x, -Client.y);
    Region = CreateRectRgn(40 - Place.left, 30 - Place.top, 140 - Place.left, 90 - Place.top);
    ok(Region != NULL, "%s: the region could not be created\n", Name);
    if (Region == NULL || !RegionSet(Window, Region))
        goto Cleanup;
    RegionShow(Window, SW_SHOWNOACTIVATE, Flush);
    CheckScreen(Name, Client.x + 40, Client.y + 30, REGION_FRONT_COLOR);
    CheckScreen(Name, Client.x + 139, Client.y + 89, REGION_FRONT_COLOR);
    CheckScreen(Name, Client.x + 39, Client.y + 60, REGION_BACK_COLOR);
    CheckScreen(Name, Client.x + 90, Client.y + 29, REGION_BACK_COLOR);
    CheckScreen(Name, Client.x + 140, Client.y + 60, REGION_BACK_COLOR);
    CheckScreen(Name, Client.x + 90, Client.y + 90, REGION_BACK_COLOR);

Cleanup:
    if (Window != NULL)
        DestroyWindow(Window);
    if (Back != NULL)
        DestroyWindow(Back);
}

/* With a second monitor a maximized window is cut off at the edge of its own one, and nothing else of it is missing */
static void
TestMaximized(PCSTR Name, WNDPROC Proc, PFN_DWM_FLUSH Flush)
{
    HWND Back = RegionCreateWindow(0, 0, 100, REGION_BACK_COLOR);
    HWND Window = RegionCreateFramed(Proc, 120, 120);
    POINT Client = { 0, 0 };
    INT Top, Middle;
    RECT Work;
    BOOL HaveClient, HaveWork = SystemParametersInfoW(SPI_GETWORKAREA, 0, &Work, 0);

    ok(HaveWork, "%s: the work area could not be read: %lu\n", Name, GetLastError());
    ok(Back != NULL, "%s: the window behind could not be created: %lu\n", Name, GetLastError());
    if (Back == NULL || Window == NULL || !HaveWork)
        goto Cleanup;
    ok(SetCursorPos((Work.left + Work.right) / 2, (Work.top + Work.bottom) / 2),
       "%s: the pointer could not be moved away from the edges: %lu\n", Name, GetLastError());
    ok(SetWindowPos(Back, NULL, Work.left, Work.top, Work.right - Work.left, Work.bottom - Work.top,
                    SWP_NOZORDER | SWP_NOACTIVATE), "%s: the window behind could not be placed: %lu\n", Name, GetLastError());
    UpdateWindow(Back);
    RegionShow(Window, SW_MAXIMIZE, Flush);
    ok(IsZoomed(Window), "%s: the window is not maximized\n", Name);
    HaveClient = ClientToScreen(Window, &Client);
    ok(HaveClient, "%s: ClientToScreen failed: %lu\n", Name, GetLastError());
    if (!HaveClient)
        goto Cleanup;
    Top = max(Client.y, Work.top);
    Middle = (Work.top + Work.bottom) / 2 + 40;
    CheckScreen(Name, Work.left, Middle, REGION_FRONT_COLOR);
    CheckScreen(Name, Work.left + 7, Middle, REGION_FRONT_COLOR);
    CheckScreen(Name, Work.left + 8, Middle, REGION_FRONT_COLOR);
    CheckScreen(Name, Work.right - 1, Middle, REGION_FRONT_COLOR);
    CheckScreen(Name, Work.left + 200, Top, REGION_FRONT_COLOR);
    CheckScreen(Name, Work.left + 200, Top + 7, REGION_FRONT_COLOR);
    CheckScreen(Name, Work.left + 200, Work.bottom - 1, REGION_FRONT_COLOR);

Cleanup:
    if (Window != NULL)
        DestroyWindow(Window);
    if (Back != NULL)
        DestroyWindow(Back);
}

START_TEST(window_region)
{
    PFN_DWM_IS_COMPOSITION_ENABLED IsCompositionEnabled;
    PFN_DWM_FLUSH Flush;
    WNDCLASSW Class = { 0 };
    HMODULE DwmApi;
    HWND Back, Front;
    HRGN Region, Leg;
    BOOL Enabled = FALSE, HaveCursor, Combined;
    POINT Cursor;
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
    ok(RegisterClassW(&Class) != 0, "The window class could not be registered: %lu\n", GetLastError());

    Back = RegionCreateWindow(100, 100, 200, REGION_BACK_COLOR);
    Front = RegionCreateWindow(150, 150, 100, REGION_FRONT_COLOR);
    ok(Back != NULL && Front != NULL, "Creating the windows failed\n");
    if (Back == NULL || Front == NULL)
        goto Cleanup;

    Region = CreateRectRgn(0, 0, 100, 30);
    Leg = CreateRectRgn(0, 30, 30, 100);
    Combined = Region != NULL && Leg != NULL && CombineRgn(Region, Region, Leg, RGN_OR) == COMPLEXREGION;
    ok(Combined, "The region could not be created\n");
    if (Leg != NULL)
        DeleteObject(Leg);
    if (!Combined)
    {
        if (Region != NULL)
            DeleteObject(Region);
        goto Cleanup;
    }
    if (!RegionSet(Front, Region))
        goto Cleanup;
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

    DestroyWindow(Front);
    DestroyWindow(Back);
    Front = Back = NULL;
    TestFramed("with a caption", RegionWndProc, Flush);
    TestFramed("with its own caption", RegionClientCaptionProc, Flush);
    HaveCursor = GetCursorPos(&Cursor);
    ok(HaveCursor, "The place of the pointer could not be read: %lu\n", GetLastError());
    if (!HaveCursor)
        goto Cleanup;
    TestMaximized("maximized", RegionWndProc, Flush);
    TestMaximized("maximized with its own frame", RegionClientFrameProc, Flush);
    ok(SetCursorPos(Cursor.x, Cursor.y), "The pointer could not be put back: %lu\n", GetLastError());

Cleanup:
    if (Front)
        DestroyWindow(Front);
    if (Back)
        DestroyWindow(Back);
    UnregisterClassW(L"DwmWindowRegion", GetModuleHandleW(NULL));
}
