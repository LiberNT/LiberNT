/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A maximized window's visible frame is the work area and nothing of it is composed below
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <dwmapi.h>
#include <shellapi.h>

#define STRIP_ROWS 8
#define STRIP_WIDTH 200

typedef HRESULT(WINAPI *PFN_GET_ATTRIBUTE)(HWND, DWORD, PVOID, DWORD);
typedef HRESULT(WINAPI *PFN_FLUSH)(VOID);
typedef HRESULT(WINAPI *PFN_COMPOSED)(BOOL *);

static LRESULT
PaintMagenta(HWND Window, HDC Dc)
{
    RECT Client;
    HBRUSH Brush = CreateSolidBrush(RGB(255, 0, 255));

    GetClientRect(Window, &Client);
    FillRect(Dc, &Client, Brush);
    DeleteObject(Brush);
    return 1;
}

static LRESULT CALLBACK
StandardProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_ERASEBKGND)
        return PaintMagenta(Window, (HDC)WParam);
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static LRESULT CALLBACK
ClientCaptionProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_NCCALCSIZE && WParam)
    {
        NCCALCSIZE_PARAMS *Params = (NCCALCSIZE_PARAMS *)LParam;
        LONG Top = Params->rgrc[0].top;
        LRESULT Result = DefWindowProcW(Window, Message, WParam, LParam);

        Params->rgrc[0].top = Top;
        return Result;
    }
    if (Message == WM_ERASEBKGND)
        return PaintMagenta(Window, (HDC)WParam);
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static VOID
CaptureStrip(const RECT *Work, COLORREF *Pixels)
{
    HDC Screen = GetDC(NULL);

    for (LONG Y = 0; Y < STRIP_ROWS; Y++)
    {
        for (LONG X = 0; X < STRIP_WIDTH; X++)
            Pixels[Y * STRIP_WIDTH + X] = GetPixel(Screen, Work->left + 200 + X, Work->bottom + Y);
    }
    ReleaseDC(NULL, Screen);
}

static VOID
CheckMaximized(PCWSTR Name, WNDPROC Proc, const RECT *Work, PFN_GET_ATTRIBUTE pGet, PFN_FLUSH pFlush)
{
    static COLORREF Before[STRIP_ROWS * STRIP_WIDTH], After[STRIP_ROWS * STRIP_WIDTH];
    WNDCLASSW Class = { 0 };
    RECT Window, Bounds = { 0, 0, 0, 0 };
    ULONG Changed = 0;
    HRESULT Result;
    HWND Hwnd;

    Class.lpfnWndProc = Proc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = Name;
    Class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    RegisterClassW(&Class);
    pFlush();
    pFlush();
    CaptureStrip(Work, Before);
    Hwnd = CreateWindowExW(0, Name, Name, WS_OVERLAPPEDWINDOW, 100, 100, 400, 300, NULL, NULL, Class.hInstance, NULL);
    ok(Hwnd != NULL, "The %ls window could not be created: %lu\n", Name, GetLastError());
    if (!Hwnd)
        goto Done;
    SetWindowPos(Hwnd, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    ShowWindow(Hwnd, SW_MAXIMIZE);
    UpdateWindow(Hwnd);
    RedrawWindow(Hwnd, NULL, NULL, RDW_FRAME | RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    pFlush();
    pFlush();
    GetWindowRect(Hwnd, &Window);
    ok(IsZoomed(Hwnd) && Window.bottom > Work->bottom,
       "The maximized %ls window spans %ld,%ld-%ld,%ld instead of reaching past the work area bottom %ld\n", Name,
       Window.left, Window.top, Window.right, Window.bottom, Work->bottom);
    Result = pGet(Hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &Bounds, sizeof(Bounds));
    ok(Result == S_OK && EqualRect(&Bounds, Work),
       "The maximized %ls window's visible frame is %ld,%ld-%ld,%ld (0x%lx) instead of the work area %ld,%ld-%ld,%ld\n",
       Name, Bounds.left, Bounds.top, Bounds.right, Bounds.bottom, Result, Work->left, Work->top, Work->right,
       Work->bottom);
    CaptureStrip(Work, After);
    for (UINT i = 0; i < STRIP_ROWS * STRIP_WIDTH; i++)
        Changed += Before[i] != After[i];
    ok(Changed == 0, "The maximized %ls window composed %lu pixels in the %d rows below the work area\n", Name, Changed,
       STRIP_ROWS);
    DestroyWindow(Hwnd);
Done:
    UnregisterClassW(Name, Class.hInstance);
}

START_TEST(maximized_bounds)
{
    HMODULE Dwmapi = LoadLibraryW(L"dwmapi.dll");
    PFN_GET_ATTRIBUTE pGet = Dwmapi ? (PFN_GET_ATTRIBUTE)GetProcAddress(Dwmapi, "DwmGetWindowAttribute") : NULL;
    PFN_FLUSH pFlush = Dwmapi ? (PFN_FLUSH)GetProcAddress(Dwmapi, "DwmFlush") : NULL;
    PFN_COMPOSED pComposed = Dwmapi ? (PFN_COMPOSED)GetProcAddress(Dwmapi, "DwmIsCompositionEnabled") : NULL;
    APPBARDATA Bar = { sizeof(Bar) };
    BOOL Composed = FALSE;
    RECT Work;

    if (!pGet || !pFlush || !pComposed || FAILED(pComposed(&Composed)) || !Composed)
    {
        skip("DWM composition is not available\n");
        return;
    }
    /* The shell undoes SPI_SETWORKAREA while it handles an earlier mode change, but it keeps the room of an appbar */
    Bar.hWnd = CreateWindowExW(WS_EX_TOOLWINDOW, L"STATIC", NULL, WS_POPUP, 0, 0, 10, 10, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Bar.hWnd != NULL, "The appbar window could not be created: %lu\n", GetLastError());
    if (!Bar.hWnd)
        return;
    if (!SHAppBarMessage(ABM_NEW, &Bar))
    {
        skip("The shell has no appbars\n");
        DestroyWindow(Bar.hWnd);
        return;
    }
    Bar.uEdge = ABE_BOTTOM;
    SetRect(&Bar.rc, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
    SHAppBarMessage(ABM_QUERYPOS, &Bar);
    Bar.rc.top = Bar.rc.bottom - 80;
    SHAppBarMessage(ABM_SETPOS, &Bar);
    ok(SystemParametersInfoW(SPI_GETWORKAREA, 0, &Work, 0), "The work area could not be read\n");
    ok(Work.bottom == Bar.rc.top, "The work area ends at %ld instead of the appbar's top %ld\n", Work.bottom, Bar.rc.top);
    SetCursorPos(0, 0);
    CheckMaximized(L"MaximizedStandardFrame", StandardProc, &Work, pGet, pFlush);
    CheckMaximized(L"MaximizedClientCaption", ClientCaptionProc, &Work, pGet, pFlush);
    SHAppBarMessage(ABM_REMOVE, &Bar);
    DestroyWindow(Bar.hWnd);
}
