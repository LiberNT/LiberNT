/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The monitors of the desktop agree with their display devices and the virtual screen
 * COPYRIGHT:   Copyright 2026 Ahmed Arif <arif193@gmail.com>
 */

#include "precomp.h"
#include <d3dkmthk.h>
#include <winreg.h>
#include <commctrl.h>
#include <libernt/displayscale.h>
#include "gdi/eng/displayattach.h"
#include "gdi/eng/multilayout.h"
#include "user/ntuser/multiwork.h"
#include "user/user32/wine/displaysource.h"

#define MAX_MONITORS 16
#define SNAP_RELEASE_SLACK_TEST 12
#define PROBE_COLOR RGB(0x12, 0x9A, 0x56)

static LONG (WINAPI *pGetDisplayConfigBufferSizes)(UINT32, UINT32 *, UINT32 *);
static LONG (WINAPI *pQueryDisplayConfig)(UINT32, UINT32 *, DISPLAYCONFIG_PATH_INFO *, UINT32 *,
                                          DISPLAYCONFIG_MODE_INFO *, DISPLAYCONFIG_TOPOLOGY_ID *);
static LONG (WINAPI *pDisplayConfigGetDeviceInfo)(DISPLAYCONFIG_DEVICE_INFO_HEADER *);

typedef struct _MONITOR_LIST
{
    ULONG Count;
    HMONITOR Handles[MAX_MONITORS];
} MONITOR_LIST;

static BOOL CALLBACK
CollectMonitor(HMONITOR Monitor, HDC Dc, LPRECT Rect, LPARAM Param)
{
    MONITOR_LIST *List = (MONITOR_LIST *)Param;

    UNREFERENCED_PARAMETER(Dc);
    UNREFERENCED_PARAMETER(Rect);
    if (List->Count < MAX_MONITORS)
        List->Handles[List->Count] = Monitor;
    List->Count++;
    return TRUE;
}

static ULONG
CountAttachedDevices(void)
{
    DISPLAY_DEVICEW Device;
    ULONG Attached = 0;
    DWORD Index;

    for (Index = 0;; Index++)
    {
        Device.cb = sizeof(Device);
        if (!EnumDisplayDevicesW(NULL, Index, &Device, 0))
            break;
        if (Device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP)
            Attached++;
    }
    return Attached;
}

static DWORD
DeviceState(PCWSTR Name)
{
    DISPLAY_DEVICEW Device;
    DWORD Index;

    for (Index = 0;; Index++)
    {
        Device.cb = sizeof(Device);
        if (!EnumDisplayDevicesW(NULL, Index, &Device, 0))
            return 0;
        if (!wcscmp(Device.DeviceName, Name))
            return Device.StateFlags;
    }
}

static void
TestMonitor(HMONITOR Monitor, RECT *Union, ULONG *Primaries)
{
    MONITORINFOEXW Info;
    DEVMODEW Mode;
    DWORD State;
    POINT Center, Cursor;

    Info.cbSize = sizeof(Info);
    ok(GetMonitorInfoW(Monitor, (MONITORINFO *)&Info), "GetMonitorInfo failed with %lu\n", GetLastError());
    ok(Info.rcWork.left >= Info.rcMonitor.left && Info.rcWork.top >= Info.rcMonitor.top &&
       Info.rcWork.right <= Info.rcMonitor.right && Info.rcWork.bottom <= Info.rcMonitor.bottom,
       "%ls: work area %s outside the monitor %s\n", Info.szDevice, wine_dbgstr_rect(&Info.rcWork),
       wine_dbgstr_rect(&Info.rcMonitor));

    State = DeviceState(Info.szDevice);
    ok(State & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP, "%ls: state 0x%lx is not attached to the desktop\n", Info.szDevice, State);

    ZeroMemory(&Mode, sizeof(Mode));
    Mode.dmSize = sizeof(Mode);
    ok(EnumDisplaySettingsExW(Info.szDevice, ENUM_CURRENT_SETTINGS, &Mode, 0), "%ls: no current mode\n", Info.szDevice);
    ok(Mode.dmPosition.x == Info.rcMonitor.left && Mode.dmPosition.y == Info.rcMonitor.top,
       "%ls: mode position (%ld,%ld), monitor %s\n", Info.szDevice, Mode.dmPosition.x, Mode.dmPosition.y,
       wine_dbgstr_rect(&Info.rcMonitor));
    ok((LONG)Mode.dmPelsWidth == Info.rcMonitor.right - Info.rcMonitor.left &&
       (LONG)Mode.dmPelsHeight == Info.rcMonitor.bottom - Info.rcMonitor.top,
       "%ls: mode %lux%lu, monitor %s\n", Info.szDevice, Mode.dmPelsWidth, Mode.dmPelsHeight,
       wine_dbgstr_rect(&Info.rcMonitor));

    Center.x = (Info.rcMonitor.left + Info.rcMonitor.right) / 2;
    Center.y = (Info.rcMonitor.top + Info.rcMonitor.bottom) / 2;
    ok(MonitorFromPoint(Center, MONITOR_DEFAULTTONULL) == Monitor, "%ls: its centre belongs to another monitor\n", Info.szDevice);
    ok(SetCursorPos(Center.x, Center.y), "%ls: SetCursorPos failed with %lu\n", Info.szDevice, GetLastError());
    ok(GetCursorPos(&Cursor) && Cursor.x == Center.x && Cursor.y == Center.y,
       "%ls: the cursor went to (%ld,%ld) for (%ld,%ld)\n", Info.szDevice, Cursor.x, Cursor.y, Center.x, Center.y);

    if (Info.dwFlags & MONITORINFOF_PRIMARY)
    {
        (*Primaries)++;
        ok(State & DISPLAY_DEVICE_PRIMARY_DEVICE, "%ls: primary monitor, device state 0x%lx\n", Info.szDevice, State);
        ok(Info.rcMonitor.left == 0 && Info.rcMonitor.top == 0, "%ls: primary monitor at %s\n", Info.szDevice,
           wine_dbgstr_rect(&Info.rcMonitor));
        ok(Info.rcMonitor.right == GetSystemMetrics(SM_CXSCREEN) && Info.rcMonitor.bottom == GetSystemMetrics(SM_CYSCREEN),
           "%ls: primary monitor %s, screen %dx%d\n", Info.szDevice, wine_dbgstr_rect(&Info.rcMonitor),
           GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
    }
    UnionRect(Union, Union, &Info.rcMonitor);
}

/* A window on a monitor other than the primary one has pixels of its own there */
static void
TestDrawingOnMonitor(HMONITOR Monitor)
{
    MONITORINFO Info;
    COLORREF Color;
    HBRUSH Brush;
    HRGN Region;
    POINT Origin;
    RECT Client, Box;
    HWND Window;
    HDC Dc;
    int x, y;

    Info.cbSize = sizeof(Info);
    if (!GetMonitorInfoW(Monitor, &Info) || (Info.dwFlags & MONITORINFOF_PRIMARY))
        return;
    x = Info.rcMonitor.left + 40;
    y = Info.rcMonitor.top + 40;
    Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"STATIC", NULL, WS_POPUP | WS_VISIBLE, x, y, 64, 64,
                             NULL, NULL, NULL, NULL);
    ok(Window != NULL, "CreateWindowEx failed with %lu\n", GetLastError());
    if (Window == NULL)
        return;
    ok(MonitorFromWindow(Window, MONITOR_DEFAULTTONULL) == Monitor, "the window is not on its monitor\n");

    Dc = GetDC(Window);
    Brush = CreateSolidBrush(PROBE_COLOR);
    GetClientRect(Window, &Client);
    FillRect(Dc, &Client, Brush);
    DeleteObject(Brush);
    Color = GetPixel(Dc, 32, 32);
    ok(GetDCOrgEx(Dc, &Origin), "GetDCOrgEx failed with %lu\n", GetLastError());
    ok(Origin.x == x && Origin.y == y, "the window DC origin is (%ld,%ld), the window is at (%d,%d)\n", Origin.x,
       Origin.y, x, y);
    Region = CreateRectRgn(0, 0, 0, 0);
    ok(GetRandomRgn(Dc, Region, SYSRGN) == 1, "GetRandomRgn(SYSRGN) failed\n");
    GetRgnBox(Region, &Box);
    ok(Box.left == x && Box.top == y && Box.right == x + 64 && Box.bottom == y + 64,
       "the system region of the window at (%d,%d) is %s\n", x, y, wine_dbgstr_rect(&Box));
    DeleteObject(Region);
    ReleaseDC(Window, Dc);
    ok(Color == PROBE_COLOR, "the window reads 0x%06lx at (%d,%d), expected 0x%06lx\n", Color, x + 32, y + 32,
       (ULONG)PROBE_COLOR);
    DestroyWindow(Window);
}

/* Each active display path names the monitor its source mode covers */
static void
TestDisplayConfig(const MONITOR_LIST *List)
{
    DISPLAYCONFIG_PATH_INFO Paths[MAX_MONITORS];
    DISPLAYCONFIG_MODE_INFO Modes[MAX_MONITORS * 2];
    DISPLAYCONFIG_SOURCE_DEVICE_NAME SourceName;
    const DISPLAYCONFIG_SOURCE_MODE *Source;
    MONITORINFOEXW Info;
    UINT32 PathCount = 0, ModeCount = 0;
    UINT32 Path;
    ULONG Index;
    LONG Result;
    BOOL Found;

    pGetDisplayConfigBufferSizes = (void *)GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDisplayConfigBufferSizes");
    pQueryDisplayConfig = (void *)GetProcAddress(GetModuleHandleW(L"user32.dll"), "QueryDisplayConfig");
    pDisplayConfigGetDeviceInfo = (void *)GetProcAddress(GetModuleHandleW(L"user32.dll"), "DisplayConfigGetDeviceInfo");
    if (pGetDisplayConfigBufferSizes == NULL || pQueryDisplayConfig == NULL || pDisplayConfigGetDeviceInfo == NULL)
    {
        skip("no display configuration API\n");
        return;
    }
    Result = pGetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &PathCount, &ModeCount);
    ok(Result == ERROR_SUCCESS, "GetDisplayConfigBufferSizes returned %ld\n", Result);
    ok(PathCount == List->Count, "%u active paths, %lu monitors\n", PathCount, List->Count);
    if (Result != ERROR_SUCCESS || PathCount == 0 || PathCount > MAX_MONITORS || ModeCount > RTL_NUMBER_OF(Modes))
        return;
    Result = pQueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &PathCount, Paths, &ModeCount, Modes, NULL);
    ok(Result == ERROR_SUCCESS, "QueryDisplayConfig returned %ld\n", Result);
    if (Result != ERROR_SUCCESS)
        return;

    for (Path = 0; Path < PathCount; Path++)
    {
        ok(Paths[Path].sourceInfo.modeInfoIdx < ModeCount, "path %u: source mode %u of %u\n", Path,
           Paths[Path].sourceInfo.modeInfoIdx, ModeCount);
        if (Paths[Path].sourceInfo.modeInfoIdx >= ModeCount)
            continue;
        ok(Modes[Paths[Path].sourceInfo.modeInfoIdx].infoType == DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE,
           "path %u: mode type %d\n", Path, Modes[Paths[Path].sourceInfo.modeInfoIdx].infoType);
        Source = &Modes[Paths[Path].sourceInfo.modeInfoIdx].sourceMode;

        ZeroMemory(&SourceName, sizeof(SourceName));
        SourceName.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
        SourceName.header.size = sizeof(SourceName);
        SourceName.header.adapterId = Paths[Path].sourceInfo.adapterId;
        SourceName.header.id = Paths[Path].sourceInfo.id;
        Result = pDisplayConfigGetDeviceInfo(&SourceName.header);
        ok(Result == ERROR_SUCCESS, "path %u: source name query returned %ld\n", Path, Result);

        Found = FALSE;
        for (Index = 0; Index < List->Count && !Found; Index++)
        {
            Info.cbSize = sizeof(Info);
            if (!GetMonitorInfoW(List->Handles[Index], (MONITORINFO *)&Info))
                continue;
            Found = Info.rcMonitor.left == Source->position.x && Info.rcMonitor.top == Source->position.y &&
                    Info.rcMonitor.right - Info.rcMonitor.left == (LONG)Source->width &&
                    Info.rcMonitor.bottom - Info.rcMonitor.top == (LONG)Source->height;
            if (Found && Result == ERROR_SUCCESS)
                ok(!wcscmp(SourceName.viewGdiDeviceName, Info.szDevice), "path %u: source %ls covers the monitor of %ls\n",
                   Path, SourceName.viewGdiDeviceName, Info.szDevice);
        }
        ok(Found, "path %u: no monitor at (%ld,%ld) %ux%u\n", Path, Source->position.x, Source->position.y,
           Source->width, Source->height);
    }
}

static BOOL
ListsMode(PCWSTR Device, UINT Width, UINT Height)
{
    DEVMODEW Mode;
    DWORD Index;

    for (Index = 0; ; Index++)
    {
        ZeroMemory(&Mode, sizeof(Mode));
        Mode.dmSize = sizeof(Mode);
        if (!EnumDisplaySettingsExW(Device, Index, &Mode, EDS_RAWMODE))
            return FALSE;
        if (Mode.dmPelsWidth == Width && Mode.dmPelsHeight == Height && Mode.dmBitsPerPel == 32)
            return TRUE;
    }
}

static void
TestModeLists(void)
{
    NTSTATUS (APIENTRY *pOpenAdapter)(D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME *);
    NTSTATUS (APIENTRY *pGetModeList)(D3DKMT_GETDISPLAYMODELIST *);
    NTSTATUS (APIENTRY *pCloseAdapter)(const D3DKMT_CLOSEADAPTER *);
    HMODULE Gdi32 = GetModuleHandleW(L"gdi32.dll");
    HMODULE Win32u = LoadLibraryW(L"win32u.dll");
    D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME Open;
    D3DKMT_GETDISPLAYMODELIST List;
    D3DKMT_CLOSEADAPTER Close;
    DISPLAY_DEVICEW Device;
    D3DKMT_DISPLAYMODE *Modes;
    ULONG Missing, Checked, Mode;
    DWORD Index;

    pOpenAdapter = (void *)GetProcAddress(Gdi32, "D3DKMTOpenAdapterFromGdiDisplayName");
    pGetModeList = (void *)GetProcAddress(Gdi32, "D3DKMTGetDisplayModeList");
    pCloseAdapter = (void *)GetProcAddress(Gdi32, "D3DKMTCloseAdapter");
    if (!pGetModeList && Win32u)
        pGetModeList = (void *)GetProcAddress(Win32u, "NtGdiDdDDIGetDisplayModeList");
    if (!pCloseAdapter && Win32u)
        pCloseAdapter = (void *)GetProcAddress(Win32u, "NtGdiDdDDICloseAdapter");
    if (!pOpenAdapter || !pGetModeList || !pCloseAdapter)
    {
        skip("no D3DKMT display mode list\n");
        return;
    }
    for (Index = 0; ; Index++)
    {
        Device.cb = sizeof(Device);
        if (!EnumDisplayDevicesW(NULL, Index, &Device, 0))
            break;
        if (!(Device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) || (Device.StateFlags & DISPLAY_DEVICE_MIRRORING_DRIVER))
            continue;
        ZeroMemory(&Open, sizeof(Open));
        lstrcpynW(Open.DeviceName, Device.DeviceName, ARRAYSIZE(Open.DeviceName));
        if (pOpenAdapter(&Open) < 0)
        {
            skip("%ls: no adapter for D3DKMT\n", Device.DeviceName);
            continue;
        }
        ZeroMemory(&List, sizeof(List));
        List.hAdapter = Open.hAdapter;
        List.VidPnSourceId = Open.VidPnSourceId;
        Modes = NULL;
        if (pGetModeList(&List) >= 0 && List.ModeCount != 0 &&
            (Modes = HeapAlloc(GetProcessHeap(), 0, List.ModeCount * sizeof(*Modes))) != NULL)
        {
            List.pModeList = Modes;
            ok(pGetModeList(&List) >= 0, "%ls: D3DKMTGetDisplayModeList failed\n", Device.DeviceName);
            Missing = 0;
            Checked = 0;
            for (Mode = 0; Mode < List.ModeCount; Mode++)
            {
                if ((Modes[Mode].Format != D3DDDIFMT_X8R8G8B8 && Modes[Mode].Format != D3DDDIFMT_A8R8G8B8) ||
                    (Modes[Mode].DisplayOrientation != D3DDDI_ROTATION_IDENTITY && Modes[Mode].DisplayOrientation != 0))
                {
                    continue;
                }
                Checked++;
                if (!ListsMode(Device.DeviceName, Modes[Mode].Width, Modes[Mode].Height))
                {
                    if (Missing == 0)
                        trace("%ls: %ux%u is not a display setting\n", Device.DeviceName, Modes[Mode].Width, Modes[Mode].Height);
                    Missing++;
                }
            }
            ok(Missing == 0, "%ls: %lu of %lu source modes are not display settings\n", Device.DeviceName, Missing, Checked);
            trace("%ls: %lu source modes checked\n", Device.DeviceName, Checked);
        }
        HeapFree(GetProcessHeap(), 0, Modes);
        Close.hAdapter = Open.hAdapter;
        pCloseAdapter(&Close);
    }
}

static void
CheckDisplaySize(PCWSTR Device, DWORD Width, DWORD Height, const char *What)
{
    DEVMODEW Current;
    WINDOWINFO Whole = { sizeof(Whole) };
    MONITORINFOEXW Info;
    HMONITOR Monitor;
    RECT Desktop, Main;
    POINT Center;

    ZeroMemory(&Current, sizeof(Current));
    Current.dmSize = sizeof(Current);
    ok(EnumDisplaySettingsW(Device, ENUM_CURRENT_SETTINGS, &Current), "%s: %ls has no current settings\n", What, Device);
    ok(Current.dmPelsWidth == Width && Current.dmPelsHeight == Height, "%s: %ls is %lux%lu, expected %lux%lu\n",
       What, Device, Current.dmPelsWidth, Current.dmPelsHeight, Width, Height);
    Center.x = Current.dmPosition.x + (LONG)Width / 2;
    Center.y = Current.dmPosition.y + (LONG)Height / 2;
    Monitor = MonitorFromPoint(Center, MONITOR_DEFAULTTONULL);
    ZeroMemory(&Info, sizeof(Info));
    Info.cbSize = sizeof(Info);
    ok(Monitor != NULL && GetMonitorInfoW(Monitor, (MONITORINFO *)&Info), "%s: no monitor at (%ld,%ld)\n", What, Center.x, Center.y);
    ok(!wcscmp(Info.szDevice, Device), "%s: the monitor at (%ld,%ld) is %ls\n", What, Center.x, Center.y, Info.szDevice);
    ok(Info.rcMonitor.left == Current.dmPosition.x && Info.rcMonitor.top == Current.dmPosition.y &&
       Info.rcMonitor.right - Info.rcMonitor.left == (LONG)Width && Info.rcMonitor.bottom - Info.rcMonitor.top == (LONG)Height,
       "%s: %ls monitor %s, expected %lux%lu at (%ld,%ld)\n", What, Device, wine_dbgstr_rect(&Info.rcMonitor),
       Width, Height, Current.dmPosition.x, Current.dmPosition.y);
    ok(Info.rcMonitor.right <= GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN) &&
       Info.rcMonitor.bottom <= GetSystemMetrics(SM_YVIRTUALSCREEN) + GetSystemMetrics(SM_CYVIRTUALSCREEN),
       "%s: %ls monitor %s is outside the virtual screen\n", What, Device, wine_dbgstr_rect(&Info.rcMonitor));
    SetRect(&Main, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
    ok(GetWindowRect(GetDesktopWindow(), &Desktop), "GetWindowRect of the desktop failed with %lu\n", GetLastError());
    ok(EqualRect(&Desktop, &Main), "%s: the desktop window is %s\n", What, wine_dbgstr_rect(&Desktop));
    ok(GetClientRect(GetDesktopWindow(), &Desktop), "GetClientRect of the desktop failed with %lu\n", GetLastError());
    ok(EqualRect(&Desktop, &Main), "%s: the desktop window's client area is %s\n", What, wine_dbgstr_rect(&Desktop));
    ok(GetWindowInfo(GetDesktopWindow(), &Whole), "GetWindowInfo of the desktop failed with %lu\n", GetLastError());
    ok(Whole.rcWindow.left == GetSystemMetrics(SM_XVIRTUALSCREEN) && Whole.rcWindow.top == GetSystemMetrics(SM_YVIRTUALSCREEN) &&
       Whole.rcWindow.right - Whole.rcWindow.left == GetSystemMetrics(SM_CXVIRTUALSCREEN) &&
       Whole.rcWindow.bottom - Whole.rcWindow.top == GetSystemMetrics(SM_CYVIRTUALSCREEN),
       "%s: GetWindowInfo gives the desktop window %s\n", What, wine_dbgstr_rect(&Whole.rcWindow));
}

static void
TestModeChange(void)
{
    DISPLAY_DEVICEW Device;
    DEVMODEW Original, Mode;
    DWORD Index;
    LONG Result;
    BOOL Found = FALSE;

    for (Index = 0; !Found; Index++)
    {
        Device.cb = sizeof(Device);
        if (!EnumDisplayDevicesW(NULL, Index, &Device, 0))
            break;
        Found = (Device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) &&
                !(Device.StateFlags & (DISPLAY_DEVICE_PRIMARY_DEVICE | DISPLAY_DEVICE_MIRRORING_DRIVER));
    }
    if (!Found)
    {
        skip("no display beside the primary one\n");
        return;
    }
    ZeroMemory(&Original, sizeof(Original));
    Original.dmSize = sizeof(Original);
    ok(EnumDisplaySettingsW(Device.DeviceName, ENUM_CURRENT_SETTINGS, &Original), "%ls has no current settings\n", Device.DeviceName);
    Found = FALSE;
    for (Index = 0; !Found; Index++)
    {
        ZeroMemory(&Mode, sizeof(Mode));
        Mode.dmSize = sizeof(Mode);
        if (!EnumDisplaySettingsW(Device.DeviceName, Index, &Mode))
            break;
        Found = Mode.dmBitsPerPel == 32 && Mode.dmPelsWidth >= 800 && Mode.dmPelsHeight >= 600 &&
                (Mode.dmPelsWidth != Original.dmPelsWidth || Mode.dmPelsHeight != Original.dmPelsHeight);
    }
    if (!Found)
    {
        skip("%ls offers one size only\n", Device.DeviceName);
        return;
    }
    Mode.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
    Result = ChangeDisplaySettingsExW(Device.DeviceName, &Mode, NULL, 0, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "changing %ls to %lux%lu returned %ld\n", Device.DeviceName,
       Mode.dmPelsWidth, Mode.dmPelsHeight, Result);
    if (Result == DISP_CHANGE_SUCCESSFUL)
        CheckDisplaySize(Device.DeviceName, Mode.dmPelsWidth, Mode.dmPelsHeight, "changed");

    Original.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
    Result = ChangeDisplaySettingsExW(Device.DeviceName, &Original, NULL, 0, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "restoring %ls to %lux%lu returned %ld\n", Device.DeviceName,
       Original.dmPelsWidth, Original.dmPelsHeight, Result);
    if (Result == DISP_CHANGE_SUCCESSFUL)
        CheckDisplaySize(Device.DeviceName, Original.dmPelsWidth, Original.dmPelsHeight, "restored");
}

typedef struct _DISPLAY_LAYOUT
{
    ULONG Count;
    WCHAR Names[MAX_MONITORS][CCHDEVICENAME];
    DEVMODEW Modes[MAX_MONITORS];
} DISPLAY_LAYOUT;

static void
SaveLayout(DISPLAY_LAYOUT *Layout)
{
    DISPLAY_DEVICEW Device;
    DEVMODEW *Mode;
    DWORD Index;

    ZeroMemory(Layout, sizeof(*Layout));
    for (Index = 0; Layout->Count < MAX_MONITORS; Index++)
    {
        Device.cb = sizeof(Device);
        if (!EnumDisplayDevicesW(NULL, Index, &Device, 0))
            break;
        if (!(Device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) || (Device.StateFlags & DISPLAY_DEVICE_MIRRORING_DRIVER))
            continue;
        Mode = &Layout->Modes[Layout->Count];
        Mode->dmSize = sizeof(*Mode);
        ok(EnumDisplaySettingsW(Device.DeviceName, ENUM_CURRENT_SETTINGS, Mode), "%ls has no current settings\n", Device.DeviceName);
        Mode->dmFields = DM_POSITION | DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
        lstrcpynW(Layout->Names[Layout->Count++], Device.DeviceName, CCHDEVICENAME);
    }
}

static BOOL
IsAtSavedPlace(const DISPLAY_LAYOUT *Layout, ULONG Display, DEVMODEW *Current)
{
    const DEVMODEW *Saved = &Layout->Modes[Display];

    ZeroMemory(Current, sizeof(*Current));
    Current->dmSize = sizeof(*Current);
    return EnumDisplaySettingsW(Layout->Names[Display], ENUM_CURRENT_SETTINGS, Current) &&
           Current->dmPosition.x == Saved->dmPosition.x && Current->dmPosition.y == Saved->dmPosition.y &&
           Current->dmPelsWidth == Saved->dmPelsWidth && Current->dmPelsHeight == Saved->dmPelsHeight;
}

/* The displays that moved when another one left go back in the same step as that one, or two of them get one place */
static ULONG
StageMovedDisplays(DISPLAY_LAYOUT *Layout, PCWSTR Returning)
{
    DEVMODEW Current;
    ULONG Display, Staged = 0;
    LONG Result;

    for (Display = 0; Display < Layout->Count; Display++)
    {
        if ((Returning != NULL && !lstrcmpiW(Layout->Names[Display], Returning)) || IsAtSavedPlace(Layout, Display, &Current))
            continue;
        Result = ChangeDisplaySettingsExW(Layout->Names[Display], &Layout->Modes[Display], NULL, CDS_UPDATEREGISTRY | CDS_NORESET, NULL);
        ok(Result == DISP_CHANGE_SUCCESSFUL, "staging %ls back at (%ld,%ld) returned %ld\n", Layout->Names[Display],
           Layout->Modes[Display].dmPosition.x, Layout->Modes[Display].dmPosition.y, Result);
        Staged++;
    }
    return Staged;
}

static void
CheckLayout(const DISPLAY_LAYOUT *Layout, const char *When)
{
    DEVMODEW Current;
    ULONG Display;
    BOOL Same;

    for (Display = 0; Display < Layout->Count; Display++)
    {
        Same = IsAtSavedPlace(Layout, Display, &Current);
        ok(Same, "%s: %ls is %lux%lu at (%ld,%ld), expected %lux%lu at (%ld,%ld)\n", When, Layout->Names[Display],
           Current.dmPelsWidth, Current.dmPelsHeight, Current.dmPosition.x, Current.dmPosition.y,
           Layout->Modes[Display].dmPelsWidth, Layout->Modes[Display].dmPelsHeight, Layout->Modes[Display].dmPosition.x,
           Layout->Modes[Display].dmPosition.y);
    }
    ok(GetSystemMetrics(SM_CMONITORS) == (int)Layout->Count, "%s: %d monitors, expected %lu\n", When,
       GetSystemMetrics(SM_CMONITORS), Layout->Count);
}

static LONG
ApplyStored(PCWSTR Device, DEVMODEW *Mode)
{
    LONG Result = ChangeDisplaySettingsExW(Device, Mode, NULL, CDS_UPDATEREGISTRY | CDS_NORESET, NULL);

    if (Result != DISP_CHANGE_SUCCESSFUL)
        return Result;
    return ChangeDisplaySettingsExW(NULL, NULL, NULL, 0, NULL);
}

static LONG
ApplyStoredByName(PCWSTR Device, DEVMODEW *Mode)
{
    LONG Result = ChangeDisplaySettingsExW(Device, Mode, NULL, CDS_UPDATEREGISTRY | CDS_NORESET, NULL);

    if (Result != DISP_CHANGE_SUCCESSFUL)
        return Result;
    return ChangeDisplaySettingsExW(Device, NULL, NULL, 0, NULL);
}

static BOOL
QueryPaths(UINT32 Flags, DISPLAYCONFIG_PATH_INFO **Paths, UINT32 *PathCount, DISPLAYCONFIG_MODE_INFO **Modes,
           UINT32 *ModeCount)
{
    LONG Result;

    *Paths = NULL;
    *Modes = NULL;
    Result = pGetDisplayConfigBufferSizes(Flags, PathCount, ModeCount);
    ok(Result == ERROR_SUCCESS, "GetDisplayConfigBufferSizes(%#x) returned %ld\n", Flags, Result);
    if (Result != ERROR_SUCCESS || *PathCount == 0 || *ModeCount == 0)
        return FALSE;
    *Paths = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, *PathCount * sizeof(**Paths));
    *Modes = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, *ModeCount * sizeof(**Modes));
    Result = (*Paths == NULL || *Modes == NULL) ? ERROR_NOT_ENOUGH_MEMORY :
             pQueryDisplayConfig(Flags, PathCount, *Paths, ModeCount, *Modes, NULL);
    ok(Result == ERROR_SUCCESS, "QueryDisplayConfig(%#x) returned %ld\n", Flags, Result);
    if (Result == ERROR_SUCCESS)
        return TRUE;
    HeapFree(GetProcessHeap(), 0, *Paths);
    HeapFree(GetProcessHeap(), 0, *Modes);
    *Paths = NULL;
    *Modes = NULL;
    return FALSE;
}

static void
FreePaths(DISPLAYCONFIG_PATH_INFO *Paths, DISPLAYCONFIG_MODE_INFO *Modes)
{
    HeapFree(GetProcessHeap(), 0, Paths);
    HeapFree(GetProcessHeap(), 0, Modes);
}

static BOOL
FindActiveTarget(PCWSTR Device, LUID *AdapterId, UINT32 *TargetId)
{
    DISPLAYCONFIG_SOURCE_DEVICE_NAME SourceName;
    DISPLAYCONFIG_PATH_INFO *Paths = NULL;
    DISPLAYCONFIG_MODE_INFO *Modes = NULL;
    UINT32 PathCount, ModeCount, Path;
    BOOL Found = FALSE;

    if (pQueryDisplayConfig == NULL || !QueryPaths(QDC_ONLY_ACTIVE_PATHS, &Paths, &PathCount, &Modes, &ModeCount))
    {
        FreePaths(Paths, Modes);
        return FALSE;
    }
    for (Path = 0; Path < PathCount && !Found; Path++)
    {
        ZeroMemory(&SourceName, sizeof(SourceName));
        SourceName.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
        SourceName.header.size = sizeof(SourceName);
        SourceName.header.adapterId = Paths[Path].sourceInfo.adapterId;
        SourceName.header.id = Paths[Path].sourceInfo.id;
        if (pDisplayConfigGetDeviceInfo(&SourceName.header) != ERROR_SUCCESS || wcscmp(SourceName.viewGdiDeviceName, Device))
            continue;
        *AdapterId = Paths[Path].targetInfo.adapterId;
        *TargetId = Paths[Path].targetInfo.id;
        Found = TRUE;
    }
    FreePaths(Paths, Modes);
    return Found;
}

/* A monitor taken off the desktop stays connected, so the query of all paths still offers its target */
static void
TestInactiveTarget(PCWSTR Device, LUID AdapterId, UINT32 TargetId, PCWSTR MonitorPath)
{
    DISPLAYCONFIG_TARGET_DEVICE_NAME TargetName;
    DISPLAYCONFIG_PATH_INFO *Paths;
    DISPLAYCONFIG_MODE_INFO *Modes;
    UINT32 PathCount, ModeCount, Path, Offered = 0, Active = 0;
    LONG Result;

    if (QueryPaths(QDC_ONLY_ACTIVE_PATHS, &Paths, &PathCount, &Modes, &ModeCount))
    {
        for (Path = 0; Path < PathCount; Path++)
        {
            if (Paths[Path].targetInfo.adapterId.LowPart == AdapterId.LowPart &&
                Paths[Path].targetInfo.adapterId.HighPart == AdapterId.HighPart && Paths[Path].targetInfo.id == TargetId)
            {
                Active++;
            }
        }
        ok(Active == 0, "the target %u of %ls has %u active paths after the detach\n", TargetId, Device, Active);
    }
    FreePaths(Paths, Modes);

    if (!QueryPaths(QDC_ALL_PATHS, &Paths, &PathCount, &Modes, &ModeCount))
    {
        FreePaths(Paths, Modes);
        return;
    }
    for (Path = 0; Path < PathCount; Path++)
    {
        const DISPLAYCONFIG_PATH_INFO *Info = &Paths[Path];

        if (Info->targetInfo.adapterId.LowPart != AdapterId.LowPart ||
            Info->targetInfo.adapterId.HighPart != AdapterId.HighPart || Info->targetInfo.id != TargetId)
        {
            continue;
        }
        Offered++;
        ok(!(Info->flags & DISPLAYCONFIG_PATH_ACTIVE), "path %u to the detached target %u is active\n", Path, TargetId);
        ok(Info->targetInfo.targetAvailable, "path %u: the detached target %u is not available\n", Path, TargetId);
        ok(Info->sourceInfo.adapterId.LowPart == AdapterId.LowPart && Info->sourceInfo.adapterId.HighPart == AdapterId.HighPart,
           "path %u: the source is on another adapter than the target %u\n", Path, TargetId);
        ok(Info->sourceInfo.modeInfoIdx == DISPLAYCONFIG_PATH_MODE_IDX_INVALID, "path %u: source mode %u\n", Path,
           Info->sourceInfo.modeInfoIdx);
        ok(Info->targetInfo.modeInfoIdx == DISPLAYCONFIG_PATH_MODE_IDX_INVALID, "path %u: target mode %u\n", Path,
           Info->targetInfo.modeInfoIdx);
    }
    ok(Offered != 0, "none of %u paths offers the target %u that %ls drove\n", PathCount, TargetId, Device);
    FreePaths(Paths, Modes);

    ZeroMemory(&TargetName, sizeof(TargetName));
    TargetName.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
    TargetName.header.size = sizeof(TargetName);
    TargetName.header.adapterId = AdapterId;
    TargetName.header.id = TargetId;
    Result = pDisplayConfigGetDeviceInfo(&TargetName.header);
    ok(Result == ERROR_SUCCESS, "the name of the detached target %u returned %ld\n", TargetId, Result);
    if (Result == ERROR_SUCCESS)
    {
        ok(!TargetName.flags.friendlyNameForced, "the detached target %u has no monitor\n", TargetId);
        ok(MonitorPath[0] && !lstrcmpiW(TargetName.monitorDevicePath, MonitorPath),
           "the monitor of the detached target %u is %s, it was %s\n", TargetId, wine_dbgstr_w(TargetName.monitorDevicePath),
           wine_dbgstr_w(MonitorPath));
    }
}

static void
TestAttachDetach(LONG (*Apply)(PCWSTR, DEVMODEW *))
{
    DISPLAY_LAYOUT Layout;
    DISPLAY_DEVICEW Device;
    DEVMODEW Original, Detach;
    MONITORINFOEXW Info;
    HMONITOR Monitor;
    POINT Center;
    RECT Desktop, Rect;
    DWORD Index;
    LONG Result;
    HWND Window;
    MSG Message;
    int Monitors = GetSystemMetrics(SM_CMONITORS);
    BOOL Found = FALSE;

    for (Index = 0; !Found; Index++)
    {
        Device.cb = sizeof(Device);
        if (!EnumDisplayDevicesW(NULL, Index, &Device, 0))
            break;
        Found = (Device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) &&
                !(Device.StateFlags & (DISPLAY_DEVICE_PRIMARY_DEVICE | DISPLAY_DEVICE_MIRRORING_DRIVER));
    }
    if (!Found)
    {
        skip("no display beside the primary one\n");
        return;
    }
    SaveLayout(&Layout);
    ZeroMemory(&Original, sizeof(Original));
    Original.dmSize = sizeof(Original);
    ok(EnumDisplaySettingsW(Device.DeviceName, ENUM_CURRENT_SETTINGS, &Original), "%ls has no current settings\n", Device.DeviceName);
    Center.x = Original.dmPosition.x + (LONG)Original.dmPelsWidth / 2;
    Center.y = Original.dmPosition.y + (LONG)Original.dmPelsHeight / 2;
    Window = CreateWindowExW(0, L"STATIC", L"MultiMonitor", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                             Center.x - 100, Center.y - 100, 200, 200, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "CreateWindowExW failed with %lu\n", GetLastError());

    ZeroMemory(&Detach, sizeof(Detach));
    Detach.dmSize = sizeof(Detach);
    Detach.dmFields = DM_POSITION | DM_PELSWIDTH | DM_PELSHEIGHT;
    Result = Apply(Device.DeviceName, &Detach);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "detaching %ls returned %ld\n", Device.DeviceName, Result);
    ok(GetSystemMetrics(SM_CMONITORS) == Monitors - 1, "%d monitors after detaching %ls, expected %d\n",
       GetSystemMetrics(SM_CMONITORS), Device.DeviceName, Monitors - 1);
    /* A third monitor closes the gap */
    ZeroMemory(&Info, sizeof(Info));
    Info.cbSize = sizeof(Info);
    Monitor = MonitorFromPoint(Center, MONITOR_DEFAULTTONULL);
    ok(Monitor == NULL || (Monitors > 2 && GetMonitorInfoW(Monitor, (MONITORINFO *)&Info) && lstrcmpiW(Info.szDevice, Device.DeviceName)),
       "a monitor is left at (%ld,%ld): '%ls'\n", Center.x, Center.y, Info.szDevice);
    Device.cb = sizeof(Device);
    ok(EnumDisplayDevicesW(NULL, Index - 1, &Device, 0) && !(Device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP),
       "%ls is still attached: %#lx\n", Device.DeviceName, Device.StateFlags);
    ok(GetWindowRect(GetDesktopWindow(), &Desktop) && Desktop.right - Desktop.left == GetSystemMetrics(SM_CXSCREEN),
       "the desktop window is %s after the detach\n", wine_dbgstr_rect(&Desktop));
    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
    ok(Window != NULL && MonitorFromWindow(Window, MONITOR_DEFAULTTONULL) != NULL,
       "a window of the detached display stays off every monitor at %s\n",
       Window != NULL && GetWindowRect(Window, &Rect) ? wine_dbgstr_rect(&Rect) : "?");
    if (Window != NULL)
        DestroyWindow(Window);

    StageMovedDisplays(&Layout, Device.DeviceName);
    Original.dmFields = DM_POSITION | DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
    Result = Apply(Device.DeviceName, &Original);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "attaching %ls again returned %ld\n", Device.DeviceName, Result);
    ok(GetSystemMetrics(SM_CMONITORS) == Monitors, "%d monitors after attaching %ls again, expected %d\n",
       GetSystemMetrics(SM_CMONITORS), Device.DeviceName, Monitors);
    if (Result == DISP_CHANGE_SUCCESSFUL)
    {
        CheckDisplaySize(Device.DeviceName, Original.dmPelsWidth, Original.dmPelsHeight, "attached again");
        if (MonitorFromPoint(Center, MONITOR_DEFAULTTONULL) != NULL)
            TestDrawingOnMonitor(MonitorFromPoint(Center, MONITOR_DEFAULTTONULL));
    }
    CheckLayout(&Layout, "attached again");
}

static void
TestDetachedAdapterTargets(PCWSTR Device)
{
    DISPLAYCONFIG_SOURCE_DEVICE_NAME SourceName;
    DISPLAYCONFIG_PATH_INFO *Paths;
    DISPLAYCONFIG_MODE_INFO *Modes;
    UINT32 PathCount, ModeCount, Path, Offered = 0;

    if (!QueryPaths(QDC_ALL_PATHS, &Paths, &PathCount, &Modes, &ModeCount))
        return;
    for (Path = 0; Path < PathCount; Path++)
    {
        const DISPLAYCONFIG_PATH_INFO *Info = &Paths[Path];

        if ((Info->flags & DISPLAYCONFIG_PATH_ACTIVE) || !Info->targetInfo.targetAvailable)
            continue;
        ZeroMemory(&SourceName, sizeof(SourceName));
        SourceName.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
        SourceName.header.size = sizeof(SourceName);
        SourceName.header.adapterId = Info->sourceInfo.adapterId;
        SourceName.header.id = Info->sourceInfo.id;
        if (pDisplayConfigGetDeviceInfo(&SourceName.header) != ERROR_SUCCESS || lstrcmpiW(SourceName.viewGdiDeviceName, Device) != 0)
            continue;
        Offered++;
        ok(Info->targetInfo.adapterId.LowPart == Info->sourceInfo.adapterId.LowPart &&
           Info->targetInfo.adapterId.HighPart == Info->sourceInfo.adapterId.HighPart,
           "path %u: the source is on another adapter than target %u\n", Path, Info->targetInfo.id);
        ok(Info->sourceInfo.modeInfoIdx == DISPLAYCONFIG_PATH_MODE_IDX_INVALID, "path %u: source mode %u\n", Path,
           Info->sourceInfo.modeInfoIdx);
        ok(Info->targetInfo.modeInfoIdx == DISPLAYCONFIG_PATH_MODE_IDX_INVALID, "path %u: target mode %u\n", Path,
           Info->targetInfo.modeInfoIdx);
    }
    ok(Offered != 0, "none of %u paths offers a connected monitor to %ls\n", PathCount, Device);
    FreePaths(Paths, Modes);
}

/* SetDisplayConfig finds the mode and the place of a display whose path names none */
static void
TestJoinWithoutMode(PCWSTR Device, LUID AdapterId, UINT32 TargetId)
{
    LONG (WINAPI *pSetDisplayConfig)(UINT32, DISPLAYCONFIG_PATH_INFO *, UINT32, DISPLAYCONFIG_MODE_INFO *, UINT32);
    DISPLAYCONFIG_PATH_INFO *Paths = NULL, *All = NULL, Wanted[MAX_MONITORS + 1];
    DISPLAYCONFIG_MODE_INFO *Modes = NULL, *AllModes = NULL;
    DISPLAYCONFIG_SOURCE_DEVICE_NAME SourceName;
    UINT32 PathCount, ModeCount, AllCount, AllModeCount, Path;
    DEVMODEW Joined;
    RECT Desktop, Place, Overlap;
    LONG Result;
    BOOL Found = FALSE;
    int Monitors = GetSystemMetrics(SM_CMONITORS);

    pSetDisplayConfig = (void *)GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetDisplayConfig");
    if (pSetDisplayConfig == NULL || pQueryDisplayConfig == NULL)
        return;
    SetRect(&Desktop, GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN),
            GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN),
            GetSystemMetrics(SM_YVIRTUALSCREEN) + GetSystemMetrics(SM_CYVIRTUALSCREEN));
    if (QueryPaths(QDC_ONLY_ACTIVE_PATHS, &Paths, &PathCount, &Modes, &ModeCount) && PathCount < ARRAYSIZE(Wanted) &&
        QueryPaths(QDC_ALL_PATHS, &All, &AllCount, &AllModes, &AllModeCount))
    {
        CopyMemory(Wanted, Paths, PathCount * sizeof(*Paths));
        for (Path = 0; Path < AllCount && !Found; Path++)
        {
            if (All[Path].targetInfo.id != TargetId || All[Path].targetInfo.adapterId.LowPart != AdapterId.LowPart ||
                All[Path].targetInfo.adapterId.HighPart != AdapterId.HighPart)
            {
                continue;
            }
            ZeroMemory(&SourceName, sizeof(SourceName));
            SourceName.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
            SourceName.header.size = sizeof(SourceName);
            SourceName.header.adapterId = All[Path].sourceInfo.adapterId;
            SourceName.header.id = All[Path].sourceInfo.id;
            Found = pDisplayConfigGetDeviceInfo(&SourceName.header) == ERROR_SUCCESS &&
                    wcscmp(SourceName.viewGdiDeviceName, Device) == 0;
            if (Found)
                Wanted[PathCount] = All[Path];
        }
        ok(Found, "no path offers target %u to %ls\n", TargetId, Device);
    }
    if (Found)
    {
        Wanted[PathCount].flags |= DISPLAYCONFIG_PATH_ACTIVE;
        Wanted[PathCount].sourceInfo.modeInfoIdx = DISPLAYCONFIG_PATH_MODE_IDX_INVALID;
        Wanted[PathCount].targetInfo.modeInfoIdx = DISPLAYCONFIG_PATH_MODE_IDX_INVALID;
        Result = pSetDisplayConfig(PathCount + 1, Wanted, ModeCount, Modes, SDC_VALIDATE | SDC_USE_SUPPLIED_DISPLAY_CONFIG);
        ok(Result == ERROR_SUCCESS, "validating %ls without a mode returned %ld\n", Device, Result);
        ok(GetSystemMetrics(SM_CMONITORS) == Monitors, "validating left %d monitors\n", GetSystemMetrics(SM_CMONITORS));
        Result = pSetDisplayConfig(PathCount + 1, Wanted, ModeCount, Modes, SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG);
        ok(Result == ERROR_SUCCESS, "joining %ls without a mode returned %ld\n", Device, Result);
        ok(GetSystemMetrics(SM_CMONITORS) == Monitors + 1, "%d monitors after %ls joined, expected %d\n",
           GetSystemMetrics(SM_CMONITORS), Device, Monitors + 1);
        ZeroMemory(&Joined, sizeof(Joined));
        Joined.dmSize = sizeof(Joined);
        if (Result == ERROR_SUCCESS)
        {
            ok(EnumDisplaySettingsW(Device, ENUM_CURRENT_SETTINGS, &Joined) && Joined.dmPelsWidth != 0 &&
               Joined.dmPelsHeight != 0, "%ls joined with %lux%lu\n", Device, Joined.dmPelsWidth, Joined.dmPelsHeight);
            SetRect(&Place, Joined.dmPosition.x, Joined.dmPosition.y, Joined.dmPosition.x + (LONG)Joined.dmPelsWidth,
                    Joined.dmPosition.y + (LONG)Joined.dmPelsHeight);
            ok(!IntersectRect(&Overlap, &Desktop, &Place), "%ls at %s covers the desktop %s\n", Device,
               wine_dbgstr_rect(&Place), wine_dbgstr_rect(&Desktop));
        }
    }
    FreePaths(Paths, Modes);
    FreePaths(All, AllModes);
}

static void
TestDetachedDisplay(void)
{
    DISPLAYCONFIG_TARGET_DEVICE_NAME TargetName;
    DISPLAY_DEVICEW Device;
    DEVMODEW Mode;
    DWORD Index;
    LONG Result;
    LUID TargetAdapter;
    UINT32 TargetId;
    BOOL HaveTarget, Found = FALSE;

    if (pQueryDisplayConfig == NULL)
        return;
    for (Index = 0; !Found; Index++)
    {
        Device.cb = sizeof(Device);
        if (!EnumDisplayDevicesW(NULL, Index, &Device, 0))
            break;
        Found = !(Device.StateFlags & (DISPLAY_DEVICE_ATTACHED_TO_DESKTOP | DISPLAY_DEVICE_MIRRORING_DRIVER));
    }
    if (!Found)
    {
        skip("no display outside the desktop\n");
        return;
    }
    TestDetachedAdapterTargets(Device.DeviceName);

    ZeroMemory(&Mode, sizeof(Mode));
    Mode.dmSize = sizeof(Mode);
    Mode.dmFields = DM_POSITION | DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
    Mode.dmPosition.x = GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN);
    Mode.dmPelsWidth = 1024;
    Mode.dmPelsHeight = 768;
    Mode.dmBitsPerPel = 32;
    Result = ApplyStored(Device.DeviceName, &Mode);
    if (Result != DISP_CHANGE_SUCCESSFUL)
    {
        skip("%ls does not join the desktop: %ld\n", Device.DeviceName, Result);
        return;
    }
    HaveTarget = FindActiveTarget(Device.DeviceName, &TargetAdapter, &TargetId);
    ZeroMemory(&TargetName, sizeof(TargetName));
    if (HaveTarget)
    {
        TargetName.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
        TargetName.header.size = sizeof(TargetName);
        TargetName.header.adapterId = TargetAdapter;
        TargetName.header.id = TargetId;
        Result = pDisplayConfigGetDeviceInfo(&TargetName.header);
        ok(Result == ERROR_SUCCESS, "the name of the target %u returned %ld\n", TargetId, Result);
    }
    ok(HaveTarget, "no active path for %ls\n", Device.DeviceName);

    ZeroMemory(&Mode, sizeof(Mode));
    Mode.dmSize = sizeof(Mode);
    Mode.dmFields = DM_POSITION | DM_PELSWIDTH | DM_PELSHEIGHT;
    Result = ApplyStored(Device.DeviceName, &Mode);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "detaching %ls returned %ld\n", Device.DeviceName, Result);
    if (HaveTarget && Result == DISP_CHANGE_SUCCESSFUL)
    {
        TestInactiveTarget(Device.DeviceName, TargetAdapter, TargetId, TargetName.monitorDevicePath);
        TestJoinWithoutMode(Device.DeviceName, TargetAdapter, TargetId);
        Result = ApplyStored(Device.DeviceName, &Mode);
        ok(Result == DISP_CHANGE_SUCCESSFUL, "detaching %ls again returned %ld\n", Device.DeviceName, Result);
    }
}

static BOOL
HasCompositorOutput(const RECT *Monitor)
{
    HWND Window = NULL;
    RECT Rect;

    while ((Window = FindWindowExW(NULL, Window, L"DwmD3dCompositor", NULL)) != NULL)
    {
        if (IsWindowVisible(Window) && GetWindowRect(Window, &Rect) && EqualRect(&Rect, Monitor))
            return TRUE;
    }
    return FALSE;
}

/* The compositor draws this window after it finished the last change of the displays, and shows none of its own
 * while it prepares a device */
static BOOL
IsComposing(void)
{
    HMODULE DwmApi = LoadLibraryW(L"dwmapi.dll");
    HRESULT (WINAPI *Flush)(void) = NULL;
    HWND Drawn, Window = NULL;
    BOOL Composing = FALSE;

    if (DwmApi != NULL)
        Flush = (HRESULT (WINAPI *)(void))GetProcAddress(DwmApi, "DwmFlush");
    Drawn = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"Static", NULL, WS_POPUP | WS_VISIBLE, 0, 0, 32, 32,
                            NULL, NULL, NULL, NULL);
    if (Drawn != NULL && Flush != NULL && UpdateWindow(Drawn) && Flush() == S_OK)
    {
        while (!Composing && (Window = FindWindowExW(NULL, Window, L"DwmD3dCompositor", NULL)) != NULL)
            Composing = IsWindowVisible(Window);
    }
    if (Drawn != NULL)
        DestroyWindow(Drawn);
    if (DwmApi != NULL)
        FreeLibrary(DwmApi);
    return Composing;
}

static void
TestCompositorOutputs(const MONITOR_LIST *List)
{
    MONITORINFOEXW Info;
    ULONG Index;

    if (List->Count < 2 || !IsComposing())
    {
        skip("no Direct3D compositor composing several monitors\n");
        return;
    }
    for (Index = 0; Index < List->Count; Index++)
    {
        ZeroMemory(&Info, sizeof(Info));
        Info.cbSize = sizeof(Info);
        ok(GetMonitorInfoW(List->Handles[Index], (MONITORINFO *)&Info), "GetMonitorInfoW failed with %lu\n",
           GetLastError());
        ok(HasCompositorOutput(&Info.rcMonitor), "no compositor output shows %ls at %s\n", Info.szDevice,
           wine_dbgstr_rect(&Info.rcMonitor));
    }
}

static void
TestDisplayDcAfterDetach(void)
{
    DISPLAY_DEVICEW Device, Primary, Detached;
    DEVMODEW Mode;
    DWORD Index;
    LONG Result;
    HDC Dc;
    BOOL HavePrimary = FALSE, HaveDetached = FALSE;

    if (GetSystemMetrics(SM_CMONITORS) != 1)
    {
        skip("%d monitors: the desktop does not shrink to one display\n", GetSystemMetrics(SM_CMONITORS));
        return;
    }
    for (Index = 0; !HavePrimary || !HaveDetached; Index++)
    {
        Device.cb = sizeof(Device);
        if (!EnumDisplayDevicesW(NULL, Index, &Device, 0))
            break;
        if (Device.StateFlags & DISPLAY_DEVICE_MIRRORING_DRIVER)
            continue;
        if (!HavePrimary && (Device.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE))
        {
            Primary = Device;
            HavePrimary = TRUE;
        }
        else if (!HaveDetached && !(Device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP))
        {
            Detached = Device;
            HaveDetached = TRUE;
        }
    }
    if (!HavePrimary || !HaveDetached)
    {
        skip("no display outside the desktop\n");
        return;
    }

    ZeroMemory(&Mode, sizeof(Mode));
    Mode.dmSize = sizeof(Mode);
    Mode.dmFields = DM_POSITION | DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
    Mode.dmPosition.x = GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN);
    Mode.dmPelsWidth = 1024;
    Mode.dmPelsHeight = 768;
    Mode.dmBitsPerPel = 32;
    Result = ApplyStored(Detached.DeviceName, &Mode);
    if (Result != DISP_CHANGE_SUCCESSFUL)
    {
        skip("%ls does not join the desktop: %ld\n", Detached.DeviceName, Result);
        return;
    }
    ok(GetSystemMetrics(SM_CMONITORS) == 2, "%d monitors after attaching %ls\n", GetSystemMetrics(SM_CMONITORS),
       Detached.DeviceName);

    Dc = CreateDCW(NULL, Primary.DeviceName, NULL, NULL);
    ok(Dc != NULL, "CreateDCW(%ls) failed with %lu\n", Primary.DeviceName, GetLastError());

    ZeroMemory(&Mode, sizeof(Mode));
    Mode.dmSize = sizeof(Mode);
    Mode.dmFields = DM_POSITION | DM_PELSWIDTH | DM_PELSHEIGHT;
    Result = ApplyStored(Detached.DeviceName, &Mode);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "detaching %ls returned %ld\n", Detached.DeviceName, Result);
    ok(GetSystemMetrics(SM_CMONITORS) == 1, "%d monitors after detaching %ls\n", GetSystemMetrics(SM_CMONITORS),
       Detached.DeviceName);

    if (Dc != NULL)
        ok(DeleteDC(Dc), "DeleteDC failed with %lu\n", GetLastError());
    Dc = CreateDCW(NULL, Primary.DeviceName, NULL, NULL);
    ok(Dc != NULL, "CreateDCW(%ls) failed after the detach with %lu\n", Primary.DeviceName, GetLastError());
    if (Dc != NULL)
    {
        ok(GetDeviceCaps(Dc, HORZRES) == GetSystemMetrics(SM_CXSCREEN), "%ls is %d pixels wide, the screen %d\n",
           Primary.DeviceName, GetDeviceCaps(Dc, HORZRES), GetSystemMetrics(SM_CXSCREEN));
        DeleteDC(Dc);
    }
}

static BOOL
SameLuid(LUID A, LUID B)
{
    return A.LowPart == B.LowPart && A.HighPart == B.HighPart;
}

static UINT32
CountActiveTarget(LUID AdapterId, UINT32 TargetId)
{
    DISPLAYCONFIG_PATH_INFO *Paths;
    DISPLAYCONFIG_MODE_INFO *Modes;
    UINT32 PathCount, ModeCount, Path, Active = 0;

    if (QueryPaths(QDC_ONLY_ACTIVE_PATHS, &Paths, &PathCount, &Modes, &ModeCount))
    {
        for (Path = 0; Path < PathCount; Path++)
        {
            if (SameLuid(Paths[Path].targetInfo.adapterId, AdapterId) && Paths[Path].targetInfo.id == TargetId)
                Active++;
        }
    }
    FreePaths(Paths, Modes);
    return Active;
}

static HWND
DesktopIconList(void)
{
    HWND Progman = FindWindowW(L"Progman", NULL);
    HWND View = Progman ? FindWindowExW(Progman, NULL, L"SHELLDLL_DefView", NULL) : NULL;
    return View ? FindWindowExW(View, NULL, WC_LISTVIEWW, NULL) : NULL;
}

static BOOL
DesktopIconPosition(HWND List, INT Item, POINT *Point)
{
    DWORD ProcessId = 0;
    HANDLE Process;
    POINT *Remote;
    BOOL Read = FALSE;

    GetWindowThreadProcessId(List, &ProcessId);
    Process = OpenProcess(PROCESS_VM_OPERATION | PROCESS_VM_READ | PROCESS_VM_WRITE, FALSE, ProcessId);
    if (Process == NULL)
        return FALSE;
    Remote = VirtualAllocEx(Process, NULL, sizeof(*Remote), MEM_COMMIT, PAGE_READWRITE);
    if (Remote != NULL)
    {
        Read = SendMessageW(List, LVM_GETITEMPOSITION, Item, (LPARAM)Remote) &&
               ReadProcessMemory(Process, Remote, Point, sizeof(*Point), NULL);
        VirtualFreeEx(Process, Remote, 0, MEM_RELEASE);
    }
    CloseHandle(Process);
    if (Read)
        MapWindowPoints(List, NULL, Point, 1);
    return Read;
}

/* A desktop icon keeps its place on the main display when another display becomes the main one */
static void
TestIconFollowsMainDisplay(HWND List, BOOL Known, const POINT *Before)
{
    POINT After = { -1, -1 };
    DWORD Spacing;

    if (!Known)
    {
        skip("no desktop icon to follow\n");
        return;
    }
    SendMessageW(GetAncestor(List, GA_ROOT), WM_NULL, 0, 0);
    ok(DesktopIconPosition(List, 0, &After), "cannot read where the first desktop icon is\n");
    /* Windows 11 lines the icons up with the new display's grid, which moves them by a few pixels */
    Spacing = (DWORD)SendMessageW(List, LVM_GETITEMSPACING, FALSE, 0);
    ok(abs(After.x - Before->x) < LOWORD(Spacing) / 2 && abs(After.y - Before->y) < HIWORD(Spacing) / 2,
       "a desktop icon at (%ld,%ld) on the main display is at (%ld,%ld) once another display is the main one\n",
       Before->x, Before->y, After.x, After.y);
}

/* A click reaches a window in its client coordinates when a display lies left of the primary */
static void
TestMouseClientCoordinates(void)
{
    HWND Window;
    MSG Msg;
    POINT Click = { 150, 160 };
    BOOL Received = FALSE;

    ok(GetSystemMetrics(SM_XVIRTUALSCREEN) < 0, "no display left of the primary, the desktop starts at %d\n",
       GetSystemMetrics(SM_XVIRTUALSCREEN));
    Window = CreateWindowExW(WS_EX_TOPMOST, L"STATIC", NULL, WS_POPUP | WS_VISIBLE | SS_NOTIFY, 100, 100, 200, 200,
                             NULL, NULL, NULL, NULL);
    ok(Window != NULL, "no window\n");
    if (Window == NULL)
        return;
    SetForegroundWindow(Window);
    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Msg);
    ok(SetCursorPos(Click.x, Click.y), "could not put the cursor at (%ld,%ld)\n", Click.x, Click.y);
    mouse_event(MOUSEEVENTF_LEFTDOWN, 0, 0, 0, 0);
    mouse_event(MOUSEEVENTF_LEFTUP, 0, 0, 0, 0);
    while (!Received && GetMessageW(&Msg, NULL, 0, 0))
    {
        if (Msg.hwnd == Window && Msg.message == WM_LBUTTONDOWN)
        {
            Received = TRUE;
            ok((SHORT)LOWORD(Msg.lParam) == Click.x - 100 && (SHORT)HIWORD(Msg.lParam) == Click.y - 100,
               "a click at (%ld,%ld) reached the window at client (%d,%d), expected (%ld,%ld)\n", Click.x, Click.y,
               (SHORT)LOWORD(Msg.lParam), (SHORT)HIWORD(Msg.lParam), Click.x - 100, Click.y - 100);
        }
        DispatchMessageW(&Msg);
    }
    DestroyWindow(Window);
}

/* A window maximizes onto the work area of the monitor it is on */
static void
TestMaximizeOnMonitor(LONG x)
{
    MONITORINFO Info;
    HMONITOR Monitor;
    POINT pt;
    RECT Window;
    HWND Wnd;

    pt.x = x;
    pt.y = 100;
    Monitor = MonitorFromPoint(pt, MONITOR_DEFAULTTONULL);
    ok(Monitor != NULL && Monitor != MonitorFromWindow(NULL, MONITOR_DEFAULTTOPRIMARY), "no other monitor at x %ld\n", x);
    ZeroMemory(&Info, sizeof(Info));
    Info.cbSize = sizeof(Info);
    if (Monitor == NULL || !GetMonitorInfoW(Monitor, &Info))
        return;
    Wnd = CreateWindowExW(0, L"STATIC", L"", WS_OVERLAPPEDWINDOW, x, 100, 300, 200, NULL, NULL, NULL, NULL);
    ok(Wnd != NULL, "CreateWindowEx failed with %lu\n", GetLastError());
    if (Wnd == NULL)
        return;
    ShowWindow(Wnd, SW_SHOWMAXIMIZED);
    GetWindowRect(Wnd, &Window);
    ok(MonitorFromWindow(Wnd, MONITOR_DEFAULTTONULL) == Monitor, "the window maximized onto another monitor: %s\n",
       wine_dbgstr_rect(&Window));
    ok(Window.left <= Info.rcWork.left && Window.right >= Info.rcWork.right && Window.left > Info.rcWork.left - 20 &&
       Window.right < Info.rcWork.right + 20, "maximized to %s, the work area is %s\n", wine_dbgstr_rect(&Window),
       wine_dbgstr_rect(&Info.rcWork));
    ok(Window.bottom >= Info.rcWork.bottom && Window.bottom < Info.rcWork.bottom + 20, "maximized to %s, the work area is %s\n",
       wine_dbgstr_rect(&Window), wine_dbgstr_rect(&Info.rcWork));
    DestroyWindow(Wnd);
}

/* The display that stays when the main one leaves, unmoved, is the primary at the origin and windows maximize onto it; nothing is saved */
static void
TestMainDisplayLeaves(void)
{
    DISPLAY_DEVICEW Device, Main, Other;
    DEVMODEW MainMode, OtherMode, Change;
    DISPLAY_LAYOUT Layout;
    MONITORINFOEXW Info;
    HMONITOR Monitor = NULL;
    HWND Wnd;
    RECT Work = { 0, 0, 0, 0 }, Window;
    DWORD Index;
    LONG Result;
    POINT Corner;
    int Joined = 0, Monitors;
    BOOL HaveMain = FALSE, HaveOther = FALSE, HaveInfo = FALSE;

    ZeroMemory(&Main, sizeof(Main));
    ZeroMemory(&Other, sizeof(Other));
    for (Index = 0; Index < 64; Index++)
    {
        Device.cb = sizeof(Device);
        if (!EnumDisplayDevicesW(NULL, Index, &Device, 0))
            break;
        if (Device.StateFlags & DISPLAY_DEVICE_MIRRORING_DRIVER)
            continue;
        if (Device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP)
        {
            if (!HaveMain && (Device.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE))
            {
                Main = Device;
                HaveMain = TRUE;
            }
            else if (!HaveOther)
            {
                Other = Device;
                HaveOther = TRUE;
            }
        }
        else if (Other.DeviceName[0] == 0 && !(Device.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE))
        {
            Other = Device;
        }
    }
    if (!HaveMain)
    {
        skip("no main display on the desktop\n");
        return;
    }
    ZeroMemory(&MainMode, sizeof(MainMode));
    MainMode.dmSize = sizeof(MainMode);
    if (!EnumDisplaySettingsW(Main.DeviceName, ENUM_CURRENT_SETTINGS, &MainMode))
    {
        skip("%ls has no current settings\n", Main.DeviceName);
        return;
    }
    MainMode.dmFields |= DM_POSITION;

    ZeroMemory(&OtherMode, sizeof(OtherMode));
    OtherMode.dmSize = sizeof(OtherMode);
    OtherMode.dmFields = DM_POSITION | DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
    if (!HaveOther)
    {
        if (Other.DeviceName[0] == 0)
        {
            skip("one display: no other display to stay\n");
            return;
        }
        OtherMode.dmPosition.x = GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN);
        OtherMode.dmPelsWidth = 1024;
        OtherMode.dmPelsHeight = 768;
        OtherMode.dmBitsPerPel = 32;
        Result = ChangeDisplaySettingsExW(Other.DeviceName, &OtherMode, NULL, 0, NULL);
        if (Result != DISP_CHANGE_SUCCESSFUL)
        {
            skip("%ls does not join the desktop for the session: %ld\n", Other.DeviceName, Result);
            return;
        }
        Joined = 1;
    }
    else
    {
        if (!EnumDisplaySettingsW(Other.DeviceName, ENUM_CURRENT_SETTINGS, &OtherMode))
        {
            skip("%ls has no current settings\n", Other.DeviceName);
            return;
        }
        OtherMode.dmFields |= DM_POSITION;
    }

    ZeroMemory(&Change, sizeof(Change));
    Change.dmSize = sizeof(Change);
    Change.dmFields = DM_POSITION | DM_PELSWIDTH | DM_PELSHEIGHT;
    Monitors = GetSystemMetrics(SM_CMONITORS);
    SaveLayout(&Layout);
    Result = ChangeDisplaySettingsExW(Main.DeviceName, &Change, NULL, 0, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "detaching the main display %ls returned %ld\n", Main.DeviceName, Result);
    ok(GetSystemMetrics(SM_CMONITORS) == Monitors - 1, "%d of %d monitors after the main display left\n",
       GetSystemMetrics(SM_CMONITORS), Monitors);

    if (Result == DISP_CHANGE_SUCCESSFUL)
    {
        ZeroMemory(&Info, sizeof(Info));
        Info.cbSize = sizeof(Info);
        Monitor = MonitorFromWindow(NULL, MONITOR_DEFAULTTOPRIMARY);
        HaveInfo = Monitor != NULL && GetMonitorInfoW(Monitor, (MONITORINFO *)&Info);
        ok(HaveInfo, "the primary monitor has no information: %lu\n", GetLastError());
        if (HaveInfo)
        {
            Work = Info.rcWork;
            ok(!lstrcmpiW(Info.szDevice, Other.DeviceName), "the primary monitor is %ls after %ls left, expected %ls\n",
               Info.szDevice, Main.DeviceName, Other.DeviceName);
            ok(Info.rcMonitor.left == 0 && Info.rcMonitor.top == 0,
               "the primary monitor %ls stays at %s after the main display left, expected at the origin\n", Info.szDevice,
               wine_dbgstr_rect(&Info.rcMonitor));
            ok(DeviceState(Other.DeviceName) & DISPLAY_DEVICE_PRIMARY_DEVICE, "%ls is not the primary device after %ls left\n",
               Other.DeviceName, Main.DeviceName);
        }

        /* A third monitor can have come to where the window opens */
        Corner.x = OtherMode.dmPosition.x + 50;
        Corner.y = OtherMode.dmPosition.y + 50;
        if (HaveInfo && Monitors > 2 && MonitorFromPoint(Corner, MONITOR_DEFAULTTONULL) != NULL)
        {
            Monitor = MonitorFromPoint(Corner, MONITOR_DEFAULTTONULL);
            HaveInfo = GetMonitorInfoW(Monitor, (MONITORINFO *)&Info);
            ok(HaveInfo, "the monitor at (%ld,%ld) has no information: %lu\n", Corner.x, Corner.y, GetLastError());
            Work = Info.rcWork;
        }
        Wnd = CreateWindowExW(0, L"STATIC", L"", WS_OVERLAPPEDWINDOW, Corner.x, Corner.y, 300, 200, NULL, NULL, NULL, NULL);
        ok(Wnd != NULL, "CreateWindowEx failed with %lu\n", GetLastError());
        if (Wnd != NULL)
        {
            ShowWindow(Wnd, SW_SHOWMAXIMIZED);
            GetWindowRect(Wnd, &Window);
            /* The taskbar takes its room on the display while this runs */
            if (HaveInfo && Window.bottom < Work.bottom && GetMonitorInfoW(Monitor, (MONITORINFO *)&Info))
                Work = Info.rcWork;
            ok(HaveInfo && MonitorFromWindow(Wnd, MONITOR_DEFAULTTONULL) == Monitor,
               "the window maximized to %s, which is not on the monitor %s\n", wine_dbgstr_rect(&Window),
               wine_dbgstr_rect(&Info.rcMonitor));
            ok(Window.left <= Work.left && Window.left > Work.left - 20 && Window.right >= Work.right &&
               Window.right < Work.right + 20 && Window.top <= Work.top && Window.top > Work.top - 20 &&
               Window.bottom >= Work.bottom && Window.bottom < Work.bottom + 20,
               "the window maximized to %s, the work area of %ls is %s\n", wine_dbgstr_rect(&Window), Info.szDevice,
               wine_dbgstr_rect(&Work));
            DestroyWindow(Wnd);
        }
    }

    /* The other displays moved together: with more than two, all of them go back in one step */
    if (Monitors > 2 && StageMovedDisplays(&Layout, NULL) != 0)
        Result = ChangeDisplaySettingsExW(NULL, NULL, NULL, 0, NULL);
    else
        Result = ChangeDisplaySettingsExW(Main.DeviceName, &MainMode, NULL, 0, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "attaching the main display %ls again returned %ld\n", Main.DeviceName, Result);
    Result = ChangeDisplaySettingsExW(Other.DeviceName, Joined ? &Change : &OtherMode, NULL, 0, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "%ls %s returned %ld\n", Other.DeviceName, Joined ? "leaving again" : "moving back",
       Result);
}

static LRESULT CALLBACK
RedWndProc(HWND Wnd, UINT Message, WPARAM wParam, LPARAM lParam)
{
    PAINTSTRUCT Paint;
    HBRUSH Brush;
    RECT Client;

    if (Message == WM_ERASEBKGND)
        return 1;
    if (Message != WM_PAINT)
        return DefWindowProcW(Wnd, Message, wParam, lParam);
    BeginPaint(Wnd, &Paint);
    GetClientRect(Wnd, &Client);
    Brush = CreateSolidBrush(RGB(255, 0, 0));
    FillRect(Paint.hdc, &Client, Brush);
    DeleteObject(Brush);
    EndPaint(Wnd, &Paint);
    return 0;
}

static void
CheckRedWindow(HWND Wnd, const char *When)
{
    RECT Client;
    POINT Spots[5];
    MSG Msg;
    HDC Dc;
    ULONG Index;

    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Msg);
    GetClientRect(Wnd, &Client);
    ok(Client.right > 100 && Client.bottom > 100, "%s the client area is %s\n", When, wine_dbgstr_rect(&Client));
    ok(MonitorFromWindow(Wnd, MONITOR_DEFAULTTONULL) != NULL, "%s the window is on no monitor\n", When);
    Spots[0].x = Spots[2].x = 2;
    Spots[1].x = Spots[3].x = Client.right - 3;
    Spots[0].y = Spots[1].y = 2;
    Spots[2].y = Spots[3].y = Client.bottom - 3;
    Spots[4].x = Client.right / 2;
    Spots[4].y = Client.bottom / 2;
    Dc = GetDC(Wnd);
    for (Index = 0; Index < ARRAYSIZE(Spots); Index++)
    {
        COLORREF Color = GetPixel(Dc, Spots[Index].x, Spots[Index].y);

        ok(Color == RGB(255, 0, 0), "%s the window shows 0x%06lx at (%ld,%ld), not what it painted\n", When, Color,
           Spots[Index].x, Spots[Index].y);
    }
    ReleaseDC(Wnd, Dc);
}

/* A window keeps its picture when the display it is on leaves the desktop and when the display comes back */
static void
TestPictureOfMovedWindow(void)
{
    WNDCLASSW Class;
    DISPLAY_DEVICEW Device, Other;
    DEVMODEW Mode, Change;
    DWORD Index;
    LONG Result;
    BOOL Attached = FALSE;
    HWND Wnd;

    ZeroMemory(&Other, sizeof(Other));
    for (Index = 0; Index < 64 && !Attached; Index++)
    {
        Device.cb = sizeof(Device);
        if (!EnumDisplayDevicesW(NULL, Index, &Device, 0))
            break;
        if (Device.StateFlags & (DISPLAY_DEVICE_MIRRORING_DRIVER | DISPLAY_DEVICE_PRIMARY_DEVICE))
            continue;
        Attached = (Device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) != 0;
        if (Attached || Other.DeviceName[0] == 0)
            Other = Device;
    }
    ZeroMemory(&Mode, sizeof(Mode));
    Mode.dmSize = sizeof(Mode);
    if (Other.DeviceName[0] == 0 || (Attached && !EnumDisplaySettingsW(Other.DeviceName, ENUM_CURRENT_SETTINGS, &Mode)))
    {
        skip("no second display\n");
        return;
    }
    if (!Attached)
    {
        Mode.dmPosition.x = GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN);
        Mode.dmPelsWidth = 1024;
        Mode.dmPelsHeight = 768;
        Mode.dmBitsPerPel = 32;
    }
    Mode.dmFields = DM_POSITION | DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
    Result = Attached ? DISP_CHANGE_SUCCESSFUL : ChangeDisplaySettingsExW(Other.DeviceName, &Mode, NULL, 0, NULL);
    if (Result != DISP_CHANGE_SUCCESSFUL)
    {
        skip("%ls does not join the desktop for the session: %ld\n", Other.DeviceName, Result);
        return;
    }

    ZeroMemory(&Class, sizeof(Class));
    Class.lpfnWndProc = RedWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"MultiMonitorRed";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed with %lu\n", GetLastError());
    Wnd = CreateWindowExW(WS_EX_TOPMOST, Class.lpszClassName, L"", WS_OVERLAPPEDWINDOW | WS_VISIBLE, Mode.dmPosition.x + 100,
                          Mode.dmPosition.y + 100, 400, 300, NULL, NULL, Class.hInstance, NULL);
    ok(Wnd != NULL, "CreateWindowExW failed with %lu\n", GetLastError());
    ZeroMemory(&Change, sizeof(Change));
    Change.dmSize = sizeof(Change);
    Change.dmFields = DM_POSITION | DM_PELSWIDTH | DM_PELSHEIGHT;
    if (Wnd != NULL)
    {
        CheckRedWindow(Wnd, "before");
        Result = ChangeDisplaySettingsExW(Other.DeviceName, &Change, NULL, 0, NULL);
        ok(Result == DISP_CHANGE_SUCCESSFUL, "detaching %ls returned %ld\n", Other.DeviceName, Result);
        CheckRedWindow(Wnd, "after its display left");
        Result = ChangeDisplaySettingsExW(Other.DeviceName, &Mode, NULL, 0, NULL);
        ok(Result == DISP_CHANGE_SUCCESSFUL, "attaching %ls again returned %ld\n", Other.DeviceName, Result);
        CheckRedWindow(Wnd, "after its display came back");
        DestroyWindow(Wnd);
    }
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
    if (!Attached)
    {
        Result = ChangeDisplaySettingsExW(Other.DeviceName, &Change, NULL, 0, NULL);
        ok(Result == DISP_CHANGE_SUCCESSFUL, "%ls leaving again returned %ld\n", Other.DeviceName, Result);
    }
}

static BOOL
QueryDriverMode(PCWSTR DeviceName, D3DKMT_DISPLAYMODE *Mode)
{
    NTSTATUS (APIENTRY *pOpenAdapter)(D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME *);
    NTSTATUS (APIENTRY *pQueryAdapterInfo)(const D3DKMT_QUERYADAPTERINFO *);
    NTSTATUS (APIENTRY *pCloseAdapter)(const D3DKMT_CLOSEADAPTER *);
    D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME Open;
    D3DKMT_CURRENTDISPLAYMODE Current;
    D3DKMT_QUERYADAPTERINFO Query;
    D3DKMT_CLOSEADAPTER Close;
    HMODULE Gdi32 = GetModuleHandleW(L"gdi32.dll");
    NTSTATUS Status;

    pOpenAdapter = (void *)GetProcAddress(Gdi32, "D3DKMTOpenAdapterFromGdiDisplayName");
    pQueryAdapterInfo = (void *)GetProcAddress(Gdi32, "D3DKMTQueryAdapterInfo");
    pCloseAdapter = (void *)GetProcAddress(Gdi32, "D3DKMTCloseAdapter");
    if (!pOpenAdapter || !pQueryAdapterInfo || !pCloseAdapter)
        return FALSE;
    ZeroMemory(&Open, sizeof(Open));
    lstrcpynW(Open.DeviceName, DeviceName, ARRAYSIZE(Open.DeviceName));
    if (pOpenAdapter(&Open) < 0)
        return FALSE;
    ZeroMemory(&Current, sizeof(Current));
    Current.VidPnSourceId = Open.VidPnSourceId;
    Query.hAdapter = Open.hAdapter;
    Query.Type = KMTQAITYPE_CURRENTDISPLAYMODE;
    Query.pPrivateDriverData = &Current;
    Query.PrivateDriverDataSize = sizeof(Current);
    Status = pQueryAdapterInfo(&Query);
    *Mode = Current.DisplayMode;
    Close.hAdapter = Open.hAdapter;
    pCloseAdapter(&Close);
    return Status >= 0;
}

/* A display that comes back with the mode it left with is driven in that mode, even while a DC of it is still open */
static void
TestDriverModeOfReturnedDisplay(void)
{
    static const SIZE Sizes[] = {{800, 600}, {1024, 768}};
    DISPLAY_DEVICEW Device, Other;
    D3DKMT_DISPLAYMODE DriverMode;
    DEVMODEW Original, Mode, Current, Detach;
    DWORD Index;
    ULONG i;
    LONG Result;
    BOOL Attached = FALSE;
    HDC Dc;

    ZeroMemory(&Other, sizeof(Other));
    for (Index = 0; Index < 64 && !Attached; Index++)
    {
        Device.cb = sizeof(Device);
        if (!EnumDisplayDevicesW(NULL, Index, &Device, 0))
            break;
        if (Device.StateFlags & (DISPLAY_DEVICE_MIRRORING_DRIVER | DISPLAY_DEVICE_PRIMARY_DEVICE))
            continue;
        Attached = (Device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) != 0;
        if (Attached || Other.DeviceName[0] == 0)
            Other = Device;
    }
    ZeroMemory(&Original, sizeof(Original));
    Original.dmSize = sizeof(Original);
    if (Other.DeviceName[0] == 0 || (Attached && !EnumDisplaySettingsW(Other.DeviceName, ENUM_CURRENT_SETTINGS, &Original)))
    {
        skip("no second display\n");
        return;
    }
    if (!Attached)
    {
        Original.dmPosition.x = GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN);
        Original.dmBitsPerPel = 32;
    }
    Original.dmFields = DM_POSITION | DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
    ZeroMemory(&Detach, sizeof(Detach));
    Detach.dmSize = sizeof(Detach);
    Detach.dmFields = DM_POSITION | DM_PELSWIDTH | DM_PELSHEIGHT;
    for (i = 0; i < ARRAYSIZE(Sizes); i++)
    {
        Mode = Original;
        Mode.dmPelsWidth = Sizes[i].cx;
        Mode.dmPelsHeight = Sizes[i].cy;
        Result = ChangeDisplaySettingsExW(Other.DeviceName, &Mode, NULL, 0, NULL);
        if (Result != DISP_CHANGE_SUCCESSFUL)
        {
            skip("%ls does not take %ldx%ld: %ld\n", Other.DeviceName, Sizes[i].cx, Sizes[i].cy, Result);
            continue;
        }
        Dc = CreateDCW(NULL, Other.DeviceName, NULL, NULL);
        ok(Dc != NULL, "CreateDCW failed for %ls\n", Other.DeviceName);
        Result = ChangeDisplaySettingsExW(Other.DeviceName, &Detach, NULL, 0, NULL);
        ok(Result == DISP_CHANGE_SUCCESSFUL, "detaching %ls returned %ld\n", Other.DeviceName, Result);
        Result = ChangeDisplaySettingsExW(Other.DeviceName, &Mode, NULL, 0, NULL);
        ok(Result == DISP_CHANGE_SUCCESSFUL, "attaching %ls again returned %ld\n", Other.DeviceName, Result);
        ZeroMemory(&Current, sizeof(Current));
        Current.dmSize = sizeof(Current);
        ok(EnumDisplaySettingsW(Other.DeviceName, ENUM_CURRENT_SETTINGS, &Current), "%ls has no mode\n", Other.DeviceName);
        ok(Current.dmPelsWidth == Mode.dmPelsWidth && Current.dmPelsHeight == Mode.dmPelsHeight,
           "%ls came back in %lux%lu instead of %lux%lu\n", Other.DeviceName, Current.dmPelsWidth, Current.dmPelsHeight,
           Mode.dmPelsWidth, Mode.dmPelsHeight);
        ZeroMemory(&DriverMode, sizeof(DriverMode));
        ok(QueryDriverMode(Other.DeviceName, &DriverMode), "%ls: its driver reports no mode\n", Other.DeviceName);
        ok(DriverMode.Width == Mode.dmPelsWidth && DriverMode.Height == Mode.dmPelsHeight,
           "the driver of %ls shows %ux%u instead of %lux%lu\n", Other.DeviceName, DriverMode.Width, DriverMode.Height,
           Mode.dmPelsWidth, Mode.dmPelsHeight);
        DeleteDC(Dc);
    }
    Result = ChangeDisplaySettingsExW(Other.DeviceName, Attached ? &Original : &Detach, NULL, 0, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "%ls going back to how it was returned %ld\n", Other.DeviceName, Result);
}

static BOOL
QueryPreferred(const DISPLAYCONFIG_PATH_INFO *Path, DISPLAYCONFIG_TARGET_PREFERRED_MODE *Preferred)
{
    ZeroMemory(Preferred, sizeof(*Preferred));
    Preferred->header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_PREFERRED_MODE;
    Preferred->header.size = sizeof(*Preferred);
    Preferred->header.adapterId = Path->targetInfo.adapterId;
    Preferred->header.id = Path->targetInfo.id;
    return pDisplayConfigGetDeviceInfo(&Preferred->header) == ERROR_SUCCESS;
}

static void
TestPreferredTargetMode(void)
{
    DISPLAYCONFIG_PATH_INFO *All;
    DISPLAYCONFIG_MODE_INFO *AllModes;
    DISPLAYCONFIG_TARGET_PREFERRED_MODE Before, After;
    DISPLAYCONFIG_SOURCE_DEVICE_NAME SourceName;
    DEVMODEW Current, Smaller;
    UINT32 AllCount, AllModeCount, Path;
    BOOL TestedInactive = FALSE, TestedActive = FALSE;
    LONG Result;

    if (pDisplayConfigGetDeviceInfo == NULL || !QueryPaths(QDC_ALL_PATHS, &All, &AllCount, &AllModes, &AllModeCount))
        return;
    for (Path = 0; Path < AllCount; Path++)
    {
        if (!All[Path].targetInfo.targetAvailable)
            continue;
        ZeroMemory(&SourceName, sizeof(SourceName));
        SourceName.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
        SourceName.header.size = sizeof(SourceName);
        SourceName.header.adapterId = All[Path].sourceInfo.adapterId;
        SourceName.header.id = All[Path].sourceInfo.id;
        if (pDisplayConfigGetDeviceInfo(&SourceName.header) == ERROR_SUCCESS)
            ok(SourceName.viewGdiDeviceName[0] != 0, "source %u has an empty GDI name\n", All[Path].sourceInfo.id);
        if (!(All[Path].flags & DISPLAYCONFIG_PATH_ACTIVE) && !TestedInactive)
        {
            TestedInactive = TRUE;
            ok(QueryPreferred(&All[Path], &Before) && Before.width != 0 && Before.height != 0 &&
               Before.targetMode.targetVideoSignalInfo.vSyncFreq.Denominator != 0,
               "the connected target %u outside the desktop has no preferred mode (%ux%u)\n",
               All[Path].targetInfo.id, Before.width, Before.height);
        }
        if ((All[Path].flags & DISPLAYCONFIG_PATH_ACTIVE) && !TestedActive && QueryPreferred(&All[Path], &Before) &&
            GetSystemMetrics(SM_CMONITORS) == 1)
        {
            ZeroMemory(&Current, sizeof(Current));
            Current.dmSize = sizeof(Current);
            if (!EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &Current))
                continue;
            Smaller = Current;
            Smaller.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT;
            Smaller.dmPelsWidth = Before.width == 800 ? 640 : 800;
            Smaller.dmPelsHeight = Before.width == 800 ? 480 : 600;
            if (ChangeDisplaySettingsExW(NULL, &Smaller, NULL, 0, NULL) != DISP_CHANGE_SUCCESSFUL)
                continue;
            TestedActive = TRUE;
            ok(QueryPreferred(&All[Path], &After) && After.width == Before.width && After.height == Before.height,
               "the preferred mode of the target followed the desktop to %ux%u (was %ux%u)\n",
               After.width, After.height, Before.width, Before.height);
            Result = ChangeDisplaySettingsExW(NULL, &Current, NULL, 0, NULL);
            ok(Result == DISP_CHANGE_SUCCESSFUL, "restoring the mode returned %ld\n", Result);
        }
    }
    if (!TestedInactive)
        skip("no connected target outside the desktop\n");
    if (!TestedActive)
        skip("no single display to change\n");
    FreePaths(All, AllModes);
}

static void
TestSetDisplayConfigRollback(void)
{
    LONG (WINAPI *pSetDisplayConfig)(UINT32, DISPLAYCONFIG_PATH_INFO *, UINT32, DISPLAYCONFIG_MODE_INFO *, UINT32);
    DISPLAYCONFIG_PATH_INFO *All, *Active, *Paths;
    DISPLAYCONFIG_MODE_INFO *AllModes, *ActiveModes, *Modes;
    UINT32 AllCount, AllModeCount, ActiveCount, ActiveModeCount, Path, Other, Chosen = MAXUINT32;
    int Monitors = GetSystemMetrics(SM_CMONITORS), Width = GetSystemMetrics(SM_CXSCREEN);
    LONG Result;

    pSetDisplayConfig = (void *)GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetDisplayConfig");
    if (pSetDisplayConfig == NULL || pQueryDisplayConfig == NULL)
    {
        skip("no SetDisplayConfig\n");
        return;
    }
    if (!QueryPaths(QDC_ALL_PATHS, &All, &AllCount, &AllModes, &AllModeCount) ||
        !QueryPaths(QDC_ONLY_ACTIVE_PATHS, &Active, &ActiveCount, &ActiveModes, &ActiveModeCount))
    {
        FreePaths(All, AllModes);
        return;
    }
    for (Path = 0; Path < AllCount && Chosen == MAXUINT32; Path++)
    {
        BOOL Busy = (All[Path].flags & DISPLAYCONFIG_PATH_ACTIVE) || !All[Path].targetInfo.targetAvailable;

        for (Other = 0; Other < ActiveCount && !Busy; Other++)
        {
            Busy = (SameLuid(Active[Other].sourceInfo.adapterId, All[Path].sourceInfo.adapterId) &&
                    Active[Other].sourceInfo.id == All[Path].sourceInfo.id) ||
                   (SameLuid(Active[Other].targetInfo.adapterId, All[Path].targetInfo.adapterId) &&
                    Active[Other].targetInfo.id == All[Path].targetInfo.id);
        }
        if (!Busy)
            Chosen = Path;
    }
    Paths = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (ActiveCount + 1) * sizeof(*Paths));
    Modes = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (ActiveModeCount + 1) * sizeof(*Modes));
    if (Chosen == MAXUINT32 || Paths == NULL || Modes == NULL)
    {
        skip("no connected monitor outside the desktop\n");
    }
    else
    {
        memcpy(Paths, Active, ActiveCount * sizeof(*Paths));
        memcpy(Modes, ActiveModes, ActiveModeCount * sizeof(*Modes));
        Paths[ActiveCount] = All[Chosen];
        Paths[ActiveCount].flags |= DISPLAYCONFIG_PATH_ACTIVE;
        Paths[ActiveCount].sourceInfo.modeInfoIdx = ActiveModeCount;
        Paths[ActiveCount].targetInfo.modeInfoIdx = DISPLAYCONFIG_PATH_MODE_IDX_INVALID;
        Modes[ActiveModeCount].infoType = DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE;
        Modes[ActiveModeCount].id = All[Chosen].sourceInfo.id;
        Modes[ActiveModeCount].adapterId = All[Chosen].sourceInfo.adapterId;
        Modes[ActiveModeCount].sourceMode.width = 1024;
        Modes[ActiveModeCount].sourceMode.height = 768;
        Modes[ActiveModeCount].sourceMode.pixelFormat = DISPLAYCONFIG_PIXELFORMAT_32BPP;
        Modes[ActiveModeCount].sourceMode.position.x = GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN);
        for (Other = 0; Other < ActiveModeCount; Other++)
        {
            if (Modes[Other].infoType == DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE &&
                Modes[Other].sourceMode.position.x == 0 && Modes[Other].sourceMode.position.y == 0)
            {
                Modes[Other].sourceMode.width = 65535;
                Modes[Other].sourceMode.height = 65535;
            }
        }
        Result = pSetDisplayConfig(ActiveCount + 1, Paths, ActiveModeCount + 1, Modes, SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG);
        ok(Result != ERROR_SUCCESS, "a main display mode of 65535x65535 was applied\n");
        ok(GetSystemMetrics(SM_CMONITORS) == Monitors && GetSystemMetrics(SM_CXSCREEN) == Width,
           "a refused topology left %d monitors, the main one %d wide (was %d, %d)\n", GetSystemMetrics(SM_CMONITORS),
           GetSystemMetrics(SM_CXSCREEN), Monitors, Width);
    }
    HeapFree(GetProcessHeap(), 0, Paths);
    HeapFree(GetProcessHeap(), 0, Modes);
    FreePaths(All, AllModes);
    FreePaths(Active, ActiveModes);
}

/* 1024x768 when the display lists it, else its first 32-bit mode */
static BOOL
FindListedMode(PCWSTR DeviceName, PDEVMODEW Found)
{
    DEVMODEW Mode;
    DWORD Index;
    BOOL Any = FALSE;

    for (Index = 0; ; Index++)
    {
        ZeroMemory(&Mode, sizeof(Mode));
        Mode.dmSize = sizeof(Mode);
        if (!EnumDisplaySettingsW(DeviceName, Index, &Mode))
            return Any;
        if (Mode.dmBitsPerPel != 32)
            continue;
        if (!Any || (Mode.dmPelsWidth == 1024 && Mode.dmPelsHeight == 768))
            *Found = Mode;
        Any = TRUE;
        if (Mode.dmPelsWidth == 1024 && Mode.dmPelsHeight == 768)
            return TRUE;
    }
}

static void
TestStagedMainDetach(void)
{
    DISPLAY_DEVICEW Device, Main, Other;
    DEVMODEW MainMode, OtherMode, Listed, Change;
    MONITORINFOEXW Info;
    BOOL HaveMain = FALSE, OtherAttached = FALSE;
    DWORD Index;
    LONG Result;

    ZeroMemory(&Main, sizeof(Main));
    ZeroMemory(&Other, sizeof(Other));
    for (Index = 0; Index < 64; Index++)
    {
        Device.cb = sizeof(Device);
        if (!EnumDisplayDevicesW(NULL, Index, &Device, 0))
            break;
        if (Device.StateFlags & DISPLAY_DEVICE_MIRRORING_DRIVER)
            continue;
        if (!HaveMain && (Device.StateFlags & (DISPLAY_DEVICE_ATTACHED_TO_DESKTOP | DISPLAY_DEVICE_PRIMARY_DEVICE)) ==
                             (DISPLAY_DEVICE_ATTACHED_TO_DESKTOP | DISPLAY_DEVICE_PRIMARY_DEVICE))
        {
            Main = Device;
            HaveMain = TRUE;
        }
        else if (Other.DeviceName[0] == 0 && !(Device.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE))
        {
            Other = Device;
            OtherAttached = (Device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) != 0;
        }
    }
    if (!HaveMain || Other.DeviceName[0] == 0)
    {
        skip("no main display with another display beside it\n");
        return;
    }
    ZeroMemory(&MainMode, sizeof(MainMode));
    MainMode.dmSize = sizeof(MainMode);
    ZeroMemory(&OtherMode, sizeof(OtherMode));
    OtherMode.dmSize = sizeof(OtherMode);
    if (!EnumDisplaySettingsW(Main.DeviceName, ENUM_CURRENT_SETTINGS, &MainMode) ||
        (OtherAttached && !EnumDisplaySettingsW(Other.DeviceName, ENUM_CURRENT_SETTINGS, &OtherMode)))
    {
        skip("no current settings\n");
        return;
    }
    if (!FindListedMode(Other.DeviceName, &Listed))
    {
        skip("%ls lists no 32-bit mode\n", Other.DeviceName);
        return;
    }
    MainMode.dmFields |= DM_POSITION;
    OtherMode.dmFields |= DM_POSITION;

    ZeroMemory(&Change, sizeof(Change));
    Change.dmSize = sizeof(Change);
    Change.dmFields = DM_POSITION | DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
    Change.dmPelsWidth = Listed.dmPelsWidth;
    Change.dmPelsHeight = Listed.dmPelsHeight;
    Change.dmBitsPerPel = 32;
    Result = ChangeDisplaySettingsExW(Other.DeviceName, &Change, NULL, CDS_UPDATEREGISTRY | CDS_NORESET, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "staging %ls with %lux%lu at the origin returned %ld\n", Other.DeviceName,
       Listed.dmPelsWidth, Listed.dmPelsHeight, Result);
    ZeroMemory(&Change, sizeof(Change));
    Change.dmSize = sizeof(Change);
    Change.dmFields = DM_POSITION | DM_PELSWIDTH | DM_PELSHEIGHT;
    Result = ChangeDisplaySettingsExW(Main.DeviceName, &Change, NULL, CDS_UPDATEREGISTRY | CDS_NORESET, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "staging the main display %ls off the desktop returned %ld\n", Main.DeviceName, Result);
    Result = ChangeDisplaySettingsExW(NULL, NULL, NULL, 0, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "applying the staged layout returned %ld\n", Result);
    ZeroMemory(&Info, sizeof(Info));
    Info.cbSize = sizeof(Info);
    ok(GetMonitorInfoW(MonitorFromWindow(NULL, MONITOR_DEFAULTTOPRIMARY), (MONITORINFO *)&Info) &&
       !lstrcmpiW(Info.szDevice, Other.DeviceName) && !(DeviceState(Main.DeviceName) & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP),
       "after staging %ls as the main display the primary monitor is %ls of %d\n", Other.DeviceName, Info.szDevice,
       GetSystemMetrics(SM_CMONITORS));

    Result = ChangeDisplaySettingsExW(Main.DeviceName, &MainMode, NULL, CDS_UPDATEREGISTRY | CDS_NORESET, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "staging %ls back returned %ld\n", Main.DeviceName, Result);
    if (OtherAttached)
    {
        Result = ChangeDisplaySettingsExW(Other.DeviceName, &OtherMode, NULL, CDS_UPDATEREGISTRY | CDS_NORESET, NULL);
    }
    else
    {
        ZeroMemory(&Change, sizeof(Change));
        Change.dmSize = sizeof(Change);
        Change.dmFields = DM_POSITION | DM_PELSWIDTH | DM_PELSHEIGHT;
        Result = ChangeDisplaySettingsExW(Other.DeviceName, &Change, NULL, CDS_UPDATEREGISTRY | CDS_NORESET, NULL);
    }
    ok(Result == DISP_CHANGE_SUCCESSFUL, "staging %ls back returned %ld\n", Other.DeviceName, Result);
    Result = ChangeDisplaySettingsExW(NULL, NULL, NULL, 0, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "applying the old layout returned %ld\n", Result);
    ok(DeviceState(Main.DeviceName) & DISPLAY_DEVICE_PRIMARY_DEVICE, "%ls is not the main display again\n", Main.DeviceName);
}

#define LAYOUT_EXTEND  0
#define LAYOUT_PRIMARY 1
#define LAYOUT_CLONE   2
#define LAYOUT_SAVED   3
#define LAYOUT_ONLY    4

/* The supplied paths are the whole new topology: a connected monitor joins the desktop, and leaves it when its path is left out.
 * The display at the origin is the primary one; sources with the same mode and position show the same image. */
static void
TestSetDisplayConfigExtend(ULONG Layout)
{
    LONG (WINAPI *pSetDisplayConfig)(UINT32, DISPLAYCONFIG_PATH_INFO *, UINT32, DISPLAYCONFIG_MODE_INFO *, UINT32);
    DISPLAYCONFIG_PATH_INFO *All, *Active, *Paths;
    DISPLAYCONFIG_MODE_INFO *AllModes, *ActiveModes, *Modes;
    UINT32 AllCount, AllModeCount, ActiveCount, ActiveModeCount, Path, Other, Chosen = MAXUINT32;
    int Monitors = GetSystemMetrics(SM_CMONITORS), Width = GetSystemMetrics(SM_CXSCREEN);
    DISPLAYCONFIG_SOURCE_DEVICE_NAME SourceName;
    MONITORINFOEXW Info;
    DEVMODEW Current;
    POINT Origin = { 0, 0 }, IconBefore = { 0, 0 };
    HWND IconList = NULL;
    BOOL IconKnown = FALSE;
    LONG Result;

    pSetDisplayConfig = (void *)GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetDisplayConfig");
    if (pSetDisplayConfig == NULL || pQueryDisplayConfig == NULL)
    {
        skip("no SetDisplayConfig\n");
        return;
    }
    if (!QueryPaths(QDC_ALL_PATHS, &All, &AllCount, &AllModes, &AllModeCount) ||
        !QueryPaths(QDC_ONLY_ACTIVE_PATHS, &Active, &ActiveCount, &ActiveModes, &ActiveModeCount))
    {
        FreePaths(All, AllModes);
        return;
    }
    for (Path = 0; Path < AllCount && Chosen == MAXUINT32; Path++)
    {
        BOOL Busy = (All[Path].flags & DISPLAYCONFIG_PATH_ACTIVE) || !All[Path].targetInfo.targetAvailable;

        for (Other = 0; Other < ActiveCount && !Busy; Other++)
        {
            Busy = (SameLuid(Active[Other].sourceInfo.adapterId, All[Path].sourceInfo.adapterId) &&
                    Active[Other].sourceInfo.id == All[Path].sourceInfo.id) ||
                   (SameLuid(Active[Other].targetInfo.adapterId, All[Path].targetInfo.adapterId) &&
                    Active[Other].targetInfo.id == All[Path].targetInfo.id);
        }
        if (!Busy)
            Chosen = Path;
    }
    if (Chosen == MAXUINT32)
    {
        skip("no connected monitor outside the desktop\n");
        FreePaths(All, AllModes);
        FreePaths(Active, ActiveModes);
        return;
    }

    Paths = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (ActiveCount + 1) * sizeof(*Paths));
    Modes = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (ActiveModeCount + 1) * sizeof(*Modes));
    ok(Paths != NULL && Modes != NULL, "out of memory\n");
    if (Paths != NULL && Modes != NULL)
    {
        memcpy(Paths, Active, ActiveCount * sizeof(*Paths));
        memcpy(Modes, ActiveModes, ActiveModeCount * sizeof(*Modes));
        Paths[ActiveCount] = All[Chosen];
        Paths[ActiveCount].flags |= DISPLAYCONFIG_PATH_ACTIVE;
        Paths[ActiveCount].sourceInfo.modeInfoIdx = ActiveModeCount;
        Paths[ActiveCount].targetInfo.modeInfoIdx = DISPLAYCONFIG_PATH_MODE_IDX_INVALID;
        Modes[ActiveModeCount].infoType = DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE;
        Modes[ActiveModeCount].id = All[Chosen].sourceInfo.id;
        Modes[ActiveModeCount].adapterId = All[Chosen].sourceInfo.adapterId;
        Modes[ActiveModeCount].sourceMode.width = 1024;
        Modes[ActiveModeCount].sourceMode.height = 768;
        Modes[ActiveModeCount].sourceMode.pixelFormat = DISPLAYCONFIG_PIXELFORMAT_32BPP;
        Modes[ActiveModeCount].sourceMode.position.x = GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN);
        Modes[ActiveModeCount].sourceMode.position.y = 0;
        if (Layout == LAYOUT_CLONE)
        {
            for (Other = 0; Other < ActiveModeCount; Other++)
            {
                if (Modes[Other].infoType == DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE &&
                    Modes[Other].sourceMode.position.x == 0 && Modes[Other].sourceMode.position.y == 0)
                {
                    Modes[Other].sourceMode.width = 1024;
                    Modes[Other].sourceMode.height = 768;
                }
            }
            Modes[ActiveModeCount].sourceMode.position.x = 0;
        }
        if (Layout == LAYOUT_ONLY)
        {
            Paths[0] = Paths[ActiveCount];
            Paths[0].sourceInfo.modeInfoIdx = 0;
            Modes[0] = Modes[ActiveModeCount];
            Modes[0].sourceMode.position.x = 0;
            Result = pSetDisplayConfig(1, Paths, 1, Modes, SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG);
            ok(Result == ERROR_SUCCESS, "showing the desktop only on target %u returned %ld\n", All[Chosen].targetInfo.id, Result);
            ok(GetSystemMetrics(SM_CMONITORS) == 1, "%d monitors when only one display is chosen\n", GetSystemMetrics(SM_CMONITORS));
            ok(CountActiveTarget(All[Chosen].targetInfo.adapterId, All[Chosen].targetInfo.id) == 1,
               "the chosen target %u is not active\n", All[Chosen].targetInfo.id);
            ZeroMemory(&SourceName, sizeof(SourceName));
            SourceName.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
            SourceName.header.size = sizeof(SourceName);
            SourceName.header.adapterId = All[Chosen].sourceInfo.adapterId;
            SourceName.header.id = All[Chosen].sourceInfo.id;
            ok(pDisplayConfigGetDeviceInfo(&SourceName.header) == ERROR_SUCCESS, "the chosen source has no name\n");
            ok(DeviceState(SourceName.viewGdiDeviceName) & DISPLAY_DEVICE_PRIMARY_DEVICE, "%ls is not the primary device\n",
               SourceName.viewGdiDeviceName);
            ok(CountAttachedDevices() == 1, "%lu display devices on the desktop, expected only the chosen one\n", CountAttachedDevices());
            ok(GetSystemMetrics(SM_CXSCREEN) == 1024 && GetSystemMetrics(SM_CYSCREEN) == 768, "the screen is %dx%d, expected 1024x768\n",
               GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));

            Result = pSetDisplayConfig(ActiveCount, Active, ActiveModeCount, ActiveModes, SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG);
            ok(Result == ERROR_SUCCESS, "restoring the topology after showing only one display returned %ld\n", Result);
            ok(GetSystemMetrics(SM_CMONITORS) == Monitors, "%d monitors after restoring, expected %d\n",
               GetSystemMetrics(SM_CMONITORS), Monitors);
            ok(CountActiveTarget(All[Chosen].targetInfo.adapterId, All[Chosen].targetInfo.id) == 0,
               "the target %u left out of the topology is still active\n", All[Chosen].targetInfo.id);
            ok(GetSystemMetrics(SM_CXSCREEN) == Width, "SM_CXSCREEN is %d after restoring, expected %d\n", GetSystemMetrics(SM_CXSCREEN), Width);
            HeapFree(GetProcessHeap(), 0, Paths);
            HeapFree(GetProcessHeap(), 0, Modes);
            FreePaths(All, AllModes);
            FreePaths(Active, ActiveModes);
            return;
        }
        if (Layout == LAYOUT_PRIMARY)
        {
            for (Other = 0; Other < ActiveModeCount; Other++)
            {
                if (Modes[Other].infoType == DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE)
                    Modes[Other].sourceMode.position.x -= GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN);
            }
            Modes[ActiveModeCount].sourceMode.position.x = 0;
            IconList = DesktopIconList();
            IconKnown = IconList != NULL && SendMessageW(IconList, LVM_GETITEMCOUNT, 0, 0) > 0 &&
                        DesktopIconPosition(IconList, 0, &IconBefore);
        }

        Result = pSetDisplayConfig(ActiveCount + 1, Paths, ActiveModeCount + 1, Modes, SDC_VALIDATE | SDC_USE_SUPPLIED_DISPLAY_CONFIG);
        ok(Result == ERROR_SUCCESS, "validating the extended topology returned %ld\n", Result);
        ok(GetSystemMetrics(SM_CMONITORS) == Monitors, "the validation changed the monitors to %d\n", GetSystemMetrics(SM_CMONITORS));

        Result = pSetDisplayConfig(ActiveCount + 1, Paths, ActiveModeCount + 1, Modes, SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG |
                                   (Layout == LAYOUT_SAVED ? SDC_SAVE_TO_DATABASE : 0));
        ok(Result == ERROR_SUCCESS, "extending the desktop to target %u returned %ld\n", All[Chosen].targetInfo.id, Result);
        if (Layout != LAYOUT_CLONE)
            ok(GetSystemMetrics(SM_CMONITORS) == Monitors + 1, "%d monitors after extending, expected %d\n",
               GetSystemMetrics(SM_CMONITORS), Monitors + 1);
        ok(CountActiveTarget(All[Chosen].targetInfo.adapterId, All[Chosen].targetInfo.id) == 1,
           "the target %u has no active path after extending\n", All[Chosen].targetInfo.id);
        ZeroMemory(&SourceName, sizeof(SourceName));
        SourceName.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
        SourceName.header.size = sizeof(SourceName);
        SourceName.header.adapterId = All[Chosen].sourceInfo.adapterId;
        SourceName.header.id = All[Chosen].sourceInfo.id;
        ok(pDisplayConfigGetDeviceInfo(&SourceName.header) == ERROR_SUCCESS, "the new source has no name\n");
        if (Layout == LAYOUT_SAVED)
        {
            ZeroMemory(&Current, sizeof(Current));
            Current.dmSize = sizeof(Current);
            ok(EnumDisplaySettingsW(SourceName.viewGdiDeviceName, ENUM_REGISTRY_SETTINGS, &Current),
               "%ls has no saved settings\n", SourceName.viewGdiDeviceName);
            ok(Current.dmPelsWidth == 1024 && Current.dmPelsHeight == 768 &&
               Current.dmPosition.x == Modes[ActiveModeCount].sourceMode.position.x && Current.dmPosition.y == 0,
               "%ls saved %lux%lu at (%ld,%ld), expected 1024x768 at (%ld,0)\n", SourceName.viewGdiDeviceName,
               Current.dmPelsWidth, Current.dmPelsHeight, Current.dmPosition.x, Current.dmPosition.y,
               Modes[ActiveModeCount].sourceMode.position.x);
        }
        if (Layout == LAYOUT_CLONE)
        {
            ZeroMemory(&Current, sizeof(Current));
            Current.dmSize = sizeof(Current);
            ok(EnumDisplaySettingsW(SourceName.viewGdiDeviceName, ENUM_CURRENT_SETTINGS, &Current),
               "%ls has no current settings\n", SourceName.viewGdiDeviceName);
            ok(Current.dmPosition.x == 0 && Current.dmPosition.y == 0 && Current.dmPelsWidth == 1024 &&
               Current.dmPelsHeight == 768, "%ls shows %lux%lu at (%ld,%ld), expected the primary's 1024x768 at the origin\n",
               SourceName.viewGdiDeviceName, Current.dmPelsWidth, Current.dmPelsHeight, Current.dmPosition.x,
               Current.dmPosition.y);
            ok(GetSystemMetrics(SM_XVIRTUALSCREEN) == 0 && GetSystemMetrics(SM_YVIRTUALSCREEN) == 0 &&
               GetSystemMetrics(SM_CXVIRTUALSCREEN) == 1024 && GetSystemMetrics(SM_CYVIRTUALSCREEN) == 768,
               "the cloned desktop is %dx%d at (%d,%d)\n", GetSystemMetrics(SM_CXVIRTUALSCREEN),
               GetSystemMetrics(SM_CYVIRTUALSCREEN), GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN));
            ok(DeviceState(SourceName.viewGdiDeviceName) & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP, "%ls is not on the desktop\n",
               SourceName.viewGdiDeviceName);
        }
        if (Layout == LAYOUT_EXTEND)
            TestMaximizeOnMonitor(Modes[ActiveModeCount].sourceMode.position.x + 100);
        if (Layout == LAYOUT_PRIMARY)
        {
            ZeroMemory(&Info, sizeof(Info));
            Info.cbSize = sizeof(Info);
            ok(GetMonitorInfoW(MonitorFromPoint(Origin, MONITOR_DEFAULTTONULL), (MONITORINFO *)&Info), "no monitor at the origin\n");
            ok(!wcscmp(Info.szDevice, SourceName.viewGdiDeviceName), "the monitor at the origin is %ls, expected %ls\n",
               Info.szDevice, SourceName.viewGdiDeviceName);
            ok(Info.dwFlags & MONITORINFOF_PRIMARY, "the monitor of %ls at the origin is not primary\n", Info.szDevice);
            ok(MonitorFromPoint(Origin, MONITOR_DEFAULTTONULL) == MonitorFromWindow(NULL, MONITOR_DEFAULTTOPRIMARY),
               "the primary monitor is not the one at the origin\n");
            ok(DeviceState(SourceName.viewGdiDeviceName) & DISPLAY_DEVICE_PRIMARY_DEVICE, "%ls is not the primary device\n",
               SourceName.viewGdiDeviceName);
            ok(GetSystemMetrics(SM_CXSCREEN) == 1024, "SM_CXSCREEN is %d with %ls primary\n", GetSystemMetrics(SM_CXSCREEN),
               SourceName.viewGdiDeviceName);
            TestMouseClientCoordinates();
            TestIconFollowsMainDisplay(IconList, IconKnown, &IconBefore);
        }

        Result = pSetDisplayConfig(ActiveCount, Active, ActiveModeCount, ActiveModes, SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG |
                                   (Layout == LAYOUT_SAVED ? SDC_SAVE_TO_DATABASE : 0));
        ok(Result == ERROR_SUCCESS, "restoring the topology returned %ld\n", Result);
        ok(GetSystemMetrics(SM_CMONITORS) == Monitors, "%d monitors after restoring, expected %d\n",
           GetSystemMetrics(SM_CMONITORS), Monitors);
        ok(CountActiveTarget(All[Chosen].targetInfo.adapterId, All[Chosen].targetInfo.id) == 0,
           "the target %u left out of the topology is still active\n", All[Chosen].targetInfo.id);
        ok(GetSystemMetrics(SM_CXSCREEN) == Width, "SM_CXSCREEN is %d after restoring, expected %d\n", GetSystemMetrics(SM_CXSCREEN), Width);
    }
    HeapFree(GetProcessHeap(), 0, Paths);
    HeapFree(GetProcessHeap(), 0, Modes);
    FreePaths(All, AllModes);
    FreePaths(Active, ActiveModes);
}

static void
TestDeviceMap(void)
{
    WCHAR Name[64];
    DWORD NameLength, Type, Max, Size, Number, Index;
    HKEY Key;
    LONG Error;

    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DEVICEMAP\\VIDEO", 0, KEY_QUERY_VALUE, &Key);
    ok(Error == ERROR_SUCCESS, "opening DEVICEMAP\\VIDEO failed with %ld\n", Error);
    if (Error != ERROR_SUCCESS)
        return;
    Size = sizeof(Max);
    Error = RegQueryValueExW(Key, L"MaxObjectNumber", NULL, &Type, (BYTE *)&Max, &Size);
    ok(Error == ERROR_SUCCESS && Type == REG_DWORD, "MaxObjectNumber: error %ld, type %lu\n", Error, Type);
    for (Index = 0; Error == ERROR_SUCCESS; Index++)
    {
        NameLength = ARRAYSIZE(Name);
        if (RegEnumValueW(Key, Index, Name, &NameLength, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        if (swscanf(Name, L"\\Device\\Video%lu", &Number) == 1)
            ok(Number <= Max, "%ls is above MaxObjectNumber %lu\n", Name, Max);
    }
    RegCloseKey(Key);
}

static BOOL
HasSavedAttachment(PCWSTR DeviceKey)
{
    static const WCHAR Machine[] = L"\\Registry\\Machine\\";
    DWORD Value, Size = sizeof(Value);
    HKEY Key;
    LONG Error;

    if (_wcsnicmp(DeviceKey, Machine, ARRAYSIZE(Machine) - 1) ||
        RegOpenKeyExW(HKEY_LOCAL_MACHINE, DeviceKey + ARRAYSIZE(Machine) - 1, 0, KEY_QUERY_VALUE, &Key) != ERROR_SUCCESS)
        return TRUE;
    Error = RegQueryValueExW(Key, L"Attach.ToDesktop", NULL, NULL, (BYTE *)&Value, &Size);
    RegCloseKey(Key);
    return Error == ERROR_SUCCESS;
}

static WCHAR g_Unarranged[MAX_MONITORS][MAX_PATH];
static ULONG g_UnarrangedCount;
static WCHAR g_LeftNames[MAX_MONITORS][32];
static DEVMODEW g_LeftModes[MAX_MONITORS];
static ULONG g_LeftCount;

static void
RememberUnarrangedDisplays(void)
{
    DISPLAY_DEVICEW Device;
    DWORD Index;

    for (Index = 0; g_UnarrangedCount < MAX_MONITORS; Index++)
    {
        ZeroMemory(&Device, sizeof(Device));
        Device.cb = sizeof(Device);
        if (!EnumDisplayDevicesW(NULL, Index, &Device, 0))
            break;
        if (!(Device.StateFlags & DISPLAY_DEVICE_MIRRORING_DRIVER) && !HasSavedAttachment(Device.DeviceKey))
            lstrcpynW(g_Unarranged[g_UnarrangedCount++], Device.DeviceKey, MAX_PATH);
    }
}

static void
ForgetTestArrangements(void)
{
    static const WCHAR Machine[] = L"\\Registry\\Machine\\";
    HKEY Key;
    LONG Error;
    ULONG Index;

    for (Index = 0; Index < g_UnarrangedCount; Index++)
    {
        if (!HasSavedAttachment(g_Unarranged[Index]) ||
            RegOpenKeyExW(HKEY_LOCAL_MACHINE, g_Unarranged[Index] + ARRAYSIZE(Machine) - 1, 0, KEY_SET_VALUE, &Key) != ERROR_SUCCESS)
            continue;
        Error = RegDeleteValueW(Key, L"Attach.ToDesktop");
        ok(Error == ERROR_SUCCESS, "forgetting the arrangement the tests saved for %ls failed with %ld\n", g_Unarranged[Index], Error);
        RegCloseKey(Key);
    }
}

/* The displays TestNewDisplayExtends took off the desktop return for the session */
static void
RejoinNewDisplays(void)
{
    ULONG Index;
    LONG Result;

    for (Index = 0; Index < g_LeftCount; Index++)
    {
        g_LeftModes[Index].dmFields = DM_POSITION | DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
        Result = ChangeDisplaySettingsExW(g_LeftNames[Index], &g_LeftModes[Index], NULL, 0, NULL);
        ok(Result == DISP_CHANGE_SUCCESSFUL, "putting %ls back on the desktop returned %ld\n", g_LeftNames[Index], Result);
    }
}

/* Whether the SMBIOS enclosure is one of a portable computer */
static BOOL
IsPortableChassis(void)
{
    static const BYTE Portable[] = { 0x08, 0x09, 0x0A, 0x0B, 0x0E, 0x1E, 0x1F, 0x20 };
    UINT Size = GetSystemFirmwareTable('RSMB', 0, NULL, 0);
    BYTE *Table, *Entry, *End;
    BOOL Result = FALSE;

    if (Size <= 8 || (Table = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size)) == NULL)
        return FALSE;
    if (GetSystemFirmwareTable('RSMB', 0, Table, Size) == Size)
    {
        End = Table + Size;
        for (Entry = Table + 8; End - Entry >= 6 && Entry[1] >= 4 && Entry[1] < End - Entry && Entry[0] != 127;)
        {
            if (Entry[0] == 3)
            {
                Result = Entry[1] > 5 && memchr(Portable, Entry[5] & 0x7F, sizeof(Portable)) != NULL;
                break;
            }
            for (Entry += Entry[1]; End - Entry >= 2 && (Entry[0] || Entry[1]); Entry++)
                ;
            if (End - Entry < 2)
                break;
            Entry += 2;
        }
    }
    HeapFree(GetProcessHeap(), 0, Table);
    return Result;
}

/* Every monitor joins the desktop at start unless a display was arranged before: next to the others, or on a portable computer
 * also duplicating the main display. The new ones leave again afterwards */
static void
TestNewDisplayExtends(void)
{
    WCHAR Names[MAX_MONITORS][32];
    RECT Rects[MAX_MONITORS], Overlap;
    BOOL New[MAX_MONITORS];
    DISPLAY_DEVICEW Device;
    DISPLAYCONFIG_PATH_INFO *Paths = NULL, *Active = NULL;
    DISPLAYCONFIG_MODE_INFO *Modes = NULL, *ActiveModes = NULL;
    UINT32 PathCount, ModeCount, ActiveCount, ActiveModeCount, Path, Other;
    DEVMODEW Mode;
    ULONG Count = 0, NewCount = 0, Index;
    BOOL Portable = IsPortableChassis();
    DWORD DeviceIndex;

    pGetDisplayConfigBufferSizes = (void *)GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDisplayConfigBufferSizes");
    pQueryDisplayConfig = (void *)GetProcAddress(GetModuleHandleW(L"user32.dll"), "QueryDisplayConfig");
    if (!pGetDisplayConfigBufferSizes || !pQueryDisplayConfig)
    {
        skip("no display configuration API\n");
        return;
    }
    for (DeviceIndex = 0; Count < MAX_MONITORS; DeviceIndex++)
    {
        ZeroMemory(&Device, sizeof(Device));
        Device.cb = sizeof(Device);
        if (!EnumDisplayDevicesW(NULL, DeviceIndex, &Device, 0))
            break;
        if (Device.StateFlags & DISPLAY_DEVICE_MIRRORING_DRIVER)
            continue;
        if (!(Device.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) && HasSavedAttachment(Device.DeviceKey))
        {
            skip("%ls was arranged before\n", Device.DeviceName);
            return;
        }
        if (!(Device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP))
            continue;
        ZeroMemory(&Mode, sizeof(Mode));
        Mode.dmSize = sizeof(Mode);
        ok(EnumDisplaySettingsW(Device.DeviceName, ENUM_CURRENT_SETTINGS, &Mode), "%ls has no current settings\n", Device.DeviceName);
        lstrcpynW(Names[Count], Device.DeviceName, ARRAYSIZE(Names[Count]));
        SetRect(&Rects[Count], Mode.dmPosition.x, Mode.dmPosition.y, Mode.dmPosition.x + Mode.dmPelsWidth,
                Mode.dmPosition.y + Mode.dmPelsHeight);
        New[Count] = !(Device.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE);
        NewCount += New[Count];
        Count++;
    }

    if (QueryPaths(QDC_ALL_PATHS, &Paths, &PathCount, &Modes, &ModeCount) &&
        QueryPaths(QDC_ONLY_ACTIVE_PATHS, &Active, &ActiveCount, &ActiveModes, &ActiveModeCount))
    {
        for (Path = 0; Path < PathCount; Path++)
        {
            const DISPLAYCONFIG_PATH_TARGET_INFO *Target = &Paths[Path].targetInfo;

            if (!Target->targetAvailable)
                continue;
            for (Other = 0; Other < ActiveCount; Other++)
            {
                if (Active[Other].targetInfo.id == Target->id &&
                    Active[Other].targetInfo.adapterId.LowPart == Target->adapterId.LowPart &&
                    Active[Other].targetInfo.adapterId.HighPart == Target->adapterId.HighPart)
                    break;
            }
            ok(Other < ActiveCount, "the monitor on target %u of adapter %08lx:%08lx is not on the desktop\n", Target->id,
               Target->adapterId.HighPart, Target->adapterId.LowPart);
        }
    }
    FreePaths(Paths, Modes);
    FreePaths(Active, ActiveModes);

    for (Index = 0; Index < Count; Index++)
    {
        for (Other = 0; Other < Index; Other++)
            ok(!IntersectRect(&Overlap, &Rects[Index], &Rects[Other]) ||
               (Portable && EqualRect(&Rects[Index], &Rects[Other]) && Rects[Index].left == 0 && Rects[Index].top == 0),
               "%ls at %s overlaps %ls at %s\n", Names[Index],
               wine_dbgstr_rect(&Rects[Index]), Names[Other], wine_dbgstr_rect(&Rects[Other]));
    }
    if (NewCount == 0)
        return;
    for (Index = 0; Index < Count; Index++)
    {
        if (!New[Index])
            continue;
        ZeroMemory(&Mode, sizeof(Mode));
        Mode.dmSize = sizeof(Mode);
        if (EnumDisplaySettingsW(Names[Index], ENUM_CURRENT_SETTINGS, &Mode))
        {
            lstrcpynW(g_LeftNames[g_LeftCount], Names[Index], ARRAYSIZE(g_LeftNames[g_LeftCount]));
            g_LeftModes[g_LeftCount++] = Mode;
        }
        ZeroMemory(&Mode, sizeof(Mode));
        Mode.dmSize = sizeof(Mode);
        Mode.dmFields = DM_POSITION | DM_PELSWIDTH | DM_PELSHEIGHT;
        ok(ChangeDisplaySettingsExW(Names[Index], &Mode, NULL, CDS_UPDATEREGISTRY | CDS_NORESET, NULL) == DISP_CHANGE_SUCCESSFUL,
           "detaching %ls failed\n", Names[Index]);
    }
    ok(ChangeDisplaySettingsExW(NULL, NULL, NULL, 0, NULL) == DISP_CHANGE_SUCCESSFUL, "applying the detach failed\n");
}

static void
TestSessionDetachStays(void)
{
    ok(!EngpDetachedDisplayRejoins(TRUE, EngpSessionDetachHolds(TRUE, FALSE), FALSE),
       "a display taken off for this session came back at a monitor event\n");
    ok(EngpDetachedDisplayRejoins(TRUE, EngpSessionDetachHolds(TRUE, TRUE), FALSE),
       "a display taken off for this session stayed off after its monitor was unplugged and plugged again\n");
    ok(EngpDetachedDisplayRejoins(TRUE, EngpSessionDetachHolds(FALSE, FALSE), FALSE), "a display kept on did not come back\n");
    ok(!EngpDetachedDisplayRejoins(FALSE, EngpSessionDetachHolds(FALSE, FALSE), FALSE), "a display saved off came back\n");
    ok(!EngpDetachedDisplayRejoins(TRUE, EngpSessionDetachHolds(FALSE, TRUE), TRUE), "an unplugged display came back without its monitor\n");
}

static void
TestRemovedDisplayLeaves(void)
{
    ok(EngpRemovalDetachesDisplay(TRUE, 2), "a display whose adapter is removed stayed on a two-display desktop\n");
    ok(!EngpRemovalDetachesDisplay(FALSE, 2), "a removed adapter outside the desktop took a display off it\n");
    ok(!EngpRemovalDetachesDisplay(TRUE, 1), "the only display was taken off the desktop\n");
    ok(EngpRemovalQueryAnswered(TRUE, FALSE), "a removal still waits after the desktop let the display go\n");
    ok(!EngpRemovalQueryAnswered(TRUE, TRUE), "a removal went on before the desktop saw it\n");
    ok(!EngpRemovalQueryAnswered(FALSE, FALSE), "a display nobody removes was answered for\n");
    ok(EngpDisplayLeavesDesktop(TRUE, FALSE, 1), "a removed display whose driver no longer answers stayed on the desktop\n");
    ok(EngpDisplayLeavesDesktop(FALSE, TRUE, 0), "a display without a monitor stayed on the desktop\n");
    ok(!EngpDisplayLeavesDesktop(FALSE, TRUE, 1), "a display with a monitor left the desktop\n");
    ok(!EngpDisplayLeavesDesktop(FALSE, FALSE, 1), "a display whose driver did not answer left the desktop\n");
}

static void
TestFirstDisplayAtStart(void)
{
    ok_int(EngpFirstDisplayJoinsDesktop(FALSE, 0, FALSE), TRUE);
    ok_int(EngpFirstDisplayJoinsDesktop(TRUE, 1, FALSE), TRUE);
    ok(!EngpFirstDisplayJoinsDesktop(TRUE, 0, FALSE), "a main display saved off the desktop joined it at start\n");
    ok(!EngpFirstDisplayJoinsDesktop(FALSE, 0, TRUE), "a main display without a monitor joined the desktop at start\n");
    ok(!EngpFirstDisplayJoinsDesktop(TRUE, 1, TRUE), "a saved main display without a monitor joined the desktop at start\n");
}

static void
TestBootLayoutToOrigin(void)
{
    RECTL Saved[2] = { { 1920, 0, 3840, 1080 }, { 3840, 0, 5120, 1024 } };
    RECTL Corner[1] = { { -1920, 0, 0, 1080 } };

    MultiLayoutToOrigin(Saved, 2);
    ok(Saved[0].left == 0 && Saved[0].top == 0 && Saved[1].left == 1920 && Saved[1].right == 3200,
       "the displays left of a missing main display went to %ld and %ld\n", Saved[0].left, Saved[1].left);
    ok_int(MultiLayoutValid(Saved, 2), TRUE);
    MultiLayoutToOrigin(Corner, 1);
    ok(Corner[0].left == 0 && Corner[0].right == 1920, "a single display stayed at %ld\n", Corner[0].left);
}

static void
TestSavedDisplayWithoutMonitor(void)
{
    ok_int(EngpSavedDisplayJoinsDesktop(1, FALSE), TRUE);
    ok_int(EngpSavedDisplayJoinsDesktop(1, TRUE), FALSE);
    ok_int(EngpSavedDisplayJoinsDesktop(0, FALSE), FALSE);
    ok_int(EngpSavedDisplayJoinsDesktop(0, TRUE), FALSE);
    ok_int(EngpUnarrangedDisplay(FALSE, 0, FALSE), TRUE);
    ok(EngpUnarrangedDisplay(TRUE, 1, FALSE), "a display kept on the desktop without a saved mode was not taken as new\n");
    ok(!EngpUnarrangedDisplay(TRUE, 1, TRUE), "a display with a saved mode was taken as new\n");
    ok(!EngpUnarrangedDisplay(TRUE, 0, FALSE), "a display saved off the desktop was taken as new\n");
}

static void
TestNewDisplayDuplicates(void)
{
    RECTL One[1] = { { 0, 0, 1920, 1080 } };
    RECTL Two[2] = { { 0, 0, 1920, 1080 }, { 1920, 0, 3200, 1024 } };
    POINTL Position;

    ok(MultiLayoutPlaceNew(One, 1, 1920, 1080, TRUE, &Position), "a display showing the primary's size did not duplicate it\n");
    ok(Position.x == 0 && Position.y == 0, "a duplicate went to (%ld,%ld)\n", Position.x, Position.y);
    ok(!MultiLayoutPlaceNew(One, 1, 1280, 1024, TRUE, &Position), "a display of another size duplicated the primary\n");
    ok(Position.x == 1920 && Position.y == 0, "an extended display went to (%ld,%ld)\n", Position.x, Position.y);
    ok(!MultiLayoutPlaceNew(Two, 2, 1280, 1024, TRUE, &Position), "a display the size of a secondary duplicated it\n");
    ok(Position.x == 3200 && Position.y == 0, "an extended display went to (%ld,%ld)\n", Position.x, Position.y);
    ok(MultiLayoutPlaceNew(Two, 2, 1920, 1080, TRUE, &Position), "a display showing the primary's size beside a secondary did not duplicate it\n");
    ok(Position.x == 0 && Position.y == 0, "a duplicate went to (%ld,%ld)\n", Position.x, Position.y);
    ok(!MultiLayoutPlaceNew(NULL, 0, 1920, 1080, TRUE, &Position), "a display duplicated an empty desktop\n");
    ok(Position.x == 0 && Position.y == 0, "the first display went to (%ld,%ld)\n", Position.x, Position.y);
}

static void
TestNewDisplayBeside(void)
{
    RECTL Displays[3] = { { 0, 0, 1920, 1080 }, { 0, 0, 1920, 1080 }, { 1920, 0, 3200, 1024 } };
    POINTL Position;

    ok(!MultiLayoutPlaceNew(Displays, 1, 1920, 1080, FALSE, &Position), "a display of the primary's size duplicated it on a desktop computer\n");
    ok(Position.x == 1920 && Position.y == 0, "an extended display went to (%ld,%ld)\n", Position.x, Position.y);
    ok(!MultiLayoutPlaceNew(Displays, 3, 1920, 1080, FALSE, &Position), "a third display duplicated the primary on a desktop computer\n");
    ok(Position.x == 3200 && Position.y == 0, "an extended display went to (%ld,%ld)\n", Position.x, Position.y);
    ok(!MultiLayoutPlaceNew(NULL, 0, 1920, 1080, FALSE, &Position), "a display duplicated an empty desktop\n");
    ok(Position.x == 0 && Position.y == 0, "the first display went to (%ld,%ld)\n", Position.x, Position.y);
}

static void
TestDisplaysAtPoint(void)
{
    RECTL Displays[3] = { { 0, 0, 1920, 1080 }, { 0, 0, 1920, 1080 }, { 1920, 0, 3200, 1024 } };

    ok(MultiLayoutDisplaysAt(Displays, 3, 0, 0) == 3, "both duplicates do not show the origin\n");
    ok(MultiLayoutDisplaysAt(Displays, 3, 1919, 1079) == 3, "both duplicates do not show their last pixel\n");
    ok(MultiLayoutDisplaysAt(Displays, 3, 1920, 0) == 4, "the third display does not show its first pixel alone\n");
    ok(MultiLayoutDisplaysAt(Displays, 3, 1920, 1024) == 0, "a display shows a point below the third one\n");
    ok(MultiLayoutDisplaysAt(Displays, 3, -1, -1) == 0, "a display shows a hidden pointer\n");
    ok(MultiLayoutDisplaysAt(Displays, 0, 0, 0) == 0, "no display shows the origin\n");
}

static void
TestScaledPicture(void)
{
    static const struct
    {
        SIZEL Desktop, Screen;
        RECTL Picture;
    } Cases[] =
    {
        { { 1920, 1080 }, { 1280, 800 }, { 0, 40, 1280, 760 } },
        { { 1280, 1024 }, { 1920, 1080 }, { 285, 0, 1635, 1080 } },
        { { 1920, 1080 }, { 1280, 720 }, { 0, 0, 1280, 720 } },
        { { 1080, 1920 }, { 1920, 1080 }, { 656, 0, 1263, 1080 } },
        { { 30000, 1 }, { 640, 480 }, { 0, 239, 640, 240 } },
        { { 1, 30000 }, { 640, 480 }, { 319, 0, 320, 480 } },
    };
    static const ULONG Desktop[4][4] =
    {
        { 0xFF000000, 0xFF0000FE, 0xFF102030, 0xFF102030 },
        { 0xFF00FE00, 0xFFFE0000, 0xFF102030, 0xFF102030 },
        { 0xFFFFFFFF, 0xFFFFFFFF, 0xFF000000, 0xFFFFFFFF },
        { 0xFFFFFFFF, 0xFFFFFFFF, 0xFF000000, 0xFFFFFFFF },
    };
    const SIZEL Four = { 4, 4 }, Two = { 2, 2 };
    ULONG Small[3][3], Large[4 * 2][4 * 2], Index, x, y;
    RECTL Picture, Part, Scaled;
    POINTL Point;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        MultiScalePicture(&Cases[Index].Desktop, &Cases[Index].Screen, &Picture);
        ok(!memcmp(&Picture, &Cases[Index].Picture, sizeof(Picture)), "case %lu: the picture is at (%ld,%ld)-(%ld,%ld)\n", Index,
           Picture.left, Picture.top, Picture.right, Picture.bottom);
        SetRect((RECT *)&Part, 0, 0, Cases[Index].Desktop.cx, Cases[Index].Desktop.cy);
        MultiScaleRect(&Cases[Index].Desktop, &Picture, &Part, &Scaled);
        ok(!memcmp(&Picture, &Scaled, sizeof(Picture)), "case %lu: the whole desktop does not fill the picture\n", Index);
        Point.x = Cases[Index].Desktop.cx - 1;
        Point.y = Cases[Index].Desktop.cy - 1;
        MultiScalePoint(&Cases[Index].Desktop, &Picture, &Point);
        ok(Point.x >= Picture.left && Point.x < Picture.right && Point.y >= Picture.top && Point.y < Picture.bottom,
           "case %lu: the desktop's last pixel is at (%ld,%ld)\n", Index, Point.x, Point.y);
    }

    MultiScalePicture(&Cases[0].Desktop, &Cases[0].Screen, &Picture);
    SetRect((RECT *)&Part, 1, 1, 2, 2);
    MultiScaleRect(&Cases[0].Desktop, &Picture, &Part, &Scaled);
    ok(Scaled.left == 0 && Scaled.top == 40 && Scaled.right == 2 && Scaled.bottom == 42,
       "a pixel between two is shown at (%ld,%ld)-(%ld,%ld)\n", Scaled.left, Scaled.top, Scaled.right, Scaled.bottom);

    memset(Small, 0x55, sizeof(Small));
    SetRect((RECT *)&Picture, 0, 0, 2, 2);
    MultiScaleBits((const UCHAR *)Desktop, sizeof(Desktop[0]), &Four, (UCHAR *)Small, sizeof(Small[0]), &Picture, &Picture);
    ok(Small[0][0] == 0xFF404040, "four colors mix to %#lx\n", Small[0][0]);
    ok(Small[0][1] == 0xFF102030, "one color became %#lx\n", Small[0][1]);
    ok(Small[1][0] == 0xFFFFFFFF, "white became %#lx\n", Small[1][0]);
    ok(Small[1][1] == 0xFF808080, "black and white mix to %#lx\n", Small[1][1]);
    ok(Small[0][2] == 0x55555555 && Small[2][0] == 0x55555555, "pixels beside the picture changed\n");

    memset(Large, 0x55, sizeof(Large));
    SetRect((RECT *)&Picture, 2, 2, 6, 6);
    SetRect((RECT *)&Part, 4, 2, 6, 4);
    MultiScaleBits((const UCHAR *)Desktop, sizeof(Desktop[0]), &Two, (UCHAR *)Large, sizeof(Large[0]), &Picture, &Part);
    for (y = 0; y < ARRAYSIZE(Large); y++)
    {
        for (x = 0; x < ARRAYSIZE(Large[0]); x++)
        {
            const ULONG Expected = x >= 4 && x < 6 && y >= 2 && y < 4 ? Desktop[0][1] : 0x55555555;

            ok(Large[y][x] == Expected, "pixel (%lu,%lu) is %#lx\n", x, y, Large[y][x]);
        }
    }
}

static void
TestCloneModeChoice(void)
{
    static const MULTI_LAYOUT_MODE Listed[] =
    {
        { 1280, 1024, 32, 60, FALSE },
        { 1920, 1080, 32, 24, FALSE },
        { 1920, 1080, 32, 60, TRUE },
        { 1920, 1080, 16, 60, FALSE },
        { 1920, 1080, 32, 60, FALSE },
        { 1920, 1080, 32, 50, FALSE },
    };
    static const MULTI_LAYOUT_MODE Interlaced[] = { { 1920, 1080, 32, 60, TRUE }, { 1920, 1080, 32, 30, FALSE } };
    MULTI_LAYOUT_MODE Main = { 1920, 1080, 32, 60, FALSE };
    ULONG i, Best, Score;

    for (i = 0, Best = MAXDWORD, Score = 0; i < ARRAYSIZE(Listed); i++)
    {
        if (MultiLayoutBetterCloneMode(&Listed[i], &Main, &Score))
            Best = i;
    }
    ok(Best == 4, "the duplicate took listed mode %lu, not 1920x1080 at 60 Hz progressive\n", Best);
    for (i = 0, Best = MAXDWORD, Score = 0; i < ARRAYSIZE(Interlaced); i++)
    {
        if (MultiLayoutBetterCloneMode(&Interlaced[i], &Main, &Score))
            Best = i;
    }
    ok(Best == 1, "the duplicate took listed mode %lu, not the progressive one\n", Best);
    Score = 0;
    ok(!MultiLayoutBetterCloneMode(&Listed[0], &Main, &Score), "a mode of another size was taken to duplicate\n");
    ok(!MultiLayoutBetterCloneMode(&Listed[3], &Main, &Score), "a mode of another depth was taken to duplicate\n");
    ok(Score == 0, "a refused mode scored %lu\n", Score);
}

static void
TestSourceChoice(void)
{
    /* Output 10 shows source 0, output 11 shows source 1, the idle output 12 can take any of the four */
    static const DISPLAY_SOURCE_PATH Paths[] =
    {
        { { 1, 0 }, 0, 10, TRUE, TRUE },
        { { 1, 0 }, 1, 11, TRUE, TRUE },
        { { 1, 0 }, 0, 12, FALSE, TRUE },
        { { 1, 0 }, 1, 12, FALSE, TRUE },
        { { 1, 0 }, 2, 12, FALSE, TRUE },
        { { 1, 0 }, 3, 12, FALSE, TRUE },
        { { 2, 0 }, 0, 20, TRUE, TRUE },
    };
    static const struct
    {
        PCSTR Name;
        ULONG Count;
        DISPLAY_SOURCE_PATH Wanted[3];
        LONG Result;
        ULONG Found[3];
    } Tests[] =
    {
        { "as it is", 2, { { { 1, 0 }, 0, 10 }, { { 1, 0 }, 1, 11 } }, ERROR_SUCCESS, { 0, 1 } },
        { "exchanged", 2, { { { 1, 0 }, 1, 10 }, { { 1, 0 }, 0, 11 } }, ERROR_SUCCESS, { 0, 1 } },
        { "one source on two outputs", 2, { { { 1, 0 }, 0, 10 }, { { 1, 0 }, 0, 11 } }, ERROR_SUCCESS, { 0, 1 } },
        { "one source on an idle output too", 2, { { { 1, 0 }, 0, 10 }, { { 1, 0 }, 0, 12 } }, ERROR_SUCCESS, { 0, 4 } },
        { "one source on three outputs", 3, { { { 1, 0 }, 0, 10 }, { { 1, 0 }, 0, 11 }, { { 1, 0 }, 0, 12 } }, ERROR_SUCCESS, { 0, 1, 4 } },
        { "moved to an idle output", 1, { { { 1, 0 }, 0, 12 } }, ERROR_SUCCESS, { 4 } },
        { "idle source", 1, { { { 1, 0 }, 3, 12 } }, ERROR_SUCCESS, { 5 } },
        { "same output twice", 2, { { { 1, 0 }, 0, 10 }, { { 1, 0 }, 1, 10 } }, ERROR_INVALID_PARAMETER },
        { "unknown source", 1, { { { 1, 0 }, 4, 10 } }, ERROR_INVALID_PARAMETER },
        { "unknown output", 1, { { { 1, 0 }, 0, 13 } }, ERROR_INVALID_PARAMETER },
        { "output of another adapter", 1, { { { 2, 0 }, 0, 10 } }, ERROR_INVALID_PARAMETER },
    };
    ULONG Test, Path, Chosen[3];
    LONG Result;

    for (Test = 0; Test < ARRAYSIZE(Tests); Test++)
    {
        Result = ERROR_SUCCESS;
        for (Path = 0; Path < Tests[Test].Count && Result == ERROR_SUCCESS; Path++)
        {
            Result = DisplaySourceChoose(Paths, ARRAYSIZE(Paths), &Tests[Test].Wanted[Path], Chosen, Path, &Chosen[Path]);
            if (Tests[Test].Result == ERROR_SUCCESS)
                ok(Chosen[Path] == Tests[Test].Found[Path], "%s: path %lu took entry %lu instead of %lu\n", Tests[Test].Name,
                   Path, Chosen[Path], Tests[Test].Found[Path]);
        }
        ok(Result == Tests[Test].Result, "%s: returned %ld instead of %ld\n", Tests[Test].Name, Result, Tests[Test].Result);
    }
    Result = DisplaySourceChoose(Paths, 4, &Tests[5].Wanted[0], Chosen, 0, &Chosen[0]);
    ok(Result == ERROR_BAD_CONFIGURATION, "no free source: returned %ld\n", Result);
}

static void
TestBootLayoutRepair(void)
{
    RECTL Valid[2] = { { 0, 0, 3840, 2160 }, { 3840, 0, 5760, 1080 } };
    RECTL Stacked[2] = { { 0, 0, 1920, 1080 }, { 0, 1080, 1920, 2160 } };
    RECTL Gap[2] = { { 0, 0, 1920, 1080 }, { 3840, 0, 5760, 1080 } };
    RECTL Overlap[2] = { { 0, 0, 1920, 1080 }, { 1000, 0, 2920, 1080 } };
    RECTL NoOrigin[3] = { { -640, 0, 0, 480 }, { 3840, 0, 5760, 1080 }, { -2560, 0, -640, 1080 } };
    RECTL LateJoin[2] = { { -640, 0, 1280, 1080 }, { 0, 0, 1920, 1080 } };
    RECTL Duplicate[3] = { { 0, 0, 1920, 1200 }, { 0, 0, 1920, 1200 }, { 0, 0, 1920, 1200 } };
    RECTL ClonedGap[3] = { { 0, 0, 1920, 1080 }, { 3840, 0, 5760, 1080 }, { 0, 0, 1920, 1080 } };
    RECTL Corner[2] = { { 0, 0, 1024, 768 }, { 1024, 768, 2048, 1536 } };
    RECTL Offset[3] = { { 0, 0, 1280, 800 }, { -1024, 40, 0, 808 }, { 2304, 0, 4224, 1200 } };
    RECTL Diagonal[3] = { { 0, 0, 640, 480 }, { -1920, 0, 0, 1080 }, { 3000, 3000, 4920, 4080 } };
    RECTL Chain[3] = { { 0, 0, 800, 600 }, { 1290, 1351, 2314, 2119 }, { 1024, 327, 2304, 1351 } };
    RECTL Meeting[6] = { { 0, 0, 1920, 1080 }, { 0, -280, 1024, 488 }, { 0, 0, 1024, 768 }, { -1000, -1360, 920, -280 },
                         { 0, 0, 1920, 1080 }, { 0, -280, 1024, 488 } };
    RECTL Met[6];
    RECTL MovedClone[4] = { { 0, 0, 1920, 1080 }, { 3840, 0, 4864, 768 }, { 3840, 0, 4864, 768 }, { 4864, 0, 5888, 768 } };
    RECTL OnePixel[4] = { { 0, 0, 1920, 1080 }, { 1921, 0, 2945, 768 }, { 1921, 0, 2945, 768 }, { 2945, 0, 3969, 768 } };
    ULONG Count, i, j;

    ok_int(MultiLayoutValid(Valid, 2), TRUE);
    ok_int(MultiLayoutValid(Stacked, 2), TRUE);
    ok_int(MultiLayoutValid(Gap, 2), FALSE);
    ok_int(MultiLayoutValid(Overlap, 2), FALSE);
    ok_int(MultiLayoutValid(NoOrigin, 3), FALSE);
    ok_int(MultiLayoutValid(Duplicate, 3), TRUE);
    ok_int(MultiLayoutValid(ClonedGap, 3), FALSE);

    MultiLayoutClose(Gap, 2);
    ok(Gap[0].left == 0 && Gap[0].top == 0 && Gap[0].right == 1920 && Gap[0].bottom == 1080, "primary moved\n");
    ok(Gap[1].left == 1920 && Gap[1].top == 0 && Gap[1].right == 3840 && Gap[1].bottom == 1080, "second at %ld,%ld\n", Gap[1].left, Gap[1].top);
    ok_int(MultiLayoutValid(Gap, 2), TRUE);

    MultiLayoutClose(NoOrigin, 3);
    ok(NoOrigin[0].left == 0 && NoOrigin[0].right == 640, "nearest display is the primary: %ld-%ld\n", NoOrigin[0].left, NoOrigin[0].right);
    ok(NoOrigin[2].left == -1920 && NoOrigin[2].right == 0, "left display at %ld-%ld\n", NoOrigin[2].left, NoOrigin[2].right);
    ok(NoOrigin[1].left == 640 && NoOrigin[1].right == 2560, "right display at %ld-%ld\n", NoOrigin[1].left, NoOrigin[1].right);
    ok_int(MultiLayoutValid(NoOrigin, 3), TRUE);

    MultiLayoutClose(ClonedGap, 3);
    ok(ClonedGap[0].left == 0 && ClonedGap[2].left == 0 && ClonedGap[2].right == 1920, "duplicate moved to %ld\n", ClonedGap[2].left);
    ok(ClonedGap[1].left == 1920 && ClonedGap[1].right == 3840, "extended display at %ld\n", ClonedGap[1].left);
    ok_int(MultiLayoutValid(ClonedGap, 3), TRUE);

    ok_int(MultiLayoutValid(LateJoin, 2), FALSE);
    MultiLayoutClose(LateJoin, 2);
    ok(LateJoin[1].left == 0 && LateJoin[1].right == 1920, "display at the origin stays the primary: %ld\n", LateJoin[1].left);
    ok(LateJoin[0].left == -1920 && LateJoin[0].right == 0, "joining display at %ld\n", LateJoin[0].left);
    ok_int(MultiLayoutValid(LateJoin, 2), TRUE);

    MultiLayoutClose(Overlap, 2);
    ok(Overlap[1].left == 1920, "overlapping display at %ld\n", Overlap[1].left);
    ok_int(MultiLayoutValid(Overlap, 2), TRUE);

    ok_int(MultiLayoutValid(Corner, 2), TRUE);

    MultiLayoutClose(Offset, 3);
    ok(Offset[1].left == -1024 && Offset[1].top == 40, "a display beside the gap went to %ld,%ld\n", Offset[1].left, Offset[1].top);
    ok(Offset[2].left == 1280 && Offset[2].top == 0, "the display behind the gap went to %ld,%ld\n", Offset[2].left, Offset[2].top);

    MultiLayoutClose(Diagonal, 3);
    ok(Diagonal[2].left == 0 && Diagonal[2].top == 480, "the display past the corner went to %ld,%ld\n", Diagonal[2].left, Diagonal[2].top);

    MultiLayoutClose(Chain, 3);
    ok(Chain[2].left == 800 && Chain[2].top == 327, "the display beside a smaller main one went to %ld,%ld\n", Chain[2].left, Chain[2].top);
    ok(Chain[1].left == 1066 && Chain[1].top == 1351, "the display attached to it went to %ld,%ld\n", Chain[1].left, Chain[1].top);

    for (Count = 4; Count <= 6; Count += 2)
    {
        CopyMemory(Met, Meeting, sizeof(Met));
        MultiLayoutClose(Met, Count);
        ok_int(MultiLayoutValid(Met, Count), TRUE);
        for (i = 0; i < Count; i++)
        {
            for (j = i + 1; j < Count; j++)
            {
                ok(MultiLayoutSame(&Met[i], &Met[j]) == MultiLayoutSame(&Meeting[i], &Meeting[j]),
                   "%lu displays: %lu at %ld,%ld and %lu at %ld,%ld do not stay apart or together\n", Count, i, Met[i].left, Met[i].top, j,
                   Met[j].left, Met[j].top);
            }
        }
    }

    MultiLayoutClose(MovedClone, 4);
    ok_int(MultiLayoutValid(MovedClone, 4), TRUE);
    ok(MovedClone[1].left == 1920 && MovedClone[2].left == 1920, "duplicated displays went to %ld and %ld\n", MovedClone[1].left, MovedClone[2].left);
    ok(MovedClone[3].left == 2944, "the display beside them went to %ld\n", MovedClone[3].left);

    MultiLayoutClose(OnePixel, 4);
    ok_int(MultiLayoutValid(OnePixel, 4), TRUE);
    ok(OnePixel[1].left == 1920 && OnePixel[2].left == 1920 && OnePixel[3].left == 2944, "a gap of one pixel closed to %ld, %ld and %ld\n",
       OnePixel[1].left, OnePixel[2].left, OnePixel[3].left);
}

/* A dragged window crosses an edge another monitor continues and snaps only at the outer edges */
static void
CheckSnapArea(const RECT *Monitors, const RECT *Work, LONG x, LONG y, LONG Slack, const RECT *Expected, int Line)
{
    RECT Area = { 1, 2, 3, 4 };
    POINT pt;
    BOOL Ret;

    pt.x = x;
    pt.y = y;
    Ret = MultiWorkSnapArea(Monitors, Work, 2, pt, Slack, &Area);
    ok_(__FILE__, Line)(Ret == (Expected != NULL), "(%ld,%ld) slack %ld: snaps %d\n", x, y, Slack, Ret);
    if (Ret && Expected)
        ok_(__FILE__, Line)(EqualRect(&Area, Expected), "(%ld,%ld): snaps in %s, expected %s\n", x, y,
                            wine_dbgstr_rect(&Area), wine_dbgstr_rect(Expected));
}

static void
TestSnapEdges(void)
{
    RECT Monitors[2] = { { 0, 0, 1920, 1080 }, { 1920, 0, 3840, 1080 } };
    RECT Work[2] = { { 0, 0, 1920, 1040 }, { 1920, 0, 3840, 1040 } };
    RECT Left[2] = { { 0, 0, 1920, 1080 }, { -1920, 0, 0, 1080 } };
    RECT LeftWork[2] = { { 0, 0, 1920, 1040 }, { -1920, 0, 0, 1080 } };
    RECT Short[2] = { { 0, 0, 1920, 1080 }, { 1920, 0, 2944, 600 } };
    RECT Bounds;

    CheckSnapArea(Monitors, Work, 1919, 500, 0, NULL, __LINE__);
    CheckSnapArea(Monitors, Work, 1920, 500, 0, NULL, __LINE__);
    CheckSnapArea(Monitors, Work, 3839, 500, 0, &Work[1], __LINE__);
    CheckSnapArea(Monitors, Work, 0, 500, 0, &Work[0], __LINE__);
    CheckSnapArea(Monitors, Work, 1000, 500, 0, &Work[0], __LINE__);
    CheckSnapArea(Monitors, Work, 2500, 0, 0, &Work[1], __LINE__);
    CheckSnapArea(Monitors, Work, 1910, 500, SNAP_RELEASE_SLACK_TEST, NULL, __LINE__);
    CheckSnapArea(Monitors, Work, 3830, 500, SNAP_RELEASE_SLACK_TEST, &Work[1], __LINE__);
    CheckSnapArea(Monitors, Work, 5000, 500, 0, NULL, __LINE__);

    CheckSnapArea(Left, LeftWork, -1920, 300, 0, &LeftWork[1], __LINE__);
    CheckSnapArea(Left, LeftWork, -1, 300, 0, NULL, __LINE__);
    CheckSnapArea(Left, LeftWork, 0, 300, 0, NULL, __LINE__);
    CheckSnapArea(Left, LeftWork, 1919, 300, 0, &LeftWork[0], __LINE__);

    CheckSnapArea(Short, Short, 1919, 800, 0, &Short[0], __LINE__);
    CheckSnapArea(Short, Short, 1919, 300, 0, NULL, __LINE__);

    MultiWorkBounds(LeftWork, 2, &Bounds);
    ok(Bounds.left == -1920 && Bounds.top == 0 && Bounds.right == 1920 && Bounds.bottom == 1080,
       "a dragged window may go over %s\n", wine_dbgstr_rect(&Bounds));
}

static void
TestPickDuplicatedMonitor(void)
{
    RECT Monitors[3] = { { 0, 0, 1920, 1080 }, { 0, 0, 1920, 1080 }, { 1920, 0, 3200, 1024 } };
    const WCHAR *Names[3] = { L"\\\\.\\DISPLAY1", L"\\\\.\\DISPLAY2", L"\\\\.\\DISPLAY3" };
    RECT Whole = { 0, 0, 1920, 1080 }, Right = { 1920, 0, 3200, 1024 }, Across = { 1800, 0, 3000, 1024 }, Away = { 5000, 0, 6000, 100 };

    ok_int(MultiWorkPickMonitor(Monitors, Names, 3, &Whole, L"\\\\.\\DISPLAY2"), 1);
    ok_int(MultiWorkPickMonitor(Monitors, Names, 3, &Whole, L"\\\\.\\display1"), 0);
    ok_int(MultiWorkPickMonitor(Monitors, Names, 3, &Whole, L""), 0);
    ok_int(MultiWorkPickMonitor(Monitors, Names, 3, &Whole, NULL), 0);
    ok_int(MultiWorkPickMonitor(Monitors, Names, 3, &Right, L"\\\\.\\DISPLAY9"), 2);
    ok_int(MultiWorkPickMonitor(Monitors, Names, 3, &Across, NULL), 2);
    ok(MultiWorkPickMonitor(Monitors, Names, 3, &Away, NULL) == MULTI_WORK_NO_MONITOR, "a window off every monitor picked one\n");
}

static void
TestMaximizeOffOrigin(void)
{
    RECT Work = { 1920, 0, 3840, 1040 }, Left = { -1280, 0, 0, 984 };
    SIZE Borders = { 8, 8 };
    POINT DefaultSize = { 1920 + 16, 1080 + 16 }, DefaultPosition = { 1920 - 8, -8 }, Size, Position;
    POINT AppSize = { 800, 600 }, AppPosition = { 100, 100 };

    Size = DefaultSize;
    Position = DefaultPosition;
    MultiWorkAdaptMaximized(&Work, &Borders, &DefaultSize, &DefaultPosition, &Size, &Position);
    ok(Position.x == 1912 && Position.y == -8 && Size.x == 1936 && Size.y == 1056,
       "a window maximized on the primary at (1920,0) went to (%ld,%ld) size %ldx%ld\n", Position.x, Position.y, Size.x, Size.y);
    Size = DefaultSize;
    Position = DefaultPosition;
    MultiWorkAdaptMaximized(&Left, &Borders, &DefaultSize, &DefaultPosition, &Size, &Position);
    ok(Position.x == -1288 && Position.y == -8 && Size.x == 1296 && Size.y == 1000,
       "a window maximized on the monitor at (-1280,0) went to (%ld,%ld) size %ldx%ld\n", Position.x, Position.y, Size.x, Size.y);
    Size = AppSize;
    Position = AppPosition;
    MultiWorkAdaptMaximized(&Work, &Borders, &DefaultSize, &DefaultPosition, &Size, &Position);
    ok(Position.x == 100 && Position.y == 100 && Size.x == 800 && Size.y == 600,
       "the size and place an application chose changed to (%ld,%ld) %ldx%ld\n", Position.x, Position.y, Size.x, Size.y);
}

static void
TestMonitorLeaves(void)
{
    RECTL PrimaryGone[2] = { { 0, 0, 1920, 1080 }, { -1920, 0, 0, 1080 } };
    BOOL FirstLeaves[3] = { TRUE, FALSE, FALSE };
    RECTL MiddleGone[3] = { { 0, 0, 1920, 1080 }, { -1280, 0, 0, 1024 }, { 1920, 0, 3840, 1080 } };
    BOOL SecondLeaves[3] = { FALSE, TRUE, FALSE };
    RECTL SideGone[3] = { { 0, 0, 1920, 1080 }, { -1280, 0, 0, 1024 }, { 1920, 0, 3840, 1080 } };
    BOOL AllLeave[2] = { TRUE, TRUE };
    RECTL Both[2] = { { 0, 0, 1920, 1080 }, { 1920, 0, 3840, 1080 } };

    ok_int(MultiLayoutWithout(PrimaryGone, 2, FirstLeaves), 1);
    ok(PrimaryGone[1].left == 0 && PrimaryGone[1].top == 0 && PrimaryGone[1].right == 1920 && PrimaryGone[1].bottom == 1080,
       "the last display stays at (%ld,%ld), not at the origin\n", PrimaryGone[1].left, PrimaryGone[1].top);

    ok_int(MultiLayoutWithout(MiddleGone, 3, FirstLeaves), 2);
    ok(MiddleGone[1].left == 0 && MiddleGone[1].right == 1280, "display nearest the origin becomes primary: %ld\n", MiddleGone[1].left);
    ok(MiddleGone[2].left == 1280 && MiddleGone[2].right == 3200, "the other display closes the gap: %ld\n", MiddleGone[2].left);
    ok(MiddleGone[0].left == 0 && MiddleGone[0].right == 1920, "a leaving display is left as it was: %ld\n", MiddleGone[0].left);
    ok_int(MultiLayoutValid(&MiddleGone[1], 2), TRUE);

    ok_int(MultiLayoutWithout(SideGone, 3, SecondLeaves), 2);
    ok(SideGone[0].left == 0 && SideGone[2].left == 1920, "a valid layout is kept: %ld %ld\n", SideGone[0].left, SideGone[2].left);

    ok_int(MultiLayoutWithout(Both, 2, AllLeave), 0);
    ok(Both[0].left == 0 && Both[1].left == 1920, "nothing moves when every monitor went away\n");
}

static void
TestScreenDcSize(HDC Dc)
{
    LONG Width = GetDeviceCaps(Dc, HORZRES), Height = GetDeviceCaps(Dc, VERTRES);
    POINT Corner;

    ok(Width == GetSystemMetrics(SM_CXSCREEN) && Height == GetSystemMetrics(SM_CYSCREEN),
       "the screen DC is %ldx%ld, the main display %dx%d\n", Width, Height, GetSystemMetrics(SM_CXSCREEN),
       GetSystemMetrics(SM_CYSCREEN));
    ok(GetDeviceCaps(Dc, DESKTOPHORZRES) == Width && GetDeviceCaps(Dc, DESKTOPVERTRES) == Height,
       "the screen DC's desktop size is %dx%d, expected %ldx%ld\n", GetDeviceCaps(Dc, DESKTOPHORZRES),
       GetDeviceCaps(Dc, DESKTOPVERTRES), Width, Height);
    Corner.x = GetDeviceCaps(Dc, HORZSIZE) * 10;
    Corner.y = -GetDeviceCaps(Dc, VERTSIZE) * 10;
    SetMapMode(Dc, MM_LOMETRIC);
    LPtoDP(Dc, &Corner, 1);
    SetMapMode(Dc, MM_TEXT);
    ok(abs(Corner.x - Width) <= Width / 100 && abs(Corner.y - Height) <= Height / 100,
       "the screen's size in millimetres maps to %ldx%ld pixels, expected %ldx%ld\n", Corner.x, Corner.y, Width, Height);
}

/* The displays of a Windows 11 virtual machine come back only through SetDisplayConfig */
static void
BringDisplaysBack(ULONG Attached)
{
    LONG (WINAPI *pSetDisplayConfig)(UINT32, DISPLAYCONFIG_PATH_INFO *, UINT32, DISPLAYCONFIG_MODE_INFO *, UINT32);
    LONG Result;

    if (is_reactos() || CountAttachedDevices() >= Attached)
        return;
    pSetDisplayConfig = (void *)GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetDisplayConfig");
    if (pSetDisplayConfig == NULL)
        return;
    Result = pSetDisplayConfig(0, NULL, 0, NULL, SDC_APPLY | SDC_TOPOLOGY_EXTEND);
    trace("extending the desktop again returned %ld, %lu of %lu displays are on it\n", Result, CountAttachedDevices(), Attached);
}

/* The next case starts from the layout that this one found */
static void
EndCase(DISPLAY_LAYOUT *Layout, const char *Case)
{
    BringDisplaysBack(Layout->Count);
    CheckLayout(Layout, Case);
    if (StageMovedDisplays(Layout, NULL) != 0)
    {
        ChangeDisplaySettingsExW(NULL, NULL, NULL, 0, NULL);
        trace("%s: the displays are put back\n", Case);
    }
}

START_TEST(MultiMonitor)
{
    MONITOR_LIST List;
    DISPLAY_LAYOUT Layout;
    RECT Union, Virtual;
    ULONG Primaries = 0;
    ULONG Index, Attached = CountAttachedDevices();
    POINT Saved, Origin;
    HDC Dc;

    RememberUnarrangedDisplays();
    TestSavedDisplayWithoutMonitor();
    TestFirstDisplayAtStart();
    TestRemovedDisplayLeaves();
    TestSessionDetachStays();
    TestBootLayoutToOrigin();
    TestBootLayoutRepair();
    TestSourceChoice();
    TestNewDisplayDuplicates();
    TestNewDisplayBeside();
    TestDisplaysAtPoint();
    TestScaledPicture();
    TestCloneModeChoice();
    TestMonitorLeaves();
    TestMaximizeOffOrigin();
    TestSnapEdges();
    TestPickDuplicatedMonitor();
    TestNewDisplayExtends();
    BringDisplaysBack(Attached);
    ZeroMemory(&List, sizeof(List));
    ok(EnumDisplayMonitors(NULL, NULL, CollectMonitor, (LPARAM)&List), "EnumDisplayMonitors failed with %lu\n", GetLastError());
    ok(List.Count != 0 && List.Count <= MAX_MONITORS, "%lu monitors\n", List.Count);
    if (List.Count == 0 || List.Count > MAX_MONITORS)
        goto Done;

    TestDeviceMap();
    TestCompositorOutputs(&List);

    ok(GetSystemMetrics(SM_CMONITORS) == (int)List.Count, "SM_CMONITORS %d, %lu monitors enumerated\n",
       GetSystemMetrics(SM_CMONITORS), List.Count);
    ok(CountAttachedDevices() == List.Count, "%lu display devices attached to the desktop, %lu monitors\n",
       CountAttachedDevices(), List.Count);

    SetRectEmpty(&Union);
    GetCursorPos(&Saved);
    for (Index = 0; Index < List.Count; Index++)
        TestMonitor(List.Handles[Index], &Union, &Primaries);
    SetCursorPos(Saved.x, Saved.y);
    ok(Primaries == 1, "%lu primary monitors\n", Primaries);

    /* The screen DC draws in screen coordinates, whatever monitor holds the virtual screen's corner */
    Dc = GetDC(NULL);
    ok(Dc != NULL && GetDCOrgEx(Dc, &Origin), "GetDCOrgEx on the screen DC failed with %lu\n", GetLastError());
    ok(Origin.x == 0 && Origin.y == 0, "the screen DC origin is (%ld,%ld)\n", Origin.x, Origin.y);
    TestScreenDcSize(Dc);
    ReleaseDC(NULL, Dc);

    Virtual.left = GetSystemMetrics(SM_XVIRTUALSCREEN);
    Virtual.top = GetSystemMetrics(SM_YVIRTUALSCREEN);
    Virtual.right = Virtual.left + GetSystemMetrics(SM_CXVIRTUALSCREEN);
    Virtual.bottom = Virtual.top + GetSystemMetrics(SM_CYVIRTUALSCREEN);
    ok(EqualRect(&Union, &Virtual), "the monitors cover %s, the virtual screen is %s\n", wine_dbgstr_rect(&Union),
       wine_dbgstr_rect(&Virtual));
    TestDisplayConfig(&List);
    TestModeLists();
    SaveLayout(&Layout);
    TestModeChange();
    EndCase(&Layout, "TestModeChange");
    TestAttachDetach(ApplyStored);
    EndCase(&Layout, "TestAttachDetach(ApplyStored)");
    TestAttachDetach(ApplyStoredByName);
    EndCase(&Layout, "TestAttachDetach(ApplyStoredByName)");
    TestDetachedDisplay();
    EndCase(&Layout, "TestDetachedDisplay");
    TestDisplayDcAfterDetach();
    EndCase(&Layout, "TestDisplayDcAfterDetach");
    TestMainDisplayLeaves();
    EndCase(&Layout, "TestMainDisplayLeaves");
    TestPictureOfMovedWindow();
    EndCase(&Layout, "TestPictureOfMovedWindow");
    TestDriverModeOfReturnedDisplay();
    EndCase(&Layout, "TestDriverModeOfReturnedDisplay");
    TestStagedMainDetach();
    EndCase(&Layout, "TestStagedMainDetach");
    TestSetDisplayConfigRollback();
    EndCase(&Layout, "TestSetDisplayConfigRollback");
    TestPreferredTargetMode();
    EndCase(&Layout, "TestPreferredTargetMode");
    TestSetDisplayConfigExtend(LAYOUT_EXTEND);
    EndCase(&Layout, "TestSetDisplayConfigExtend(LAYOUT_EXTEND)");
    TestSetDisplayConfigExtend(LAYOUT_PRIMARY);
    EndCase(&Layout, "TestSetDisplayConfigExtend(LAYOUT_PRIMARY)");
    TestSetDisplayConfigExtend(LAYOUT_CLONE);
    EndCase(&Layout, "TestSetDisplayConfigExtend(LAYOUT_CLONE)");
    TestSetDisplayConfigExtend(LAYOUT_SAVED);
    EndCase(&Layout, "TestSetDisplayConfigExtend(LAYOUT_SAVED)");
    TestSetDisplayConfigExtend(LAYOUT_ONLY);
    EndCase(&Layout, "TestSetDisplayConfigExtend(LAYOUT_ONLY)");

    if (List.Count < 2)
        skip("one monitor: no drawing beyond the primary display\n");
    for (Index = 0; List.Count >= 2 && Index < List.Count; Index++)
        TestDrawingOnMonitor(List.Handles[Index]);
Done:
    RejoinNewDisplays();
    ForgetTestArrangements();
}
