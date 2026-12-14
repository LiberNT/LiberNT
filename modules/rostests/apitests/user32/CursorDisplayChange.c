/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the cursor is given to the display again after another thread changed the mode
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <ntstatus.h>
#include <winternl.h>
#include <winreg.h>
#include <cfgmgr32.h>
#include <swdevice.h>
#include <d3dkmthk.h>
#include <drivers/directx/rdpvdd.h>
#include <libernt/dwmframe.h>

#define CREATE_LIMIT 15000
#define CHANGE_LIMIT 15000

typedef struct _CREATE_CONTEXT
{
    HANDLE Event;
    HRESULT Result;
} CREATE_CONTEXT, *PCREATE_CONTEXT;

typedef struct _DISPLAY_TOPOLOGY
{
    UINT32 PathCount;
    UINT32 ModeCount;
    DISPLAYCONFIG_PATH_INFO *Paths;
    DISPLAYCONFIG_MODE_INFO *Modes;
} DISPLAY_TOPOLOGY, *PDISPLAY_TOPOLOGY;

static BOOL DisplayChanged;

static LRESULT CALLBACK
WindowProc(
    _In_ HWND hWnd,
    _In_ UINT uMsg,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    if (uMsg == WM_DISPLAYCHANGE)
        DisplayChanged = TRUE;
    return DefWindowProcW(hWnd, uMsg, wParam, lParam);
}

static VOID
PumpMessages(VOID)
{
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Msg);
}

static VOID WINAPI
CreateCallback(
    _In_ HSWDEVICE hSwDevice,
    _In_ HRESULT CreateResult,
    _In_opt_ PVOID pContext,
    _In_opt_ PCWSTR pszDeviceInstanceId)
{
    PCREATE_CONTEXT Create = pContext;

    UNREFERENCED_PARAMETER(hSwDevice);
    UNREFERENCED_PARAMETER(pszDeviceInstanceId);
    Create->Result = CreateResult;
    SetEvent(Create->Event);
}

static BOOL
SaveTopology(
    _Out_ PDISPLAY_TOPOLOGY Topology)
{
    LONG Result;

    ZeroMemory(Topology, sizeof(*Topology));
    Result = GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &Topology->PathCount, &Topology->ModeCount);
    if (Result == ERROR_SUCCESS)
    {
        Topology->Paths = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (Topology->PathCount + 1) * sizeof(*Topology->Paths));
        Topology->Modes = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (Topology->ModeCount + 1) * sizeof(*Topology->Modes));
        if (Topology->Paths && Topology->Modes)
            Result = QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &Topology->PathCount, Topology->Paths,
                                        &Topology->ModeCount, Topology->Modes, NULL);
        else
            Result = ERROR_NOT_ENOUGH_MEMORY;
    }
    ok_long(Result, ERROR_SUCCESS);
    return Result == ERROR_SUCCESS;
}

static VOID
FreeTopology(
    _In_ PDISPLAY_TOPOLOGY Topology)
{
    if (Topology->Paths)
        HeapFree(GetProcessHeap(), 0, Topology->Paths);
    if (Topology->Modes)
        HeapFree(GetProcessHeap(), 0, Topology->Modes);
}

/* Nobody else installs the driver in a session without an interactive logon */
static VOID
InstallRemoteDisplayDriver(VOID)
{
    BOOL (WINAPI *pUpdateDriver)(HWND, LPCWSTR, LPCWSTR, DWORD, PBOOL);
    HMODULE NewDev = LoadLibraryW(L"newdev.dll");
    WCHAR InfPath[MAX_PATH];
    BOOL Reboot = FALSE;

    pUpdateDriver = (PVOID)GetProcAddress(NewDev, "UpdateDriverForPlugAndPlayDevicesW");
    if (pUpdateDriver && ExpandEnvironmentStringsW(L"%SystemRoot%\\INF\\rdpvdd.inf", InfPath, ARRAYSIZE(InfPath)))
        trace("The driver update returned %d\n", pUpdateDriver(NULL, L"RdpVdd_RemoteDisplay", InfPath, 0, &Reboot));
    if (NewDev)
        FreeLibrary(NewDev);
}

static HSWDEVICE
CreateRemoteDisplay(VOID)
{
    static const WCHAR HardwareIds[] = L"RdpVdd_RemoteDisplay\0";
    SW_DEVICE_CREATE_INFO Info = { 0 };
    CREATE_CONTEXT Create = { CreateEventW(NULL, TRUE, FALSE, NULL), E_PENDING };
    HSWDEVICE SwDevice = NULL;
    BOOL Created = FALSE;

    ok(Create.Event != NULL, "CreateEventW failed with %lu\n", GetLastError());
    if (!Create.Event)
        return NULL;
    Info.cbSize = sizeof(Info);
    Info.pszInstanceId = L"CursorDisplayChange";
    Info.pszzHardwareIds = HardwareIds;
    Info.pszzCompatibleIds = HardwareIds;
    Info.CapabilityFlags = SWDeviceCapabilitiesRemovable | SWDeviceCapabilitiesSilentInstall |
                           SWDeviceCapabilitiesDriverRequired;
    Info.pszDeviceDescription = L"LiberNT cursor display test";
    if (SUCCEEDED(SwDeviceCreate(L"LiberNTDisplayTest", L"HTREE\\ROOT\\0", &Info, 0, NULL, CreateCallback, &Create,
                                 &SwDevice)))
    {
        Created = WaitForSingleObject(Create.Event, CREATE_LIMIT) == WAIT_OBJECT_0 && SUCCEEDED(Create.Result);
        if (Created)
            InstallRemoteDisplayDriver();
        else
            trace("The remote display was not created, 0x%08lx\n", Create.Result);
    }
    if (SwDevice && !Created)
    {
        /* This waits for a callback that is still running */
        SwDeviceClose(SwDevice);
        SwDevice = NULL;
    }
    CloseHandle(Create.Event);
    return SwDevice;
}

static BOOL
HasHardwarePointer(VOID)
{
    LONG Hardware = 0;
    HDC Dc = GetDC(NULL);
    BOOL Known = ExtEscape(Dc, CDD_ESCAPE_HW_POINTER, 0, NULL, sizeof(Hardware), (PSTR)&Hardware) > 0;

    ReleaseDC(NULL, Dc);
    return Known && Hardware != 0;
}

static ULONG
CountPointerShapes(VOID)
{
    DXGK_PRESENT_STATS Stats = { 0 };
    HDC Dc = GetDC(NULL);

    ok(ExtEscape(Dc, CDD_ESCAPE_PRESENT_STATS, 0, NULL, sizeof(Stats), (PSTR)&Stats) > 0, "No pointer counters\n");
    ReleaseDC(NULL, Dc);
    return Stats.PointerShapeCalls;
}

static DWORD WINAPI
ChangeModeThread(
    _In_ PVOID Parameter)
{
    return (DWORD)ChangeDisplaySettingsExW(NULL, Parameter, NULL, 0, NULL);
}

static LONG
ChangeModeFromAnotherThread(
    _In_ DEVMODEW *Mode)
{
    DWORD Result = (DWORD)DISP_CHANGE_FAILED, Wait;
    HANDLE Thread = CreateThread(NULL, 0, ChangeModeThread, Mode, 0, NULL);

    ok(Thread != NULL, "CreateThread failed with %lu\n", GetLastError());
    if (!Thread)
        return DISP_CHANGE_FAILED;
    while ((Wait = MsgWaitForMultipleObjects(1, &Thread, FALSE, CHANGE_LIMIT, QS_ALLINPUT)) == WAIT_OBJECT_0 + 1)
        PumpMessages();
    ok_long(Wait, WAIT_OBJECT_0);
    if (Wait == WAIT_OBJECT_0)
        GetExitCodeThread(Thread, &Result);
    CloseHandle(Thread);
    return (LONG)Result;
}

/* The driver names its new mode and the system changes the desktop to it */
static LONG
ResizeRemoteDisplay(
    _In_ const DEVMODEW *Mode)
{
    RDPVDD_ESCAPE Request = { RDPVDD_ESCAPE_SET_MODE, Mode->dmPelsWidth, Mode->dmPelsHeight };
    NTSTATUS (APIENTRY *pOpenAdapter)(D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME *);
    NTSTATUS (APIENTRY *pEscape)(const D3DKMT_ESCAPE *);
    NTSTATUS (APIENTRY *pCloseAdapter)(const D3DKMT_CLOSEADAPTER *);
    D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME Open = { 0 };
    MONITORINFOEXW Monitor;
    D3DKMT_ESCAPE Escape = { 0 };
    D3DKMT_CLOSEADAPTER Close;
    HMODULE Gdi = GetModuleHandleW(L"gdi32.dll");
    POINT Origin = { 0, 0 };
    NTSTATUS Status;

    pOpenAdapter = (PVOID)GetProcAddress(Gdi, "D3DKMTOpenAdapterFromGdiDisplayName");
    pEscape = (PVOID)GetProcAddress(Gdi, "D3DKMTEscape");
    pCloseAdapter = (PVOID)GetProcAddress(Gdi, "D3DKMTCloseAdapter");
    ok(pOpenAdapter && pEscape && pCloseAdapter, "No D3DKMT functions\n");
    if (!pOpenAdapter || !pEscape || !pCloseAdapter)
        return DISP_CHANGE_FAILED;

    Monitor.cbSize = sizeof(Monitor);
    ok(GetMonitorInfoW(MonitorFromPoint(Origin, MONITOR_DEFAULTTOPRIMARY), (LPMONITORINFO)&Monitor),
       "GetMonitorInfoW failed with %lu\n", GetLastError());
    lstrcpynW(Open.DeviceName, Monitor.szDevice, ARRAYSIZE(Open.DeviceName));
    Status = pOpenAdapter(&Open);
    ok_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return DISP_CHANGE_FAILED;

    DisplayChanged = FALSE;
    Escape.hAdapter = Open.hAdapter;
    Escape.Type = D3DKMT_ESCAPE_DRIVERPRIVATE;
    Escape.pPrivateDriverData = &Request;
    Escape.PrivateDriverDataSize = sizeof(Request);
    Status = pEscape(&Escape);
    ok_hex(Status, STATUS_SUCCESS);
    Close.hAdapter = Open.hAdapter;
    ok_hex(pCloseAdapter(&Close), STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return DISP_CHANGE_FAILED;
    PumpMessages();
    while (!DisplayChanged && MsgWaitForMultipleObjects(0, NULL, FALSE, CHANGE_LIMIT, QS_ALLINPUT) == WAIT_OBJECT_0)
        PumpMessages();
    ok(DisplayChanged, "The display change was not announced\n");
    return DisplayChanged ? DISP_CHANGE_SUCCESSFUL : DISP_CHANGE_FAILED;
}

static BOOL
FindOtherMode(
    _In_ const DEVMODEW *Current,
    _Out_ DEVMODEW *Other)
{
    ULONG Index;

    ZeroMemory(Other, sizeof(*Other));
    Other->dmSize = sizeof(*Other);
    for (Index = 0; EnumDisplaySettingsW(NULL, Index, Other); Index++)
    {
        if (Other->dmBitsPerPel == Current->dmBitsPerPel && Other->dmPelsWidth >= 400 && Other->dmPelsHeight >= 400 &&
            (Other->dmPelsWidth != Current->dmPelsWidth || Other->dmPelsHeight != Current->dmPelsHeight))
        {
            return TRUE;
        }
    }
    return FALSE;
}

static VOID
TestModeChange(
    _In_ HCURSOR Cursor,
    _In_ DEVMODEW *Mode,
    _In_ BOOL Remote)
{
    CURSORINFO Info = { sizeof(Info) };
    ULONG Before, After;

    ok(SetCursorPos(100, 100) && SetCursorPos(120, 120), "SetCursorPos failed with %lu\n", GetLastError());
    PumpMessages();
    SetCursor(Cursor);
    ok(GetCursorInfo(&Info), "GetCursorInfo failed with %lu\n", GetLastError());
    ok(Info.flags == CURSOR_SHOWING && Info.hCursor == Cursor, "Cursor %p with flags 0x%lx before the change, expected %p\n",
       Info.hCursor, Info.flags, Cursor);

    Before = CountPointerShapes();
    ok_long(Remote ? ResizeRemoteDisplay(Mode) : ChangeModeFromAnotherThread(Mode), DISP_CHANGE_SUCCESSFUL);
    After = CountPointerShapes();
    ok_int(GetSystemMetrics(SM_CXSCREEN), (INT)Mode->dmPelsWidth);
    ok_int(GetSystemMetrics(SM_CYSCREEN), (INT)Mode->dmPelsHeight);
    ok(After != Before, "The display was not given the cursor for %lux%lu, %lu shapes set\n",
       Mode->dmPelsWidth, Mode->dmPelsHeight, After);

    Info.cbSize = sizeof(Info);
    ok(GetCursorInfo(&Info), "GetCursorInfo failed with %lu\n", GetLastError());
    ok(Info.flags == CURSOR_SHOWING && Info.hCursor != NULL, "Cursor %p with flags 0x%lx after the change\n",
       Info.hCursor, Info.flags);
}

static VOID
TestModeChanges(
    _In_ HCURSOR Cursor,
    _In_ BOOL Remote)
{
    DEVMODEW Mode = { 0 }, Other;

    if (!HasHardwarePointer())
    {
        skip("No hardware pointer\n");
        return;
    }
    Mode.dmSize = sizeof(Mode);
    ok(EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &Mode), "No current settings\n");
    if (Remote)
    {
        Other = Mode;
        Other.dmPelsWidth = 800;
        Other.dmPelsHeight = 600;
        ok(Mode.dmPelsWidth != Other.dmPelsWidth, "The remote display starts with the mode to change to\n");
    }
    else if (!FindOtherMode(&Mode, &Other))
    {
        skip("The display has the single mode %lux%lu\n", Mode.dmPelsWidth, Mode.dmPelsHeight);
        return;
    }
    TestModeChange(Cursor, &Other, Remote);
    TestModeChange(Cursor, &Mode, Remote);
}

START_TEST(CursorDisplayChange)
{
    WNDCLASSW Class = { 0 };
    DISPLAY_TOPOLOGY Topology = { 0 };
    HSWDEVICE SwDevice = NULL;
    BOOL Moved = FALSE;
    HWND Window;

    Class.lpfnWndProc = WindowProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hCursor = LoadCursorW(NULL, (PCWSTR)IDC_CROSS);
    Class.lpszClassName = L"CursorDisplayChange";
    RegisterClassW(&Class);
    Window = CreateWindowExW(WS_EX_TOPMOST, Class.lpszClassName, L"", WS_POPUP | WS_VISIBLE, 0, 0, 400, 400,
                             NULL, NULL, Class.hInstance, NULL);
    ok(Window != NULL, "CreateWindowExW failed with %lu\n", GetLastError());
    if (!Window)
        return;
    PumpMessages();

    if (!HasHardwarePointer())
    {
        if (SaveTopology(&Topology))
            SwDevice = CreateRemoteDisplay();
        Moved = SwDevice != NULL &&
                SetDisplayConfig(0, NULL, 0, NULL, SDC_APPLY | SDC_TOPOLOGY_EXTERNAL) == ERROR_SUCCESS;
        PumpMessages();
    }
    TestModeChanges(Class.hCursor, Moved);

    if (Moved && Topology.PathCount == 1)
        ok_long(SetDisplayConfig(0, NULL, 0, NULL, SDC_APPLY | SDC_TOPOLOGY_INTERNAL), ERROR_SUCCESS);
    else if (Moved)
        ok_long(SetDisplayConfig(Topology.PathCount, Topology.Paths, Topology.ModeCount, Topology.Modes,
                                 SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_ALLOW_CHANGES), ERROR_SUCCESS);
    if (SwDevice)
        SwDeviceClose(SwDevice);
    FreeTopology(&Topology);
    DestroyWindow(Window);
}
