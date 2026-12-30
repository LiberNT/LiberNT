/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Without a visual style, an extended window frame is filled like a classic caption
 * COPYRIGHT:   Copyright 2026 logan <logan814106@gmail.com>
 */

#include <apitest.h>
#include <windows.h>
#include <dwmapi.h>

typedef HRESULT (WINAPI *PFN_DwmExtendFrameIntoClientArea)(HWND, const MARGINS *);
typedef HRESULT (WINAPI *PFN_DwmIsCompositionEnabled)(BOOL *);
typedef BOOL (WINAPI *PFN_IsThemeActive)(void);

#define FILL_TOLERANCE 3
#define FILL_ROW 30

static LRESULT CALLBACK
FillProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_NCCALCSIZE && WParam)
        return 0;
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static COLORREF
Blend(COLORREF From, COLORREF To, LONG Offset, LONG Width)
{
    return RGB(GetRValue(From) + ((LONG)GetRValue(To) - (LONG)GetRValue(From)) * Offset / Width,
               GetGValue(From) + ((LONG)GetGValue(To) - (LONG)GetGValue(From)) * Offset / Width,
               GetBValue(From) + ((LONG)GetBValue(To) - (LONG)GetBValue(From)) * Offset / Width);
}

static BOOL
Near(COLORREF A, COLORREF B)
{
    return abs((int)GetRValue(A) - (int)GetRValue(B)) <= FILL_TOLERANCE &&
           abs((int)GetGValue(A) - (int)GetGValue(B)) <= FILL_TOLERANCE &&
           abs((int)GetBValue(A) - (int)GetBValue(B)) <= FILL_TOLERANCE;
}

static void
CheckFill(HWND Frame, BOOL Gradient)
{
    BOOL Active = GetForegroundWindow() == Frame;
    COLORREF From = GetSysColor(Active ? COLOR_ACTIVECAPTION : COLOR_INACTIVECAPTION);
    COLORREF To = Gradient ? GetSysColor(Active ? COLOR_GRADIENTACTIVECAPTION : COLOR_GRADIENTINACTIVECAPTION) : From;
    static const LONG Eighths[] = { 1, 4, 6 };
    RECT Window;
    HDC Screen;
    LONG Width;
    ULONG Index;

    if (!GetWindowRect(Frame, &Window))
    {
        ok(FALSE, "GetWindowRect failed with %lu\n", GetLastError());
        return;
    }
    Width = Window.right - Window.left;
    Screen = GetDC(NULL);
    ok(Screen != NULL, "GetDC failed with %lu\n", GetLastError());
    if (!Screen)
        return;
    for (Index = 0; Index < ARRAYSIZE(Eighths); ++Index)
    {
        LONG Offset = Width * Eighths[Index] / 8;
        COLORREF Expected = Blend(From, To, Offset, Width);
        COLORREF Pixel = GetPixel(Screen, Window.left + Offset, Window.top + FILL_ROW);

        ok(Pixel != CLR_INVALID && Near(Pixel, Expected), "gradient %d, active %d, column %ld of %ld: pixel %06lx, expected %06lx\n",
           Gradient, Active, Offset, Width, (ULONG)Pixel, (ULONG)Expected);
    }
    ReleaseDC(NULL, Screen);
}

static BOOL
SetGradient(HWND Frame, BOOL Gradient)
{
    BOOL Current = !Gradient;
    BOOL Changed = SystemParametersInfoW(SPI_SETGRADIENTCAPTIONS, 0, (PVOID)(ULONG_PTR)Gradient, SPIF_SENDCHANGE);
    HRESULT hr;

    ok(Changed, "Setting gradient to %d failed with %lu\n", Gradient, GetLastError());
    if (!Changed)
        return FALSE;
    Changed = SystemParametersInfoW(SPI_GETGRADIENTCAPTIONS, 0, &Current, 0);
    ok(Changed && Current == Gradient, "Requested gradient %d, read %d, success %d\n", Gradient, Current, Changed);
    if (!Changed || Current != Gradient)
        return FALSE;
    RedrawWindow(Frame, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW | RDW_FRAME);
    hr = DwmFlush();
    ok(hr == S_OK, "DwmFlush failed with 0x%lx\n", hr);
    return hr == S_OK;
}

START_TEST(extended_frame_fill)
{
    static const WCHAR ClassName[] = L"ExtendedFrameFill";
    HMODULE DwmApi = LoadLibraryW(L"dwmapi.dll");
    HMODULE UxTheme = LoadLibraryW(L"uxtheme.dll");
    PFN_DwmExtendFrameIntoClientArea ExtendFrame = NULL;
    PFN_DwmIsCompositionEnabled IsComposition = NULL;
    PFN_IsThemeActive IsThemeActivePtr = NULL;
    MARGINS Margins = {8, 8, 40, 8};
    WNDCLASSW Class = {0};
    BOOL Composited = FALSE, Gradient = FALSE, Saved;
    HRESULT hr;
    HWND Frame = NULL;

    if (DwmApi)
    {
        ExtendFrame = (PFN_DwmExtendFrameIntoClientArea)GetProcAddress(DwmApi, "DwmExtendFrameIntoClientArea");
        IsComposition = (PFN_DwmIsCompositionEnabled)GetProcAddress(DwmApi, "DwmIsCompositionEnabled");
    }
    if (UxTheme)
        IsThemeActivePtr = (PFN_IsThemeActive)GetProcAddress(UxTheme, "IsThemeActive");
    if (!ExtendFrame || !IsComposition || FAILED(IsComposition(&Composited)) || !Composited)
    {
        skip("DWM composition is not available\n");
        goto Cleanup;
    }
    if (!IsThemeActivePtr || IsThemeActivePtr())
    {
        skip("a visual style is active; the classic frame fill applies only without one\n");
        goto Cleanup;
    }
    Saved = SystemParametersInfoW(SPI_GETGRADIENTCAPTIONS, 0, &Gradient, 0);
    ok(Saved, "SPI_GETGRADIENTCAPTIONS failed: %lu\n", GetLastError());
    if (!Saved)
        goto Cleanup;

    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpfnWndProc = FillProc;
    Class.lpszClassName = ClassName;
    Class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    Class.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    if (!RegisterClassW(&Class))
    {
        Class.lpszClassName = NULL;
        ok(FALSE, "RegisterClassW failed with %lu\n", GetLastError());
        goto Cleanup;
    }
    Frame = CreateWindowExW(WS_EX_TOPMOST, ClassName, L"extended frame fill", WS_OVERLAPPEDWINDOW,
                            100, 100, 480, 320, NULL, NULL, Class.hInstance, NULL);
    ok(Frame != NULL, "CreateWindow failed: %lu\n", GetLastError());
    if (!Frame)
        goto Cleanup;
    SetWindowPos(Frame, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    hr = ExtendFrame(Frame, &Margins);
    ok(hr == S_OK, "DwmExtendFrameIntoClientArea returned 0x%lx\n", hr);
    ShowWindow(Frame, SW_SHOWNORMAL);
    SetForegroundWindow(Frame);
    UpdateWindow(Frame);
    hr = DwmFlush();
    ok(hr == S_OK, "DwmFlush failed with 0x%lx\n", hr);
    if (hr != S_OK)
        goto Cleanup;

    if (SetGradient(Frame, TRUE))
        CheckFill(Frame, TRUE);
    if (SetGradient(Frame, FALSE))
        CheckFill(Frame, FALSE);
    SetGradient(Frame, Gradient);

Cleanup:
    if (Frame)
        DestroyWindow(Frame);
    if (Class.lpszClassName)
        UnregisterClassW(ClassName, Class.hInstance);
    if (UxTheme)
        FreeLibrary(UxTheme);
    if (DwmApi)
        FreeLibrary(DwmApi);
}
