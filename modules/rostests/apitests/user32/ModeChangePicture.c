/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that windows keep their picture when the display mode changes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define TOP_COLOR RGB(0, 160, 80)
#define CHILD_COLOR RGB(160, 0, 80)

static BOOL Drawing;
static ULONG Paints, Erases;

static LRESULT CALLBACK
PictureProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    PAINTSTRUCT Paint;

    switch (Message)
    {
        case WM_ERASEBKGND:
            if (!Drawing)
                Erases++;
            return 1;

        case WM_PAINT:
            BeginPaint(Window, &Paint);
            if (!Drawing)
                Paints++;
            EndPaint(Window, &Paint);
            return 0;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static VOID
DispatchMessages(VOID)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
}

static BOOL
Fill(HWND Window, COLORREF Color)
{
    HBRUSH Brush = CreateSolidBrush(Color);
    HDC Dc = GetDC(Window);
    BOOL Filled = FALSE;
    RECT Client;

    if (Brush != NULL && Dc != NULL && GetClientRect(Window, &Client))
        Filled = FillRect(Dc, &Client, Brush);
    GdiFlush();
    if (Dc != NULL)
        ReleaseDC(Window, Dc);
    if (Brush != NULL)
        DeleteObject(Brush);
    return Filled;
}

static VOID
CheckPicture(HWND Window, COLORREF Expected, PCSTR Name, PCSTR When)
{
    HDC Dc = GetDC(Window);
    COLORREF Color = GetPixel(Dc, 10, 10);

    ok(Color == Expected, "%s, %s: color %06lx, expected %06lx\n", When, Name, Color, Expected);
    ReleaseDC(Window, Dc);
}

static VOID
CheckChange(HWND Top, HWND Child, BOOL Resized, DEVMODEW *Mode, PCSTR When)
{
    LONG Result;

    Paints = Erases = 0;
    Result = ChangeDisplaySettingsExW(NULL, Mode, NULL, Mode ? CDS_FULLSCREEN : 0, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "%s: returned %ld\n", When, Result);
    CheckPicture(Top, TOP_COLOR, "window", When);
    CheckPicture(Child, CHILD_COLOR, "child", When);
    if (!Resized)
    {
        ok(!GetUpdateRect(Top, NULL, FALSE), "%s: the window has to paint\n", When);
        ok(!GetUpdateRect(Child, NULL, FALSE), "%s: the child has to paint\n", When);
    }
    DispatchMessages();
    if (!Resized)
    {
        ok(Paints == 0, "%s: %lu WM_PAINT\n", When, Paints);
        ok(Erases == 0, "%s: %lu WM_ERASEBKGND\n", When, Erases);
    }
    CheckPicture(Top, TOP_COLOR, "window after its messages", When);
    CheckPicture(Child, CHILD_COLOR, "child after its messages", When);
}

static VOID
TestWindow(PCSTR Name, DWORD Style, DWORD ExStyle, DEVMODEW *Smaller)
{
    HINSTANCE Instance = GetModuleHandleW(NULL);
    BOOL Resized = (Style & WS_MAXIMIZE) != 0;
    HWND Top, Child;
    CHAR When[64];

    Drawing = TRUE;
    Top = CreateWindowExW(ExStyle | WS_EX_TOPMOST | WS_EX_NOACTIVATE, L"ModeChangePicture", L"", Style | WS_CLIPCHILDREN,
                          40, 40, 300, 200, NULL, NULL, Instance, NULL);
    ok(Top != NULL, "%s: CreateWindow failed, error %lu\n", Name, GetLastError());
    if (Top == NULL)
        return;
    if (ExStyle & WS_EX_LAYERED)
        ok(SetLayeredWindowAttributes(Top, 0, 255, LWA_ALPHA), "%s: error %lu\n", Name, GetLastError());
    Child = CreateWindowExW(0, L"ModeChangePicture", L"", WS_CHILD | WS_VISIBLE, 100, 60, 80, 60, Top, NULL, Instance, NULL);
    ok(Child != NULL, "%s: CreateWindow failed, error %lu\n", Name, GetLastError());
    if (Child == NULL)
    {
        DestroyWindow(Top);
        return;
    }
    ShowWindow(Top, Resized ? SW_SHOWMAXIMIZED : SW_SHOWNOACTIVATE);
    UpdateWindow(Top);
    UpdateWindow(Child);
    DispatchMessages();
    if (!Fill(Top, TOP_COLOR) || !Fill(Child, CHILD_COLOR))
    {
        ok(FALSE, "%s: a window can't be filled\n", Name);
        DestroyWindow(Top);
        return;
    }
    Drawing = FALSE;
    CheckPicture(Top, TOP_COLOR, "window", Name);
    CheckPicture(Child, CHILD_COLOR, "child", Name);

    sprintf(When, "%s, smaller mode", Name);
    CheckChange(Top, Child, Resized, Smaller, When);
    sprintf(When, "%s, first mode again", Name);
    CheckChange(Top, Child, Resized, NULL, When);
    DestroyWindow(Top);
}

START_TEST(ModeChangePicture)
{
    WNDCLASSW Class = { 0 };
    DEVMODEW Current = { 0 }, Smaller = { 0 };
    HRESULT (WINAPI *IsCompositionEnabled)(BOOL *);
    BOOL Composited = FALSE;
    DWORD Index;
    ATOM Atom;

    IsCompositionEnabled = (PVOID)GetProcAddress(LoadLibraryW(L"dwmapi.dll"), "DwmIsCompositionEnabled");
    if (IsCompositionEnabled == NULL || FAILED(IsCompositionEnabled(&Composited)) || !Composited)
    {
        skip("Desktop composition is off\n");
        return;
    }
    Current.dmSize = Smaller.dmSize = sizeof(DEVMODEW);
    ok(EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &Current), "No current mode\n");
    for (Index = 0; EnumDisplaySettingsW(NULL, Index, &Smaller); Index++)
    {
        if (Smaller.dmPelsWidth < Current.dmPelsWidth && Smaller.dmPelsHeight < Current.dmPelsHeight &&
            Smaller.dmPelsWidth >= 640 && Smaller.dmPelsHeight >= 480 && Smaller.dmBitsPerPel == Current.dmBitsPerPel)
            break;
        Smaller.dmPelsWidth = 0;
    }
    if (Smaller.dmPelsWidth == 0)
    {
        skip("No smaller mode\n");
        return;
    }
    Smaller.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;

    Class.lpfnWndProc = PictureProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"ModeChangePicture";
    Atom = RegisterClassW(&Class);
    ok(Atom != 0, "RegisterClass failed, error %lu\n", GetLastError());
    if (Atom == 0)
        return;

    TestWindow("popup", WS_POPUP, 0, &Smaller);
    TestWindow("layered", WS_POPUP, WS_EX_LAYERED, &Smaller);
    TestWindow("maximized", WS_OVERLAPPEDWINDOW | WS_MAXIMIZE, 0, &Smaller);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
