/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the desktop window's erase reaches the screen only through the compositor
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <libernt/dwmframe.h>
#include <libernt/dwmprof.h>

typedef HRESULT (WINAPI *PFN_DWM_FLUSH)(VOID);
typedef HRESULT (WINAPI *PFN_DWM_IS_COMPOSITION_ENABLED)(BOOL *);
typedef HRESULT (WINAPI *PFN_PROFILE_START)(ULONG *);
typedef HRESULT (WINAPI *PFN_PROFILE_STOP)(ULONG, DPT_SNAPSHOT *, ULONG);

#define ERASE_COVER RGB(0, 200, 0)

static LRESULT CALLBACK
EraseWndProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_ERASEBKGND)
    {
        RECT Client;
        HBRUSH Brush = CreateSolidBrush(ERASE_COVER);

        GetClientRect(Window, &Client);
        FillRect((HDC)wParam, &Client, Brush);
        DeleteObject(Brush);
        return 1;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static COLORREF
EraseRead(POINT Point)
{
    HDC Screen = GetDC(NULL);
    COLORREF Color = GetPixel(Screen, Point.x, Point.y);

    ReleaseDC(NULL, Screen);
    return Color;
}

static UINT
EraseHideCovers(HWND Desktop, POINT Point, HWND *Hidden, UINT Limit)
{
    UINT Count = 0;
    HWND Window;

    while (Count < Limit && (Window = WindowFromPoint(Point)) != NULL && Window != Desktop)
    {
        Window = GetAncestor(Window, GA_ROOT);
        ShowWindow(Window, SW_HIDE);
        if (IsWindowVisible(Window))
            break;
        Hidden[Count++] = Window;
    }
    return Count;
}

START_TEST(desktop_erase)
{
    HMODULE DwmApi = LoadLibraryW(L"dwmapi.dll");
    PFN_DWM_IS_COMPOSITION_ENABLED IsCompositionEnabled =
        DwmApi ? (PFN_DWM_IS_COMPOSITION_ENABLED)GetProcAddress(DwmApi, "DwmIsCompositionEnabled") : NULL;
    PFN_DWM_FLUSH Flush = DwmApi ? (PFN_DWM_FLUSH)GetProcAddress(DwmApi, "DwmFlush") : NULL;
    HWND Desktop = GetDesktopWindow(), Shell = FindWindowW(L"Progman", NULL), Cover = NULL;
    BOOL ShellShown = Shell != NULL && IsWindowVisible(Shell);
    RECT Area = { 200, 200, 400, 300 };
    POINT Point = { 300, 250 };
    HWND Hidden[32];
    UINT HiddenCount;
    WNDCLASSW Class = { 0 };
    BOOL Enabled = FALSE;
    COLORREF Wallpaper, Seen;
    HMODULE Profiler = LoadLibraryW(L"dwmprof.dll");
    PFN_PROFILE_START ProfileStart = Profiler ? (PFN_PROFILE_START)GetProcAddress(Profiler, "DwmProfileStartCapture") : NULL;
    PFN_PROFILE_STOP ProfileStop = Profiler ? (PFN_PROFILE_STOP)GetProcAddress(Profiler, "DwmProfileStopCapture") : NULL;
    static DPT_SNAPSHOT Snapshot;
    ULONG Session = 0;

    if (!IsCompositionEnabled || !Flush || FAILED(IsCompositionEnabled(&Enabled)) || !Enabled)
    {
        skip("Desktop composition is off\n");
        return;
    }
    if (ShellShown)
        ShowWindow(Shell, SW_HIDE);
    HiddenCount = EraseHideCovers(Desktop, Point, Hidden, _countof(Hidden));
    ok(Flush() == S_OK, "DwmFlush failed\n");
    ok(WindowFromPoint(Point) == Desktop, "The desktop window does not own the test point\n");
    Wallpaper = EraseRead(Point);
    ok(Wallpaper != ERASE_COVER, "The wallpaper has the cover colour\n");

    Class.lpfnWndProc = EraseWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"DwmDesktopErase";
    RegisterClassW(&Class);
    Cover = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"DwmDesktopErase", L"",
                            WS_POPUP, Area.left, Area.top, Area.right - Area.left, Area.bottom - Area.top, NULL, NULL,
                            Class.hInstance, NULL);
    ok(Cover != NULL, "Creating the layered window failed\n");
    if (!Cover)
        goto Cleanup;
    SetLayeredWindowAttributes(Cover, 0, 255, LWA_ALPHA);
    ShowWindow(Cover, SW_SHOWNOACTIVATE);
    UpdateWindow(Cover);
    ok(Flush() == S_OK, "DwmFlush failed\n");
    Seen = EraseRead(Point);
    ok(Seen == ERASE_COVER, "The layered window shows 0x%06lx instead of 0x%06lx\n", Seen, (ULONG)ERASE_COVER);

    /* The owner's clock can read one tick ahead of the kernel's when the hold starts */
    ok(ProfileStart && ProfileStop && SUCCEEDED(ProfileStart(&Session)), "The compositor profile could not be started\n");
    ok(SetPropW(Desktop, DWM_PROP_COMPOSITION_HOLD, (HANDLE)(ULONG_PTR)((GetTickCount() + 16) | 1)),
       "The composition hold could not be taken\n");
    ShowWindow(Cover, SW_HIDE);
    RedrawWindow(Desktop, &Area, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ERASENOW | RDW_UPDATENOW);
    Seen = EraseRead(Point);
    ok(Seen == ERASE_COVER, "Under the composition hold the desktop erase put 0x%06lx on the screen instead of the held 0x%06lx\n",
       Seen, (ULONG)ERASE_COVER);
    RemovePropW(Desktop, DWM_PROP_COMPOSITION_HOLD);
    ok(Flush() == S_OK, "DwmFlush after the hold failed\n");
    Seen = EraseRead(Point);
    ok(Seen == Wallpaper, "After the hold the screen shows 0x%06lx instead of the wallpaper 0x%06lx\n", Seen, Wallpaper);
    if (Session && ProfileStop && SUCCEEDED(ProfileStop(Session, &Snapshot, sizeof(Snapshot))) && (Snapshot.Available & 1))
    {
        ULONGLONG Screen = (ULONGLONG)GetSystemMetrics(SM_CXSCREEN) * GetSystemMetrics(SM_CYSCREEN) * 4;

        ok(Snapshot.Domain[0].Counter[DPT_FRAME].Bytes < Screen,
           "Composing the erased %ldx%ld area presented %I64u bytes, a whole screen is %I64u\n", Area.right - Area.left,
           Area.bottom - Area.top, Snapshot.Domain[0].Counter[DPT_FRAME].Bytes, Screen);
    }
    else
        ok(0, "The compositor profile could not be read\n");

Cleanup:
    RemovePropW(Desktop, DWM_PROP_COMPOSITION_HOLD);
    if (Cover)
        DestroyWindow(Cover);
    UnregisterClassW(L"DwmDesktopErase", GetModuleHandleW(NULL));
    if (Profiler)
        FreeLibrary(Profiler);
    while (HiddenCount != 0)
        ShowWindow(Hidden[--HiddenCount], SW_SHOWNA);
    if (ShellShown)
        ShowWindow(Shell, SW_SHOWNA);
}
