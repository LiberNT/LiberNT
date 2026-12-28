/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test the runtime removal of a display adapter that is not on the desktop
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"
#include <winreg.h>
#include <cfgmgr32.h>
#include <swdevice.h>

#define MAX_TEST_DEVICES 16
#define REMOTE_HARDWARE_ID L"RdpVdd_RemoteDisplay"

static WCHAR RemoteInstanceId[MAX_DEVICE_ID_LEN];

static VOID WINAPI
CreateCallback(
    _In_ HSWDEVICE hSwDevice,
    _In_ HRESULT CreateResult,
    _In_opt_ PVOID pContext,
    _In_opt_ PCWSTR pszDeviceInstanceId)
{
    UNREFERENCED_PARAMETER(hSwDevice);
    if (SUCCEEDED(CreateResult) && pszDeviceInstanceId)
        lstrcpynW(RemoteInstanceId, pszDeviceInstanceId, ARRAYSIZE(RemoteInstanceId));
    SetEvent(pContext);
}

static HSWDEVICE
CreateRemoteDisplay(
    _In_ PCWSTR InstanceId)
{
    static const WCHAR HardwareIds[] = REMOTE_HARDWARE_ID L"\0";
    SW_DEVICE_CREATE_INFO Info = { 0 };
    HSWDEVICE SwDevice = NULL;
    HANDLE Event;

    Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    Info.cbSize = sizeof(Info);
    Info.pszInstanceId = InstanceId;
    Info.pszzHardwareIds = HardwareIds;
    Info.pszzCompatibleIds = HardwareIds;
    Info.CapabilityFlags = SWDeviceCapabilitiesRemovable | SWDeviceCapabilitiesSilentInstall |
                           SWDeviceCapabilitiesDriverRequired;
    Info.pszDeviceDescription = L"LiberNT display removal test";
    if (FAILED(SwDeviceCreate(L"LiberNTDisplayTest", L"HTREE\\ROOT\\0", &Info, 0, NULL, CreateCallback, Event,
                              &SwDevice)) ||
        WaitForSingleObject(Event, 15000) != WAIT_OBJECT_0)
    {
        if (SwDevice)
            SwDeviceClose(SwDevice);
        SwDevice = NULL;
    }
    CloseHandle(Event);
    return SwDevice;
}

/* Lists the display devices, only those of one model when DeviceId is given */
static ULONG
ListDisplayDevices(
    _In_opt_ PCWSTR DeviceId,
    _Out_writes_(MAX_TEST_DEVICES) PDISPLAY_DEVICEW Devices)
{
    ULONG Index, Count = 0;

    for (Index = 0; Index < MAX_TEST_DEVICES; Index++)
    {
        ZeroMemory(&Devices[Count], sizeof(Devices[Count]));
        Devices[Count].cb = sizeof(Devices[Count]);
        if (!EnumDisplayDevicesW(NULL, Index, &Devices[Count], 0))
            break;
        if (!(Devices[Count].StateFlags & DISPLAY_DEVICE_MIRRORING_DRIVER) &&
            (!DeviceId || !lstrcmpiW(Devices[Count].DeviceID, DeviceId)))
        {
            Count++;
        }
    }
    return Count;
}

static BOOL
IsListed(
    _In_ PCWSTR DeviceName,
    _In_reads_(Count) const DISPLAY_DEVICEW *Devices,
    _In_ ULONG Count)
{
    ULONG Index;

    for (Index = 0; Index < Count; Index++)
    {
        if (!lstrcmpiW(Devices[Index].DeviceName, DeviceName))
            return TRUE;
    }
    return FALSE;
}

/* Finds a display device of this model that is not one of the known ones */
static BOOL
FindNewDevice(
    _In_ PCWSTR DeviceId,
    _In_reads_(KnownCount) const DISPLAY_DEVICEW *Known,
    _In_ ULONG KnownCount,
    _Out_ PDISPLAY_DEVICEW Found)
{
    static DISPLAY_DEVICEW Devices[MAX_TEST_DEVICES];
    ULONG Count = ListDisplayDevices(DeviceId, Devices), Index;

    ZeroMemory(Found, sizeof(*Found));
    for (Index = 0; Index < Count; Index++)
    {
        if (!IsListed(Devices[Index].DeviceName, Known, KnownCount))
        {
            *Found = Devices[Index];
            return TRUE;
        }
    }
    return FALSE;
}

static BOOL
WaitForNewDevice(
    _In_ PCWSTR DeviceId,
    _In_reads_(KnownCount) const DISPLAY_DEVICEW *Known,
    _In_ ULONG KnownCount,
    _Out_ PDISPLAY_DEVICEW Found)
{
    DWORD Start = GetTickCount();

    while (!FindNewDevice(DeviceId, Known, KnownCount, Found))
    {
        if (GetTickCount() - Start > 10000)
            return FALSE;
        Sleep(100);
    }
    return TRUE;
}

/* Waits until only the displays that stay are left of this model: a card takes all of its outputs away */
static BOOL
WaitForRemoval(
    _In_ PCWSTR DeviceId,
    _In_reads_(StayCount) const DISPLAY_DEVICEW *Stay,
    _In_ ULONG StayCount)
{
    DWORD Start = GetTickCount();
    DISPLAY_DEVICEW Left;

    while (FindNewDevice(DeviceId, Stay, StayCount, &Left))
    {
        if (GetTickCount() - Start > 10000)
            return FALSE;
        Sleep(100);
    }
    return TRUE;
}

/* A detached display whose model no other display has, so that its device node is known */
static BOOL
FindUniqueDetached(
    _Out_ PDISPLAY_DEVICEW Found)
{
    static DISPLAY_DEVICEW Devices[MAX_TEST_DEVICES], Same[MAX_TEST_DEVICES];
    ULONG Count = ListDisplayDevices(NULL, Devices), Index;

    for (Index = 0; Index < Count; Index++)
    {
        if (!(Devices[Index].StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) && Devices[Index].DeviceID[0] &&
            ListDisplayDevices(Devices[Index].DeviceID, Same) == 1)
        {
            *Found = Devices[Index];
            return TRUE;
        }
    }
    return FALSE;
}

static BOOL
FindPrimary(
    _Out_ PDISPLAY_DEVICEW Primary)
{
    DISPLAY_DEVICEW Device;
    ULONG Index;

    for (Index = 0; Index < MAX_TEST_DEVICES; Index++)
    {
        ZeroMemory(&Device, sizeof(Device));
        Device.cb = sizeof(Device);
        if (!EnumDisplayDevicesW(NULL, Index, &Device, 0))
            break;
        if (Device.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE)
        {
            *Primary = Device;
            return TRUE;
        }
    }
    return FALSE;
}

static BOOL
FindDevNode(
    _In_ PCWSTR HardwareId,
    _Out_ DEVINST *DevInst)
{
    WCHAR Class[64], Ids[512];
    PWSTR List, Id;
    ULONG Size = 0, Length;
    BOOL Found = FALSE;

    if (CM_Get_Device_ID_List_SizeW(&Size, NULL, CM_GETIDLIST_FILTER_PRESENT) != CR_SUCCESS || !Size)
        return FALSE;
    List = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size * sizeof(WCHAR));
    if (!List)
        return FALSE;
    if (CM_Get_Device_ID_ListW(NULL, List, Size, CM_GETIDLIST_FILTER_PRESENT) == CR_SUCCESS)
    {
        for (Id = List; *Id && !Found; Id += wcslen(Id) + 1)
        {
            if (CM_Locate_DevNodeW(DevInst, Id, CM_LOCATE_DEVNODE_NORMAL) != CR_SUCCESS)
                continue;
            Length = sizeof(Class);
            if (CM_Get_DevNode_Registry_PropertyW(*DevInst, CM_DRP_CLASS, NULL, Class, &Length, 0) != CR_SUCCESS ||
                lstrcmpiW(Class, L"Display"))
            {
                continue;
            }
            ZeroMemory(Ids, sizeof(Ids));
            Length = sizeof(Ids) - sizeof(WCHAR);
            if (CM_Get_DevNode_Registry_PropertyW(*DevInst, CM_DRP_HARDWAREID, NULL, Ids, &Length, 0) == CR_SUCCESS &&
                !lstrcmpiW(Ids, HardwareId))
            {
                Found = TRUE;
            }
        }
    }
    HeapFree(GetProcessHeap(), 0, List);
    return Found;
}

static VOID
TestRemoval(
    _In_ PDISPLAY_DEVICEW pDetached,
    _In_reads_(StayCount) const DISPLAY_DEVICEW *Stay,
    _In_ ULONG StayCount);

START_TEST(DisplayDeviceRemoval)
{
    static DISPLAY_DEVICEW Known[MAX_TEST_DEVICES], All[MAX_TEST_DEVICES];
    DISPLAY_DEVICEW Detached;
    HSWDEVICE SwDevice = NULL, Other;
    ULONG KnownCount, AllCount, Index;
    BOOL Found = FALSE;

    /* A display of the same model stays */
    KnownCount = ListDisplayDevices(NULL, Known);
    AllCount = ListDisplayDevices(NULL, All);
    Other = CreateRemoteDisplay(L"RemoteDisplayStays");
    if (Other)
    {
        ok(WaitForNewDevice(REMOTE_HARDWARE_ID, Known, KnownCount, &Detached), "the other display is not listed\n");
        KnownCount = ListDisplayDevices(NULL, Known);
        SwDevice = CreateRemoteDisplay(L"RemoteDisplayRemoval");
        Found = SwDevice && WaitForNewDevice(REMOTE_HARDWARE_ID, Known, KnownCount, &Detached);
        ok(Found, "the display to remove is not listed\n");
    }
    else
    {
        Found = FindUniqueDetached(&Detached);
        for (KnownCount = 0, Index = 0; Found && Index < AllCount; Index++)
        {
            if (lstrcmpiW(All[Index].DeviceName, Detached.DeviceName))
                Known[KnownCount++] = All[Index];
        }
    }
    if (Found)
        TestRemoval(&Detached, Known, KnownCount);
    else
        skip("No display device is detached from the desktop\n");
    if (SwDevice)
        SwDeviceClose(SwDevice);
    if (Other)
        SwDeviceClose(Other);
}

/* Finds a display of this model under a name that none of the others has */
static BOOL
FindReturned(
    _In_ PCWSTR DeviceId,
    _In_reads_(OtherCount) const DISPLAY_DEVICEW *Others,
    _In_ ULONG OtherCount,
    _Out_ PDISPLAY_DEVICEW Returned)
{
    ULONG Index, Other;

    for (Index = 0; Index < MAX_TEST_DEVICES; Index++)
    {
        ZeroMemory(Returned, sizeof(*Returned));
        Returned->cb = sizeof(*Returned);
        if (!EnumDisplayDevicesW(NULL, Index, Returned, 0))
            break;
        for (Other = 0; Other < OtherCount && lstrcmpiW(Others[Other].DeviceName, Returned->DeviceName); Other++);
        if (Other == OtherCount && !lstrcmpiW(Returned->DeviceID, DeviceId))
            return TRUE;
    }
    return FALSE;
}

/* A program that has the adapter open keeps it, and the display that left for the removal is there again, maybe under
 * another name */
static VOID
TestRefusedRemoval(
    _Inout_ PDISPLAY_DEVICEW pDetached,
    _In_ DEVINST DevInst)
{
    static GUID AdapterInterface = { 0x1ca05180, 0xa699, 0x450a, { 0x9a, 0x0c, 0xde, 0x4f, 0xbe, 0x3d, 0xdd, 0x89 } };
    WCHAR InstanceId[MAX_DEVICE_ID_LEN], Path[512] = L"", VetoName[MAX_PATH] = L"";
    PNP_VETO_TYPE VetoType = PNP_VetoTypeUnknown;
    HANDLE Adapter = INVALID_HANDLE_VALUE;
    static DISPLAY_DEVICEW Others[MAX_TEST_DEVICES];
    DISPLAY_DEVICEW Device;
    ULONG OtherCount = 0, Index;
    DWORD Start;
    BOOL Found;
    CONFIGRET cr;

    if (CM_Get_Device_IDW(DevInst, InstanceId, ARRAYSIZE(InstanceId), 0) == CR_SUCCESS &&
        CM_Get_Device_Interface_ListW(&AdapterInterface, InstanceId, Path, ARRAYSIZE(Path), CM_GET_DEVICE_INTERFACE_LIST_PRESENT) == CR_SUCCESS &&
        Path[0])
    {
        Adapter = CreateFileW(Path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    }
    if (Adapter == INVALID_HANDLE_VALUE)
    {
        skip("The adapter '%ls' of %ls cannot be opened: %lu\n", Path, pDetached->DeviceName, GetLastError());
        return;
    }

    for (Index = 0; Index < MAX_TEST_DEVICES; Index++)
    {
        ZeroMemory(&Others[OtherCount], sizeof(Others[OtherCount]));
        Others[OtherCount].cb = sizeof(Others[OtherCount]);
        if (!EnumDisplayDevicesW(NULL, Index, &Others[OtherCount], 0))
            break;
        if (lstrcmpiW(Others[OtherCount].DeviceName, pDetached->DeviceName))
            OtherCount++;
    }
    cr = CM_Query_And_Remove_SubTreeW(DevInst, &VetoType, VetoName, ARRAYSIZE(VetoName), CM_REMOVE_NO_RESTART);
    ok(cr == CR_REMOVE_VETOED, "CM_Query_And_Remove_SubTreeW: %lu, veto %d '%ls'\n", cr, VetoType, VetoName);
    CloseHandle(Adapter);
    Start = GetTickCount();
    while (!(Found = FindReturned(pDetached->DeviceID, Others, OtherCount, &Device)) && GetTickCount() - Start <= 10000)
        Sleep(100);
    ok(Found, "%ls did not come back after a refused removal\n", pDetached->DeviceID);
    if (Found)
        *pDetached = Device;
}

static VOID
TestRemoval(
    _In_ PDISPLAY_DEVICEW pDetached,
    _In_reads_(StayCount) const DISPLAY_DEVICEW *Stay,
    _In_ ULONG StayCount)
{
    static DISPLAY_DEVICEW Remaining[MAX_TEST_DEVICES];
    DISPLAY_DEVICEW Detached = *pDetached, Primary, PrimaryAfter, Device;
    ULONG RemainingCount, Index;
    PNP_VETO_TYPE VetoType;
    WCHAR VetoName[MAX_PATH];
    DEVMODEW Before, After;
    DEVINST DevInst;
    CONFIGRET cr;

    ok(FindPrimary(&Primary), "No primary display device\n");
    trace("Removing %ls '%ls' (%ls), primary %ls\n",
          Detached.DeviceName, Detached.DeviceString, Detached.DeviceID, Primary.DeviceName);

    if ((!RemoteInstanceId[0] || CM_Locate_DevNodeW(&DevInst, RemoteInstanceId, CM_LOCATE_DEVNODE_NORMAL) != CR_SUCCESS) &&
        !FindDevNode(Detached.DeviceID, &DevInst))
    {
        skip("No device node for %ls\n", Detached.DeviceID);
        return;
    }

    TestRefusedRemoval(&Detached, DevInst);

    ZeroMemory(&Before, sizeof(Before));
    Before.dmSize = sizeof(Before);
    ok(EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &Before), "EnumDisplaySettingsW failed\n");

    VetoType = PNP_VetoTypeUnknown;
    VetoName[0] = UNICODE_NULL;
    cr = CM_Query_And_Remove_SubTreeW(DevInst, &VetoType, VetoName, ARRAYSIZE(VetoName), CM_REMOVE_NO_RESTART);
    ok(cr == CR_SUCCESS, "CM_Query_And_Remove_SubTreeW: %lu, veto %d '%ls'\n", cr, VetoType, VetoName);
    if (cr != CR_SUCCESS)
        return;

    ok(WaitForRemoval(Detached.DeviceID, Stay, StayCount), "a display '%ls' is still listed\n", Detached.DeviceID);
    RemainingCount = ListDisplayDevices(NULL, Remaining);
    for (Index = 0; Index < StayCount; Index++)
    {
        ok(IsListed(Stay[Index].DeviceName, Remaining, RemainingCount), "%ls is not listed after the removal of %ls\n",
           Stay[Index].DeviceName, Detached.DeviceName);
    }
    ok(FindPrimary(&PrimaryAfter), "No primary display device after the removal\n");
    ok(!lstrcmpiW(PrimaryAfter.DeviceName, Primary.DeviceName), "Primary changed from %ls to %ls\n",
       Primary.DeviceName, PrimaryAfter.DeviceName);
    ok(PrimaryAfter.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP, "Primary %ls is detached\n", PrimaryAfter.DeviceName);
    ok(GetSystemMetrics(SM_CMONITORS) >= 1, "SM_CMONITORS is %d\n", GetSystemMetrics(SM_CMONITORS));

    ZeroMemory(&After, sizeof(After));
    After.dmSize = sizeof(After);
    ok(EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &After), "EnumDisplaySettingsW failed after the removal\n");
    ok(After.dmPelsWidth == Before.dmPelsWidth && After.dmPelsHeight == Before.dmPelsHeight,
       "Desktop changed from %lux%lu to %lux%lu\n", Before.dmPelsWidth, Before.dmPelsHeight,
       After.dmPelsWidth, After.dmPelsHeight);

    cr = CM_Setup_DevNode(DevInst, CM_SETUP_DEVNODE_READY);
    ok(cr == CR_SUCCESS, "CM_Setup_DevNode: %lu\n", cr);
    ok(WaitForNewDevice(Detached.DeviceID, Remaining, RemainingCount, &Device), "%ls did not come back\n", Detached.DeviceID);
    if (is_reactos())
    {
        /* TODO: Expect the restored adapter on an extended desktop once LiberNT has one (rdp branch 5) */
        skip("%ls came back as %ls with flags 0x%lx, no extended desktop\n", Detached.DeviceID, Device.DeviceName,
             Device.StateFlags);
    }
    else
    {
        ok((Device.StateFlags & (DISPLAY_DEVICE_ATTACHED_TO_DESKTOP | DISPLAY_DEVICE_PRIMARY_DEVICE)) ==
               DISPLAY_DEVICE_ATTACHED_TO_DESKTOP,
           "%ls came back as %ls with flags 0x%lx\n", Detached.DeviceID, Device.DeviceName, Device.StateFlags);
    }
    ok(FindPrimary(&PrimaryAfter) && !lstrcmpiW(PrimaryAfter.DeviceName, Primary.DeviceName),
       "Primary changed from %ls to %ls\n", Primary.DeviceName, PrimaryAfter.DeviceName);
}
