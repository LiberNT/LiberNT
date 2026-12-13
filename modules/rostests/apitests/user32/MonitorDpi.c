/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the DPI of each monitor
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"
#include <winreg.h>
#include <libernt/monitordpi.h>

static BOOL (WINAPI *pGetDpiForMonitorInternal)(HMONITOR, UINT, UINT *, UINT *);
static DPI_AWARENESS_CONTEXT (WINAPI *pSetThreadDpiAwarenessContext)(DPI_AWARENESS_CONTEXT);
static UINT (WINAPI *pGetDpiForSystem)(VOID);
static UINT (WINAPI *pGetDpiForWindow)(HWND);

static BOOL
SetMonitorScale(HMONITOR Monitor, UINT Dpi)
{
    return (BOOL)NtUserCallTwoParam((DWORD_PTR)Monitor, Dpi, ROS_SET_MONITOR_DPI);
}

static UINT DpiChangedCount;
static WPARAM DpiChangedWParam;
static RECT DpiChangedRect;
static UINT DpiInHandler;

static UINT
MonitorDpiAs(HMONITOR Monitor, DPI_AWARENESS_CONTEXT Context)
{
    DPI_AWARENESS_CONTEXT Old = pSetThreadDpiAwarenessContext(Context);
    UINT DpiX = 0, DpiY = 0;

    ok(Old != NULL, "setting the thread awareness failed\n");
    ok(pGetDpiForMonitorInternal(Monitor, 0, &DpiX, &DpiY), "the monitor DPI query failed: %lu\n", GetLastError());
    ok(DpiX == DpiY, "the monitor DPI is %ux%u\n", DpiX, DpiY);
    pSetThreadDpiAwarenessContext(Old);
    return DpiX;
}

static UINT
CurrentMonitorDpi(HMONITOR Monitor)
{
    return MonitorDpiAs(Monitor, DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
}

#define DPI_LOG_MAX 32

static struct
{
    HWND hWnd;
    UINT Msg;
    WPARAM wParam;
    LPARAM lParam;
} DpiLog[DPI_LOG_MAX];
static ULONG DpiLogCount;

static LONG
DpiLogIndex(HWND hWnd, UINT Msg)
{
    ULONG Index;

    for (Index = 0; Index < DpiLogCount; Index++)
    {
        if (DpiLog[Index].hWnd == hWnd && DpiLog[Index].Msg == Msg)
            return (LONG)Index;
    }
    return -1;
}

static LRESULT CALLBACK
DpiWndProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    if ((Msg == WM_DPICHANGED || Msg == WM_DPICHANGED_BEFOREPARENT || Msg == WM_DPICHANGED_AFTERPARENT) &&
        DpiLogCount < DPI_LOG_MAX)
    {
        DpiLog[DpiLogCount].hWnd = hWnd;
        DpiLog[DpiLogCount].Msg = Msg;
        DpiLog[DpiLogCount].wParam = wParam;
        DpiLog[DpiLogCount++].lParam = lParam;
    }
    if (Msg == WM_DPICHANGED)
    {
        DpiChangedCount++;
        DpiChangedWParam = wParam;
        DpiChangedRect = *(const RECT *)lParam;
        DpiInHandler = pGetDpiForWindow(hWnd);
        return 0;
    }
    return DefWindowProcW(hWnd, Msg, wParam, lParam);
}

static HWND
CreateDpiWindow(DPI_AWARENESS_CONTEXT Context, HWND Parent)
{
    DPI_AWARENESS_CONTEXT Old = pSetThreadDpiAwarenessContext(Context);
    HWND hWnd = CreateWindowExW(0, L"MonitorDpiTest", NULL,
                                Parent ? WS_CHILD | WS_VISIBLE : WS_POPUP | WS_VISIBLE,
                                0, 0, Parent ? 40 : 200, Parent ? 20 : 100, Parent, NULL,
                                GetModuleHandleW(NULL), NULL);

    ok(hWnd != NULL, "creating a window failed: %lu\n", GetLastError());
    pSetThreadDpiAwarenessContext(Old);
    return hWnd;
}

static VOID
TestDescendantDpi(HMONITOR Monitor, UINT Saved, UINT Chosen, DPI_AWARENESS_CONTEXT Context, BOOL Told)
{
    static const UINT Messages[2] = { WM_DPICHANGED_BEFOREPARENT, WM_DPICHANGED_AFTERPARENT };
    LONG First, Second, Grandchild, Top;
    WNDCLASSW Class = { 0 };
    HWND Windows[4] = { NULL };
    ULONG Index;

    Class.lpfnWndProc = DpiWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"MonitorDpiTest";
    RegisterClassW(&Class);
    Windows[0] = CreateDpiWindow(Context, NULL);
    if (Windows[0])
        Windows[1] = CreateDpiWindow(Context, Windows[0]);
    if (Windows[1])
        Windows[2] = CreateDpiWindow(Context, Windows[1]);
    if (Windows[2])
        Windows[3] = CreateDpiWindow(Context, Windows[0]);
    if (Windows[3])
    {
        DpiLogCount = 0;
        ok(SetMonitorScale(Monitor, Chosen), "choosing %u DPI failed: %lu\n", Chosen, GetLastError());
        ok(DpiLogCount == (Told ? 7 : 1), "the windows got %lu DPI messages\n", DpiLogCount);
        Top = DpiLogIndex(Windows[0], WM_DPICHANGED);
        ok(Top == (Told ? 3 : 0), "the top-level window was told as number %ld\n", Top);
        for (Index = 0; Index < ARRAYSIZE(Messages); Index++)
        {
            First = DpiLogIndex(Windows[1], Messages[Index]);
            Grandchild = DpiLogIndex(Windows[2], Messages[Index]);
            Second = DpiLogIndex(Windows[3], Messages[Index]);
            ok(DpiLogIndex(Windows[0], Messages[Index]) == -1, "the top-level window got message %#x\n", Messages[Index]);
            if (!Told)
            {
                ok(First == -1 && Grandchild == -1 && Second == -1, "message %#x came as number %ld, %ld, %ld\n",
                   Messages[Index], First, Grandchild, Second);
                continue;
            }
            ok(First != -1 && Grandchild != -1 && Second != -1, "message %#x came as number %ld, %ld, %ld\n",
               Messages[Index], First, Grandchild, Second);
            if (Messages[Index] == WM_DPICHANGED_BEFOREPARENT)
                ok(Grandchild < First && First < Top && Second < Top, "before the parent the order is %ld, %ld, %ld, parent %ld\n",
                   Grandchild, First, Second, Top);
            else
                ok(Top < First && First < Grandchild && Top < Second, "after the parent the order is %ld, %ld, %ld, parent %ld\n",
                   First, Grandchild, Second, Top);
        }
        for (Index = 0; Index < DpiLogCount; Index++)
        {
            ok(DpiLog[Index].Msg == WM_DPICHANGED || (DpiLog[Index].wParam == 0 && DpiLog[Index].lParam == 0),
               "message %#x has the parameters %Ix, %Ix\n", DpiLog[Index].Msg, DpiLog[Index].wParam,
               (WPARAM)DpiLog[Index].lParam);
        }
        ok(SetMonitorScale(Monitor, Saved), "restoring %u DPI failed: %lu\n", Saved, GetLastError());
    }
    if (Windows[0])
        DestroyWindow(Windows[0]);
    UnregisterClassW(L"MonitorDpiTest", GetModuleHandleW(NULL));
}

static VOID
TestWindowDpi(HMONITOR Monitor, UINT Saved, UINT Chosen, UINT SystemDpi)
{
    WNDCLASSW Class = { 0 };
    HWND Aware, Child, SystemAware;

    Class.lpfnWndProc = DpiWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"MonitorDpiTest";
    RegisterClassW(&Class);
    Aware = CreateDpiWindow(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2, NULL);
    Child = CreateDpiWindow(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2, Aware);
    SystemAware = CreateDpiWindow(DPI_AWARENESS_CONTEXT_SYSTEM_AWARE, NULL);
    if (!Aware || !Child || !SystemAware)
        goto Done;
    ok(MonitorFromWindow(Aware, MONITOR_DEFAULTTONULL) == Monitor, "the window is not on the monitor whose scale changes\n");
    ok(pGetDpiForWindow(Aware) == Saved, "a per-monitor-aware window has %u DPI on a %u DPI monitor\n", pGetDpiForWindow(Aware), Saved);

    DpiChangedCount = 0;
    ok(SetMonitorScale(Monitor, Chosen), "choosing %u DPI failed: %lu\n", Chosen, GetLastError());
    ok(DpiChangedCount == 1, "the window was told %u times about the monitor's new scale\n", DpiChangedCount);
    ok(LOWORD(DpiChangedWParam) == Chosen && HIWORD(DpiChangedWParam) == Chosen,
       "WM_DPICHANGED gave %ux%u DPI, chose %u\n", LOWORD(DpiChangedWParam), HIWORD(DpiChangedWParam), Chosen);
    ok(DpiChangedRect.right - DpiChangedRect.left == MulDiv(200, Chosen, Saved) &&
       DpiChangedRect.bottom - DpiChangedRect.top == MulDiv(100, Chosen, Saved),
       "the suggested size is %ldx%ld\n", DpiChangedRect.right - DpiChangedRect.left, DpiChangedRect.bottom - DpiChangedRect.top);
    ok(DpiInHandler == Chosen, "during WM_DPICHANGED the window has %u DPI\n", DpiInHandler);
    ok(pGetDpiForWindow(Aware) == Chosen, "the window has %u DPI after the change to %u\n", pGetDpiForWindow(Aware), Chosen);
    ok(pGetDpiForWindow(Child) == Chosen, "a child window has %u DPI after the change to %u\n", pGetDpiForWindow(Child), Chosen);
    ok(pGetDpiForWindow(SystemAware) == SystemDpi, "a system-aware window has %u DPI\n", pGetDpiForWindow(SystemAware));

    DpiChangedCount = 0;
    ok(SetMonitorScale(Monitor, Saved), "restoring %u DPI failed: %lu\n", Saved, GetLastError());
    ok(DpiChangedCount == 1 && LOWORD(DpiChangedWParam) == Saved,
       "restoring told the window %u times, last %u DPI\n", DpiChangedCount, LOWORD(DpiChangedWParam));
    ok(pGetDpiForWindow(Aware) == Saved, "the window has %u DPI after restoring %u\n", pGetDpiForWindow(Aware), Saved);

    DpiChangedCount = 0;
    ok(SetMonitorScale(Monitor, Saved), "choosing the same %u DPI failed: %lu\n", Saved, GetLastError());
    ok(DpiChangedCount == 0, "the same scale told the window %u times\n", DpiChangedCount);

Done:
    if (SystemAware)
        DestroyWindow(SystemAware);
    if (Aware)
        DestroyWindow(Aware);
    UnregisterClassW(L"MonitorDpiTest", GetModuleHandleW(NULL));
}

typedef struct _MONITOR_PAIR
{
    HMONITOR Monitor[2];
    RECT Rect[2];
    WCHAR Device[2][CCHDEVICENAME];
    ULONG Count;
} MONITOR_PAIR;

static BOOL CALLBACK
FindApartMonitor(HMONITOR Monitor, HDC hdc, LPRECT Rect, LPARAM Param)
{
    MONITOR_PAIR *Pair = (MONITOR_PAIR *)Param;
    MONITORINFOEXW Info;
    RECT Overlap;

    Info.cbSize = sizeof(Info);
    if (!GetMonitorInfoW(Monitor, (MONITORINFO *)&Info))
        return TRUE;
    if (Pair->Count == 1 && IntersectRect(&Overlap, &Pair->Rect[0], &Info.rcMonitor))
        return TRUE;
    Pair->Monitor[Pair->Count] = Monitor;
    Pair->Rect[Pair->Count] = Info.rcMonitor;
    lstrcpynW(Pair->Device[Pair->Count], Info.szDevice, CCHDEVICENAME);
    return ++Pair->Count < 2;
}

static BOOL
ResizeDisplay(LPCWSTR Device, const RECT *Current, DEVMODEW *Saved)
{
    DEVMODEW Mode;
    DWORD Index;

    ZeroMemory(Saved, sizeof(*Saved));
    Saved->dmSize = sizeof(*Saved);
    if (!EnumDisplaySettingsW(Device, ENUM_CURRENT_SETTINGS, Saved))
        return FALSE;
    for (Index = 0; ; Index++)
    {
        ZeroMemory(&Mode, sizeof(Mode));
        Mode.dmSize = sizeof(Mode);
        if (!EnumDisplaySettingsW(Device, Index, &Mode))
            return FALSE;
        if (Mode.dmBitsPerPel == Saved->dmBitsPerPel &&
            (LONG)Mode.dmPelsWidth < Current->right - Current->left &&
            (LONG)Mode.dmPelsHeight < Current->bottom - Current->top &&
            Mode.dmPelsWidth >= 640)
        {
            break;
        }
    }
    Mode.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
    return ChangeDisplaySettingsExW(Device, &Mode, NULL, 0, NULL) == DISP_CHANGE_SUCCESSFUL;
}

static VOID
TestMoveAcrossMonitors(VOID)
{
    MONITOR_PAIR Pair = { 0 };
    WNDCLASSW Class = { 0 };
    DEVMODEW SavedMode;
    MONITORINFO Info = { sizeof(Info) };
    UINT Dpi[2], SavedDpi;
    BOOL Resized;
    HWND Aware = NULL;

    EnumDisplayMonitors(NULL, NULL, FindApartMonitor, (LPARAM)&Pair);
    if (Pair.Count < 2)
    {
        skip("no two monitors side by side\n");
        return;
    }
    Resized = ResizeDisplay(Pair.Device[1], &Pair.Rect[1], &SavedMode);
    ok(Resized, "giving %ls a smaller resolution failed\n", Pair.Device[1]);
    ok(GetMonitorInfoW(Pair.Monitor[1], &Info), "the second monitor went away: %lu\n", GetLastError());
    Pair.Rect[1] = Info.rcMonitor;
    Dpi[0] = CurrentMonitorDpi(Pair.Monitor[0]);
    SavedDpi = CurrentMonitorDpi(Pair.Monitor[1]);
    Dpi[1] = Dpi[0] == 144 ? 120 : 144;
    ok(SetMonitorScale(Pair.Monitor[1], Dpi[1]), "choosing %u DPI for the second monitor failed\n", Dpi[1]);

    Class.lpfnWndProc = DpiWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"MonitorDpiTest";
    RegisterClassW(&Class);
    Aware = CreateDpiWindow(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2, NULL);
    if (!Aware)
        goto Done;
    SetWindowPos(Aware, NULL, Pair.Rect[0].left + 10, Pair.Rect[0].top + 10, 200, 100, SWP_NOZORDER | SWP_NOACTIVATE);
    ok(pGetDpiForWindow(Aware) == Dpi[0], "on the first monitor the window has %u DPI, not %u\n", pGetDpiForWindow(Aware), Dpi[0]);

    DpiChangedCount = 0;
    SetWindowPos(Aware, NULL, Pair.Rect[1].left + 10, Pair.Rect[1].top + 10, 200, 100, SWP_NOZORDER | SWP_NOACTIVATE);
    ok(MonitorFromWindow(Aware, MONITOR_DEFAULTTONULL) == Pair.Monitor[1], "the window did not reach the second monitor\n");
    ok(DpiChangedCount == 1 && LOWORD(DpiChangedWParam) == Dpi[1],
       "moving to a %u DPI monitor told the window %u times, last %u DPI\n", Dpi[1], DpiChangedCount, LOWORD(DpiChangedWParam));
    ok(DpiChangedRect.left == Pair.Rect[1].left + 10 && DpiChangedRect.top == Pair.Rect[1].top + 10,
       "the suggested rectangle starts at %ld,%ld\n", DpiChangedRect.left, DpiChangedRect.top);
    ok(pGetDpiForWindow(Aware) == Dpi[1], "on the second monitor the window has %u DPI, not %u\n", pGetDpiForWindow(Aware), Dpi[1]);

    DpiChangedCount = 0;
    SetWindowPos(Aware, NULL, Pair.Rect[1].left + 20, Pair.Rect[1].top + 20, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    ok(DpiChangedCount == 0, "moving within one monitor told the window %u times\n", DpiChangedCount);

    DpiChangedCount = 0;
    SetWindowPos(Aware, NULL, Pair.Rect[0].left + 10, Pair.Rect[0].top + 10, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    ok(DpiChangedCount == 1 && LOWORD(DpiChangedWParam) == Dpi[0],
       "moving back told the window %u times, last %u DPI\n", DpiChangedCount, LOWORD(DpiChangedWParam));
    ok(pGetDpiForWindow(Aware) == Dpi[0], "back on the first monitor the window has %u DPI\n", pGetDpiForWindow(Aware));

Done:
    if (Aware)
        DestroyWindow(Aware);
    UnregisterClassW(L"MonitorDpiTest", GetModuleHandleW(NULL));
    ok(SetMonitorScale(Pair.Monitor[1], SavedDpi), "restoring %u DPI failed\n", SavedDpi);
    if (Resized)
        ok(ChangeDisplaySettingsExW(Pair.Device[1], &SavedMode, NULL, 0, NULL) == DISP_CHANGE_SUCCESSFUL,
           "restoring the resolution of %ls failed\n", Pair.Device[1]);
}

static BOOL
SavedScale(DWORD Serial, DWORD *Dpi)
{
    WCHAR Name[256], Text[12];
    DWORD Index, NameLength, Size, Type;
    BOOL Found = FALSE;
    HKEY Key;

    wsprintfW(Text, L"_%08lX_", Serial);
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Control Panel\\Desktop\\PerMonitorSettings", 0, KEY_READ, &Key) != ERROR_SUCCESS)
        return FALSE;
    for (Index = 0; !Found; Index++)
    {
        NameLength = ARRAYSIZE(Name);
        Size = sizeof(*Dpi);
        if (RegEnumValueW(Key, Index, Name, &NameLength, NULL, &Type, (BYTE *)Dpi, &Size) != ERROR_SUCCESS)
            break;
        Found = Type == REG_DWORD && wcsstr(Name, Text) != NULL;
    }
    if (Found)
        RegDeleteValueW(Key, Name);
    RegCloseKey(Key);
    return Found;
}

/* Two monitors of one model that take turns on an output keep a scale each */
static VOID
TestIdenticalMonitors(HMONITOR Monitor, UINT Saved)
{
    static const BYTE Header[8] = { 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00 };
    static const DWORD Serials[2] = { 0x4C4E5401, 0x4C4E5402 };
    static const UINT Dpis[2] = { 144, 120 };
    MONITORINFOEXW Info;
    DISPLAY_DEVICEW Device;
    WCHAR Path[MAX_PATH], *Cut;
    BYTE Edid[1024], Changed[1024];
    DWORD Size = sizeof(Edid), OldSize, Type = 0, Dpi, Index;
    LONG Error;
    HKEY Key;

    Info.cbSize = sizeof(Info);
    ZeroMemory(&Device, sizeof(Device));
    Device.cb = sizeof(Device);
    if (!GetMonitorInfoW(Monitor, (MONITORINFO *)&Info) ||
        !EnumDisplayDevicesW(Info.szDevice, 0, &Device, EDD_GET_DEVICE_INTERFACE_NAME) || wcslen(Device.DeviceID) < 5)
    {
        skip("the display has no monitor device\n");
        return;
    }
    if (wcslen(Device.DeviceID) > ARRAYSIZE(Path) - 64)
    {
        skip("the monitor device has the long name %ls\n", Device.DeviceID);
        return;
    }
    lstrcpyW(Path, L"SYSTEM\\CurrentControlSet\\Enum\\");
    lstrcatW(Path, Device.DeviceID + 4);
    Cut = wcsrchr(Path, L'#');
    if (Cut != NULL)
        *Cut = UNICODE_NULL;
    for (Cut = Path; *Cut; Cut++)
    {
        if (*Cut == L'#')
            *Cut = L'\\';
    }
    lstrcatW(Path, L"\\Device Parameters");
    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_READ | KEY_SET_VALUE, &Key);
    if (Error != ERROR_SUCCESS)
    {
        skip("%ls does not open: %ld\n", Path, Error);
        return;
    }
    Error = RegQueryValueExW(Key, L"EDID", NULL, &Type, Edid, &Size);
    OldSize = Error == ERROR_SUCCESS ? Size : 0;
    ZeroMemory(Changed, sizeof(Changed));
    CopyMemory(Changed, Edid, OldSize);
    CopyMemory(Changed, Header, sizeof(Header));
    for (Index = 0; Index < ARRAYSIZE(Serials); Index++)
    {
        CopyMemory(&Changed[12], &Serials[Index], sizeof(Serials[Index]));
        Error = RegSetValueExW(Key, L"EDID", 0, REG_BINARY, Changed, max(OldSize, 128));
        ok(Error == ERROR_SUCCESS, "writing the EDID failed with %ld\n", Error);
        ok(SetMonitorScale(Monitor, Dpis[Index]), "choosing %u DPI failed: %lu\n", Dpis[Index], GetLastError());
    }
    for (Index = 0; Index < ARRAYSIZE(Serials); Index++)
    {
        Dpi = 0;
        ok(SavedScale(Serials[Index], &Dpi), "no scale is kept for the monitor with the serial number %08lX\n", Serials[Index]);
        ok(Dpi == Dpis[Index], "the monitor with the serial number %08lX keeps %lu DPI, chose %u\n", Serials[Index], Dpi, Dpis[Index]);
    }
    if (OldSize != 0)
        RegSetValueExW(Key, L"EDID", 0, Type, Edid, OldSize);
    else
        RegDeleteValueW(Key, L"EDID");
    RegCloseKey(Key);
    ok(SetMonitorScale(Monitor, Saved), "restoring %u DPI failed: %lu\n", Saved, GetLastError());
}

START_TEST(MonitorDpi)
{
    HMODULE User32 = GetModuleHandleW(L"user32.dll");
    POINT Origin = { 0, 0 };
    HMONITOR Monitor = MonitorFromPoint(Origin, MONITOR_DEFAULTTOPRIMARY);
    UINT SystemDpi, Saved, Chosen;

    pGetDpiForMonitorInternal = (void *)GetProcAddress(User32, "GetDpiForMonitorInternal");
    pSetThreadDpiAwarenessContext = (void *)GetProcAddress(User32, "SetThreadDpiAwarenessContext");
    pGetDpiForSystem = (void *)GetProcAddress(User32, "GetDpiForSystem");
    pGetDpiForWindow = (void *)GetProcAddress(User32, "GetDpiForWindow");
    if (!pGetDpiForMonitorInternal || !pSetThreadDpiAwarenessContext || !pGetDpiForSystem || !pGetDpiForWindow)
    {
        skip("no monitor DPI query\n");
        return;
    }
    ok(GetProcAddress(User32, "LiberSetDpiForMonitor") == NULL, "user32 exports a function Windows does not have\n");
    SystemDpi = pGetDpiForSystem();
    ok(MonitorDpiAs(Monitor, DPI_AWARENESS_CONTEXT_SYSTEM_AWARE) == SystemDpi, "a system-aware caller does not get the system DPI\n");
    if (SystemDpi == USER_DEFAULT_SCREEN_DPI)
        ok(MonitorDpiAs(Monitor, DPI_AWARENESS_CONTEXT_UNAWARE) == USER_DEFAULT_SCREEN_DPI, "an unaware caller does not get 96\n");
    if (!is_reactos())
    {
        skip("no way to choose a monitor's scale\n");
        return;
    }

    Saved = CurrentMonitorDpi(Monitor);
    Chosen = Saved == 144 ? 120 : 144;
    SetLastError(0xdeadbeef);
    ok(!SetMonitorScale(NULL, Chosen), "a scale was set on no monitor\n");
    SetLastError(0xdeadbeef);
    ok(!SetMonitorScale(Monitor, 10), "a DPI of 10 was accepted\n");
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "a DPI of 10 failed with %lu\n", GetLastError());
    ok(CurrentMonitorDpi(Monitor) == Saved, "a refused scale changed the monitor's DPI\n");

    ok(SetMonitorScale(Monitor, Chosen), "choosing %u DPI failed: %lu\n", Chosen, GetLastError());
    ok(CurrentMonitorDpi(Monitor) == Chosen, "a per-monitor-aware caller gets %u DPI, chose %u\n", CurrentMonitorDpi(Monitor), Chosen);
    ok(MonitorDpiAs(Monitor, DPI_AWARENESS_CONTEXT_SYSTEM_AWARE) == SystemDpi, "a system-aware caller sees the monitor's own DPI\n");
    if (SystemDpi == USER_DEFAULT_SCREEN_DPI)
        ok(MonitorDpiAs(Monitor, DPI_AWARENESS_CONTEXT_UNAWARE) == USER_DEFAULT_SCREEN_DPI, "an unaware caller sees the monitor's own DPI\n");
    ok(pGetDpiForSystem() == SystemDpi, "the system DPI followed one monitor's scale\n");

    ok(SetMonitorScale(Monitor, Saved), "restoring %u DPI failed: %lu\n", Saved, GetLastError());
    ok(CurrentMonitorDpi(Monitor) == Saved, "the monitor kept %u DPI after restoring %u\n", CurrentMonitorDpi(Monitor), Saved);

    TestWindowDpi(Monitor, Saved, Chosen, SystemDpi);
    TestDescendantDpi(Monitor, Saved, Chosen, DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2, TRUE);
    TestDescendantDpi(Monitor, Saved, Chosen, DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE, FALSE);
    TestIdenticalMonitors(Monitor, Saved);
    TestMoveAcrossMonitors();
}
