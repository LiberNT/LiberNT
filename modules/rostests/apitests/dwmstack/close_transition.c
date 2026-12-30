/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a closing window fades and shrinks out from its last frame as the theme's close transition
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <libernt/dwmframe.h>
#include <libernt/dwmprof.h>

#include "wallpaper.h"

typedef HRESULT (WINAPI *PFN_DWM_FLUSH)(VOID);

#define CLOSE_BACK RGB(30, 160, 60)
#define CLOSE_FACE RGB(200, 30, 30)

static LRESULT CALLBACK
CloseWndProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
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

/* CSS cubic-bezier(X1, Y1, X2, Y2) at Progress */
static double
CloseCurve(double Progress, double X1, double Y1, double X2, double Y2)
{
    double Low = 0.0, High = 1.0, T = 0.5;

    for (int i = 0; i < 60; i++)
    {
        T = (Low + High) / 2.0;
        if (3.0 * (1.0 - T) * (1.0 - T) * T * X1 + 3.0 * (1.0 - T) * T * T * X2 + T * T * T < Progress)
            Low = T;
        else
            High = T;
    }
    return 3.0 * (1.0 - T) * (1.0 - T) * T * Y1 + 3.0 * (1.0 - T) * T * T * Y2 + T * T * T;
}

static COLORREF
CloseScreen(LONG X, LONG Y)
{
    HDC Dc = GetDC(NULL);
    COLORREF Color = GetPixel(Dc, X, Y);

    ReleaseDC(NULL, Dc);
    return Color;
}

static HWND
CloseFace(VOID)
{
    HWND Window = CreateWindowExW(WS_EX_TOPMOST, L"DwmCloseTransition", L"", WS_OVERLAPPED | WS_CAPTION, 100, 80, 600,
                                  440, NULL, NULL, GetModuleHandleW(NULL), NULL);

    if (Window)
    {
        SetWindowLongPtrW(Window, GWLP_USERDATA, (LONG_PTR)CLOSE_FACE);
        ShowWindow(Window, SW_SHOWNOACTIVATE);
        UpdateWindow(Window);
    }
    return Window;
}

static VOID
CheckBlend(PCSTR Stage, COLORREF Pixel, double Alpha)
{
    LONG Red = (LONG)(GetRValue(CLOSE_FACE) * Alpha + GetRValue(CLOSE_BACK) * (1.0 - Alpha) + 0.5);
    LONG Green = (LONG)(GetGValue(CLOSE_FACE) * Alpha + GetGValue(CLOSE_BACK) * (1.0 - Alpha) + 0.5);
    LONG Blue = (LONG)(GetBValue(CLOSE_FACE) * Alpha + GetBValue(CLOSE_BACK) * (1.0 - Alpha) + 0.5);

    ok(abs(GetRValue(Pixel) - Red) <= 4 && abs(GetGValue(Pixel) - Green) <= 4 && abs(GetBValue(Pixel) - Blue) <= 4,
       "%s the closing window shows 0x%06lx instead of its last frame at %.3f opacity, 0x%06lx\n", Stage, Pixel, Alpha,
       (ULONG)RGB(Red, Green, Blue));
}

START_TEST(close_transition)
{
    HMODULE DwmApi = LoadLibraryW(L"dwmapi.dll");
    PFN_DWM_FLUSH pFlush = DwmApi ? (PFN_DWM_FLUSH)GetProcAddress(DwmApi, "DwmFlush") : NULL;
    HWND Desktop = GetDesktopWindow(), Back = NULL, Face = NULL;
    HANDLE Open = GetPropW(Desktop, DWM_PROP_OPEN_TRANSITION), Close = GetPropW(Desktop, DWM_PROP_CLOSE_TRANSITION);
    HANDLE Curve = GetPropW(Desktop, DWM_PROP_CLOSE_TRANSITION_CURVE);
    ANIMATIONINFO Saved = { sizeof(Saved) }, Animate = { sizeof(Animate), 1 };
    double Eased = CloseCurve(0.9, 179 / 255.0, 0.0, 1.0, 128 / 255.0);
    WNDCLASSW Class = { 0 };
    POINT Client = { 0, 0 };
    RECT Rect;

    if (!pFlush)
    {
        skip("dwmapi.dll misses DwmFlush\n");
        return;
    }
    SetCursorPos(0, 0);
    SystemParametersInfoW(SPI_GETANIMATION, sizeof(Saved), &Saved, 0);
    SystemParametersInfoW(SPI_SETANIMATION, sizeof(Animate), &Animate, 0);
    RemovePropW(Desktop, DWM_PROP_OPEN_TRANSITION);
    SetPropW(Desktop, DWM_PROP_CLOSE_TRANSITION, (HANDLE)(ULONG_PTR)DWM_OPEN_TRANSITION_PACK(950, 160));
    SetPropW(Desktop, DWM_PROP_CLOSE_TRANSITION_CURVE, (HANDLE)(ULONG_PTR)DWM_TRANSITION_CURVE(179, 0, 255, 128));
    SetPropW(Desktop, DWM_PROP_CLOSE_TRANSITION_PROGRESS, (HANDLE)(ULONG_PTR)(900 + 1));
    Class.lpfnWndProc = CloseWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"DwmCloseTransition";
    RegisterClassW(&Class);
    Back = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"DwmCloseTransition", L"", WS_POPUP, 40, 20, 720, 560,
                           NULL, NULL, GetModuleHandleW(NULL), NULL);
    if (Back)
    {
        SetWindowLongPtrW(Back, GWLP_USERDATA, (LONG_PTR)CLOSE_BACK);
        ShowWindow(Back, SW_SHOWNOACTIVATE);
        UpdateWindow(Back);
    }
    Face = Back ? CloseFace() : NULL;
    ok(Face != NULL, "The windows could not be created\n");
    if (!Face)
        goto Done;
    pFlush();
    GetWindowRect(Face, &Rect);
    ClientToScreen(Face, &Client);
    ok(CloseScreen((Rect.left + Rect.right) / 2, (Rect.top + Rect.bottom) / 2) == CLOSE_FACE,
       "The window shows 0x%06lx before it closes\n", CloseScreen((Rect.left + Rect.right) / 2, (Rect.top + Rect.bottom) / 2));

    ShowWindow(Face, SW_HIDE);
    pFlush();
    CheckBlend("90% into the transition after it hid", CloseScreen((Rect.left + Rect.right) / 2, (Rect.top + Rect.bottom) / 2),
               1.0 - Eased);
    {
        LONG Center = (Rect.left + Rect.right) / 2;
        LONG Shrunk = Center + (LONG)((Client.x - Center) * (1.0 - 0.05 * Eased) + 0.5);
        COLORREF Outside = CloseScreen(Client.x + 2, (Rect.top + Rect.bottom) / 2);
        COLORREF Inside = CloseScreen(Shrunk + 4, (Rect.top + Rect.bottom) / 2);

        ok(Shrunk - Client.x >= 6, "The test window is too small to see the window shrink (%ld px)\n", Shrunk - Client.x);
        ok(GetRValue(Outside) < 60, "The closing window still covers its client edge, 0x%06lx, instead of shrinking to %.3f\n",
           Outside, 1.0 - 0.05 * Eased);
        ok(GetRValue(Inside) >= 60, "The shrunk closing window's client edge shows 0x%06lx instead of its last frame\n",
           Inside);
    }
    SetPropW(Desktop, DWM_PROP_CLOSE_TRANSITION_PROGRESS, (HANDLE)(ULONG_PTR)(1000 + 1));
    RedrawWindow(Back, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
    pFlush();
    ok(CloseScreen((Rect.left + Rect.right) / 2, (Rect.top + Rect.bottom) / 2) == CLOSE_BACK,
       "Once the transition ends the closed window still shows 0x%06lx\n",
       CloseScreen((Rect.left + Rect.right) / 2, (Rect.top + Rect.bottom) / 2));
    DestroyWindow(Face);

    SetPropW(Desktop, DWM_PROP_CLOSE_TRANSITION_PROGRESS, (HANDLE)(ULONG_PTR)(900 + 1));
    Face = CloseFace();
    pFlush();
    DestroyWindow(Face);
    Face = NULL;
    pFlush();
    CheckBlend("90% into the transition after it was destroyed",
               CloseScreen((Rect.left + Rect.right) / 2, (Rect.top + Rect.bottom) / 2), 1.0 - Eased);
    SetPropW(Desktop, DWM_PROP_CLOSE_TRANSITION_PROGRESS, (HANDLE)(ULONG_PTR)(1000 + 1));
    RedrawWindow(Back, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
    pFlush();

Done:
    if (Face)
        DestroyWindow(Face);
    if (Back)
        DestroyWindow(Back);
    UnregisterClassW(L"DwmCloseTransition", GetModuleHandleW(NULL));
    RemovePropW(Desktop, DWM_PROP_CLOSE_TRANSITION_PROGRESS);
    if (Close)
        SetPropW(Desktop, DWM_PROP_CLOSE_TRANSITION, Close);
    else
        RemovePropW(Desktop, DWM_PROP_CLOSE_TRANSITION);
    if (Curve)
        SetPropW(Desktop, DWM_PROP_CLOSE_TRANSITION_CURVE, Curve);
    else
        RemovePropW(Desktop, DWM_PROP_CLOSE_TRANSITION_CURVE);
    if (Open)
        SetPropW(Desktop, DWM_PROP_OPEN_TRANSITION, Open);
    SystemParametersInfoW(SPI_SETANIMATION, sizeof(Saved), &Saved, 0);
}

typedef HRESULT (WINAPI *PFN_TRACE_START)(ULONG *);
typedef HRESULT (WINAPI *PFN_TRACE_STOP)(ULONG, DPT_SNAPSHOT *, ULONG);

#define WALLPAPER_LEVEL 0x3A

/* What the compositor uploads in a few frames of a closing window, in screens; no window is repainted meanwhile */
static double
UploadedScreens(PFN_TRACE_START Start, PFN_TRACE_STOP Stop, PFN_DWM_FLUSH pFlush, PCWSTR Wallpaper, ULONGLONG *Frames)
{
    static DPT_SNAPSHOT Snapshot;
    double Screen = (double)GetSystemMetrics(SM_CXVIRTUALSCREEN) * GetSystemMetrics(SM_CYVIRTUALSCREEN) * sizeof(ULONG);
    ULONG Session = 0, Frame;
    HRESULT hr;

    *Frames = 0;
    hr = Start(&Session);
    ok(hr == S_OK, "DwmProfileStartCapture returned %#lx\n", hr);
    if (FAILED(hr))
        return 0.0;
    if (Wallpaper)
        ok(SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, (PVOID)Wallpaper, 0), "The wallpaper could not be set\n");
    for (Frame = 0; Frame < 4; ++Frame)
        ok_hr(pFlush(), S_OK);
    ZeroMemory(&Snapshot, sizeof(Snapshot));
    hr = Stop(Session, &Snapshot, sizeof(Snapshot));
    ok(SUCCEEDED(hr) && (Snapshot.Available & 1), "DwmProfileStopCapture returned %#lx, domains %#lx\n", hr,
       Snapshot.Available);
    *Frames = Snapshot.Domain[0].Counter[DPT_BEGIN].Completed;
    return Snapshot.Domain[0].Counter[DPT_CPU_UPLOAD].Bytes / Screen;
}

/* A value that does not exist reads as absent, every other failure as an error */
static BOOL
ReadDesktopSetting(HKEY Key, PCWSTR Name, PWSTR Value, DWORD Bytes, BOOL *Present)
{
    DWORD Type = REG_NONE, Size = Bytes - sizeof(WCHAR);
    LONG Error = RegQueryValueExW(Key, Name, NULL, &Type, (PBYTE)Value, &Size);

    *Present = Error == ERROR_SUCCESS;
    ok(Error == ERROR_FILE_NOT_FOUND || (Error == ERROR_SUCCESS && Type == REG_SZ),
       "%ls could not be read, error %ld, type %lu\n", Name, Error, Type);
    return Error == ERROR_FILE_NOT_FOUND || (Error == ERROR_SUCCESS && Type == REG_SZ);
}

static VOID
WriteDesktopSetting(HKEY Key, PCWSTR Name, PCWSTR Value)
{
    LONG Error;

    if (Value)
        Error = RegSetValueExW(Key, Name, 0, REG_SZ, (const BYTE *)Value, (lstrlenW(Value) + 1) * sizeof(WCHAR));
    else
        Error = RegDeleteValueW(Key, Name);
    ok(Error == ERROR_SUCCESS, "%ls could not be %ls, error %ld\n", Name, Value ? L"written" : L"removed", Error);
}

static VOID
RestoreDesktopProp(HWND Desktop, PCWSTR Name, HANDLE Value)
{
    if (Value)
        SetPropW(Desktop, Name, Value);
    else
        RemovePropW(Desktop, Name);
}

static VOID
CheckClosingUploads(PFN_TRACE_START Start, PFN_TRACE_STOP Stop, PFN_DWM_FLUSH pFlush, PCWSTR Wallpaper)
{
    POINT Probe = { GetSystemMetrics(SM_CXSCREEN) - 40, 40 };
    HWND Desktop = GetDesktopWindow(), Face, Cover;
    ULONGLONG Frames;
    double Screens;
    COLORREF Color;
    HDC Dc;

    Face = CloseFace();
    ok(Face != NULL, "The window could not be created\n");
    if (!Face)
        return;
    ok_hr(pFlush(), S_OK);
    ShowWindow(Face, SW_HIDE);
    ok_hr(pFlush(), S_OK);
    ok_hr(pFlush(), S_OK);
    Screens = UploadedScreens(Start, Stop, pFlush, NULL, &Frames);
    ok(Frames != 0, "The closing window was not drawn\n");
    ok(Screens < 1.0, "%I64u frames of a closing window uploaded the unchanged wallpaper, %.2f screens\n", Frames,
       Screens);

    Screens = UploadedScreens(Start, Stop, pFlush, Wallpaper, &Frames);
    ok(Screens >= 1.0, "%I64u frames after the wallpaper was set uploaded %.2f screens\n", Frames, Screens);
    Cover = WindowFromPoint(Probe);
    ok(Cover == Desktop, "Window %p covers the wallpaper at %ld,%ld\n", Cover, Probe.x, Probe.y);
    Dc = GetDC(NULL);
    Color = GetPixel(Dc, Probe.x, Probe.y);
    ReleaseDC(NULL, Dc);
    ok(Color == RGB(WALLPAPER_LEVEL, WALLPAPER_LEVEL, WALLPAPER_LEVEL), "The desktop shows 0x%06lx, not the new wallpaper\n",
       Color);

    SetPropW(Desktop, DWM_PROP_CLOSE_TRANSITION_PROGRESS, (HANDLE)(ULONG_PTR)(1000 + 1));
    ok_hr(pFlush(), S_OK);
    DestroyWindow(Face);
    ok_hr(pFlush(), S_OK);
}

START_TEST(close_transition_wallpaper)
{
    HMODULE DwmApi = LoadLibraryW(L"dwmapi.dll"), Profiler = LoadLibraryW(L"dwmprof.dll");
    PFN_DWM_FLUSH pFlush = DwmApi ? (PFN_DWM_FLUSH)GetProcAddress(DwmApi, "DwmFlush") : NULL;
    PFN_TRACE_START Start = Profiler ? (PFN_TRACE_START)GetProcAddress(Profiler, "DwmProfileStartCapture") : NULL;
    PFN_TRACE_STOP Stop = Profiler ? (PFN_TRACE_STOP)GetProcAddress(Profiler, "DwmProfileStopCapture") : NULL;
    HWND Desktop = GetDesktopWindow(), Shell = GetShellWindow();
    HANDLE Open = GetPropW(Desktop, DWM_PROP_OPEN_TRANSITION), Close = GetPropW(Desktop, DWM_PROP_CLOSE_TRANSITION);
    HANDLE Progress = GetPropW(Desktop, DWM_PROP_CLOSE_TRANSITION_PROGRESS);
    ANIMATIONINFO Saved = { sizeof(Saved) }, Animate = { sizeof(Animate), 1 };
    WCHAR Previous[MAX_PATH] = L"", Folder[MAX_PATH], Path[MAX_PATH], Style[16] = L"", Tile[16] = L"";
    BOOL StylePresent = FALSE, TilePresent = FALSE;
    WNDCLASSW Class = { 0 };
    HKEY Key = NULL;
    DWORD Length;

    if (!pFlush || !Start || !Stop)
    {
        skip("The compositor has no presentation trace\n");
    }
    else if (!SystemParametersInfoW(SPI_GETANIMATION, sizeof(Saved), &Saved, 0) ||
             !SystemParametersInfoW(SPI_GETDESKWALLPAPER, _countof(Previous), Previous, 0) ||
             RegOpenKeyExW(HKEY_CURRENT_USER, L"Control Panel\\Desktop", 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &Key) !=
                 ERROR_SUCCESS ||
             !ReadDesktopSetting(Key, L"WallpaperStyle", Style, sizeof(Style), &StylePresent) ||
             !ReadDesktopSetting(Key, L"TileWallpaper", Tile, sizeof(Tile), &TilePresent))
    {
        ok(FALSE, "The desktop settings could not be read, error %lu\n", GetLastError());
    }
    else if ((Length = GetTempPathW(_countof(Folder), Folder)) == 0 || Length >= _countof(Folder) ||
             !GetTempFileNameW(Folder, L"dwm", 0, Path))
    {
        ok(FALSE, "No temporary file for the wallpaper, error %lu\n", GetLastError());
    }
    else
    {
        WriteDesktopSetting(Key, L"WallpaperStyle", L"10");
        WriteDesktopSetting(Key, L"TileWallpaper", L"0");
        ok(WriteSolidWallpaper(Path, WALLPAPER_LEVEL), "%ls could not be written, error %lu\n", Path, GetLastError());

        ok(SystemParametersInfoW(SPI_SETANIMATION, sizeof(Animate), &Animate, 0), "The animations could not be enabled\n");
        RemovePropW(Desktop, DWM_PROP_OPEN_TRANSITION);
        SetPropW(Desktop, DWM_PROP_CLOSE_TRANSITION, (HANDLE)(ULONG_PTR)DWM_OPEN_TRANSITION_PACK(950, 160));
        SetPropW(Desktop, DWM_PROP_CLOSE_TRANSITION_PROGRESS, (HANDLE)(ULONG_PTR)(500 + 1));
        Class.lpfnWndProc = CloseWndProc;
        Class.hInstance = GetModuleHandleW(NULL);
        Class.lpszClassName = L"DwmCloseTransition";
        RegisterClassW(&Class);
        /* The shell's window paints the wallpaper itself and would hide what the compositor draws */
        if (Shell)
            ShowWindow(Shell, SW_HIDE);

        CheckClosingUploads(Start, Stop, pFlush, Path);

        UnregisterClassW(L"DwmCloseTransition", GetModuleHandleW(NULL));
        RestoreDesktopProp(Desktop, DWM_PROP_CLOSE_TRANSITION_PROGRESS, Progress);
        RestoreDesktopProp(Desktop, DWM_PROP_CLOSE_TRANSITION, Close);
        RestoreDesktopProp(Desktop, DWM_PROP_OPEN_TRANSITION, Open);
        ok(SystemParametersInfoW(SPI_SETANIMATION, sizeof(Saved), &Saved, 0), "The animations could not be restored\n");
        WriteDesktopSetting(Key, L"WallpaperStyle", StylePresent ? Style : NULL);
        WriteDesktopSetting(Key, L"TileWallpaper", TilePresent ? Tile : NULL);
        ok(SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, Previous, 0), "The wallpaper could not be restored\n");
        if (Shell)
            ShowWindow(Shell, SW_SHOWNA);
        ok(DeleteFileW(Path), "%ls could not be deleted, error %lu\n", Path, GetLastError());
    }
    if (Key)
        RegCloseKey(Key);
    if (Profiler)
        FreeLibrary(Profiler);
    if (DwmApi)
        FreeLibrary(DwmApi);
}

#define EXIT_ENV L"DWMSTACK_CLOSE_EXIT"
#define EXIT_EVENT(Name) L"Local\\DwmCloseExit." Name

static VOID
CloseExitChild(VOID)
{
    HANDLE Ready = OpenEventW(EVENT_MODIFY_STATE | SYNCHRONIZE, FALSE, EXIT_EVENT(L"Ready"));
    HANDLE Hide = OpenEventW(EVENT_MODIFY_STATE | SYNCHRONIZE, FALSE, EXIT_EVENT(L"Hide"));
    HANDLE Hidden = OpenEventW(EVENT_MODIFY_STATE | SYNCHRONIZE, FALSE, EXIT_EVENT(L"Hidden"));
    WNDCLASSW Class = { 0 };
    HWND Face;

    if (!Ready || !Hide || !Hidden)
        return;
    Class.lpfnWndProc = CloseWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"DwmCloseTransition";
    RegisterClassW(&Class);
    Face = CloseFace();
    if (!Face)
        return;
    GdiFlush();
    SetEvent(Ready);
    WaitForSingleObject(Hide, INFINITE);
    ShowWindow(Face, SW_HIDE);
    SetEvent(Hidden);
    for (;;)
        WaitForSingleObject(Hide, INFINITE);
}

static DWORD
CloseCompositorPid(VOID)
{
    HWND Notify = FindWindowW(L"LiberNT.Dwm.Notification", NULL);
    DWORD Pid = 0;

    if (Notify)
        GetWindowThreadProcessId(Notify, &Pid);
    return Pid;
}

START_TEST(close_transition_exit)
{
    HMODULE DwmApi = LoadLibraryW(L"dwmapi.dll");
    PFN_DWM_FLUSH pFlush = DwmApi ? (PFN_DWM_FLUSH)GetProcAddress(DwmApi, "DwmFlush") : NULL;
    HWND Desktop = GetDesktopWindow(), Back = NULL;
    HANDLE Open = GetPropW(Desktop, DWM_PROP_OPEN_TRANSITION), Close = GetPropW(Desktop, DWM_PROP_CLOSE_TRANSITION);
    HANDLE Curve = GetPropW(Desktop, DWM_PROP_CLOSE_TRANSITION_CURVE);
    HANDLE Ready = NULL, Hide = NULL, Hidden = NULL;
    ANIMATIONINFO Saved = { sizeof(Saved) }, Animate = { sizeof(Animate), 1 };
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info = { 0 };
    WCHAR Path[MAX_PATH], Command[MAX_PATH + 32];
    WNDCLASSW Class = { 0 };
    DWORD Compositor;
    BOOL Started;
    COLORREF Pixel;

    if (GetEnvironmentVariableW(EXIT_ENV, Path, _countof(Path)))
    {
        CloseExitChild();
        ExitProcess(0);
    }
    if (!pFlush)
    {
        skip("dwmapi.dll misses DwmFlush\n");
        return;
    }
    SetCursorPos(0, 0);
    SystemParametersInfoW(SPI_GETANIMATION, sizeof(Saved), &Saved, 0);
    SystemParametersInfoW(SPI_SETANIMATION, sizeof(Animate), &Animate, 0);
    RemovePropW(Desktop, DWM_PROP_OPEN_TRANSITION);
    SetPropW(Desktop, DWM_PROP_CLOSE_TRANSITION, (HANDLE)(ULONG_PTR)DWM_OPEN_TRANSITION_PACK(950, 160));
    SetPropW(Desktop, DWM_PROP_CLOSE_TRANSITION_CURVE, (HANDLE)(ULONG_PTR)DWM_TRANSITION_CURVE(179, 0, 255, 128));
    SetPropW(Desktop, DWM_PROP_CLOSE_TRANSITION_PROGRESS, (HANDLE)(ULONG_PTR)(900 + 1));
    Class.lpfnWndProc = CloseWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"DwmCloseTransition";
    RegisterClassW(&Class);
    Back = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"DwmCloseTransition", L"", WS_POPUP, 40, 20, 720, 560,
                           NULL, NULL, GetModuleHandleW(NULL), NULL);
    if (Back)
    {
        SetWindowLongPtrW(Back, GWLP_USERDATA, (LONG_PTR)CLOSE_BACK);
        ShowWindow(Back, SW_SHOWNOACTIVATE);
        UpdateWindow(Back);
    }
    Ready = CreateEventW(NULL, FALSE, FALSE, EXIT_EVENT(L"Ready"));
    Hide = CreateEventW(NULL, FALSE, FALSE, EXIT_EVENT(L"Hide"));
    Hidden = CreateEventW(NULL, FALSE, FALSE, EXIT_EVENT(L"Hidden"));
    GetModuleFileNameW(NULL, Path, _countof(Path));
    wsprintfW(Command, L"\"%s\" close_transition_exit", Path);
    SetEnvironmentVariableW(EXIT_ENV, L"1");
    Started = Back && Ready && Hide && Hidden &&
              CreateProcessW(Path, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info);
    SetEnvironmentVariableW(EXIT_ENV, NULL);
    ok(Started, "The closing process could not be started: %lu\n", GetLastError());
    if (!Started)
        goto Done;
    {
        HANDLE Handles[2] = { Ready, Info.hProcess };

        if (WaitForMultipleObjects(2, Handles, FALSE, INFINITE) != WAIT_OBJECT_0)
            goto Done;
        pFlush();
        Compositor = CloseCompositorPid();
        SetEvent(Hide);
        Handles[0] = Hidden;
        if (WaitForMultipleObjects(2, Handles, FALSE, INFINITE) != WAIT_OBJECT_0)
            goto Done;
    }
    ok(TerminateProcess(Info.hProcess, 1), "The closing process could not be stopped: %lu\n", GetLastError());
    WaitForSingleObject(Info.hProcess, INFINITE);
    ok(pFlush() == S_OK, "DwmFlush after the closing process exited failed\n");
    ok(CloseCompositorPid() == Compositor && Compositor != 0,
       "The compositor (pid %lu) did not survive a process that exited during its close transition (now %lu)\n",
       Compositor, CloseCompositorPid());
    SetPropW(Desktop, DWM_PROP_CLOSE_TRANSITION_PROGRESS, (HANDLE)(ULONG_PTR)(1000 + 1));
    RedrawWindow(Back, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
    ok(pFlush() == S_OK, "DwmFlush after the transition ended failed\n");
    Pixel = CloseScreen(400, 300);
    ok(Pixel == CLOSE_BACK, "The exited process's closed window leaves 0x%06lx behind instead of 0x%06lx\n", Pixel,
       (ULONG)CLOSE_BACK);

Done:
    if (Info.hProcess)
    {
        TerminateProcess(Info.hProcess, 1);
        CloseHandle(Info.hProcess);
        CloseHandle(Info.hThread);
    }
    if (Hidden) CloseHandle(Hidden);
    if (Hide) CloseHandle(Hide);
    if (Ready) CloseHandle(Ready);
    if (Back)
        DestroyWindow(Back);
    UnregisterClassW(L"DwmCloseTransition", GetModuleHandleW(NULL));
    RemovePropW(Desktop, DWM_PROP_CLOSE_TRANSITION_PROGRESS);
    if (Close)
        SetPropW(Desktop, DWM_PROP_CLOSE_TRANSITION, Close);
    else
        RemovePropW(Desktop, DWM_PROP_CLOSE_TRANSITION);
    if (Curve)
        SetPropW(Desktop, DWM_PROP_CLOSE_TRANSITION_CURVE, Curve);
    else
        RemovePropW(Desktop, DWM_PROP_CLOSE_TRANSITION_CURVE);
    if (Open)
        SetPropW(Desktop, DWM_PROP_OPEN_TRANSITION, Open);
    SystemParametersInfoW(SPI_SETANIMATION, sizeof(Saved), &Saved, 0);
}

#define ORDER_UPPER RGB(30, 60, 200)

static HWND
OrderWindow(LONG X, LONG Y, COLORREF Color)
{
    HWND Window = CreateWindowExW(WS_EX_TOPMOST, L"DwmCloseTransition", L"", WS_OVERLAPPED | WS_CAPTION, X, Y, 420, 320,
                                  NULL, NULL, GetModuleHandleW(NULL), NULL);

    if (Window)
    {
        SetWindowLongPtrW(Window, GWLP_USERDATA, (LONG_PTR)Color);
        ShowWindow(Window, SW_SHOWNOACTIVATE);
        UpdateWindow(Window);
    }
    return Window;
}

START_TEST(close_transition_order)
{
    HMODULE DwmApi = LoadLibraryW(L"dwmapi.dll");
    PFN_DWM_FLUSH pFlush = DwmApi ? (PFN_DWM_FLUSH)GetProcAddress(DwmApi, "DwmFlush") : NULL;
    HWND Desktop = GetDesktopWindow(), Back = NULL, Lower = NULL, Upper = NULL;
    HANDLE Open = GetPropW(Desktop, DWM_PROP_OPEN_TRANSITION), Close = GetPropW(Desktop, DWM_PROP_CLOSE_TRANSITION);
    HANDLE Curve = GetPropW(Desktop, DWM_PROP_CLOSE_TRANSITION_CURVE);
    ANIMATIONINFO Saved = { sizeof(Saved) }, Animate = { sizeof(Animate), 1 };
    double Alpha = 1.0 - CloseCurve(0.5, 179 / 255.0, 0.0, 1.0, 128 / 255.0);
    WNDCLASSW Class = { 0 };
    COLORREF Overlap, UpperOnly;
    LONG Red, Green, Blue;

    if (!pFlush)
    {
        skip("dwmapi.dll misses DwmFlush\n");
        return;
    }
    SetCursorPos(0, 0);
    SystemParametersInfoW(SPI_GETANIMATION, sizeof(Saved), &Saved, 0);
    SystemParametersInfoW(SPI_SETANIMATION, sizeof(Animate), &Animate, 0);
    RemovePropW(Desktop, DWM_PROP_OPEN_TRANSITION);
    SetPropW(Desktop, DWM_PROP_CLOSE_TRANSITION, (HANDLE)(ULONG_PTR)DWM_OPEN_TRANSITION_PACK(950, 160));
    SetPropW(Desktop, DWM_PROP_CLOSE_TRANSITION_CURVE, (HANDLE)(ULONG_PTR)DWM_TRANSITION_CURVE(179, 0, 255, 128));
    SetPropW(Desktop, DWM_PROP_CLOSE_TRANSITION_PROGRESS, (HANDLE)(ULONG_PTR)(500 + 1));
    Class.lpfnWndProc = CloseWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"DwmCloseTransition";
    RegisterClassW(&Class);
    Back = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"DwmCloseTransition", L"", WS_POPUP, 20, 20, 760, 560,
                           NULL, NULL, GetModuleHandleW(NULL), NULL);
    if (Back)
    {
        SetWindowLongPtrW(Back, GWLP_USERDATA, (LONG_PTR)CLOSE_BACK);
        ShowWindow(Back, SW_SHOWNOACTIVATE);
        UpdateWindow(Back);
    }
    Lower = Back ? OrderWindow(60, 60, CLOSE_FACE) : NULL;
    Upper = Lower ? OrderWindow(300, 200, ORDER_UPPER) : NULL;
    ok(Upper != NULL, "The windows could not be created\n");
    if (!Upper)
        goto Done;
    pFlush();
    ok(CloseScreen(400, 300) == ORDER_UPPER, "The upper window shows 0x%06lx where the two overlap\n", CloseScreen(400, 300));

    ShowWindow(Lower, SW_HIDE);
    pFlush();
    Overlap = CloseScreen(400, 300);
    ok(Overlap == ORDER_UPPER,
       "Half way through the lower window's close transition the upper window shows 0x%06lx where they overlap: the "
       "closing window's last frame is drawn over the window above it\n", Overlap);

    ShowWindow(Upper, SW_HIDE);
    pFlush();
    UpperOnly = CloseScreen(640, 470);
    Red = (LONG)(GetRValue(ORDER_UPPER) * Alpha + GetRValue(CLOSE_BACK) * (1.0 - Alpha) + 0.5);
    Green = (LONG)(GetGValue(ORDER_UPPER) * Alpha + GetGValue(CLOSE_BACK) * (1.0 - Alpha) + 0.5);
    Blue = (LONG)(GetBValue(ORDER_UPPER) * Alpha + GetBValue(CLOSE_BACK) * (1.0 - Alpha) + 0.5);
    ok(abs(GetRValue(UpperOnly) - Red) <= 4 && abs(GetGValue(UpperOnly) - Green) <= 4 && abs(GetBValue(UpperOnly) - Blue) <= 4,
       "The upper window's close transition shows 0x%06lx instead of its own last frame at %.3f opacity, 0x%06lx\n",
       UpperOnly, Alpha, (ULONG)RGB(Red, Green, Blue));
    SetPropW(Desktop, DWM_PROP_CLOSE_TRANSITION_PROGRESS, (HANDLE)(ULONG_PTR)(1000 + 1));
    RedrawWindow(Back, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
    pFlush();

Done:
    if (Upper)
        DestroyWindow(Upper);
    if (Lower)
        DestroyWindow(Lower);
    if (Back)
        DestroyWindow(Back);
    UnregisterClassW(L"DwmCloseTransition", GetModuleHandleW(NULL));
    RemovePropW(Desktop, DWM_PROP_CLOSE_TRANSITION_PROGRESS);
    if (Close)
        SetPropW(Desktop, DWM_PROP_CLOSE_TRANSITION, Close);
    else
        RemovePropW(Desktop, DWM_PROP_CLOSE_TRANSITION);
    if (Curve)
        SetPropW(Desktop, DWM_PROP_CLOSE_TRANSITION_CURVE, Curve);
    else
        RemovePropW(Desktop, DWM_PROP_CLOSE_TRANSITION_CURVE);
    if (Open)
        SetPropW(Desktop, DWM_PROP_OPEN_TRANSITION, Open);
    SystemParametersInfoW(SPI_SETANIMATION, sizeof(Saved), &Saved, 0);
}
