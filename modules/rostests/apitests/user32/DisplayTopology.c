/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test moving the desktop between display adapters with SetDisplayConfig topologies
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"
#include <winreg.h>
#include <cfgmgr32.h>
#include <swdevice.h>

#define MAX_TEST_DEVICES 16
#define REMOTE_HARDWARE_ID L"RdpVdd_RemoteDisplay"

static LONG DisplayChanges;

static LRESULT CALLBACK
WatchProc(
    _In_ HWND hWnd,
    _In_ UINT uMsg,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    if (uMsg == WM_DISPLAYCHANGE)
        InterlockedIncrement(&DisplayChanges);
    return DefWindowProcW(hWnd, uMsg, wParam, lParam);
}

static VOID
PumpFor(
    _In_ DWORD Milliseconds)
{
    DWORD Start = GetTickCount();
    MSG Msg;

    do
    {
        while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Msg);
        Sleep(10);
    } while (GetTickCount() - Start < Milliseconds);
}

static VOID WINAPI
CreateCallback(
    _In_ HSWDEVICE hSwDevice,
    _In_ HRESULT CreateResult,
    _In_opt_ PVOID pContext,
    _In_opt_ PCWSTR pszDeviceInstanceId)
{
    UNREFERENCED_PARAMETER(hSwDevice);
    UNREFERENCED_PARAMETER(CreateResult);
    UNREFERENCED_PARAMETER(pszDeviceInstanceId);
    SetEvent(pContext);
}

static BOOL
FindDevice(
    _In_opt_ PCWSTR DeviceName,
    _In_ BOOL Primary,
    _In_ BOOL Other,
    _Out_ PDISPLAY_DEVICEW Found)
{
    DISPLAY_DEVICEW Device;
    ULONG Index;

    for (Index = 0; Index < MAX_TEST_DEVICES; Index++)
    {
        ZeroMemory(&Device, sizeof(Device));
        Device.cb = sizeof(Device);
        if (!EnumDisplayDevicesW(NULL, Index, &Device, 0))
            break;
        if (Device.StateFlags & DISPLAY_DEVICE_MIRRORING_DRIVER)
            continue;
        if (DeviceName && (lstrcmpiW(Device.DeviceName, DeviceName) == 0) == Other)
            continue;
        if (Primary && !(Device.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE))
            continue;
        *Found = Device;
        return TRUE;
    }
    return FALSE;
}

static ULONG
CountDevices(VOID)
{
    DISPLAY_DEVICEW Device;
    ULONG Index, Count = 0;

    for (Index = 0; Index < MAX_TEST_DEVICES; Index++)
    {
        ZeroMemory(&Device, sizeof(Device));
        Device.cb = sizeof(Device);
        if (!EnumDisplayDevicesW(NULL, Index, &Device, 0))
            break;
        if (!(Device.StateFlags & DISPLAY_DEVICE_MIRRORING_DRIVER))
            Count++;
    }
    return Count;
}

static BOOL
WaitForPrimary(
    _In_ PCWSTR DeviceName,
    _Out_ PDISPLAY_DEVICEW Found)
{
    DWORD Start = GetTickCount();

    for (;;)
    {
        if (FindDevice(DeviceName, TRUE, FALSE, Found))
            return TRUE;
        if (GetTickCount() - Start > 15000)
            return FALSE;
        PumpFor(100);
    }
}

static HSWDEVICE
CreateRemoteDisplay(
    _Out_ PDISPLAY_DEVICEW Remote)
{
    static const WCHAR HardwareIds[] = REMOTE_HARDWARE_ID L"\0";
    SW_DEVICE_CREATE_INFO Info = { 0 };
    HSWDEVICE SwDevice = NULL;
    DISPLAY_DEVICEW Device;
    HANDLE Event;
    DWORD Start;
    ULONG Index;

    Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    Info.cbSize = sizeof(Info);
    Info.pszInstanceId = L"DisplayTopology";
    Info.pszzHardwareIds = HardwareIds;
    Info.pszzCompatibleIds = HardwareIds;
    Info.CapabilityFlags = SWDeviceCapabilitiesRemovable | SWDeviceCapabilitiesSilentInstall |
                           SWDeviceCapabilitiesDriverRequired;
    Info.pszDeviceDescription = L"LiberNT display topology test";
    if (FAILED(SwDeviceCreate(L"LiberNTDisplayTest", L"HTREE\\ROOT\\0", &Info, 0, NULL, CreateCallback, Event,
                              &SwDevice)) ||
        WaitForSingleObject(Event, 15000) != WAIT_OBJECT_0)
    {
        CloseHandle(Event);
        if (SwDevice)
            SwDeviceClose(SwDevice);
        return NULL;
    }
    CloseHandle(Event);

    for (Start = GetTickCount(); GetTickCount() - Start < 15000; PumpFor(100))
    {
        for (Index = 0; Index < MAX_TEST_DEVICES; Index++)
        {
            ZeroMemory(&Device, sizeof(Device));
            Device.cb = sizeof(Device);
            if (!EnumDisplayDevicesW(NULL, Index, &Device, 0))
                break;
            if (!lstrcmpiW(Device.DeviceID, REMOTE_HARDWARE_ID))
            {
                *Remote = Device;
                return SwDevice;
            }
        }
    }
    SwDeviceClose(SwDevice);
    return NULL;
}

static VOID
TestOneDisplay(VOID)
{
    ok_long(SetDisplayConfig(0, NULL, 0, NULL, SDC_VALIDATE | SDC_TOPOLOGY_INTERNAL), ERROR_SUCCESS);
    ok_long(SetDisplayConfig(0, NULL, 0, NULL, SDC_VALIDATE | SDC_TOPOLOGY_EXTERNAL), ERROR_GEN_FAILURE);
    ok_long(SetDisplayConfig(0, NULL, 0, NULL, SDC_VALIDATE | SDC_TOPOLOGY_CLONE), ERROR_GEN_FAILURE);
    ok_long(SetDisplayConfig(0, NULL, 0, NULL, SDC_VALIDATE | SDC_TOPOLOGY_EXTEND), ERROR_GEN_FAILURE);
    ok_long(SetDisplayConfig(0, NULL, 0, NULL, SDC_APPLY | SDC_TOPOLOGY_INTERNAL), ERROR_SUCCESS);
}

static ULONG
CountConnectedTargets(VOID);

static VOID
TestMove(
    _In_ PDISPLAY_DEVICEW Internal,
    _In_ PDISPLAY_DEVICEW External,
    _In_opt_ HSWDEVICE SwDevice)
{
    const INT Externals = SwDevice ? 1 : (INT)CountConnectedTargets() - 1;
    DISPLAY_DEVICEW Device;
    DEVMODEW Before, Mode;
    LONG Result;

    ZeroMemory(&Before, sizeof(Before));
    Before.dmSize = sizeof(Before);
    ok(EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &Before), "EnumDisplaySettingsW failed\n");

    ok_long(SetDisplayConfig(0, NULL, 0, NULL, SDC_VALIDATE | SDC_TOPOLOGY_EXTERNAL), ERROR_SUCCESS);
    PumpFor(500);
    InterlockedExchange(&DisplayChanges, 0);
    Result = SetDisplayConfig(0, NULL, 0, NULL, SDC_APPLY | SDC_TOPOLOGY_EXTERNAL);
    ok_long(Result, ERROR_SUCCESS);
    if (Result != ERROR_SUCCESS)
        return;
    ok(WaitForPrimary(External->DeviceName, &Device), "%ls did not become the primary\n", External->DeviceName);
    PumpFor(2000);
    ok_long(DisplayChanges, 1);
    ok((Device.StateFlags & (DISPLAY_DEVICE_ATTACHED_TO_DESKTOP | DISPLAY_DEVICE_PRIMARY_DEVICE)) ==
       (DISPLAY_DEVICE_ATTACHED_TO_DESKTOP | DISPLAY_DEVICE_PRIMARY_DEVICE),
       "%ls has flags 0x%lx\n", Device.DeviceName, Device.StateFlags);
    ok(FindDevice(Internal->DeviceName, FALSE, FALSE, &Device) &&
       !(Device.StateFlags & (DISPLAY_DEVICE_ATTACHED_TO_DESKTOP | DISPLAY_DEVICE_PRIMARY_DEVICE)),
       "%ls has flags 0x%lx\n", Internal->DeviceName, Device.StateFlags);
    ok_int(GetSystemMetrics(SM_CMONITORS), Externals);
    ZeroMemory(&Mode, sizeof(Mode));
    Mode.dmSize = sizeof(Mode);
    ok(EnumDisplaySettingsW(External->DeviceName, ENUM_CURRENT_SETTINGS, &Mode) &&
       GetSystemMetrics(SM_CXSCREEN) == (INT)Mode.dmPelsWidth && GetSystemMetrics(SM_CYSCREEN) == (INT)Mode.dmPelsHeight,
       "Screen %dx%d, %ls %lux%lu\n", GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN),
       External->DeviceName, Mode.dmPelsWidth, Mode.dmPelsHeight);
    ZeroMemory(&Mode, sizeof(Mode));
    Mode.dmSize = sizeof(Mode);
    ok(!EnumDisplaySettingsW(Internal->DeviceName, ENUM_CURRENT_SETTINGS, &Mode),
       "%ls still has a current mode %lux%lu\n", Internal->DeviceName, Mode.dmPelsWidth, Mode.dmPelsHeight);

    InterlockedExchange(&DisplayChanges, 0);
    ok_long(SetDisplayConfig(0, NULL, 0, NULL, SDC_APPLY | SDC_TOPOLOGY_EXTERNAL), ERROR_SUCCESS);
    PumpFor(1500);
    ok_long(DisplayChanges, 0);

    InterlockedExchange(&DisplayChanges, 0);
    ok_long(SetDisplayConfig(0, NULL, 0, NULL, SDC_APPLY | SDC_TOPOLOGY_INTERNAL), ERROR_SUCCESS);
    ok(WaitForPrimary(Internal->DeviceName, &Device), "%ls did not come back as the primary\n", Internal->DeviceName);
    PumpFor(2000);
    ok_long(DisplayChanges, 1);
    ok(FindDevice(External->DeviceName, FALSE, FALSE, &Device) &&
       !(Device.StateFlags & (DISPLAY_DEVICE_ATTACHED_TO_DESKTOP | DISPLAY_DEVICE_PRIMARY_DEVICE)),
       "%ls has flags 0x%lx\n", External->DeviceName, Device.StateFlags);
    ok(GetSystemMetrics(SM_CXSCREEN) == (INT)Before.dmPelsWidth && GetSystemMetrics(SM_CYSCREEN) == (INT)Before.dmPelsHeight,
       "Screen %dx%d, was %lux%lu\n", GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN),
       Before.dmPelsWidth, Before.dmPelsHeight);

    if (!SwDevice)
        return;

    ok_long(SetDisplayConfig(0, NULL, 0, NULL, SDC_APPLY | SDC_TOPOLOGY_EXTERNAL), ERROR_SUCCESS);
    ok(WaitForPrimary(External->DeviceName, &Device), "%ls did not become the primary\n", External->DeviceName);
    PumpFor(1000);
    InterlockedExchange(&DisplayChanges, 0);
    SwDeviceClose(SwDevice);
    ok(WaitForPrimary(Internal->DeviceName, &Device), "The desktop did not leave the removed %ls\n", External->DeviceName);
    ok(Device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP, "%ls has flags 0x%lx\n", Device.DeviceName, Device.StateFlags);
    PumpFor(2000);
    ok_long(DisplayChanges, 1);
    ok(!FindDevice(External->DeviceName, FALSE, FALSE, &Device), "The removed %ls is still listed\n", External->DeviceName);
    ok(GetSystemMetrics(SM_CXSCREEN) == (INT)Before.dmPelsWidth && GetSystemMetrics(SM_CYSCREEN) == (INT)Before.dmPelsHeight,
       "Screen %dx%d, was %lux%lu\n", GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN),
       Before.dmPelsWidth, Before.dmPelsHeight);
}

static ULONG
CountAttached(VOID)
{
    DISPLAY_DEVICEW Device;
    ULONG Index, Count = 0;

    for (Index = 0; Index < MAX_TEST_DEVICES; Index++)
    {
        ZeroMemory(&Device, sizeof(Device));
        Device.cb = sizeof(Device);
        if (!EnumDisplayDevicesW(NULL, Index, &Device, 0))
            break;
        Count += (Device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) != 0;
    }
    return Count;
}

/* A display can be listed while nothing is connected to it, and then there is nothing to extend the desktop to */
static ULONG
CountConnectedTargets(VOID)
{
    DISPLAYCONFIG_PATH_INFO *Paths;
    DISPLAYCONFIG_MODE_INFO *Modes;
    UINT32 PathCount = 0, ModeCount = 0, Path, Other;
    ULONG Count = 0;

    if (GetDisplayConfigBufferSizes(QDC_ALL_PATHS, &PathCount, &ModeCount) != ERROR_SUCCESS)
        return 0;
    Paths = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (PathCount + 1) * sizeof(*Paths));
    Modes = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (ModeCount + 1) * sizeof(*Modes));
    if (Paths && Modes && QueryDisplayConfig(QDC_ALL_PATHS, &PathCount, Paths, &ModeCount, Modes, NULL) == ERROR_SUCCESS)
    {
        for (Path = 0; Path < PathCount; Path++)
        {
            const DISPLAYCONFIG_PATH_TARGET_INFO *Target = &Paths[Path].targetInfo;

            for (Other = 0; Other < Path; Other++)
            {
                if (Paths[Other].targetInfo.targetAvailable && Paths[Other].targetInfo.id == Target->id &&
                    Paths[Other].targetInfo.adapterId.LowPart == Target->adapterId.LowPart &&
                    Paths[Other].targetInfo.adapterId.HighPart == Target->adapterId.HighPart)
                {
                    break;
                }
            }
            Count += Target->targetAvailable && Other == Path;
        }
    }
    HeapFree(GetProcessHeap(), 0, Paths);
    HeapFree(GetProcessHeap(), 0, Modes);
    return Count;
}

/* Both displays show the same part of the desktop */
static BOOL
AllDisplaysHaveSize(ULONG Width, ULONG Height)
{
    DISPLAY_DEVICEW Device;
    DEVMODEW Mode;
    ULONG Index;

    for (Index = 0; Index < MAX_TEST_DEVICES; Index++)
    {
        ZeroMemory(&Device, sizeof(Device));
        Device.cb = sizeof(Device);
        if (!EnumDisplayDevicesW(NULL, Index, &Device, 0))
            break;
        if (!(Device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP))
            continue;
        ZeroMemory(&Mode, sizeof(Mode));
        Mode.dmSize = sizeof(Mode);
        if (!EnumDisplaySettingsW(Device.DeviceName, ENUM_CURRENT_SETTINGS, &Mode) || Mode.dmPelsWidth != Width ||
            Mode.dmPelsHeight != Height || Mode.dmPosition.x != 0 || Mode.dmPosition.y != 0)
        {
            return FALSE;
        }
    }
    return TRUE;
}

/* Going back to the stored settings keeps the duplicates only if no display has another size or place stored */
static BOOL
StoresOtherLayout(const DEVMODEW *Current)
{
    DISPLAY_DEVICEW Device;
    DEVMODEW Mode;
    ULONG Index;

    for (Index = 0; Index < MAX_TEST_DEVICES; Index++)
    {
        ZeroMemory(&Device, sizeof(Device));
        Device.cb = sizeof(Device);
        if (!EnumDisplayDevicesW(NULL, Index, &Device, 0))
            break;
        ZeroMemory(&Mode, sizeof(Mode));
        Mode.dmSize = sizeof(Mode);
        if ((Device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) &&
            EnumDisplaySettingsW(Device.DeviceName, ENUM_REGISTRY_SETTINGS, &Mode) && Mode.dmPelsWidth != 0 &&
            (Mode.dmPelsWidth != Current->dmPelsWidth || Mode.dmPelsHeight != Current->dmPelsHeight ||
             Mode.dmPosition.x != 0 || Mode.dmPosition.y != 0))
        {
            return TRUE;
        }
    }
    return FALSE;
}

static VOID
TestDuplicates(VOID)
{
    DEVMODEW Before, Mode;
    LONG Result;

    ZeroMemory(&Before, sizeof(Before));
    Before.dmSize = sizeof(Before);
    ok(EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &Before), "the main display has no current mode\n");
    if (CountAttached() < 2 || !AllDisplaysHaveSize(Before.dmPelsWidth, Before.dmPelsHeight) ||
        (Before.dmPelsWidth == 800 && Before.dmPelsHeight == 600))
    {
        skip("no duplicated displays\n");
        return;
    }
    ZeroMemory(&Mode, sizeof(Mode));
    Mode.dmSize = sizeof(Mode);
    Mode.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT;
    Mode.dmPelsWidth = 800;
    Mode.dmPelsHeight = 600;
    Result = ChangeDisplaySettingsExW(NULL, &Mode, NULL, 0, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "800x600 returned %ld\n", Result);
    ok(AllDisplaysHaveSize(800, 600), "the duplicated displays have different sizes after a mode change\n");
    Mode.dmPelsWidth = Before.dmPelsWidth;
    Mode.dmPelsHeight = Before.dmPelsHeight;
    Result = ChangeDisplaySettingsExW(NULL, StoresOtherLayout(&Before) ? &Mode : NULL, NULL, 0, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "going back returned %ld\n", Result);
    ok(AllDisplaysHaveSize(Before.dmPelsWidth, Before.dmPelsHeight), "the duplicated displays have different sizes after going back\n");
}

static BOOL
ListsSize(
    _In_ PCWSTR DeviceName,
    _In_ ULONG Width,
    _In_ ULONG Height)
{
    DEVMODEW Mode;
    ULONG Index;

    for (Index = 0;; Index++)
    {
        ZeroMemory(&Mode, sizeof(Mode));
        Mode.dmSize = sizeof(Mode);
        if (!EnumDisplaySettingsW(DeviceName, Index, &Mode))
            return FALSE;
        if (Mode.dmPelsWidth == Width && Mode.dmPelsHeight == Height)
            return TRUE;
    }
}

/* A device context of one display draws on its part of the desktop, up to the last pixel */
static VOID
TestDrawOnDisplay(
    _In_ PCWSTR DeviceName,
    _In_ INT Width,
    _In_ INT Height)
{
    HDC hdc = CreateDCW(DeviceName, NULL, NULL, NULL);

    ok(hdc != NULL, "no device context of %ls\n", DeviceName);
    if (hdc == NULL)
        return;
    ok(GetDeviceCaps(hdc, HORZRES) == Width && GetDeviceCaps(hdc, VERTRES) == Height, "%ls is %dx%d\n", DeviceName,
       GetDeviceCaps(hdc, HORZRES), GetDeviceCaps(hdc, VERTRES));
    ok(PatBlt(hdc, Width - 64, Height - 64, 64, 64, WHITENESS), "PatBlt on %ls failed\n", DeviceName);
    ok(BitBlt(hdc, Width - 32, Height - 32, 32, 32, hdc, 0, 0, SRCCOPY), "BitBlt on %ls failed\n", DeviceName);
    ok(GetPixel(hdc, Width - 1, Height - 1) != CLR_INVALID, "the last pixel of %ls cannot be read\n", DeviceName);
    DeleteDC(hdc);
}

/* A duplicated display that lacks the size of the desktop shows it scaled, and has a mode of its own without it */
static VOID
TestScaledDuplicate(
    _In_ PDISPLAY_DEVICEW Internal,
    _In_ PDISPLAY_DEVICEW External)
{
    DEVMODEW Before, Mode, Larger, Own;
    POINT Point = { 0, 0 };
    BOOL Found = FALSE;
    ULONG Index, Round;
    LONG Result;

    ZeroMemory(&Before, sizeof(Before));
    Before.dmSize = sizeof(Before);
    ok(EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &Before), "the main display has no current mode\n");
    for (Index = 0; !Found; Index++)
    {
        ZeroMemory(&Larger, sizeof(Larger));
        Larger.dmSize = sizeof(Larger);
        if (!EnumDisplaySettingsW(Internal->DeviceName, Index, &Larger))
            break;
        Found = Larger.dmBitsPerPel == 32 && Larger.dmPelsWidth >= 1280 &&
                !ListsSize(External->DeviceName, Larger.dmPelsWidth, Larger.dmPelsHeight);
    }
    if (!Found)
    {
        skip("the second display has every size of the main one\n");
        return;
    }

    ok_long(SetDisplayConfig(0, NULL, 0, NULL, SDC_APPLY | SDC_TOPOLOGY_EXTEND), ERROR_SUCCESS);
    ZeroMemory(&Own, sizeof(Own));
    Own.dmSize = sizeof(Own);
    ok(EnumDisplaySettingsW(External->DeviceName, ENUM_CURRENT_SETTINGS, &Own), "the second display has no mode of its own\n");
    ok_long(SetDisplayConfig(0, NULL, 0, NULL, SDC_APPLY | SDC_TOPOLOGY_INTERNAL), ERROR_SUCCESS);

    for (Round = 0; Round < 2; Round++)
    {
        Result = SetDisplayConfig(0, NULL, 0, NULL, SDC_APPLY | SDC_TOPOLOGY_CLONE);
        ok(Result == ERROR_SUCCESS, "round %lu: duplicating returned %ld\n", Round, Result);
        ok(CountAttached() >= 2, "round %lu: %lu displays are duplicated\n", Round, CountAttached());
        Larger.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT;
        Result = ChangeDisplaySettingsExW(NULL, &Larger, NULL, 0, NULL);
        ok(Result == DISP_CHANGE_SUCCESSFUL, "round %lu: %lux%lu returned %ld\n", Round, Larger.dmPelsWidth, Larger.dmPelsHeight, Result);
        ok(AllDisplaysHaveSize(Larger.dmPelsWidth, Larger.dmPelsHeight), "round %lu: a display does not show the %lux%lu desktop\n",
           Round, Larger.dmPelsWidth, Larger.dmPelsHeight);
        ok(GetSystemMetrics(SM_CXVIRTUALSCREEN) == (INT)Larger.dmPelsWidth &&
           GetSystemMetrics(SM_CYVIRTUALSCREEN) == (INT)Larger.dmPelsHeight, "round %lu: the desktop is %dx%d\n", Round,
           GetSystemMetrics(SM_CXVIRTUALSCREEN), GetSystemMetrics(SM_CYVIRTUALSCREEN));
        ok(SetCursorPos(Larger.dmPelsWidth - 1, Larger.dmPelsHeight - 1) && GetCursorPos(&Point) &&
           Point.x == (LONG)Larger.dmPelsWidth - 1 && Point.y == (LONG)Larger.dmPelsHeight - 1,
           "round %lu: the pointer is at (%ld,%ld)\n", Round, Point.x, Point.y);
        TestDrawOnDisplay(External->DeviceName, Larger.dmPelsWidth, Larger.dmPelsHeight);

        Result = SetDisplayConfig(0, NULL, 0, NULL, SDC_APPLY | (Round == 0 ? SDC_TOPOLOGY_EXTERNAL : SDC_TOPOLOGY_EXTEND));
        ok(Result == ERROR_SUCCESS, "round %lu: ending the duplicates returned %ld\n", Round, Result);
        ZeroMemory(&Mode, sizeof(Mode));
        Mode.dmSize = sizeof(Mode);
        ok(EnumDisplaySettingsW(External->DeviceName, ENUM_CURRENT_SETTINGS, &Mode), "round %lu: the second display has no mode\n", Round);
        ok(ListsSize(External->DeviceName, Mode.dmPelsWidth, Mode.dmPelsHeight), "round %lu: the second display is left at %lux%lu\n",
           Round, Mode.dmPelsWidth, Mode.dmPelsHeight);
        ok(Mode.dmPelsWidth == Own.dmPelsWidth && Mode.dmPelsHeight == Own.dmPelsHeight,
           "round %lu: the second display came back at %lux%lu, it had %lux%lu before\n", Round, Mode.dmPelsWidth,
           Mode.dmPelsHeight, Own.dmPelsWidth, Own.dmPelsHeight);
        Result = SetDisplayConfig(0, NULL, 0, NULL, SDC_APPLY | SDC_TOPOLOGY_INTERNAL);
        ok(Result == ERROR_SUCCESS, "round %lu: the main display alone returned %ld\n", Round, Result);
    }
    Before.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT;
    Result = ChangeDisplaySettingsExW(NULL, &Before, NULL, 0, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "going back to %lux%lu returned %ld\n", Before.dmPelsWidth, Before.dmPelsHeight, Result);
}

/* The displays of the last layout chosen come back, not one that only left for the session */
static VOID
TestStoredLayout(
    _In_ PDISPLAY_DEVICEW External)
{
    DEVMODEW Off;
    LONG Result;
    ULONG Attached;

    ok_long(SetDisplayConfig(0, NULL, 0, NULL, SDC_APPLY | SDC_TOPOLOGY_INTERNAL), ERROR_SUCCESS);
    Result = ChangeDisplaySettingsExW(NULL, NULL, NULL, 0, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "putting one stored display back returned %ld\n", Result);
    ok(CountAttached() == 1, "%lu displays are back on a desktop of one\n", CountAttached());

    ok_long(SetDisplayConfig(0, NULL, 0, NULL, SDC_APPLY | SDC_TOPOLOGY_EXTEND), ERROR_SUCCESS);
    Attached = CountAttached();
    ok(Attached >= 2, "%lu displays extend the desktop\n", Attached);
    ZeroMemory(&Off, sizeof(Off));
    Off.dmSize = sizeof(Off);
    Off.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_POSITION;
    Result = ChangeDisplaySettingsExW(External->DeviceName, &Off, NULL, 0, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "turning the second display off returned %ld\n", Result);
    ok(CountAttached() == Attached - 1, "%lu of %lu displays are left\n", CountAttached(), Attached);
    Result = ChangeDisplaySettingsExW(NULL, NULL, NULL, 0, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "putting the stored displays back returned %ld\n", Result);
    ok(CountAttached() == Attached, "%lu of %lu displays are back on the desktop\n", CountAttached(), Attached);
}

static VOID
TestSpanning(
    _In_ PDISPLAY_DEVICEW Internal,
    _In_ PDISPLAY_DEVICEW External)
{
    static const UINT32 Order[] = { SDC_TOPOLOGY_EXTEND, SDC_TOPOLOGY_INTERNAL, SDC_TOPOLOGY_CLONE, SDC_TOPOLOGY_EXTEND,
                                    SDC_TOPOLOGY_EXTERNAL, SDC_TOPOLOGY_INTERNAL, SDC_TOPOLOGY_EXTEND, SDC_TOPOLOGY_CLONE,
                                    SDC_TOPOLOGY_EXTERNAL, SDC_TOPOLOGY_EXTEND, SDC_TOPOLOGY_INTERNAL };
    DISPLAY_DEVICEW Device;
    DEVMODEW Mode;
    ULONG Index, All = 0, Expected;
    LONG Result;

    for (Index = 0; Index < ARRAYSIZE(Order); Index++)
    {
        ok(SetDisplayConfig(0, NULL, 0, NULL, SDC_VALIDATE | Order[Index]) == ERROR_SUCCESS, "step %lu: topology %#x is refused\n",
           Index, Order[Index]);
        Result = SetDisplayConfig(0, NULL, 0, NULL, SDC_APPLY | Order[Index]);
        ok(Result == ERROR_SUCCESS, "step %lu: topology %#x returned %ld\n", Index, Order[Index], Result);
        if (Result != ERROR_SUCCESS)
            continue;
        if (All == 0)
        {
            All = CountAttached();
            ok(All >= 2, "%lu displays extend the desktop\n", All);
        }
        Expected = Order[Index] == SDC_TOPOLOGY_INTERNAL ? 1 : Order[Index] == SDC_TOPOLOGY_EXTERNAL ? All - 1 : All;
        ok(CountAttached() == Expected, "step %lu: topology %#x left %lu displays on the desktop, not %lu\n",
           Index, Order[Index], CountAttached(), Expected);
        ok(FindDevice(NULL, TRUE, FALSE, &Device) &&
           !lstrcmpiW(Device.DeviceName, Order[Index] == SDC_TOPOLOGY_EXTERNAL ? External->DeviceName : Internal->DeviceName),
           "step %lu: topology %#x made %ls the main display\n", Index, Order[Index], Device.DeviceName);
        ZeroMemory(&Mode, sizeof(Mode));
        Mode.dmSize = sizeof(Mode);
        ok(EnumDisplaySettingsW(NULL, 0, &Mode), "step %lu: the main display lists no modes\n", Index);
        ZeroMemory(&Mode, sizeof(Mode));
        Mode.dmSize = sizeof(Mode);
        ok(EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &Mode), "step %lu: the main display has no current mode\n", Index);
        ok(GetSystemMetrics(SM_CXSCREEN) == (INT)Mode.dmPelsWidth && GetSystemMetrics(SM_CYSCREEN) == (INT)Mode.dmPelsHeight,
           "step %lu: the screen is %dx%d, its mode %lux%lu\n", Index, GetSystemMetrics(SM_CXSCREEN),
           GetSystemMetrics(SM_CYSCREEN), Mode.dmPelsWidth, Mode.dmPelsHeight);
        ok((Expected > 1 && Order[Index] != SDC_TOPOLOGY_CLONE) == (GetSystemMetrics(SM_CXVIRTUALSCREEN) > GetSystemMetrics(SM_CXSCREEN)),
           "step %lu: topology %#x has a desktop %d wide on a screen %d wide\n", Index, Order[Index],
           GetSystemMetrics(SM_CXVIRTUALSCREEN), GetSystemMetrics(SM_CXSCREEN));
    }
}

static HANDLE g_StartChanges;

static DWORD WINAPI
ChangeTopologies(PVOID Failures)
{
    LONG Round, Result;

    WaitForSingleObject(g_StartChanges, INFINITE);
    for (Round = 0; Round < 10; Round++)
    {
        Result = SetDisplayConfig(0, NULL, 0, NULL, SDC_APPLY | ((Round & 1) ? SDC_TOPOLOGY_EXTEND : SDC_TOPOLOGY_INTERNAL));
        if (Result != ERROR_SUCCESS)
            InterlockedIncrement((LONG *)Failures);
    }
    return 0;
}

/* A change that starts while another one runs waits for it */
static void
TestChangesOfTwoThreads(void)
{
    HANDLE Threads[2];
    LONG Failures = 0;
    DWORD Left, Wait;
    MSG Msg;

    g_StartChanges = CreateEventW(NULL, TRUE, FALSE, NULL);
    Threads[0] = CreateThread(NULL, 0, ChangeTopologies, &Failures, 0, NULL);
    Threads[1] = CreateThread(NULL, 0, ChangeTopologies, &Failures, 0, NULL);
    ok(g_StartChanges != NULL && Threads[0] != NULL && Threads[1] != NULL, "no threads: %lu\n", GetLastError());
    SetEvent(g_StartChanges);
    for (Left = 2; Left != 0;)
    {
        Wait = MsgWaitForMultipleObjects(Left, Threads, FALSE, INFINITE, QS_ALLINPUT);
        if (Wait < WAIT_OBJECT_0 + Left)
        {
            CloseHandle(Threads[Wait - WAIT_OBJECT_0]);
            Threads[Wait - WAIT_OBJECT_0] = Threads[--Left];
            continue;
        }
        if (Wait != WAIT_OBJECT_0 + Left)
        {
            ok(0, "waiting returned %lu, error %lu\n", Wait, GetLastError());
            break;
        }
        while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Msg);
    }
    CloseHandle(g_StartChanges);
    ok(Failures == 0, "%ld of 20 changes failed\n", Failures);
    ok_long(SetDisplayConfig(0, NULL, 0, NULL, SDC_APPLY | SDC_TOPOLOGY_EXTEND), ERROR_SUCCESS);
    ok(CountAttached() >= 2, "%lu displays are on the desktop after the changes of two threads\n", CountAttached());
    ok_long(SetDisplayConfig(0, NULL, 0, NULL, SDC_APPLY | SDC_TOPOLOGY_INTERNAL), ERROR_SUCCESS);
}

START_TEST(DisplayTopology)
{
    DISPLAY_DEVICEW Internal, External;
    WNDCLASSW Class = { 0 };
    HSWDEVICE SwDevice = NULL;
    HWND hWatch;

    Class.lpfnWndProc = WatchProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"DisplayTopologyWatch";
    RegisterClassW(&Class);
    hWatch = CreateWindowExW(0, Class.lpszClassName, L"", WS_POPUP, 0, 0, 1, 1, NULL, NULL, Class.hInstance, NULL);
    ok(hWatch != NULL, "CreateWindowExW failed: %lu\n", GetLastError());

    TestDuplicates();
    if (CountDevices() == 1)
        TestOneDisplay();
    else
        skip("%lu display devices\n", CountDevices());

    ok_long(SetDisplayConfig(0, NULL, 0, NULL, SDC_APPLY | SDC_TOPOLOGY_INTERNAL), ERROR_SUCCESS);
    PumpFor(1000);
    if (!FindDevice(NULL, TRUE, FALSE, &Internal))
    {
        skip("No primary display device\n");
        goto done;
    }
    if (FindDevice(Internal.DeviceName, FALSE, TRUE, &External))
    {
        if (CountConnectedTargets() < 2)
        {
            skip("%ls is listed, but only %lu targets are connected\n", External.DeviceName, CountConnectedTargets());
            goto done;
        }
        if (CountConnectedTargets() > 2)
        {
            /* Any of several external displays can be the main one */
            ok_long(SetDisplayConfig(0, NULL, 0, NULL, SDC_APPLY | SDC_TOPOLOGY_EXTERNAL), ERROR_SUCCESS);
            PumpFor(1000);
            ok(FindDevice(NULL, TRUE, FALSE, &External) && lstrcmpiW(External.DeviceName, Internal.DeviceName),
               "%ls is the main display of the external ones\n", External.DeviceName);
            ok_long(SetDisplayConfig(0, NULL, 0, NULL, SDC_APPLY | SDC_TOPOLOGY_INTERNAL), ERROR_SUCCESS);
            PumpFor(1000);
        }
        TestSpanning(&Internal, &External);
        TestScaledDuplicate(&Internal, &External);
        TestChangesOfTwoThreads();
    }
    else
    {
        SwDevice = CreateRemoteDisplay(&External);
        if (!SwDevice)
        {
            skip("No second display device\n");
            goto done;
        }
    }
    trace("Internal %ls '%ls', external %ls '%ls'\n", Internal.DeviceName, Internal.DeviceString,
          External.DeviceName, External.DeviceString);
    TestMove(&Internal, &External, SwDevice);
    if (!SwDevice)
        TestStoredLayout(&External);

done:
    if (hWatch)
        DestroyWindow(hWatch);
}
