/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that only black pixels of a client-extended frame show the material and other colours stay opaque
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <dwmapi.h>
#include <libernt/dwmframe.h>

typedef HRESULT (WINAPI *PFN_DWM_FLUSH)(VOID);
typedef HRESULT (WINAPI *PFN_DWM_IS_COMPOSITION_ENABLED)(BOOL *);
typedef HRESULT (WINAPI *PFN_DWM_EXTEND_FRAME)(HWND, const MARGINS *);

#define CONTENT_KEY   RGB(0xEE, 0xF4, 0xFD)
#define CONTENT_NEAR  RGB(0xE8, 0xEE, 0xF7)
#define CONTENT_BACK  RGB(200, 40, 40)
#define CONTENT_BAND  60

static LRESULT CALLBACK
ContentWndProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_PAINT)
    {
        PAINTSTRUCT Paint;
        HDC Dc = BeginPaint(Window, &Paint);
        RECT Client, Rect;
        HBRUSH Brush;

        GetClientRect(Window, &Client);
        if (GetWindowLongPtrW(Window, GWLP_USERDATA))
        {
            Brush = CreateSolidBrush(CONTENT_BACK);
            FillRect(Dc, &Client, Brush);
            DeleteObject(Brush);
        }
        else
        {
            SetRect(&Rect, 0, 0, Client.right / 2, CONTENT_BAND);
            FillRect(Dc, &Rect, (HBRUSH)GetStockObject(BLACK_BRUSH));
            SetRect(&Rect, Client.right / 2, 0, Client.right, CONTENT_BAND);
            Brush = CreateSolidBrush(CONTENT_NEAR);
            FillRect(Dc, &Rect, Brush);
            DeleteObject(Brush);
            SetRect(&Rect, 0, CONTENT_BAND, Client.right, Client.bottom);
            FillRect(Dc, &Rect, (HBRUSH)GetStockObject(WHITE_BRUSH));
        }
        EndPaint(Window, &Paint);
        return 0;
    }
    if (Message == WM_ERASEBKGND)
        return 1;
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static const struct
{
    PCSTR Name;
    ULONG_PTR Type;
    ULONG_PTR Glass;
} ContentCases[] =
{
    { "mica", DWM_BACKDROP_MAIN, 0 },
    { "theme glass", DWM_BACKDROP_TRANSIENT, DWM_BACKDROP_GLASS(30, 150) },
    { "plain", DWM_BACKDROP_NONE, 0 },
};

START_TEST(frame_content)
{
    HMODULE DwmApi = LoadLibraryW(L"dwmapi.dll");
    PFN_DWM_IS_COMPOSITION_ENABLED IsCompositionEnabled =
        DwmApi ? (PFN_DWM_IS_COMPOSITION_ENABLED)GetProcAddress(DwmApi, "DwmIsCompositionEnabled") : NULL;
    PFN_DWM_EXTEND_FRAME ExtendFrame =
        DwmApi ? (PFN_DWM_EXTEND_FRAME)GetProcAddress(DwmApi, "DwmExtendFrameIntoClientArea") : NULL;
    PFN_DWM_FLUSH Flush = DwmApi ? (PFN_DWM_FLUSH)GetProcAddress(DwmApi, "DwmFlush") : NULL;
    WNDCLASSW Class = { 0 };
    MARGINS Margins = { 0, 0, CONTENT_BAND, 0 };
    BOOL Enabled = FALSE;
    HWND Back = NULL, Window = NULL;
    COLORREF Black, Near;
    RECT Client;
    POINT Probe;
    HDC Screen;
    UINT i;

    if (!IsCompositionEnabled || !ExtendFrame || !Flush || FAILED(IsCompositionEnabled(&Enabled)) || !Enabled)
    {
        skip("Desktop composition is off\n");
        return;
    }
    Class.lpfnWndProc = ContentWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"DwmFrameContent";
    RegisterClassW(&Class);
    Back = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"DwmFrameContent", L"", WS_POPUP, 250, 250, 400, 300,
                           NULL, NULL, Class.hInstance, NULL);
    ok(Back != NULL, "Creating the backdrop window failed\n");
    if (!Back)
        goto Cleanup;
    SetWindowLongPtrW(Back, GWLP_USERDATA, 1);
    ShowWindow(Back, SW_SHOWNOACTIVATE);
    UpdateWindow(Back);
    for (i = 0; i < _countof(ContentCases); i++)
    {
        Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"DwmFrameContent", L"Frame content",
                                 WS_OVERLAPPEDWINDOW, 300, 280, 320, 240, NULL, NULL, Class.hInstance, NULL);
        ok(Window != NULL, "Creating the %s window failed\n", ContentCases[i].Name);
        if (!Window)
            continue;
        ok(SetPropW(Window, DWM_PROP_SYSTEM_BACKDROP_TYPE, (HANDLE)ContentCases[i].Type) &&
               SetPropW(Window, DWM_PROP_BACKDROP_OPACITY, (HANDLE)(ULONG_PTR)(80 + 1)) &&
               SetPropW(Window, DWM_PROP_BACKDROP_COLOR, (HANDLE)(ULONG_PTR)(CONTENT_KEY + 1)) &&
               SetPropW(Window, DWM_PROP_BACKDROP_REGION, (HANDLE)(ULONG_PTR)DWM_BACKDROP_REGION_NONCLIENT) &&
               (!ContentCases[i].Glass || SetPropW(Window, DWM_PROP_BACKDROP_GLASS, (HANDLE)ContentCases[i].Glass)),
           "The %s props could not be set\n", ContentCases[i].Name);
        ok(ExtendFrame(Window, &Margins) == S_OK, "The %s frame could not be extended\n", ContentCases[i].Name);
        ShowWindow(Window, SW_SHOWNOACTIVATE);
        UpdateWindow(Window);
        GdiFlush();
        ok(Flush() == S_OK, "DwmFlush failed\n");

        GetClientRect(Window, &Client);
        Screen = GetDC(NULL);
        Probe.x = 40;
        Probe.y = CONTENT_BAND / 2;
        ClientToScreen(Window, &Probe);
        Black = GetPixel(Screen, Probe.x, Probe.y);
        Probe.x = Client.right - 40;
        Probe.y = CONTENT_BAND / 2;
        ClientToScreen(Window, &Probe);
        Near = GetPixel(Screen, Probe.x, Probe.y);
        ReleaseDC(NULL, Screen);
        if (ContentCases[i].Type == DWM_BACKDROP_NONE)
            ok(Black == GetSysColor(COLOR_INACTIVECAPTION),
               "The black part of an extended frame without a material shows 0x%06lx instead of the caption colour "
               "0x%06lx\n", Black, GetSysColor(COLOR_INACTIVECAPTION));
        ok(Black != RGB(0, 0, 0), "The black part of the %s extended frame shows black instead of the material\n",
           ContentCases[i].Name);
        ok(Near == CONTENT_NEAR,
           "A colour 6 levels from the material key in the %s extended frame shows 0x%06lx instead of staying opaque "
           "0x%06lx\n", ContentCases[i].Name, Near, CONTENT_NEAR);
        DestroyWindow(Window);
        Window = NULL;
    }

Cleanup:
    if (Window)
        DestroyWindow(Window);
    if (Back)
        DestroyWindow(Back);
    UnregisterClassW(L"DwmFrameContent", GetModuleHandleW(NULL));
}
