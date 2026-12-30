/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DWM places and hit-tests the caption buttons of a window that removed its standard frame
 * COPYRIGHT:   Copyright 2026 logan <logan814106@gmail.com>
 */

#include <apitest.h>
#include <windows.h>
#include <dwmapi.h>
#include <uxtheme.h>

#ifndef DWMWA_CAPTION_BUTTON_BOUNDS
#define DWMWA_CAPTION_BUTTON_BOUNDS 5
#endif

typedef HRESULT (WINAPI *PFN_DwmGetWindowAttribute)(HWND, DWORD, PVOID, DWORD);
typedef HRESULT (WINAPI *PFN_DwmExtendFrameIntoClientArea)(HWND, const MARGINS *);
typedef BOOL (WINAPI *PFN_DwmDefWindowProc)(HWND, UINT, WPARAM, LPARAM, LRESULT *);
typedef HRESULT (WINAPI *PFN_DwmIsCompositionEnabled)(BOOL *);
typedef BOOL (WINAPI *PFN_IsThemeActive)(void);

static LRESULT CALLBACK
FramelessProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_NCCALCSIZE && WParam)
        return 0;
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static LRESULT
HitTest(PFN_DwmDefWindowProc DefProc, HWND Window, LONG X, LONG Y, BOOL *Handled)
{
    LRESULT Result = HTNOWHERE;

    *Handled = DefProc(Window, WM_NCHITTEST, 0, MAKELPARAM(X, Y), &Result);
    return Result;
}

START_TEST(extended_caption_buttons)
{
    static const WCHAR ClassName[] = L"ExtendedCaptionButtons";
    HMODULE DwmApi = LoadLibraryW(L"dwmapi.dll");
    HMODULE UxTheme = LoadLibraryW(L"uxtheme.dll");
    PFN_DwmGetWindowAttribute GetAttribute = NULL;
    PFN_DwmExtendFrameIntoClientArea ExtendFrame = NULL;
    PFN_DwmDefWindowProc DefProc = NULL;
    PFN_DwmIsCompositionEnabled IsComposition = NULL;
    PFN_IsThemeActive IsThemeActivePtr = NULL;
    MARGINS Margins = {8, 8, 40, 8};
    WNDCLASSW Class = {0};
    RECT Window, Bounds;
    BOOL Composited = FALSE, Handled;
    LONG Y, Sixth;
    LRESULT Result;
    HRESULT hr;
    HWND Frame = NULL;

    if (DwmApi)
    {
        GetAttribute = (PFN_DwmGetWindowAttribute)GetProcAddress(DwmApi, "DwmGetWindowAttribute");
        ExtendFrame = (PFN_DwmExtendFrameIntoClientArea)GetProcAddress(DwmApi, "DwmExtendFrameIntoClientArea");
        DefProc = (PFN_DwmDefWindowProc)GetProcAddress(DwmApi, "DwmDefWindowProc");
        IsComposition = (PFN_DwmIsCompositionEnabled)GetProcAddress(DwmApi, "DwmIsCompositionEnabled");
    }
    if (UxTheme)
        IsThemeActivePtr = (PFN_IsThemeActive)GetProcAddress(UxTheme, "IsThemeActive");
    if (!GetAttribute || !ExtendFrame || !DefProc || !IsComposition ||
        FAILED(IsComposition(&Composited)) || !Composited)
    {
        skip("DWM composition is not available\n");
        goto Cleanup;
    }
    trace("visual style %s\n", (IsThemeActivePtr && IsThemeActivePtr()) ? "active" : "inactive");

    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpfnWndProc = FramelessProc;
    Class.lpszClassName = ClassName;
    Class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    if (!RegisterClassW(&Class))
    {
        Class.lpszClassName = NULL;
        ok(FALSE, "RegisterClassW failed with %lu\n", GetLastError());
        goto Cleanup;
    }
    Frame = CreateWindowExW(0, ClassName, L"extended caption", WS_OVERLAPPEDWINDOW, 100, 100, 480, 320,
                            NULL, NULL, Class.hInstance, NULL);
    ok(Frame != NULL, "CreateWindow failed: %lu\n", GetLastError());
    if (!Frame)
        goto Cleanup;
    SetWindowPos(Frame, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    hr = ExtendFrame(Frame, &Margins);
    ok(hr == S_OK, "DwmExtendFrameIntoClientArea returned 0x%lx\n", hr);
    ShowWindow(Frame, SW_SHOWNORMAL);
    UpdateWindow(Frame);
    hr = DwmFlush();
    ok(hr == S_OK, "DwmFlush failed with 0x%lx\n", hr);
    if (hr != S_OK)
        goto Cleanup;

    if (!GetWindowRect(Frame, &Window))
    {
        ok(FALSE, "GetWindowRect failed with %lu\n", GetLastError());
        goto Cleanup;
    }
    SetRectEmpty(&Bounds);
    hr = GetAttribute(Frame, DWMWA_CAPTION_BUTTON_BOUNDS, &Bounds, sizeof(Bounds));
    ok(hr == S_OK, "DWMWA_CAPTION_BUTTON_BOUNDS returned 0x%lx\n", hr);
    ok(!IsRectEmpty(&Bounds), "caption button bounds are empty\n");
    if (hr != S_OK || IsRectEmpty(&Bounds))
        goto Cleanup;
    ok(Bounds.left > (Window.right - Window.left) / 2 && Bounds.right <= Window.right - Window.left,
       "caption buttons at %ld-%ld, window width %ld\n", Bounds.left, Bounds.right, Window.right - Window.left);
    ok(Bounds.top >= 0 && Bounds.bottom <= Margins.cyTopHeight,
       "caption buttons at rows %ld-%ld, extended frame %d\n", Bounds.top, Bounds.bottom, Margins.cyTopHeight);

    Y = Window.top + (Bounds.top + Bounds.bottom) / 2;
    Sixth = (Bounds.right - Bounds.left) / 6;
    Result = HitTest(DefProc, Frame, Window.left + Bounds.right - Sixth, Y, &Handled);
    ok(Handled && Result == HTCLOSE, "right third of the buttons: handled %d, hit %ld\n", Handled, (LONG)Result);
    Result = HitTest(DefProc, Frame, Window.left + (Bounds.left + Bounds.right) / 2, Y, &Handled);
    ok(Handled && Result == HTMAXBUTTON, "middle third of the buttons: handled %d, hit %ld\n", Handled, (LONG)Result);
    Result = HitTest(DefProc, Frame, Window.left + Bounds.left + Sixth, Y, &Handled);
    ok(Handled && Result == HTMINBUTTON, "left third of the buttons: handled %d, hit %ld\n", Handled, (LONG)Result);
    Result = HitTest(DefProc, Frame, Window.left + Bounds.left - 8, Y, &Handled);
    ok(!Handled, "left of the buttons: handled %d, hit %ld\n", Handled, (LONG)Result);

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
