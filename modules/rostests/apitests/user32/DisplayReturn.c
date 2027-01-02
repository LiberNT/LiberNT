/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A display whose monitor comes back takes its mode, its place and its windows again
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"
#include <winternl.h>
#include <winreg.h>
#include <dbt.h>
#include <cfgmgr32.h>
#include <swdevice.h>
#include <d3dkmthk.h>
#include <initguid.h>
#include <ntddvdeo.h>
#include <drivers/directx/rdpvdd.h>
#include "multilayout.h"

#define REMOTE_HARDWARE_ID L"RdpVdd_RemoteDisplay"

/* The mode the display lists before it has a monitor */
#define REMOTE_WIDTH 1024
#define REMOTE_HEIGHT 768

static WCHAR g_InstanceId[MAX_DEVICE_ID_LEN];

static VOID WINAPI
DeviceCreated(HSWDEVICE Device, HRESULT Result, PVOID Context, PCWSTR InstanceId)
{
    UNREFERENCED_PARAMETER(Device);
    if (SUCCEEDED(Result) && InstanceId)
        lstrcpynW(g_InstanceId, InstanceId, ARRAYSIZE(g_InstanceId));
    SetEvent(Context);
}

/* Nothing else installs the driver in a session without an interactive logon */
static void
InstallRemoteDisplayDriver(void)
{
    BOOL (WINAPI *pUpdateDriver)(HWND, LPCWSTR, LPCWSTR, DWORD, PBOOL);
    HMODULE NewDev = LoadLibraryW(L"newdev.dll");
    WCHAR InfPath[MAX_PATH];
    BOOL Reboot = FALSE;

    pUpdateDriver = NewDev ? (void *)GetProcAddress(NewDev, "UpdateDriverForPlugAndPlayDevicesW") : NULL;
    if (pUpdateDriver && ExpandEnvironmentStringsW(L"%SystemRoot%\\INF\\rdpvdd.inf", InfPath, ARRAYSIZE(InfPath)))
        trace("the driver update returned %d\n", pUpdateDriver(NULL, REMOTE_HARDWARE_ID, InfPath, 0, &Reboot));
    if (NewDev)
        FreeLibrary(NewDev);
}

static HSWDEVICE
CreateRemoteDisplay(void)
{
    static const WCHAR HardwareIds[] = REMOTE_HARDWARE_ID L"\0";
    SW_DEVICE_CREATE_INFO Info;
    HSWDEVICE Device = NULL;
    HANDLE Created = CreateEventW(NULL, TRUE, FALSE, NULL);

    ZeroMemory(&Info, sizeof(Info));
    Info.cbSize = sizeof(Info);
    Info.pszInstanceId = L"DisplayReturn";
    Info.pszzHardwareIds = HardwareIds;
    Info.pszzCompatibleIds = HardwareIds;
    Info.CapabilityFlags = SWDeviceCapabilitiesRemovable | SWDeviceCapabilitiesSilentInstall | SWDeviceCapabilitiesDriverRequired;
    Info.pszDeviceDescription = L"LiberNT display return test";
    if (SUCCEEDED(SwDeviceCreate(L"LiberNTDisplayReturn", L"HTREE\\ROOT\\0", &Info, 0, NULL, DeviceCreated, Created, &Device)))
        WaitForSingleObject(Created, INFINITE);
    CloseHandle(Created);
    if (Device && !g_InstanceId[0])
    {
        SwDeviceClose(Device);
        Device = NULL;
    }
    if (Device)
        InstallRemoteDisplayDriver();
    return Device;
}

static BOOL
FindRemoteDisplay(DISPLAY_DEVICEW *Device)
{
    DWORD i;

    for (i = 0; i < 64; i++)
    {
        ZeroMemory(Device, sizeof(*Device));
        Device->cb = sizeof(*Device);
        if (!EnumDisplayDevicesW(NULL, i, Device, 0))
            return FALSE;
        if (!lstrcmpiW(Device->DeviceID, REMOTE_HARDWARE_ID))
            return TRUE;
    }
    return FALSE;
}

static BOOL
RemoteDisplayOnDesktop(DISPLAY_DEVICEW *Device)
{
    return FindRemoteDisplay(Device) && (Device->StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP);
}

/* Every change of the desktop reaches a top-level window as WM_DISPLAYCHANGE */
static void
WaitForRemoteDisplay(BOOL OnDesktop, DISPLAY_DEVICEW *Device)
{
    MSG Msg;

    while (!!RemoteDisplayOnDesktop(Device) != OnDesktop && GetMessageW(&Msg, NULL, 0, 0) > 0)
        DispatchMessageW(&Msg);
    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Msg);
}

/* The virtual display has a monitor while it has a size */
static BOOL
PlugRemoteMonitor(UINT Width, UINT Height)
{
    RDPVDD_ESCAPE Request = { RDPVDD_ESCAPE_SET_MODE, Width, Height };
    NTSTATUS (APIENTRY *pOpenAdapter)(D3DKMT_OPENADAPTERFROMDEVICENAME *);
    NTSTATUS (APIENTRY *pEscape)(const D3DKMT_ESCAPE *);
    NTSTATUS (APIENTRY *pCloseAdapter)(const D3DKMT_CLOSEADAPTER *);
    D3DKMT_OPENADAPTERFROMDEVICENAME Open;
    D3DKMT_ESCAPE Escape;
    D3DKMT_CLOSEADAPTER Close;
    WCHAR Interfaces[512] = L"";
    GUID Class = GUID_DISPLAY_DEVICE_ARRIVAL;
    CONFIGRET cr;
    HMODULE Gdi = GetModuleHandleW(L"gdi32.dll");
    NTSTATUS Status;

    pOpenAdapter = (void *)GetProcAddress(Gdi, "D3DKMTOpenAdapterFromDeviceName");
    pEscape = (void *)GetProcAddress(Gdi, "D3DKMTEscape");
    pCloseAdapter = (void *)GetProcAddress(Gdi, "D3DKMTCloseAdapter");
    if (!pOpenAdapter || !pEscape || !pCloseAdapter)
        return FALSE;
    cr = CM_Get_Device_Interface_ListW(&Class, g_InstanceId, Interfaces, ARRAYSIZE(Interfaces),
                                       CM_GET_DEVICE_INTERFACE_LIST_PRESENT);
    ok(cr == CR_SUCCESS && Interfaces[0], "%ls has no display interface: %lu\n", g_InstanceId, cr);
    if (!Interfaces[0])
        return FALSE;
    ZeroMemory(&Open, sizeof(Open));
    Open.pDeviceName = Interfaces;
    Status = pOpenAdapter(&Open);
    ok(Status == 0, "D3DKMTOpenAdapterFromDeviceName of %ls returned 0x%lx\n", Interfaces, Status);
    if (Status != 0)
        return FALSE;
    ZeroMemory(&Escape, sizeof(Escape));
    Escape.hAdapter = Open.hAdapter;
    Escape.Type = D3DKMT_ESCAPE_DRIVERPRIVATE;
    Escape.pPrivateDriverData = &Request;
    Escape.PrivateDriverDataSize = sizeof(Request);
    Status = pEscape(&Escape);
    ok(Status == 0, "D3DKMTEscape returned 0x%lx\n", Status);
    Close.hAdapter = Open.hAdapter;
    pCloseAdapter(&Close);
    return Status == 0;
}

static void
CheckMode(PCWSTR DeviceName, const DEVMODEW *Expected, PCSTR When)
{
    DEVMODEW Mode;

    ZeroMemory(&Mode, sizeof(Mode));
    Mode.dmSize = sizeof(Mode);
    ok(EnumDisplaySettingsW(DeviceName, ENUM_CURRENT_SETTINGS, &Mode), "%s: %ls has no mode\n", When, DeviceName);
    ok(Mode.dmPelsWidth == Expected->dmPelsWidth && Mode.dmPelsHeight == Expected->dmPelsHeight,
       "%s: %ls is %lux%lu instead of %lux%lu\n", When, DeviceName, Mode.dmPelsWidth, Mode.dmPelsHeight,
       Expected->dmPelsWidth, Expected->dmPelsHeight);
    ok(Mode.dmPosition.x == Expected->dmPosition.x && Mode.dmPosition.y == Expected->dmPosition.y,
       "%s: %ls is at %ld,%ld instead of %ld,%ld\n", When, DeviceName, Mode.dmPosition.x, Mode.dmPosition.y,
       Expected->dmPosition.x, Expected->dmPosition.y);
}

static void
TestReturn(PCWSTR DeviceName, HWND Wnd, const DEVMODEW *Mode)
{
    DISPLAY_DEVICEW Device;
    RECT Before, After;

    SetWindowPos(Wnd, NULL, Mode->dmPosition.x + 60, Mode->dmPosition.y + 50, 300, 200, SWP_NOZORDER | SWP_NOACTIVATE);
    GetWindowRect(Wnd, &Before);
    if (!PlugRemoteMonitor(0, 0))
        return;
    WaitForRemoteDisplay(FALSE, &Device);
    GetWindowRect(Wnd, &After);
    ok(MonitorFromRect(&After, MONITOR_DEFAULTTONULL) != NULL, "the window stays at %s, where no display is\n",
       wine_dbgstr_rect(&After));

    if (!PlugRemoteMonitor(Mode->dmPelsWidth, Mode->dmPelsHeight))
        return;
    WaitForRemoteDisplay(TRUE, &Device);
    ok(!lstrcmpiW(Device.DeviceName, DeviceName), "%ls came back as %ls\n", DeviceName, Device.DeviceName);
    CheckMode(Device.DeviceName, Mode, "after its return");
    GetWindowRect(Wnd, &After);
    ok(EqualRect(&After, &Before), "the window is at %s instead of %s\n", wine_dbgstr_rect(&After), wine_dbgstr_rect(&Before));
}

static BOOL g_MonitorArrived;

static LRESULT CALLBACK
ArrivalProc(HWND Wnd, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_DEVICECHANGE && wParam == DBT_DEVICEARRIVAL)
    {
        /* GetMessage does not return for a sent message */
        g_MonitorArrived = TRUE;
        PostMessageW(Wnd, WM_NULL, 0, 0);
    }
    return DefWindowProcW(Wnd, Message, wParam, lParam);
}

/* The thread that brings the display back owns the windows that return to it */
static void
TestReturnOwnWindows(PCWSTR DeviceName, const DEVMODEW *Mode)
{
    DEV_BROADCAST_DEVICEINTERFACE_W Filter = { sizeof(Filter), DBT_DEVTYP_DEVICEINTERFACE };
    DISPLAY_DEVICEW Device;
    DEVMODEW Off = *Mode;
    HDEVNOTIFY Notify;
    HWND Windows[3];
    RECT Before[3], After;
    RECT Old = { Mode->dmPosition.x, Mode->dmPosition.y };
    LONG Result;
    MSG Msg;
    INT i;

    for (i = 0; i < 3; i++)
    {
        Windows[i] = CreateWindowExW(0, L"STATIC", L"DisplayReturn", WS_OVERLAPPEDWINDOW | WS_VISIBLE, Old.left + 40 * i + 20,
                                     Old.top + 30 * i + 20, 300, 200, NULL, NULL, GetModuleHandleW(NULL), NULL);
        GetWindowRect(Windows[i], &Before[i]);
        OffsetRect(&Before[i], -Old.left, -Old.top);
    }
    SetWindowLongPtrW(Windows[0], GWLP_WNDPROC, (LONG_PTR)ArrivalProc);
    Filter.dbcc_classguid = GUID_DEVINTERFACE_MONITOR;
    Notify = RegisterDeviceNotificationW(Windows[0], &Filter, DEVICE_NOTIFY_WINDOW_HANDLE);
    ok(Notify != NULL, "RegisterDeviceNotificationW failed with %lu\n", GetLastError());
    if (!Notify || !PlugRemoteMonitor(0, 0))
        goto Cleanup;
    WaitForRemoteDisplay(FALSE, &Device);

    /* A display stored off the desktop does not come back by itself */
    Off.dmPelsWidth = Off.dmPelsHeight = 0;
    Result = ChangeDisplaySettingsExW(DeviceName, &Off, NULL, CDS_UPDATEREGISTRY | CDS_NORESET, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "storing the display off the desktop returned %ld\n", Result);
    if (!PlugRemoteMonitor(Mode->dmPelsWidth, Mode->dmPelsHeight))
        goto Cleanup;
    while (!g_MonitorArrived && GetMessageW(&Msg, NULL, 0, 0) > 0)
        DispatchMessageW(&Msg);
    ok(!RemoteDisplayOnDesktop(&Device), "%ls came back by itself\n", DeviceName);
    Result = SetDisplayConfig(0, NULL, 0, NULL, SDC_APPLY | SDC_TOPOLOGY_EXTEND);
    ok(Result == ERROR_SUCCESS, "extending the desktop returned %ld\n", Result);
    ZeroMemory(&Off, sizeof(Off));
    Off.dmSize = sizeof(Off);
    EnumDisplaySettingsW(DeviceName, ENUM_CURRENT_SETTINGS, &Off);
    for (i = 0; i < 3; i++)
    {
        GetWindowRect(Windows[i], &After);
        OffsetRect(&After, -Off.dmPosition.x, -Off.dmPosition.y);
        ok(EqualRect(&After, &Before[i]), "window %d is at %s of the display instead of %s\n", i, wine_dbgstr_rect(&After),
           wine_dbgstr_rect(&Before[i]));
    }

Cleanup:
    if (Notify)
        UnregisterDeviceNotification(Notify);
    for (i = 0; i < 3; i++)
        DestroyWindow(Windows[i]);
}

static BOOL g_DisplayChanged;

/* win32k sets the mode again for every monitor event it handles, also when the size stays the same */
static LRESULT CALLBACK
DisplayChangeProc(HWND Wnd, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_DISPLAYCHANGE)
    {
        /* GetMessage does not return for a sent message */
        g_DisplayChanged = TRUE;
        PostMessageW(Wnd, WM_NULL, 0, 0);
    }
    return DefWindowProcW(Wnd, Message, wParam, lParam);
}

/* A monitor that comes with another size moves the displays around it */
static void
TestResizedMonitor(PCWSTR DeviceName, HWND Wnd, const DEVMODEW *Mode, UINT Width, UINT Height)
{
    RECTL Displays[MULTI_LAYOUT_MAX_DISPLAYS];
    DISPLAY_DEVICEW Device;
    DEVMODEW Place, Current;
    ULONG Count = 0;
    LONG Result;
    BOOL Known, Changed, Got = TRUE;
    DWORD i;
    MSG Msg;

    ZeroMemory(&Place, sizeof(Place));
    Place.dmSize = sizeof(Place);
    Known = EnumDisplaySettingsW(DeviceName, ENUM_CURRENT_SETTINGS, &Place) && Place.dmPelsWidth != 0 && Place.dmPelsHeight != 0;
    ok(Known, "%ux%u: %ls has no mode\n", Width, Height, DeviceName);
    if (!Known)
        return;
    ok(Place.dmPelsWidth != Width || Place.dmPelsHeight != Height, "%ls is %ux%u already\n", DeviceName, Width, Height);
    Place.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_POSITION;
    Place.dmPosition.x = -(LONG)Place.dmPelsWidth;
    Place.dmPosition.y = Mode->dmPosition.y;
    Result = ChangeDisplaySettingsExW(DeviceName, &Place, NULL, 0, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "%ux%u: placing the display returned %ld\n", Width, Height, Result);
    if (Result != DISP_CHANGE_SUCCESSFUL)
        return;
    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Msg);
    SetWindowLongPtrW(Wnd, GWLP_WNDPROC, (LONG_PTR)DisplayChangeProc);
    g_DisplayChanged = FALSE;
    if (!PlugRemoteMonitor(Width, Height))
        return;
    for (;;)
    {
        Changed = g_DisplayChanged;
        ZeroMemory(&Current, sizeof(Current));
        Current.dmSize = sizeof(Current);
        EnumDisplaySettingsW(DeviceName, ENUM_CURRENT_SETTINGS, &Current);
        /* The old monitor may leave the desktop in a change of its own before the new one arrives */
        if ((Changed && Current.dmPelsWidth != 0) || (Current.dmPelsWidth == Width && Current.dmPelsHeight == Height))
            break;
        g_DisplayChanged = FALSE;
        Got = GetMessageW(&Msg, NULL, 0, 0) > 0;
        if (!Got)
            break;
        DispatchMessageW(&Msg);
    }
    ok(Got, "%ux%u: waiting for the display change failed\n", Width, Height);
    ok(Current.dmPelsWidth == Width && Current.dmPelsHeight == Height, "%ux%u: %ls is %lux%lu\n", Width, Height, DeviceName,
       Current.dmPelsWidth, Current.dmPelsHeight);
    if (!Got || Current.dmPelsWidth != Width || Current.dmPelsHeight != Height)
        return;
    for (i = 0; Count < ARRAYSIZE(Displays); i++)
    {
        ZeroMemory(&Device, sizeof(Device));
        Device.cb = sizeof(Device);
        if (!EnumDisplayDevicesW(NULL, i, &Device, 0))
            break;
        ZeroMemory(&Current, sizeof(Current));
        Current.dmSize = sizeof(Current);
        if (!(Device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) ||
            !EnumDisplaySettingsW(Device.DeviceName, ENUM_CURRENT_SETTINGS, &Current))
        {
            continue;
        }
        trace("%ux%u: %ls is at %ld,%ld %lux%lu\n", Width, Height, Device.DeviceName, Current.dmPosition.x,
              Current.dmPosition.y, Current.dmPelsWidth, Current.dmPelsHeight);
        Displays[Count].left = Current.dmPosition.x;
        Displays[Count].top = Current.dmPosition.y;
        Displays[Count].right = Current.dmPosition.x + (LONG)Current.dmPelsWidth;
        Displays[Count++].bottom = Current.dmPosition.y + (LONG)Current.dmPelsHeight;
    }
    ok(Count > 1, "%ux%u: %lu displays on the desktop\n", Width, Height, Count);
    ok(MultiLayoutValid(Displays, Count), "%ux%u: the displays overlap or leave a gap\n", Width, Height);
}

static UINT32
ActivePaths(DISPLAYCONFIG_PATH_INFO *Paths, UINT32 PathCount, DISPLAYCONFIG_MODE_INFO *Modes, UINT32 *ModeCount)
{
    LONG Result = QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &PathCount, Paths, ModeCount, Modes, NULL);

    ok(Result == ERROR_SUCCESS, "QueryDisplayConfig returned %ld\n", Result);
    return Result == ERROR_SUCCESS ? PathCount : 0;
}

/* The desktop is on this display alone; it leaves with the monitor and is back on it alone with the monitor */
static void
TestOnlyDisplay(PCWSTR DeviceName, const DEVMODEW *Mode)
{
    DISPLAYCONFIG_PATH_INFO Paths[16];
    DISPLAYCONFIG_MODE_INFO Modes[32];
    DISPLAYCONFIG_SOURCE_DEVICE_NAME Source;
    UINT32 PathCount, ModeCount = ARRAYSIZE(Modes), i, Only = MAXUINT32;
    DISPLAY_DEVICEW Device;
    DEVMODEW Current;
    POINTL *Position, Before;
    LONG Result;

    PathCount = ActivePaths(Paths, ARRAYSIZE(Paths), Modes, &ModeCount);
    for (i = 0; i < PathCount; i++)
    {
        ZeroMemory(&Source, sizeof(Source));
        Source.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
        Source.header.size = sizeof(Source);
        Source.header.adapterId = Paths[i].sourceInfo.adapterId;
        Source.header.id = Paths[i].sourceInfo.id;
        Result = DisplayConfigGetDeviceInfo(&Source.header);
        ok(Result == ERROR_SUCCESS, "path %u has no source name: %ld\n", i, Result);
        if (!lstrcmpiW(Source.viewGdiDeviceName, DeviceName))
            Only = i;
    }
    ok(PathCount > 1 && Only != MAXUINT32, "%ls is not one of %u active paths\n", DeviceName, PathCount);
    if (PathCount < 2 || Only == MAXUINT32)
        return;
    Position = &Modes[Paths[Only].sourceInfo.modeInfoIdx].sourceMode.position;
    Before = *Position;
    Position->x = Position->y = 0;
    Result = SetDisplayConfig(1, &Paths[Only], ModeCount, Modes,
                              SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_ALLOW_CHANGES | SDC_SAVE_TO_DATABASE);
    ok(Result == ERROR_SUCCESS, "the desktop does not go to %ls alone: %ld\n", DeviceName, Result);
    if (Result != ERROR_SUCCESS)
        return;
    ok(RemoteDisplayOnDesktop(&Device) && GetSystemMetrics(SM_CMONITORS) == 1, "%d monitors\n", GetSystemMetrics(SM_CMONITORS));

    for (i = 0; i < 3; i++)
    {
        if (!PlugRemoteMonitor(0, 0))
            break;
        WaitForRemoteDisplay(FALSE, &Device);
        ok(GetSystemMetrics(SM_CMONITORS) == 1, "round %u: %d monitors without the one in use\n", i, GetSystemMetrics(SM_CMONITORS));
        if (i == 2)
        {
            /* A change made now belongs to the monitors that are there now */
            ZeroMemory(&Current, sizeof(Current));
            Current.dmSize = sizeof(Current);
            EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &Current);
            Result = ChangeDisplaySettingsExW(NULL, &Current, NULL, CDS_UPDATEREGISTRY, NULL);
            ok(Result == DISP_CHANGE_SUCCESSFUL, "a change without the monitor returned %ld\n", Result);
        }
        if (!PlugRemoteMonitor(Mode->dmPelsWidth, Mode->dmPelsHeight))
            break;
        WaitForRemoteDisplay(TRUE, &Device);
        ok(!lstrcmpiW(Device.DeviceName, DeviceName) && (Device.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE),
           "round %u: %ls came back with flags 0x%lx\n", i, Device.DeviceName, Device.StateFlags);
        ok(GetSystemMetrics(SM_CMONITORS) == 1, "round %u: %d monitors after the return\n", i, GetSystemMetrics(SM_CMONITORS));
        ok(GetSystemMetrics(SM_CXSCREEN) == (INT)Mode->dmPelsWidth && GetSystemMetrics(SM_CYSCREEN) == (INT)Mode->dmPelsHeight,
           "round %u: the screen is %dx%d\n", i, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
    }
    /* The main display is the main one again, or the taskbar would move after the test */
    *Position = Before;
    Result = SetDisplayConfig(PathCount, Paths, ModeCount, Modes,
                              SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_ALLOW_CHANGES | SDC_SAVE_TO_DATABASE);
    ok(Result == ERROR_SUCCESS, "extending the desktop returned %ld\n", Result);
    ok(GetSystemMetrics(SM_CMONITORS) == (INT)PathCount, "%d monitors on the extended desktop\n", GetSystemMetrics(SM_CMONITORS));
    ok(RemoteDisplayOnDesktop(&Device) && !(Device.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE),
       "%ls has flags 0x%lx on the extended desktop\n", Device.DeviceName, Device.StateFlags);
}

/* Returns whether something, such as the taskbar, has its place beside the work area */
static BOOL
GetMainWorkArea(RECT *Work)
{
    MONITORINFO Info = { sizeof(Info) };
    const POINT Origin = { 0, 0 };

    ok(GetMonitorInfoW(MonitorFromPoint(Origin, MONITOR_DEFAULTTOPRIMARY), &Info), "GetMonitorInfoW failed\n");
    *Work = Info.rcWork;
    return !EqualRect(&Info.rcWork, &Info.rcMonitor);
}

static LRESULT CALLBACK
SettingChangeProc(HWND Wnd, UINT Message, WPARAM wParam, LPARAM lParam)
{
    /* GetMessage does not return for a sent message */
    if (Message == WM_SETTINGCHANGE)
        PostMessageW(Wnd, WM_NULL, 0, 0);
    return DefWindowProcW(Wnd, Message, wParam, lParam);
}

/* The taskbar takes its place on the main display again on its own time; the tests after this one need the work area.
 * It can still have been on its way when this test started, so the work area from before need not return */
static void
WaitForWorkArea(HWND Wnd, const RECT *Before)
{
    RECT Work;
    MSG Msg;

    SetWindowLongPtrW(Wnd, GWLP_WNDPROC, (LONG_PTR)SettingChangeProc);
    while (!GetMainWorkArea(&Work) && !EqualRect(&Work, Before) && GetMessageW(&Msg, NULL, 0, 0) > 0)
        DispatchMessageW(&Msg);
    ok(GetMainWorkArea(&Work) || EqualRect(&Work, Before), "the work area is %s, it was %s\n", wine_dbgstr_rect(&Work), wine_dbgstr_rect(Before));
}

/* A display that is off lists the modes of the monitor that is connected to it now, and stays off */
static void
TestModesWhileOff(PCSTR When, UINT Width, UINT Height)
{
    DEV_BROADCAST_DEVICEINTERFACE_W Filter = { sizeof(Filter), DBT_DEVTYP_DEVICEINTERFACE };
    DISPLAY_DEVICEW Device;
    HDEVNOTIFY Notify;
    DEVMODEW Mode;
    ULONG Count, Sized = 0;
    HWND Wnd;
    MSG Msg;

    Wnd = CreateWindowExW(0, L"STATIC", L"DisplayReturn", WS_POPUP, 0, 0, 10, 10, NULL, NULL, GetModuleHandleW(NULL), NULL);
    SetWindowLongPtrW(Wnd, GWLP_WNDPROC, (LONG_PTR)ArrivalProc);
    Filter.dbcc_classguid = GUID_DEVINTERFACE_MONITOR;
    Notify = RegisterDeviceNotificationW(Wnd, &Filter, DEVICE_NOTIFY_WINDOW_HANDLE);
    ok(Notify != NULL, "%s: RegisterDeviceNotificationW failed with %lu\n", When, GetLastError());
    g_MonitorArrived = FALSE;
    if (Notify && PlugRemoteMonitor(Width, Height))
    {
        while (!g_MonitorArrived && GetMessageW(&Msg, NULL, 0, 0) > 0)
            DispatchMessageW(&Msg);
        ok(FindRemoteDisplay(&Device), "%s: the display is not listed\n", When);
        ok(!(Device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP), "%s: %ls came on by itself\n", When, Device.DeviceName);
        for (Count = 0;; Count++)
        {
            ZeroMemory(&Mode, sizeof(Mode));
            Mode.dmSize = sizeof(Mode);
            if (!EnumDisplaySettingsW(Device.DeviceName, Count, &Mode))
                break;
            Sized += Mode.dmPelsWidth == Width && Mode.dmPelsHeight == Height;
        }
        ok(Sized != 0, "%s: %ls lists %lu modes, none is %ux%u\n", When, Device.DeviceName, Count, Width, Height);
        ok(!RemoteDisplayOnDesktop(&Device), "%s: %ls is on after its modes were listed\n", When, Device.DeviceName);
    }
    if (Notify)
        UnregisterDeviceNotification(Notify);
    DestroyWindow(Wnd);
}

START_TEST(DisplayReturn)
{
    RECT Work;
    DISPLAY_DEVICEW Device;
    DEVMODEW Mode;
    HSWDEVICE Remote;
    HWND Wnd;
    LONG Result = DISP_CHANGE_FAILED;

    GetMainWorkArea(&Work);
    Wnd = CreateWindowExW(0, L"STATIC", L"DisplayReturn", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 300, 200, NULL, NULL,
                          GetModuleHandleW(NULL), NULL);
    ok(Wnd != NULL, "CreateWindowExW failed with %lu\n", GetLastError());
    if (!Wnd)
        return;
    if (!SetWindowLongPtrW(Wnd, GWLP_WNDPROC, (LONG_PTR)DisplayChangeProc))
    {
        ok(FALSE, "SetWindowLongPtrW failed with %lu\n", GetLastError());
        DestroyWindow(Wnd);
        return;
    }
    Remote = CreateRemoteDisplay();
    if (!Remote)
    {
        skip("no virtual display\n");
        DestroyWindow(Wnd);
        return;
    }
    if (PlugRemoteMonitor(REMOTE_WIDTH, REMOTE_HEIGHT) && FindRemoteDisplay(&Device))
    {
        ZeroMemory(&Mode, sizeof(Mode));
        Mode.dmSize = sizeof(Mode);
        Mode.dmFields = DM_POSITION | DM_PELSWIDTH | DM_PELSHEIGHT;
        Mode.dmPelsWidth = REMOTE_WIDTH;
        Mode.dmPelsHeight = REMOTE_HEIGHT;
        Mode.dmPosition.x = GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN);
        Result = ChangeDisplaySettingsExW(Device.DeviceName, &Mode, NULL, CDS_UPDATEREGISTRY, NULL);
        ok(Result == DISP_CHANGE_SUCCESSFUL, "the virtual display does not join the desktop: %ld\n", Result);
        /* The place for this session differs from the stored one */
        Mode.dmPosition.x = GetSystemMetrics(SM_XVIRTUALSCREEN) - REMOTE_WIDTH;
        Mode.dmPosition.y = 40;
        if (Result == DISP_CHANGE_SUCCESSFUL)
            Result = ChangeDisplaySettingsExW(Device.DeviceName, &Mode, NULL, 0, NULL);
    }
    if (Result != DISP_CHANGE_SUCCESSFUL)
    {
        skip("the virtual display does not join the desktop: %ld\n", Result);
    }
    else
    {
        CheckMode(Device.DeviceName, &Mode, "before");
        TestReturn(Device.DeviceName, Wnd, &Mode);
        TestReturnOwnWindows(Device.DeviceName, &Mode);
        TestOnlyDisplay(Device.DeviceName, &Mode);
        TestResizedMonitor(Device.DeviceName, Wnd, &Mode, 1280, 1024);
        TestResizedMonitor(Device.DeviceName, Wnd, &Mode, 800, 600);
    }
    if (FindRemoteDisplay(&Device))
    {
        Mode.dmPelsWidth = Mode.dmPelsHeight = 0;
        Mode.dmFields = DM_POSITION | DM_PELSWIDTH | DM_PELSHEIGHT;
        ChangeDisplaySettingsExW(Device.DeviceName, &Mode, NULL, CDS_UPDATEREGISTRY, NULL);
    }
    if (Result == DISP_CHANGE_SUCCESSFUL)
    {
        ok(!RemoteDisplayOnDesktop(&Device), "%ls stays on the desktop\n", Device.DeviceName);
        if (PlugRemoteMonitor(0, 0))
            TestModesWhileOff("another monitor", 1440, 912);
        SwDeviceClose(Remote);
        Remote = CreateRemoteDisplay();
        ok(Remote != NULL, "the adapter did not start again\n");
        if (Remote)
            TestModesWhileOff("the adapter started again", REMOTE_WIDTH, REMOTE_HEIGHT);
    }
    if (Remote)
        SwDeviceClose(Remote);
    WaitForWorkArea(Wnd, &Work);
    DestroyWindow(Wnd);
}
