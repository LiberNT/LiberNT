/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests that IRP_MN_FILTER_RESOURCE_REQUIREMENTS carries the requirements in IoStatus.Information
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>
#include <ndk/cmfuncs.h>
#include <ndk/setypes.h>
#include <sddl.h>
#include <winuser.h>
#include <winreg.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <newdev.h>
#include <dbt.h>
#include "MessageSupport.h"

/* ok_eq_ulong evaluates its value twice: a call with an effect goes through this once */
#define ok_once(call, expected) \
    do { ULONG Once_ = (ULONG)(call); ok(Once_ == (ULONG)(expected), #call " = %lu, expected %lu\n", Once_, (ULONG)(expected)); } while (0)

#define TEST_WAIT_MS 120000
#define TEST_REPORTED_MAGIC 0x4B465251
#define TEST_DMA_CHANNEL 3
#define TEST_DMA_REQUEST_LINE 21
#define TEST_DMA_WIDTH 2
#define TEST_CONNECTION_ID_LOW 0x5A7E
#define TEST_HIGH_MEMORY_START 0x3E00000000ULL
#define TEST_HIGH_MEMORY_END 0x3FFFFFFFFFULL

static const GUID TestClass = {0x4d36e97d, 0xe325, 0x11ce, {0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18}};
static const GUID ChildInterfaceGuid = { 0x5e1a6a42, 0x8c3b, 0x4b21, { 0x9c, 0x7e, 0x3f, 0x2d, 0x8a, 0x61, 0xb0, 0xc4 } };
static const WCHAR BusHardwareIds[] = L"ROOT\\KMTESTFILTERREQ\0";
static const WCHAR ChildHardwareIds[] = L"KMTEST\\FILTERREQCHILD\0";
static const WCHAR ChildDeviceId[] = L"KMTEST\\FILTERREQCHILD\\";
static const WCHAR NullDeviceId[] = L"KMTEST\\FILTERREQNULL\\";
enum { FixtureFull, FixtureMessages, FixtureReregister };

static const WCHAR ServiceKey[] = L"SYSTEM\\CurrentControlSet\\Services\\KmtestFilterReq";
static const PCWSTR Values[] = { L"FilterInformationIsList", L"FilterReportedMagic", L"FilterBusKeptList", L"StartPrivateMask",
                                 L"StartCount", L"StopSeen", L"RestartPrivateMask", L"EjectChild", L"EjectAfterRemove",
                                 L"BusRelationsQueried", L"StartDmaV3", L"StartConnection", L"BusStateQueried", L"FailBus",
                                 L"HideChild", L"ChildSurprises", L"ChildFdoRemoves", L"BusSurprised", L"BusFdoRemoves",
                                 L"ChildPdoRemoves", L"ChildPdoQueryRemoves", L"EjectMissing", L"ChildInterfaceEnabled",
                                 L"LargeMemory", L"StartLargeMemory", L"NullChild", L"ChildAddDevices", L"FailChildStart",
                                 L"DriverUnloaded", L"HoldEntry", L"EntryHeld", L"SlowAddDevice", L"AddDeviceEntered",
                                 L"HoldQueryRemoves", L"HoldCancels", L"HoldCompletes", L"HoldReregistered",
                                 L"NoRequirements", L"NoListFilterSeen", L"NoListStartMask", L"NoListRestartMask",
                                 L"NoListEmpty", L"EarlyInterface", L"EarlyArrivals", L"EarlyEnableStatus",
                                 L"EarlyArrivalInAddDevice", L"EarlyArrivalBeforeStart", L"MessageBlock",
                                 L"MessageBlockStatus", L"MessageBlockCount", L"MessageBlockShared", L"MessagesOnly",
                                 L"OccupiedMemory", L"OccupiedClaim", L"BootSetting", L"BootSettingTaken", L"StartBootPage" };

static BOOL FixtureInf(PWSTR InfPath, DWORD Count)
{
    DWORD Length = GetModuleFileNameW(NULL, InfPath, Count);
    PWSTR Filename;

    ok(Length != 0 && Length < Count, "Cannot locate kmtest.exe: %lu\n", GetLastError());
    if (!Length || Length >= Count)
        return FALSE;
    Filename = wcsrchr(InfPath, L'\\');
    if (!Filename || Filename - InfPath + RTL_NUMBER_OF(L"\\kmtest_filterreq.inf") > Count)
    {
        ok(FALSE, "INF path is too long\n");
        return FALSE;
    }
    wcscpy(Filename + 1, L"kmtest_filterreq.inf");
    return TRUE;
}

static VOID ClearValues(VOID)
{
    HKEY Key;
    ULONG Index;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, ServiceKey, 0, KEY_SET_VALUE, &Key) != ERROR_SUCCESS)
        return;
    for (Index = 0; Index < RTL_NUMBER_OF(Values); Index++)
        RegDeleteValueW(Key, Values[Index]);
    RegCloseKey(Key);
}

static BOOL ReadValue(PCWSTR Name, PDWORD Value)
{
    DWORD Size = sizeof(*Value), Type = 0;
    HKEY Key;
    LONG Error;

    *Value = MAXDWORD;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, ServiceKey, 0, KEY_QUERY_VALUE, &Key) != ERROR_SUCCESS)
        return FALSE;
    Error = RegQueryValueExW(Key, Name, NULL, &Type, (BYTE *)Value, &Size);
    RegCloseKey(Key);
    return Error == ERROR_SUCCESS && Type == REG_DWORD;
}

static BOOL ChildStarted(DEVINST Bus, DWORD Timeout)
{
    ULONG Status = 0, Problem = 0;
    DWORD Start = GetTickCount();
    DEVINST Child;

    do
    {
        if (CM_Get_Child(&Child, Bus, 0) == CR_SUCCESS && CM_Get_DevNode_Status(&Status, &Problem, Child, 0) == CR_SUCCESS &&
            (Status & DN_STARTED))
        {
            return TRUE;
        }
        Sleep(10);
    } while (GetTickCount() - Start < Timeout);

    return FALSE;
}

/* The path of the child's interface while the child is present */
static BOOL ChildInterface(PWSTR Path, ULONG Length)
{
    return CM_Get_Device_Interface_ListW((LPGUID)&ChildInterfaceGuid, NULL, Path, Length, CM_GET_DEVICE_INTERFACE_LIST_PRESENT) ==
               CR_SUCCESS &&
           *Path != UNICODE_NULL;
}

static DWORD OpenInterface(PCWSTR Path)
{
    HANDLE File = CreateFileW(Path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);

    if (File == INVALID_HANDLE_VALUE)
        return GetLastError();
    CloseHandle(File);
    return ERROR_SUCCESS;
}

static BOOL InstallChild(PCWSTR InfPath)
{
    BOOL Reboot = FALSE;
    DWORD Start = GetTickCount();

    while (GetTickCount() - Start < TEST_WAIT_MS)
    {
        if (UpdateDriverForPlugAndPlayDevicesW(NULL, ChildHardwareIds, InfPath, INSTALLFLAG_FORCE | INSTALLFLAG_NONINTERACTIVE, &Reboot))
            return TRUE;
        if (GetLastError() != ERROR_NO_SUCH_DEVINST)
            break;
        Sleep(250);
    }
    trace("Installing the child returned error %lu\n", GetLastError());
    return FALSE;
}

static VOID CheckRecorded(VOID)
{
    DWORD Value;

    ok(ReadValue(L"FilterInformationIsList", &Value), "The filter request never reached the function driver\n");
    ok(Value == 1, "IoStatus.Information did not point to the requirements list (%lu)\n", Value);
    ok(ReadValue(L"FilterReportedMagic", &Value), "The function driver did not record the supplied list\n");
    ok(Value == TEST_REPORTED_MAGIC, "The supplied list was not the bus driver's requirements (0x%lx)\n", Value);
    ok(ReadValue(L"FilterBusKeptList", &Value), "The filter request did not come back up\n");
    ok(Value == 1, "The bus driver did not leave IoStatus.Information as it was (%lu)\n", Value);
    ok(ReadValue(L"StartPrivateMask", &Value), "The child device did not start\n");
    ok(Value == 3, "The start resources were not the filtered requirements (mask %lu)\n", Value);
    ok(ReadValue(L"BusStateQueried", &Value) && Value != 0, "The bus was not asked for its state after its start\n");
    ok(ReadValue(L"StartDmaV3", &Value) && Value == (TEST_DMA_CHANNEL | (TEST_DMA_REQUEST_LINE << 8) | (TEST_DMA_WIDTH << 16)),
       "The start resources lost the version 3 DMA channel, request line or width (0x%lx)\n", Value);
    ok(ReadValue(L"StartConnection", &Value) &&
       Value == (CM_RESOURCE_CONNECTION_CLASS_SERIAL | (CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C << 8) | (TEST_CONNECTION_ID_LOW << 16)),
       "The start resources lost the connection class, type or ID (0x%lx)\n", Value);
}

/* The function driver reports new requirements after its first start; the wait only bounds a lost restart */
static VOID CheckRestart(VOID)
{
    DWORD Start = GetTickCount();
    DWORD Value = 0;

    while ((!ReadValue(L"StartCount", &Value) || Value < 2) && GetTickCount() - Start < TEST_WAIT_MS)
        Sleep(10);

    ok(Value == 2, "The device was not started again after its requirements changed (%lu starts)\n", Value);
    ok(!ReadValue(L"StopSeen", &Value), "The device was stopped for a change of its requirements\n");
    ok(ReadValue(L"RestartPrivateMask", &Value) && Value == 3, "The restart did not carry the device's resources (mask %lu)\n", Value);
}

/* A user-mode reenumeration asks the bus driver for its children again */
static VOID CheckReenumerate(DEVINST Bus)
{
    DWORD Queried = 0, Value = 0;

    ok(ReadValue(L"BusRelationsQueried", &Queried), "The bus driver was never asked for its children\n");
    ok_once(CM_Reenumerate_DevNode(Bus, CM_REENUMERATE_SYNCHRONOUS), (ULONG)CR_SUCCESS);
    ok(ReadValue(L"BusRelationsQueried", &Value) && Value > Queried, "Reenumerating the bus did not ask it for its children\n");
}

static VOID SetRequest(PCWSTR Name, DWORD Value)
{
    HKEY Key;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, ServiceKey, 0, KEY_SET_VALUE, &Key) != ERROR_SUCCESS)
        return;
    RegSetValueExW(Key, Name, 0, REG_DWORD, (const BYTE *)&Value, sizeof(Value));
    RegCloseKey(Key);
}

static HANDLE OpenDevice(DEVINST Device, DWORD Access)
{
    WCHAR Path[MAX_PATH] = L"\\\\?\\GLOBALROOT";
    ULONG Size = sizeof(Path) - sizeof(L"\\\\?\\GLOBALROOT");
    HANDLE File;

    if (CM_Get_DevNode_Registry_PropertyW(Device, CM_DRP_PHYSICAL_DEVICE_OBJECT_NAME, NULL, Path + wcslen(Path), &Size, 0) !=
        CR_SUCCESS)
    {
        ok(FALSE, "The device has no PDO name\n");
        return INVALID_HANDLE_VALUE;
    }

    File = CreateFileW(Path, Access, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Opening %ls failed: %lu\n", Path, GetLastError());
    return File;
}

/* A child its bus stops reporting is surprise-removed, gets its remove request after its last handle closes
 * and leaves the tree; the waits only bound a lost request */
static VOID CheckSurpriseRemoval(DEVINST Bus)
{
    PLUGPLAY_CONTROL_DEVICE_CONTROL_DATA Reset;
    WCHAR Instance[MAX_DEVICE_ID_LEN];
    ULONG Status = 0, Problem = 0;
    DWORD Start, Value = 0, Returned;
    DEVINST Child;
    HANDLE File;

    if (CM_Get_Child(&Child, Bus, 0) != CR_SUCCESS ||
        CM_Get_Device_IDW(Child, Instance, RTL_NUMBER_OF(Instance), 0) != CR_SUCCESS)
    {
        ok(FALSE, "The bus has no child to remove\n");
        return;
    }

    File = OpenDevice(Child, 0);
    if (File == INVALID_HANDLE_VALUE)
        return;

    SetRequest(L"HideChild", 1);
    ok_once(CM_Reenumerate_DevNode(Bus, CM_REENUMERATE_SYNCHRONOUS), (ULONG)CR_SUCCESS);

    ok(ReadValue(L"ChildSurprises", &Value) && Value == 1, "The missing child was not surprise-removed\n");

    /* While it waits for its last close, the stack takes no state query, eject or reset, and a stream file of its
     * driver is no close of its own */
    SetRequest(L"EjectMissing", 1);
    ok_once(CM_Reenumerate_DevNode(Bus, CM_REENUMERATE_SYNCHRONOUS), (ULONG)CR_SUCCESS);
    SetRequest(L"EjectMissing", 0);
    RtlInitUnicodeString(&Reset.DeviceInstance, Instance);
    NtPlugPlayControl(PlugPlayControlResetDevice, &Reset, sizeof(Reset));
    ok(DeviceIoControl(File, CTL_CODE(FILE_DEVICE_UNKNOWN, 0x800, METHOD_NEITHER, FILE_ANY_ACCESS), NULL, 0, NULL, 0,
                       &Returned, NULL),
       "The child's driver opened no stream file: %lu\n", GetLastError());
    ok_once(CM_Reenumerate_DevNode(Bus, CM_REENUMERATE_SYNCHRONOUS), (ULONG)CR_SUCCESS);

    ok(ReadValue(L"ChildSurprises", &Value) && Value == 1, "The missing child was surprise-removed again (%lu)\n", Value);
    ok(!ReadValue(L"ChildFdoRemoves", &Value), "The missing child was removed while a handle was open\n");

    CloseHandle(File);

    Start = GetTickCount();
    while (!ReadValue(L"ChildFdoRemoves", &Value) && GetTickCount() - Start < TEST_WAIT_MS)
        Sleep(10);
    ok(ReadValue(L"ChildFdoRemoves", &Value) && Value == 1, "The missing child was not removed after its last close\n");

    Start = GetTickCount();
    while (CM_Get_Child(&Child, Bus, 0) == CR_SUCCESS && GetTickCount() - Start < TEST_WAIT_MS)
        Sleep(10);
    ok(CM_Get_Child(&Child, Bus, 0) != CR_SUCCESS, "The missing child is still in the device tree\n");

    SetRequest(L"HideChild", 0);
    ok_once(CM_Reenumerate_DevNode(Bus, CM_REENUMERATE_SYNCHRONOUS), (ULONG)CR_SUCCESS);

    Start = GetTickCount();
    while ((CM_Get_Child(&Child, Bus, 0) != CR_SUCCESS ||
            CM_Get_DevNode_Status(&Status, &Problem, Child, 0) != CR_SUCCESS || !(Status & DN_STARTED)) &&
           GetTickCount() - Start < TEST_WAIT_MS)
    {
        Sleep(10);
    }
    ok(Status & DN_STARTED, "The child did not come back when its bus reported it again (status 0x%lx)\n", Status);
}

/* An uninstalled child its bus still reports is set up and installed again when user mode rescans the devices,
 * as Windows 11 does; the wait only bounds the installation */
static VOID CheckReinstall(DEVINST Bus, PCWSTR InfPath)
{
    SP_DEVINFO_DATA Device = { sizeof(Device) };
    WCHAR Instance[MAX_DEVICE_ID_LEN];
    WCHAR HardwareIds[64];
    ULONG Size = sizeof(HardwareIds);
    HDEVINFO Devices;
    DEVINST Child, Root;
    BOOL Removed = FALSE;

    if (CM_Get_Child(&Child, Bus, 0) != CR_SUCCESS ||
        CM_Get_Device_IDW(Child, Instance, RTL_NUMBER_OF(Instance), 0) != CR_SUCCESS)
    {
        ok(FALSE, "The bus has no child to uninstall\n");
        return;
    }

    Devices = SetupDiCreateDeviceInfoList(NULL, NULL);
    if (Devices != INVALID_HANDLE_VALUE && SetupDiOpenDeviceInfoW(Devices, Instance, NULL, 0, &Device))
        Removed = SetupDiCallClassInstaller(DIF_REMOVE, Devices, &Device);
    if (Devices != INVALID_HANDLE_VALUE)
        SetupDiDestroyDeviceInfoList(Devices);
    ok(Removed, "Uninstalling %ls failed: %lu\n", Instance, GetLastError());
    if (!Removed)
        return;

    ok_once(CM_Locate_DevNodeW(&Root, NULL, CM_LOCATE_DEVNODE_NORMAL), (ULONG)CR_SUCCESS);
    ok_once(CM_Reenumerate_DevNode(Root, CM_REENUMERATE_SYNCHRONOUS), (ULONG)CR_SUCCESS);

    ok(CM_Get_Child(&Child, Bus, 0) == CR_SUCCESS &&
       CM_Get_DevNode_Registry_PropertyW(Child, CM_DRP_HARDWAREID, NULL, HardwareIds, &Size, 0) == CR_SUCCESS &&
       !wcscmp(HardwareIds, L"KMTEST\\FILTERREQCHILD"),
       "The uninstalled child was not set up again on a rescan\n");

    ok(ChildStarted(Bus, TEST_WAIT_MS), "The uninstalled child was not installed again on a rescan\n");
    if (!ChildStarted(Bus, 0))
        ok(InstallChild(InfPath), "Installing the child again failed\n");
}

/* A child plugged in again while its old stack still has an open handle starts at once under its instance ID, as
 * Windows 11 does; the old stack gets its remove request after the close. The waits only bound a lost request */
static VOID CheckReplug(DEVINST Bus)
{
    WCHAR Before[MAX_DEVICE_ID_LEN] = L"", After[MAX_DEVICE_ID_LEN] = L"";
    WCHAR Interface[2 * MAX_PATH] = L"";
    DWORD Start, Removes = 0, Value = 0;
    DEVINST Child;
    HANDLE File;

    if (CM_Get_Child(&Child, Bus, 0) != CR_SUCCESS ||
        CM_Get_Device_IDW(Child, Before, RTL_NUMBER_OF(Before), 0) != CR_SUCCESS)
    {
        ok(FALSE, "The bus has no child to plug in again\n");
        return;
    }
    if (!ReadValue(L"ChildFdoRemoves", &Removes))
        Removes = 0;

    File = OpenDevice(Child, 0);
    if (File == INVALID_HANDLE_VALUE)
        return;

    SetRequest(L"HideChild", 1);
    ok_once(CM_Reenumerate_DevNode(Bus, CM_REENUMERATE_SYNCHRONOUS), (ULONG)CR_SUCCESS);
    SetRequest(L"HideChild", 0);
    ok_once(CM_Reenumerate_DevNode(Bus, CM_REENUMERATE_SYNCHRONOUS), (ULONG)CR_SUCCESS);

    ok(ChildStarted(Bus, TEST_WAIT_MS), "The child plugged in again did not start while the old stack was open\n");
    ok(CM_Get_Child(&Child, Bus, 0) == CR_SUCCESS &&
       CM_Get_Device_IDW(Child, After, RTL_NUMBER_OF(After), 0) == CR_SUCCESS && !wcscmp(Before, After),
       "The child plugged in again is %ls, not %ls\n", After, Before);
    ok(!ReadValue(L"ChildFdoRemoves", &Value) || Value == Removes, "The old stack was removed while a handle was open\n");
    ok(ChildInterface(Interface, RTL_NUMBER_OF(Interface)), "The child plugged in again has no present interface\n");
    ok_once(OpenInterface(Interface), (ULONG)ERROR_SUCCESS);

    CloseHandle(File);

    Start = GetTickCount();
    while ((!ReadValue(L"ChildFdoRemoves", &Value) || Value == Removes) && GetTickCount() - Start < TEST_WAIT_MS)
        Sleep(10);
    ok(Value == Removes + 1, "The old stack was not removed after its last close (%lu removals)\n", Value);
    ok(ChildStarted(Bus, 0), "The child plugged in again stopped when the old stack went\n");
}

/* Removing a child that is removed already asks its stack nothing and sends it no second remove request; set up
 * again, it starts */
static VOID CheckRemoveTwice(DEVINST Bus)
{
    WCHAR Interface[2 * MAX_PATH] = L"";
    WCHAR VetoName[MAX_PATH];
    PNP_VETO_TYPE VetoType;
    DWORD Removes = 0, Queries = 0, Value = 0;
    DEVINST Child;

    if (CM_Get_Child(&Child, Bus, 0) != CR_SUCCESS)
    {
        ok(FALSE, "The bus has no child to remove\n");
        return;
    }

    ok(ChildInterface(Interface, RTL_NUMBER_OF(Interface)), "The child has no present interface\n");
    ok_once(OpenInterface(Interface), (ULONG)ERROR_SUCCESS);

    ok_once(CM_Query_And_Remove_SubTreeW(Child, &VetoType, VetoName, RTL_NUMBER_OF(VetoName), CM_REMOVE_UI_NOT_OK),
            (ULONG)CR_SUCCESS);
    ok(ReadValue(L"ChildPdoRemoves", &Removes), "The child got no remove request\n");
    /* The PnP manager retires the interface its driver left enabled, link included (Windows 11) */
    ok_once(OpenInterface(Interface), (ULONG)ERROR_FILE_NOT_FOUND);
    ok(ReadValue(L"ChildPdoQueryRemoves", &Queries), "The child was not asked whether it can be removed\n");

    CM_Query_And_Remove_SubTreeW(Child, &VetoType, VetoName, RTL_NUMBER_OF(VetoName), CM_REMOVE_UI_NOT_OK);
    ok(ReadValue(L"ChildPdoRemoves", &Value) && Value == Removes, "The removed child got a second remove request\n");
    ok(ReadValue(L"ChildPdoQueryRemoves", &Value) && Value == Queries, "The removed child was asked again\n");

    ok_once(CM_Setup_DevNode(Child, CM_SETUP_DEVNODE_READY), (ULONG)CR_SUCCESS);
    ok(ChildStarted(Bus, TEST_WAIT_MS), "The removed child did not start again\n");
    ok_once(OpenInterface(Interface), (ULONG)ERROR_SUCCESS);
}

/* An interface its driver enables in AddDevice is announced once IRP_MN_START_DEVICE completes (IoSetDeviceInterfaceState) */
static VOID CheckEarlyInterface(DEVINST Bus)
{
    WCHAR VetoName[MAX_PATH];
    PNP_VETO_TYPE VetoType;
    DWORD Value = 0, Start;
    DEVINST Child;

    if (CM_Get_Child(&Child, Bus, 0) != CR_SUCCESS)
    {
        ok(FALSE, "The bus has no child to restart\n");
        return;
    }

    SetRequest(L"EarlyInterface", 1);
    ok_once(CM_Query_And_Remove_SubTreeW(Child, &VetoType, VetoName, RTL_NUMBER_OF(VetoName), CM_REMOVE_UI_NOT_OK),
            (ULONG)CR_SUCCESS);
    ok_once(CM_Setup_DevNode(Child, CM_SETUP_DEVNODE_READY), (ULONG)CR_SUCCESS);
    ok(ChildStarted(Bus, TEST_WAIT_MS), "The child did not start again\n");

    Start = GetTickCount();
    while (!ReadValue(L"EarlyArrivals", &Value) && GetTickCount() - Start < TEST_WAIT_MS)
        Sleep(10);
    ok(Value == 1, "The interface enabled in AddDevice arrived %lu times\n", Value);
    ok(ReadValue(L"EarlyEnableStatus", &Value) && Value == 0, "Enabling the interface in AddDevice returned 0x%lx\n", Value);
    ok(!ReadValue(L"EarlyArrivalInAddDevice", &Value), "The interface arrival was announced inside AddDevice\n");
    ok(!ReadValue(L"EarlyArrivalBeforeStart", &Value), "The interface arrival was announced before the start completed\n");

    SetRequest(L"EarlyInterface", 0);
}

/* Sets the child's security property from an SDDL string, restarts the child and opens it for reading */
static DWORD SecureChild(DEVINST Bus, PCWSTR Sddl)
{
    WCHAR Path[MAX_PATH] = L"\\\\?\\GLOBALROOT";
    ULONG Length = sizeof(Path) - sizeof(L"\\\\?\\GLOBALROOT");
    PSECURITY_DESCRIPTOR Descriptor = NULL;
    WCHAR VetoName[MAX_PATH];
    PNP_VETO_TYPE VetoType;
    DEVINST Child;
    HANDLE File;
    ULONG Size;
    DWORD Error;

    if (CM_Get_Child(&Child, Bus, 0) != CR_SUCCESS ||
        !ConvertStringSecurityDescriptorToSecurityDescriptorW(Sddl, SDDL_REVISION_1, &Descriptor, &Size))
    {
        return ERROR_INVALID_DATA;
    }
    ok_once(CM_Set_DevNode_Registry_PropertyW(Child, CM_DRP_SECURITY, Descriptor, Size, 0), (ULONG)CR_SUCCESS);
    LocalFree(Descriptor);

    ok_once(CM_Query_And_Remove_SubTreeW(Child, &VetoType, VetoName, RTL_NUMBER_OF(VetoName), CM_REMOVE_UI_NOT_OK),
            (ULONG)CR_SUCCESS);
    ok_once(CM_Setup_DevNode(Child, CM_SETUP_DEVNODE_READY), (ULONG)CR_SUCCESS);
    ok(ChildStarted(Bus, TEST_WAIT_MS), "The secured child did not start again\n");

    if (CM_Get_DevNode_Registry_PropertyW(Child, CM_DRP_PHYSICAL_DEVICE_OBJECT_NAME, NULL, Path + wcslen(Path), &Length, 0) !=
        CR_SUCCESS)
    {
        return ERROR_INVALID_DATA;
    }

    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    Error = (File == INVALID_HANDLE_VALUE) ? GetLastError() : ERROR_SUCCESS;
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
    return Error;
}

static DWORD WINAPI SetUpChild(PVOID Context)
{
    return CM_Setup_DevNode((DEVINST)(ULONG_PTR)Context, CM_SETUP_DEVNODE_READY);
}

/* The registry's security covers the child's PDO before its drivers are added: an open while the stack is built is
 * refused when the descriptor denies it */
static VOID CheckEarlySecurity(DEVINST Bus)
{
    WCHAR Path[MAX_PATH] = L"\\\\?\\GLOBALROOT";
    ULONG Length = sizeof(Path) - sizeof(L"\\\\?\\GLOBALROOT");
    PSECURITY_DESCRIPTOR Descriptor = NULL;
    WCHAR VetoName[MAX_PATH];
    PNP_VETO_TYPE VetoType;
    DEVINST Child;
    HANDLE Thread, File;
    DWORD Value, Start;
    ULONG Size;

    if (CM_Get_Child(&Child, Bus, 0) != CR_SUCCESS ||
        CM_Get_DevNode_Registry_PropertyW(Child, CM_DRP_PHYSICAL_DEVICE_OBJECT_NAME, NULL, Path + wcslen(Path), &Length, 0) !=
            CR_SUCCESS ||
        !ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:(D;;FA;;;WD)", SDDL_REVISION_1, &Descriptor, &Size))
    {
        ok(FALSE, "The child cannot be prepared\n");
        return;
    }
    ok_once(CM_Set_DevNode_Registry_PropertyW(Child, CM_DRP_SECURITY, Descriptor, Size, 0), (ULONG)CR_SUCCESS);
    LocalFree(Descriptor);

    ok_once(CM_Query_And_Remove_SubTreeW(Child, &VetoType, VetoName, RTL_NUMBER_OF(VetoName), CM_REMOVE_UI_NOT_OK),
            (ULONG)CR_SUCCESS);
    SetRequest(L"SlowAddDevice", 1);
    Thread = CreateThread(NULL, 0, SetUpChild, (PVOID)(ULONG_PTR)Child, 0, NULL);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (Thread != NULL)
    {
        Start = GetTickCount();
        while (!ReadValue(L"AddDeviceEntered", &Value) && GetTickCount() - Start < TEST_WAIT_MS)
            Sleep(10);
        File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        ok(File == INVALID_HANDLE_VALUE, "The child was opened while its stack was built\n");
        if (File != INVALID_HANDLE_VALUE)
            CloseHandle(File);
        ok_once(WaitForSingleObject(Thread, TEST_WAIT_MS), WAIT_OBJECT_0);
        CloseHandle(Thread);
    }
    SetRequest(L"SlowAddDevice", 0);
    ok_once(SecureChild(Bus, L"D:(A;;FA;;;WD)"), (ULONG)ERROR_SUCCESS);
}

/* The security descriptor a device's registry holds covers its stack once its drivers are added (SPDRP_SECURITY) */
static VOID CheckDeviceSecurity(DEVINST Bus)
{
    ok_once(SecureChild(Bus, L"D:(D;;FA;;;SY)(D;;FA;;;BA)(A;;FA;;;WD)"), (ULONG)ERROR_ACCESS_DENIED);
    ok_once(SecureChild(Bus, L"D:(A;;FA;;;WD)"), (ULONG)ERROR_SUCCESS);
}

/* The child's stacks that are still attached: each AddDevice adds one, each remove request takes one away */
static ULONG LiveStacks(VOID)
{
    DWORD Added, Removed;

    if (!ReadValue(L"ChildAddDevices", &Added) || !ReadValue(L"ChildFdoRemoves", &Removed))
        return MAXULONG;
    return Added - Removed;
}

static BOOL WaitChildProblem(DEVINST Bus, ULONG Expected)
{
    ULONG Status = 0, Problem = 0;
    DWORD Start = GetTickCount();
    DEVINST Child;

    do
    {
        if (CM_Get_Child(&Child, Bus, 0) == CR_SUCCESS && CM_Get_DevNode_Status(&Status, &Problem, Child, 0) == CR_SUCCESS &&
            (Status & DN_HAS_PROBLEM) && Problem == Expected)
        {
            return TRUE;
        }
        Sleep(10);
    } while (GetTickCount() - Start < TEST_WAIT_MS);

    return FALSE;
}

/* A disabled child that is uninstalled is installed again, enabled, when user mode rescans the devices: the uninstall
 * deleted the instance key that held its CONFIGFLAG_DISABLED */
static VOID CheckReinstallDisabled(DEVINST Bus)
{
    SP_DEVINFO_DATA Device = { sizeof(Device) };
    WCHAR Instance[MAX_DEVICE_ID_LEN];
    ULONG Status = 0, Problem = 0;
    HDEVINFO Devices;
    DEVINST Child, Root;
    BOOL Removed = FALSE;

    if (CM_Get_Child(&Child, Bus, 0) != CR_SUCCESS ||
        CM_Get_Device_IDW(Child, Instance, RTL_NUMBER_OF(Instance), 0) != CR_SUCCESS)
    {
        ok(FALSE, "The bus has no child to disable\n");
        return;
    }

    /* The reloaded bus driver would eject its child again at the rescan: CheckEject leaves its request set */
    SetRequest(L"EjectChild", 0);
    ok_once(CM_Disable_DevNode(Child, CM_DISABLE_UI_NOT_OK | CM_DISABLE_PERSIST), (ULONG)CR_SUCCESS);
    ok(WaitChildProblem(Bus, CM_PROB_DISABLED), "The disabled child has no CM_PROB_DISABLED\n");

    Devices = SetupDiCreateDeviceInfoList(NULL, NULL);
    if (Devices != INVALID_HANDLE_VALUE && SetupDiOpenDeviceInfoW(Devices, Instance, NULL, 0, &Device))
        Removed = SetupDiCallClassInstaller(DIF_REMOVE, Devices, &Device);
    if (Devices != INVALID_HANDLE_VALUE)
        SetupDiDestroyDeviceInfoList(Devices);
    ok(Removed, "Uninstalling %ls failed: %lu\n", Instance, GetLastError());
    if (!Removed)
        return;

    ok_once(CM_Locate_DevNodeW(&Root, NULL, CM_LOCATE_DEVNODE_NORMAL), (ULONG)CR_SUCCESS);
    ok_once(CM_Reenumerate_DevNode(Root, CM_REENUMERATE_SYNCHRONOUS), (ULONG)CR_SUCCESS);

    ok(ChildStarted(Bus, TEST_WAIT_MS), "The uninstalled disabled child was not installed again on a rescan\n");
    ok(CM_Get_Child(&Child, Bus, 0) == CR_SUCCESS && CM_Get_DevNode_Status(&Status, &Problem, Child, 0) == CR_SUCCESS &&
       !(Status & DN_HAS_PROBLEM),
       "The reinstalled child kept problem %lu (status 0x%lx)\n", Problem, Status);
}

/* A device that fails once its drivers are added gets its remove request and starts over with one stack only */
static VOID CheckFailedStack(DEVINST Bus)
{
    static const BYTE Broken[] = { 1, 2, 3, 4 };
    PLUGPLAY_CONTROL_DEVICE_CONTROL_DATA Reset;
    WCHAR Instance[MAX_DEVICE_ID_LEN];
    WCHAR VetoName[MAX_PATH];
    PNP_VETO_TYPE VetoType;
    DWORD Before, After;
    DEVINST Child;
    HKEY Key;

    if (CM_Get_Child(&Child, Bus, 0) != CR_SUCCESS || CM_Get_Device_IDW(Child, Instance, RTL_NUMBER_OF(Instance), 0) != CR_SUCCESS ||
        CM_Open_DevNode_Key(Child, KEY_SET_VALUE, 0, RegDisposition_OpenAlways, &Key, CM_REGISTRY_HARDWARE) != CR_SUCCESS)
    {
        ok(FALSE, "The child's device parameters cannot be opened\n");
        return;
    }

    ok_once(RegSetValueExW(Key, L"Security", 0, REG_BINARY, Broken, sizeof(Broken)), ERROR_SUCCESS);
    ok_once(CM_Query_And_Remove_SubTreeW(Child, &VetoType, VetoName, RTL_NUMBER_OF(VetoName), CM_REMOVE_UI_NOT_OK),
            (ULONG)CR_SUCCESS);
    CM_Setup_DevNode(Child, CM_SETUP_DEVNODE_READY);
    ok(WaitChildProblem(Bus, CM_PROB_REGISTRY), "A broken security descriptor did not give the child CM_PROB_REGISTRY\n");
    ok_once(LiveStacks(), 0UL);

    RtlInitUnicodeString(&Reset.DeviceInstance, Instance);
    NtPlugPlayControl(PlugPlayControlResetDevice, &Reset, sizeof(Reset));
    ok(WaitChildProblem(Bus, CM_PROB_REGISTRY), "The reset child lost CM_PROB_REGISTRY\n");
    ok_once(LiveStacks(), 0UL);

    RegDeleteValueW(Key, L"Security");
    RegCloseKey(Key);
    ok_once(CM_Setup_DevNode(Child, CM_SETUP_DEVNODE_READY), (ULONG)CR_SUCCESS);
    ok(ChildStarted(Bus, TEST_WAIT_MS), "The child did not start again\n");
    ok_once(LiveStacks(), 1UL);

    SetRequest(L"FailChildStart", 1);
    ok_once(CM_Query_And_Remove_SubTreeW(Child, &VetoType, VetoName, RTL_NUMBER_OF(VetoName), CM_REMOVE_UI_NOT_OK),
            (ULONG)CR_SUCCESS);
    CM_Setup_DevNode(Child, CM_SETUP_DEVNODE_READY);
    ok(WaitChildProblem(Bus, CM_PROB_FAILED_START), "The child that failed its start has no CM_PROB_FAILED_START\n");
    ok_once(LiveStacks(), 0UL);

    /* Unplugged after its stack was removed, the child's PDO gets the remove request that lets its bus delete it */
    Before = After = 0;
    ReadValue(L"ChildPdoRemoves", &Before);
    SetRequest(L"HideChild", 1);
    ok_once(CM_Reenumerate_DevNode(Bus, CM_REENUMERATE_SYNCHRONOUS), (ULONG)CR_SUCCESS);
    ok(ReadValue(L"ChildPdoRemoves", &After) && After == Before + 1, "The unplugged child's PDO got %lu remove requests\n",
       After - Before);
    SetRequest(L"FailChildStart", 0);
    SetRequest(L"HideChild", 0);
    ok_once(CM_Reenumerate_DevNode(Bus, CM_REENUMERATE_SYNCHRONOUS), (ULONG)CR_SUCCESS);

    ok_once(CM_Setup_DevNode(Child, CM_SETUP_DEVNODE_READY), (ULONG)CR_SUCCESS);
    ok(ChildStarted(Bus, TEST_WAIT_MS), "The child did not start after its failed start\n");
    ok_once(LiveStacks(), 1UL);
}

#define IOCTL_HOLD_CHILD CTL_CODE(FILE_DEVICE_UNKNOWN, 0x801, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_RELEASE_CHILD CTL_CODE(FILE_DEVICE_UNKNOWN, 0x802, METHOD_BUFFERED, FILE_ANY_ACCESS)

/* A driver registered for target device change on the child is asked before the child's removal: refusing keeps the
 * child and tells it the removal is cancelled; closing its handle lets the child go and tells it the removal completes */
/* An application holding the child registered its window on its handle; it denies the query or closes the handle */
typedef struct _APP_HOLDER
{
    HANDLE File;
    HWND Window;
    HDEVNOTIFY Notify;
    BOOL Deny;
    HANDLE Ready;
    HANDLE Heard;
    DWORD Codes[8];
    LONG Count;
} APP_HOLDER, *PAPP_HOLDER;

static APP_HOLDER AppHolder;

static LRESULT CALLBACK AppHolderProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    LONG Index;

    if (Message != WM_DEVICECHANGE)
        return DefWindowProcW(Window, Message, wParam, lParam);

    Index = InterlockedIncrement(&AppHolder.Count) - 1;
    if (Index < (LONG)RTL_NUMBER_OF(AppHolder.Codes))
        AppHolder.Codes[Index] = (DWORD)wParam;
    SetEvent(AppHolder.Heard);

    if (wParam != DBT_DEVICEQUERYREMOVE)
        return TRUE;
    if (AppHolder.Deny)
        return BROADCAST_QUERY_DENY;
    CloseHandle(AppHolder.File);
    AppHolder.File = INVALID_HANDLE_VALUE;
    return TRUE;
}

static DWORD WINAPI AppHolderThread(PVOID Context)
{
    DEV_BROADCAST_HANDLE Filter;
    WNDCLASSW Class;
    MSG Message;

    UNREFERENCED_PARAMETER(Context);

    ZeroMemory(&Class, sizeof(Class));
    Class.lpfnWndProc = AppHolderProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"KmtestAppHolder";
    RegisterClassW(&Class);
    AppHolder.Window = CreateWindowExW(0, Class.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, Class.hInstance, NULL);

    ZeroMemory(&Filter, sizeof(Filter));
    Filter.dbch_size = sizeof(Filter);
    Filter.dbch_devicetype = DBT_DEVTYP_HANDLE;
    Filter.dbch_handle = AppHolder.File;
    if (AppHolder.Window != NULL)
        AppHolder.Notify = RegisterDeviceNotificationW(AppHolder.Window, &Filter, DEVICE_NOTIFY_WINDOW_HANDLE);
    SetEvent(AppHolder.Ready);

    while (AppHolder.Notify != NULL && GetMessageW(&Message, NULL, 0, 0) > 0)
        DispatchMessageW(&Message);

    if (AppHolder.Notify != NULL)
        UnregisterDeviceNotification(AppHolder.Notify);
    if (AppHolder.Window != NULL)
        DestroyWindow(AppHolder.Window);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
    return 0;
}

static BOOL HeardCode(DWORD Code, DWORD Timeout)
{
    DWORD Start = GetTickCount();
    LONG Index;

    for (;;)
    {
        for (Index = 0; Index < AppHolder.Count && Index < (LONG)RTL_NUMBER_OF(AppHolder.Codes); Index++)
        {
            if (AppHolder.Codes[Index] == Code)
                return TRUE;
        }
        if (GetTickCount() - Start >= Timeout || WaitForSingleObject(AppHolder.Heard, Timeout - (GetTickCount() - Start)) != WAIT_OBJECT_0)
            return FALSE;
    }
}

static VOID CheckApplicationHolder(DEVINST Bus, DEVINST Child, BOOL Deny)
{
    WCHAR VetoName[MAX_PATH], Path[MAX_PATH] = L"\\\\?\\GLOBALROOT";
    PNP_VETO_TYPE VetoType = PNP_VetoTypeUnknown;
    ULONG Size = sizeof(Path) - sizeof(L"\\\\?\\GLOBALROOT");
    HANDLE Thread;
    CONFIGRET Result;

    ZeroMemory(&AppHolder, sizeof(AppHolder));
    AppHolder.Deny = Deny;
    ok_once(CM_Get_DevNode_Registry_PropertyW(Child, CM_DRP_PHYSICAL_DEVICE_OBJECT_NAME, NULL,
                                              Path + wcslen(Path), &Size, 0), (ULONG)CR_SUCCESS);
    AppHolder.File = CreateFileW(Path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(AppHolder.File != INVALID_HANDLE_VALUE, "%ls cannot be opened: %lu\n", Path, GetLastError());
    if (AppHolder.File == INVALID_HANDLE_VALUE)
        return;

    AppHolder.Ready = CreateEventW(NULL, FALSE, FALSE, NULL);
    AppHolder.Heard = CreateEventW(NULL, FALSE, FALSE, NULL);
    Thread = CreateThread(NULL, 0, AppHolderThread, NULL, 0, NULL);
    ok(Thread != NULL, "The holder thread did not start: %lu\n", GetLastError());
    if (Thread != NULL)
    {
        ok_once(WaitForSingleObject(AppHolder.Ready, TEST_WAIT_MS), WAIT_OBJECT_0);
        ok(AppHolder.Notify != NULL, "The window did not register on the handle\n");

        Result = CM_Query_And_Remove_SubTreeW(Child, &VetoType, VetoName, RTL_NUMBER_OF(VetoName), CM_REMOVE_UI_NOT_OK);
        ok(HeardCode(DBT_DEVICEQUERYREMOVE, 0), "The window was not asked before the removal\n");
        if (Deny)
        {
            ok_eq_ulong(Result, (ULONG)CR_REMOVE_VETOED);
            ok_eq_ulong((ULONG)VetoType, (ULONG)PNP_VetoWindowsApp);
            ok(ChildStarted(Bus, 0), "The child went although the application denied its removal\n");
            ok(HeardCode(DBT_DEVICEQUERYREMOVEFAILED, TEST_WAIT_MS), "The window did not hear that the removal failed\n");
        }
        else
        {
            ok_eq_ulong(Result, (ULONG)CR_SUCCESS);
            ok(AppHolder.File == INVALID_HANDLE_VALUE, "The window kept its handle\n");
            ok(HeardCode(DBT_DEVICEREMOVECOMPLETE, TEST_WAIT_MS), "The window did not hear that the removal completed\n");
        }

        if (AppHolder.Window != NULL)
            PostMessageW(AppHolder.Window, WM_QUIT, 0, 0);
        ok_once(WaitForSingleObject(Thread, TEST_WAIT_MS), WAIT_OBJECT_0);
        CloseHandle(Thread);
    }

    if (AppHolder.File != INVALID_HANDLE_VALUE)
        CloseHandle(AppHolder.File);
    CloseHandle(AppHolder.Ready);
    CloseHandle(AppHolder.Heard);
}

static DWORD CALLBACK CmHolderCallback(HCMNOTIFICATION Notify, PVOID Context, CM_NOTIFY_ACTION Action,
                                       PCM_NOTIFY_EVENT_DATA EventData, DWORD EventDataSize)
{
    LONG Index;

    UNREFERENCED_PARAMETER(Notify);
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(EventData);
    UNREFERENCED_PARAMETER(EventDataSize);

    Index = InterlockedIncrement(&AppHolder.Count) - 1;
    if (Index < (LONG)RTL_NUMBER_OF(AppHolder.Codes))
        AppHolder.Codes[Index] = (DWORD)Action;
    SetEvent(AppHolder.Heard);

    if (Action != CM_NOTIFY_ACTION_DEVICEQUERYREMOVE)
        return ERROR_SUCCESS;
    if (AppHolder.Deny)
        return ERROR_CANCELLED;
    CloseHandle(AppHolder.File);
    AppHolder.File = INVALID_HANDLE_VALUE;
    return ERROR_SUCCESS;
}

/* The same holder registered through CM_Register_Notification on its handle: its callback answers the query */
static VOID CheckCmHolder(DEVINST Bus, DEVINST Child, BOOL Deny)
{
    WCHAR VetoName[MAX_PATH], Path[MAX_PATH] = L"\\\\?\\GLOBALROOT";
    PNP_VETO_TYPE VetoType = PNP_VetoTypeUnknown;
    ULONG Size = sizeof(Path) - sizeof(L"\\\\?\\GLOBALROOT");
    HCMNOTIFICATION Notify = NULL;
    CM_NOTIFY_FILTER Filter;
    CONFIGRET Result;

    ZeroMemory(&AppHolder, sizeof(AppHolder));
    AppHolder.Deny = Deny;
    ok_once(CM_Get_DevNode_Registry_PropertyW(Child, CM_DRP_PHYSICAL_DEVICE_OBJECT_NAME, NULL,
                                              Path + wcslen(Path), &Size, 0), (ULONG)CR_SUCCESS);
    AppHolder.File = CreateFileW(Path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(AppHolder.File != INVALID_HANDLE_VALUE, "%ls cannot be opened: %lu\n", Path, GetLastError());
    if (AppHolder.File == INVALID_HANDLE_VALUE)
        return;
    AppHolder.Heard = CreateEventW(NULL, FALSE, FALSE, NULL);

    ZeroMemory(&Filter, sizeof(Filter));
    Filter.cbSize = sizeof(Filter);
    Filter.FilterType = CM_NOTIFY_FILTER_TYPE_DEVICEHANDLE;
    Filter.u.DeviceHandle.hTarget = AppHolder.File;
    ok_once(CM_Register_Notification(&Filter, NULL, CmHolderCallback, &Notify), (ULONG)CR_SUCCESS);

    Result = CM_Query_And_Remove_SubTreeW(Child, &VetoType, VetoName, RTL_NUMBER_OF(VetoName), CM_REMOVE_UI_NOT_OK);
    ok(HeardCode(CM_NOTIFY_ACTION_DEVICEQUERYREMOVE, 0), "The callback was not asked before the removal\n");
    if (Deny)
    {
        ok_eq_ulong(Result, (ULONG)CR_REMOVE_VETOED);
        ok(ChildStarted(Bus, 0), "The child went although the callback denied its removal\n");
        ok(HeardCode(CM_NOTIFY_ACTION_DEVICEQUERYREMOVEFAILED, TEST_WAIT_MS),
           "The callback did not hear that the removal failed\n");
    }
    else
    {
        ok_eq_ulong(Result, (ULONG)CR_SUCCESS);
        ok(AppHolder.File == INVALID_HANDLE_VALUE, "The callback kept its handle\n");
        ok(HeardCode(CM_NOTIFY_ACTION_DEVICEREMOVECOMPLETE, TEST_WAIT_MS),
           "The callback did not hear that the removal completed\n");
    }

    if (Notify != NULL)
        ok_once(CM_Unregister_Notification(Notify), (ULONG)CR_SUCCESS);
    if (AppHolder.File != INVALID_HANDLE_VALUE)
        CloseHandle(AppHolder.File);
    CloseHandle(AppHolder.Heard);
}

static VOID CheckApplicationRemoval(DEVINST Bus)
{
    DEVINST Child;

    if (CM_Get_Child(&Child, Bus, 0) != CR_SUCCESS)
    {
        ok(FALSE, "The bus has no child\n");
        return;
    }

    CheckApplicationHolder(Bus, Child, TRUE);
    CheckApplicationHolder(Bus, Child, FALSE);
    ok_once(CM_Setup_DevNode(Child, CM_SETUP_DEVNODE_READY), (ULONG)CR_SUCCESS);
    ok(ChildStarted(Bus, TEST_WAIT_MS), "The child did not start again\n");

    CheckCmHolder(Bus, Child, TRUE);
    CheckCmHolder(Bus, Child, FALSE);
    ok_once(CM_Setup_DevNode(Child, CM_SETUP_DEVNODE_READY), (ULONG)CR_SUCCESS);
    ok(ChildStarted(Bus, TEST_WAIT_MS), "The child did not start again after the callback let it go\n");
}

static VOID CheckTargetRemoval(DEVINST Bus)
{
    WCHAR VetoName[MAX_PATH];
    PNP_VETO_TYPE VetoType;
    DWORD Mode, Returned, Value = 0;
    DEVINST Child;
    HANDLE File;

    if (CM_Get_Child(&Child, Bus, 0) != CR_SUCCESS)
    {
        ok(FALSE, "The bus has no child\n");
        return;
    }
    File = OpenDevice(Bus, 0);
    if (File == INVALID_HANDLE_VALUE)
        return;

    Mode = 1;
    ok(DeviceIoControl(File, IOCTL_HOLD_CHILD, &Mode, sizeof(Mode), NULL, 0, &Returned, NULL),
       "The holder did not register on the child: %lu\n", GetLastError());
    ok_once(CM_Query_And_Remove_SubTreeW(Child, &VetoType, VetoName, RTL_NUMBER_OF(VetoName), CM_REMOVE_UI_NOT_OK),
            (ULONG)CR_REMOVE_VETOED);
    ok(ChildStarted(Bus, 0), "The child went although its holder refused\n");
    ok(ReadValue(L"HoldQueryRemoves", &Value) && Value == 1, "The holder was not asked (%lu)\n", Value);
    ok(ReadValue(L"HoldCancels", &Value) && Value == 1, "The holder did not hear the removal was cancelled (%lu)\n", Value);
    ok(DeviceIoControl(File, IOCTL_RELEASE_CHILD, NULL, 0, NULL, 0, &Returned, NULL), "Release failed: %lu\n", GetLastError());

    /* A holder that registers again when the removal is cancelled is told once; its new registration hears the next query */
    Mode = 4;
    ok(DeviceIoControl(File, IOCTL_HOLD_CHILD, &Mode, sizeof(Mode), NULL, 0, &Returned, NULL),
       "The holder did not register on the child: %lu\n", GetLastError());
    ok_once(CM_Query_And_Remove_SubTreeW(Child, &VetoType, VetoName, RTL_NUMBER_OF(VetoName), CM_REMOVE_UI_NOT_OK),
            (ULONG)CR_REMOVE_VETOED);
    ok(ReadValue(L"HoldCancels", &Value) && Value == 2, "The cancelled removal reached the holder %lu times\n", Value - 1);
    ok(ReadValue(L"HoldReregistered", &Value) && Value == 1, "The holder did not register again (%lu)\n", Value);
    ok_once(CM_Query_And_Remove_SubTreeW(Child, &VetoType, VetoName, RTL_NUMBER_OF(VetoName), CM_REMOVE_UI_NOT_OK),
            (ULONG)CR_REMOVE_VETOED);
    ok(ReadValue(L"HoldQueryRemoves", &Value) && Value == 3, "The new registration was not asked (%lu)\n", Value);
    ok(ReadValue(L"HoldCancels", &Value) && Value == 3, "The second cancelled removal reached the holder %lu times\n", Value - 2);
    ok(ChildStarted(Bus, 0), "The child went although its holder refused\n");
    ok(DeviceIoControl(File, IOCTL_RELEASE_CHILD, NULL, 0, NULL, 0, &Returned, NULL), "Release failed: %lu\n", GetLastError());

    /* A handle nobody closes keeps the child */
    Mode = 3;
    VetoType = PNP_VetoTypeUnknown;
    ok(DeviceIoControl(File, IOCTL_HOLD_CHILD, &Mode, sizeof(Mode), NULL, 0, &Returned, NULL),
       "The holder did not open the child: %lu\n", GetLastError());
    ok_once(CM_Query_And_Remove_SubTreeW(Child, &VetoType, VetoName, RTL_NUMBER_OF(VetoName), CM_REMOVE_UI_NOT_OK),
            (ULONG)CR_REMOVE_VETOED);
    ok_eq_ulong((ULONG)VetoType, (ULONG)PNP_VetoOutstandingOpen);
    ok(ChildStarted(Bus, 0), "The child went with a handle still open\n");
    ok(DeviceIoControl(File, IOCTL_RELEASE_CHILD, NULL, 0, NULL, 0, &Returned, NULL), "Release failed: %lu\n", GetLastError());

    Mode = 2;
    ok(DeviceIoControl(File, IOCTL_HOLD_CHILD, &Mode, sizeof(Mode), NULL, 0, &Returned, NULL),
       "The holder did not register on the child: %lu\n", GetLastError());
    ok_once(CM_Query_And_Remove_SubTreeW(Child, &VetoType, VetoName, RTL_NUMBER_OF(VetoName), CM_REMOVE_UI_NOT_OK),
            (ULONG)CR_SUCCESS);
    ok(ReadValue(L"HoldQueryRemoves", &Value) && Value == 4, "The holder was not asked again (%lu)\n", Value);
    ok(ReadValue(L"HoldCompletes", &Value) && Value == 1, "The holder did not hear the removal completed (%lu)\n", Value);
    ok(DeviceIoControl(File, IOCTL_RELEASE_CHILD, NULL, 0, NULL, 0, &Returned, NULL), "Release failed: %lu\n", GetLastError());

    CloseHandle(File);
    ok_once(CM_Setup_DevNode(Child, CM_SETUP_DEVNODE_READY), (ULONG)CR_SUCCESS);
    ok(ChildStarted(Bus, TEST_WAIT_MS), "The child did not start again\n");
}

static VOID RestartChild(DEVINST Bus)
{
    WCHAR VetoName[MAX_PATH];
    PNP_VETO_TYPE VetoType;
    DEVINST Child;

    if (CM_Get_Child(&Child, Bus, 0) != CR_SUCCESS)
    {
        ok(FALSE, "The bus has no child to restart\n");
        return;
    }
    ok_once(CM_Query_And_Remove_SubTreeW(Child, &VetoType, VetoName, RTL_NUMBER_OF(VetoName), CM_REMOVE_UI_NOT_OK),
            (ULONG)CR_SUCCESS);
    ok_once(CM_Setup_DevNode(Child, CM_SETUP_DEVNODE_READY), (ULONG)CR_SUCCESS);
    ok(ChildStarted(Bus, TEST_WAIT_MS), "The child did not start again\n");
}

/* A memory window of 4 GB or more is assigned whole, with its scaled length (CM_RESOURCE_MEMORY_LARGE): here
 * 8 GB at the top of its 64 to 256 GB range */
static VOID CheckLargeMemory(DEVINST Bus)
{
    DWORD Value = 0;

    SetRequest(L"LargeMemory", 1);
    RestartChild(Bus);
    ok(ReadValue(L"StartLargeMemory", &Value) && Value == (8 | (248 << 16)),
       "The child got no 8 GB window at 248 GB (0x%lx)\n", Value);

    SetRequest(L"LargeMemory", 0);
    RestartChild(Bus);
}

/* The four messages of one MSI block reach the processor and address of its single address register, with
 * consecutive data */
static VOID CheckMessageBlock(DEVINST Bus)
{
    DWORD Value = 0;

    SetRequest(L"MessageBlock", 4);
    RestartChild(Bus);
    if (skip(!KmtMessageSupport.MayConnectNoMessages || !ReadValue(L"MessageBlockStatus", &Value) ||
                 Value != (DWORD)STATUS_NOT_SUPPORTED,
             "The system connects no messages for this device\n"))
    {
        SetRequest(L"MessageBlock", 0);
        RestartChild(Bus);
        return;
    }
    ok(ReadValue(L"MessageBlockStatus", &Value) && Value == 0, "Connecting the message block failed (0x%lx)\n", Value);
    ok(ReadValue(L"MessageBlockCount", &Value) && Value == 4, "The child got %lu messages instead of 4\n", Value);
    Value = 0;
    ok(ReadValue(L"MessageBlockShared", &Value) && Value == 7,
       "The messages do not share one target (%lu), one address (%lu) and consecutive data (%lu)\n",
       Value & 1, (Value >> 1) & 1, (Value >> 2) & 1);

    SetRequest(L"MessageBlock", 0);
    RestartChild(Bus);
}

/* A bus that reports no requirements still lets the function driver add some; the wait only bounds a lost restart */
static VOID CheckNoRequirements(DEVINST Bus)
{
    DWORD Start, Value = 0;

    SetRequest(L"NoRequirements", 1);
    RestartChild(Bus);
    ok(ReadValue(L"NoListFilterSeen", &Value) && Value == 1,
       "The function driver was not asked to filter a device without requirements (%lu)\n", Value);
    Value = 0;
    ok(ReadValue(L"NoListStartMask", &Value) && Value == 3,
       "The device did not start with the requirements its function driver added (mask %lu)\n", Value);
    Start = GetTickCount();
    Value = 0;
    while (!ReadValue(L"NoListRestartMask", &Value) && GetTickCount() - Start < TEST_WAIT_MS)
        Sleep(10);
    ok(Value == 3, "The restart did not carry the requirements the function driver added (mask %lu)\n", Value);

    SetRequest(L"NoListEmpty", 1);
    RestartChild(Bus);
    Value = MAXDWORD;
    ok(ReadValue(L"NoListStartMask", &Value) && Value == 0, "The device started with resources nobody asked for (mask %lu)\n", Value);

    SetRequest(L"NoListEmpty", 0);
    SetRequest(L"NoRequirements", 0);
    RestartChild(Bus);
    Value = 0;
    ok(ReadValue(L"StartPrivateMask", &Value) && Value == 3,
       "A device that once needed no resources was not asked for its requirements after its removal (mask %lu)\n", Value);
}

/* Uninstalls the child and rescans the devices, which set it up again as a new device */
static VOID ReinstallChild(DEVINST Child)
{
    SP_DEVINFO_DATA Device = { sizeof(Device) };
    WCHAR Instance[MAX_DEVICE_ID_LEN];
    HDEVINFO Devices;
    DEVINST Root;
    BOOL Removed = FALSE;

    if (CM_Get_Device_IDW(Child, Instance, RTL_NUMBER_OF(Instance), 0) != CR_SUCCESS)
    {
        ok(FALSE, "The child has no instance ID\n");
        return;
    }
    Devices = SetupDiCreateDeviceInfoList(NULL, NULL);
    if (Devices != INVALID_HANDLE_VALUE && SetupDiOpenDeviceInfoW(Devices, Instance, NULL, 0, &Device))
        Removed = SetupDiCallClassInstaller(DIF_REMOVE, Devices, &Device);
    if (Devices != INVALID_HANDLE_VALUE)
        SetupDiDestroyDeviceInfoList(Devices);
    ok(Removed, "Uninstalling %ls failed: %lu\n", Instance, GetLastError());
    if (!Removed)
        return;
    ok_once(CM_Locate_DevNodeW(&Root, NULL, CM_LOCATE_DEVNODE_NORMAL), (ULONG)CR_SUCCESS);
    ok_once(CM_Reenumerate_DevNode(Root, CM_REENUMERATE_SYNCHRONOUS), (ULONG)CR_SUCCESS);
}

/* A setting held by another driver is not given to the child, which is left with a resource conflict until it is
 * set up again: CM_Setup_DevNode does not restart a device that needs a restart */
static BOOL CheckOccupiedMemory(DEVINST Bus)
{
    WCHAR VetoName[MAX_PATH];
    PNP_VETO_TYPE VetoType;
    ULONG Status = 0, Problem = 0;
    DEVINST Child;
    DWORD Value = 0;

    if (CM_Get_Child(&Child, Bus, 0) != CR_SUCCESS)
    {
        ok(FALSE, "The bus has no child\n");
        return FALSE;
    }
    SetRequest(L"OccupiedMemory", 1);
    ok_once(CM_Query_And_Remove_SubTreeW(Child, &VetoType, VetoName, RTL_NUMBER_OF(VetoName), CM_REMOVE_UI_NOT_OK),
            (ULONG)CR_SUCCESS);
    ok_once(CM_Setup_DevNode(Child, CM_SETUP_DEVNODE_READY), (ULONG)CR_SUCCESS);
    ok(ReadValue(L"OccupiedClaim", &Value) && Value == STATUS_SUCCESS, "The page was not claimed (0x%lx)\n", Value);
    ok(WaitChildProblem(Bus, CM_PROB_NORMAL_CONFLICT), "The child started on a page another driver holds\n");
    ok_once(CM_Get_DevNode_Status(&Status, &Problem, Child, 0), (ULONG)CR_SUCCESS);
    ok(Status & DN_NEED_RESTART, "The child left with a resource conflict does not need a restart (status 0x%lx)\n", Status);

    SetRequest(L"OccupiedMemory", 0);
    ok_once(CM_Setup_DevNode(Child, CM_SETUP_DEVNODE_READY), (ULONG)CR_SUCCESS);
    ok(!ChildStarted(Bus, 0), "The child that needs a restart started again\n");
    ok(WaitChildProblem(Bus, CM_PROB_NORMAL_CONFLICT), "The child that needs a restart lost its resource conflict\n");

    ReinstallChild(Child);
    ok(ChildStarted(Bus, TEST_WAIT_MS), "The child set up again did not start\n");
    Status = 0;
    ok(CM_Get_Child(&Child, Bus, 0) == CR_SUCCESS && CM_Get_DevNode_Status(&Status, &Problem, Child, 0) == CR_SUCCESS &&
       !(Status & DN_NEED_RESTART),
       "The child that started again still needs a restart (status 0x%lx)\n", Status);
    return ChildStarted(Bus, 0);
}

/* A block of messages that cannot be allocated is not cut down to one message: with no other choice the child is
 * left with a resource conflict */
static VOID CheckMessageFallback(DEVINST Bus)
{
    WCHAR VetoName[MAX_PATH];
    ULONG Status = 0, Problem = 0;
    PNP_VETO_TYPE VetoType;
    DEVINST Child;
    DWORD Start;

    if (CM_Get_Child(&Child, Bus, 0) != CR_SUCCESS)
    {
        ok(FALSE, "The bus has no child\n");
        return;
    }
    SetRequest(L"MessageBlock", 32);
    ok_once(CM_Query_And_Remove_SubTreeW(Child, &VetoType, VetoName, RTL_NUMBER_OF(VetoName), CM_REMOVE_UI_NOT_OK),
            (ULONG)CR_SUCCESS);
    ok_once(CM_Setup_DevNode(Child, CM_SETUP_DEVNODE_READY), (ULONG)CR_SUCCESS);
    Start = GetTickCount();
    while ((CM_Get_DevNode_Status(&Status, &Problem, Child, 0) != CR_SUCCESS || !(Status & (DN_STARTED | DN_HAS_PROBLEM))) &&
           GetTickCount() - Start < TEST_WAIT_MS)
    {
        Sleep(10);
    }
    if (KmtMessageSupport.StartsWithManyMessages)
    {
        ok(Status & DN_STARTED, "The child that asks for 32 messages did not start (status 0x%lx, problem %lu)\n",
           Status, Problem);
    }
    else
    {
        ok(!(Status & DN_STARTED), "The child that asks for 32 messages started (status 0x%lx)\n", Status);
        ok((Status & DN_HAS_PROBLEM) && Problem == CM_PROB_NORMAL_CONFLICT,
           "The child that asks for 32 messages has problem %lu (status 0x%lx), expected a resource conflict\n",
           Problem, Status);
    }

    SetRequest(L"MessageBlock", 0);
    ok_once(CM_Disable_DevNode(Child, CM_DISABLE_UI_NOT_OK), (ULONG)CR_SUCCESS);
    ok_once(CM_Enable_DevNode(Child, 0), (ULONG)CR_SUCCESS);
    ok(ChildStarted(Bus, TEST_WAIT_MS), "The child disabled and enabled again did not start\n");
}

/* A device starts on the setting its boot configuration names when its requirements allow it, and on another when that one is held */
/* A resource conflict is final: the child does not start later by itself */
static BOOL ChildStartedWithoutConflict(DEVINST Bus)
{
    ULONG Status = 0, Problem = 0;
    DWORD Start = GetTickCount();
    DEVINST Child;

    while (!ChildStarted(Bus, 0))
    {
        if ((CM_Get_Child(&Child, Bus, 0) == CR_SUCCESS && CM_Get_DevNode_Status(&Status, &Problem, Child, 0) == CR_SUCCESS &&
             (Status & DN_HAS_PROBLEM) && Problem == CM_PROB_NORMAL_CONFLICT) ||
            GetTickCount() - Start >= TEST_WAIT_MS)
        {
            return FALSE;
        }
        Sleep(10);
    }
    return TRUE;
}

/* FALSE when the child did not start: another device can claim the range, and every later check would wait in vain */
static BOOL CheckBootSetting(DEVINST Bus)
{
    WCHAR VetoName[MAX_PATH];
    PNP_VETO_TYPE VetoType;
    DEVINST Child;
    DWORD Value = 0;

    if (CM_Get_Child(&Child, Bus, 0) != CR_SUCCESS)
    {
        ok(FALSE, "The bus has no child\n");
        return FALSE;
    }
    SetRequest(L"BootSetting", 1);
    ok_once(CM_Query_And_Remove_SubTreeW(Child, &VetoType, VetoName, RTL_NUMBER_OF(VetoName), CM_REMOVE_UI_NOT_OK),
            (ULONG)CR_SUCCESS);
    ok_once(CM_Setup_DevNode(Child, CM_SETUP_DEVNODE_READY), (ULONG)CR_SUCCESS);
    if (!ChildStartedWithoutConflict(Bus))
    {
        ok(FALSE, "The child did not start with a boot configuration\n");
        return FALSE;
    }
    ok(ReadValue(L"StartBootPage", &Value) && Value == 0x21 + 1,
       "The child started on page %lu of its range, not on its boot page\n", Value);

    SetRequest(L"BootSettingTaken", 1);
    ok_once(CM_Query_And_Remove_SubTreeW(Child, &VetoType, VetoName, RTL_NUMBER_OF(VetoName), CM_REMOVE_UI_NOT_OK),
            (ULONG)CR_SUCCESS);
    ok_once(CM_Setup_DevNode(Child, CM_SETUP_DEVNODE_READY), (ULONG)CR_SUCCESS);
    if (!ChildStartedWithoutConflict(Bus))
    {
        ok(FALSE, "The child did not start beside a held boot page\n");
        return FALSE;
    }
    Value = 0;
    ok(ReadValue(L"StartBootPage", &Value) && Value == 0x100,
       "The child started on page %lu of its range, not on the highest free one\n", Value);

    SetRequest(L"BootSettingTaken", 0);
    SetRequest(L"BootSetting", 0);
    ok_once(CM_Query_And_Remove_SubTreeW(Child, &VetoType, VetoName, RTL_NUMBER_OF(VetoName), CM_REMOVE_UI_NOT_OK),
            (ULONG)CR_SUCCESS);
    ok_once(CM_Setup_DevNode(Child, CM_SETUP_DEVNODE_READY), (ULONG)CR_SUCCESS);
    Value = ChildStartedWithoutConflict(Bus);
    ok(Value, "The child did not start again\n");
    return Value;
}

/* The bus driver asks for its child's eject at the next enumeration; the wait only bounds a lost eject */
static VOID CheckEject(DEVINST Bus)
{
    DWORD Start, Value = 1;
    ULONG Status = 0, Problem = 0;
    DEVINST Child;
    HKEY Key;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, ServiceKey, 0, KEY_SET_VALUE, &Key) != ERROR_SUCCESS)
    {
        ok(FALSE, "The fixture's service key is missing\n");
        return;
    }
    RegSetValueExW(Key, L"EjectChild", 0, REG_DWORD, (const BYTE *)&Value, sizeof(Value));
    RegCloseKey(Key);

    ok_once(CM_Reenumerate_DevNode(Bus, CM_REENUMERATE_SYNCHRONOUS), (ULONG)CR_SUCCESS);

    Start = GetTickCount();
    while (!ReadValue(L"EjectAfterRemove", &Value) && GetTickCount() - Start < TEST_WAIT_MS)
        Sleep(10);

    ok(ReadValue(L"EjectAfterRemove", &Value), "The child was not ejected\n");
    ok(Value == 1, "The child was ejected before it was removed\n");

    /* A removal hands user mode nothing to install, so the ejected child stays down */
    ok_once(CMP_WaitNoPendingInstallEvents(TEST_WAIT_MS), (ULONG)WAIT_OBJECT_0);

    if (CM_Get_Child(&Child, Bus, 0) != CR_SUCCESS)
        return;
    ok_once(CM_Get_DevNode_Status(&Status, &Problem, Child, 0), (ULONG)CR_SUCCESS);
    ok(Problem == CM_PROB_HELD_FOR_EJECT, "The ejected child has problem %lu (status 0x%lx)\n", Problem, Status);
}

/* The bus reports itself failed at the next enumeration: it is surprise-removed and gets its remove request
 * after its last handle closes; the waits only bound a lost report */
static VOID CheckFailed(DEVINST Bus)
{
    DWORD Start, Value = 0;
    ULONG Status = 0, Problem = 0;
    HANDLE File;

    File = OpenDevice(Bus, 0);
    if (File == INVALID_HANDLE_VALUE)
        return;

    SetRequest(L"FailBus", 1);
    ok_once(CM_Reenumerate_DevNode(Bus, CM_REENUMERATE_SYNCHRONOUS), (ULONG)CR_SUCCESS);

    Start = GetTickCount();
    while ((CM_Get_DevNode_Status(&Status, &Problem, Bus, 0) != CR_SUCCESS || Problem != CM_PROB_FAILED_POST_START) &&
           GetTickCount() - Start < TEST_WAIT_MS)
    {
        Sleep(10);
    }

    ok(Problem == CM_PROB_FAILED_POST_START, "The failed bus has problem %lu (status 0x%lx)\n", Problem, Status);
    ok(ReadValue(L"BusSurprised", &Value) && Value == 1, "The failed bus was not surprise-removed\n");
    ok(!ReadValue(L"BusFdoRemoves", &Value), "The failed bus was removed while a handle was open\n");

    CloseHandle(File);

    Start = GetTickCount();
    while (!ReadValue(L"BusFdoRemoves", &Value) && GetTickCount() - Start < TEST_WAIT_MS)
        Sleep(10);
    ok(ReadValue(L"BusFdoRemoves", &Value) && Value == 1, "The failed bus was not removed after its last close\n");
}

static VOID RemoveInstance(PCWSTR Instance)
{
    SP_DEVINFO_DATA Device = { sizeof(Device) };
    HDEVINFO Devices = SetupDiCreateDeviceInfoList(NULL, NULL);

    if (Devices == INVALID_HANDLE_VALUE)
        return;
    if (SetupDiOpenDeviceInfoW(Devices, Instance, NULL, 0, &Device))
        SetupDiCallClassInstaller(DIF_REMOVE, Devices, &Device);
    SetupDiDestroyDeviceInfoList(Devices);
}

static BOOL IsFixtureChild(PCWSTR Instance)
{
    return !_wcsnicmp(Instance, ChildDeviceId, wcslen(ChildDeviceId)) ||
           !_wcsnicmp(Instance, NullDeviceId, wcslen(NullDeviceId));
}

static VOID CheckFixtureNames(VOID)
{
    static const struct { PCWSTR Instance; BOOL Ours; } Names[] =
    {
        { L"KMTEST\\FILTERREQCHILD\\0", TRUE },
        { L"KMTEST\\FilterReqChild\\1&2A5F3C71&0&0", TRUE },
        { L"KMTEST\\FILTERREQNULL\\0", TRUE },
        { L"KMTEST\\FILTERREQCHILD2\\0", FALSE },
        { L"KMTEST\\FILTERREQOLD\\1", FALSE },
        { L"KMTEST\\FILTERREQ\\0", FALSE },
        { L"KMTEST\\FILTERREQCHILD", FALSE },
    };
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Names); i++)
    {
        ok(IsFixtureChild(Names[i].Instance) == Names[i].Ours, "%ls %s\n", Names[i].Instance,
           Names[i].Ours ? "is not taken for a child of the fixture" : "is taken for a child of the fixture");
    }
}

static VOID RemoveChildInstances(VOID)
{
    PWSTR List, Instance;
    ULONG Length;
    CONFIGRET Result;

    Result = CM_Get_Device_ID_List_SizeW(&Length, L"KMTEST", CM_GETIDLIST_FILTER_ENUMERATOR);
    ok(Result == CR_SUCCESS, "CM_Get_Device_ID_List_Size failed: %lu\n", Result);
    if (Result != CR_SUCCESS)
        return;
    List = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (Length + 1) * sizeof(WCHAR));
    if (!List)
    {
        ok(FALSE, "No memory for the device list\n");
        return;
    }
    Result = CM_Get_Device_ID_ListW(L"KMTEST", List, Length, CM_GETIDLIST_FILTER_ENUMERATOR);
    ok(Result == CR_SUCCESS, "CM_Get_Device_ID_List failed: %lu\n", Result);
    for (Instance = List; Result == CR_SUCCESS && *Instance; Instance += wcslen(Instance) + 1)
    {
        if (IsFixtureChild(Instance))
            RemoveInstance(Instance);
    }
    HeapFree(GetProcessHeap(), 0, List);
}

static BOOL FindNullChild(DEVINST Bus, PDEVINST Child, PWSTR Instance, ULONG Length)
{
    CONFIGRET Result;

    for (Result = CM_Get_Child(Child, Bus, 0); Result == CR_SUCCESS; Result = CM_Get_Sibling(Child, *Child, 0))
    {
        if (CM_Get_Device_IDW(*Child, Instance, Length, 0) == CR_SUCCESS &&
            !_wcsnicmp(Instance, NullDeviceId, wcslen(NullDeviceId)))
        {
            return TRUE;
        }
    }
    return FALSE;
}

static BOOL DeviceStarted(DEVINST Device, DWORD Timeout)
{
    ULONG Status = 0, Problem = 0;
    DWORD Start = GetTickCount();

    do
    {
        if (CM_Get_DevNode_Status(&Status, &Problem, Device, 0) == CR_SUCCESS && (Status & DN_STARTED))
            return TRUE;
        Sleep(10);
    } while (GetTickCount() - Start < Timeout);

    return FALSE;
}

/* A reported child whose staged driver is a null one is installed by user mode and left down without a problem.
 * A device removed right after its start while user mode installs that child stays removed: its arrival is
 * handled once it is gone and does not set it up again */
static VOID CheckNullChild(DEVINST Bus)
{
    WCHAR Driver[MAX_PATH], Instance[MAX_DEVICE_ID_LEN] = L"";
    WCHAR VetoName[MAX_PATH];
    ULONG Status = 0, Problem = 0, Size;
    PNP_VETO_TYPE VetoType;
    BOOL Configured = FALSE;
    DEVINST Child, Other;
    DWORD Start;

    if (CM_Get_Child(&Other, Bus, 0) != CR_SUCCESS)
    {
        ok(FALSE, "The bus has no child\n");
        return;
    }

    SetRequest(L"NullChild", 1);
    ok_once(CM_Reenumerate_DevNode(Bus, CM_REENUMERATE_SYNCHRONOUS), (ULONG)CR_SUCCESS);

    ok_once(CM_Query_And_Remove_SubTreeW(Other, &VetoType, VetoName, RTL_NUMBER_OF(VetoName), CM_REMOVE_UI_NOT_OK),
            (ULONG)CR_SUCCESS);
    ok_once(CM_Setup_DevNode(Other, CM_SETUP_DEVNODE_READY), (ULONG)CR_SUCCESS);
    ok(DeviceStarted(Other, TEST_WAIT_MS), "The removed child did not start again\n");
    ok_once(CM_Query_And_Remove_SubTreeW(Other, &VetoType, VetoName, RTL_NUMBER_OF(VetoName), CM_REMOVE_UI_NOT_OK),
            (ULONG)CR_SUCCESS);

    Start = GetTickCount();
    do
    {
        Size = sizeof(Driver);
        Configured = FindNullChild(Bus, &Child, Instance, RTL_NUMBER_OF(Instance)) &&
                     CM_Get_DevNode_Status(&Status, &Problem, Child, 0) == CR_SUCCESS && !(Status & DN_HAS_PROBLEM) &&
                     CM_Get_DevNode_Registry_PropertyW(Child, CM_DRP_DRIVER, NULL, Driver, &Size, 0) == CR_SUCCESS;
        if (!Configured)
            Sleep(10);
    } while (!Configured && GetTickCount() - Start < TEST_WAIT_MS);

    ok(Instance[0] != UNICODE_NULL, "The bus did not report the null driver child\n");
    ok(Configured, "%ls was not installed (status 0x%lx, problem %lu)\n", Instance, Status, Problem);
    ok(!(Status & DN_STARTED), "%ls was started (status 0x%lx)\n", Instance, Status);

    ok_once(CMP_WaitNoPendingInstallEvents(TEST_WAIT_MS), (ULONG)WAIT_OBJECT_0);
    ok_once(CM_Get_DevNode_Status(&Status, &Problem, Other, 0), (ULONG)CR_SUCCESS);
    ok(!(Status & DN_STARTED), "The child removed right after its start was started again (status 0x%lx)\n", Status);
    ok_once(CM_Setup_DevNode(Other, CM_SETUP_DEVNODE_READY), (ULONG)CR_SUCCESS);
    ok(DeviceStarted(Other, TEST_WAIT_MS), "The removed child did not start again\n");

    SetRequest(L"NullChild", 0);
    ok_once(CM_Reenumerate_DevNode(Bus, CM_REENUMERATE_SYNCHRONOUS), (ULONG)CR_SUCCESS);
    if (Instance[0] != UNICODE_NULL)
        RemoveInstance(Instance);
}

static BOOL WaitValue(PCWSTR Name, DWORD Timeout)
{
    DWORD Start = GetTickCount(), Value;

    while (!ReadValue(Name, &Value) && GetTickCount() - Start < Timeout)
        Sleep(10);
    return ReadValue(Name, &Value) && Value != 0;
}

static DWORD WINAPI LoadFixtureDriver(PVOID Context)
{
    UNICODE_STRING Service = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services\\KmtestFilterReq");

    *(PNTSTATUS)Context = NtLoadDriver(&Service);
    return 0;
}

/* A PnP driver is unloaded and loaded again once its devices are gone, the interfaces they registered included.
 * A device set up while its driver is still in the DriverEntry of that load waits for the load to finish */
static VOID CheckDriverReload(DEVINST Bus)
{
    NTSTATUS Loaded = STATUS_UNSUCCESSFUL;
    WCHAR VetoName[MAX_PATH];
    PNP_VETO_TYPE VetoType;
    BOOLEAN Enabled;
    NTSTATUS Status;
    HANDLE Thread;

    SetRequest(L"FailBus", 0);
    ok_once(CM_Query_And_Remove_SubTreeW(Bus, &VetoType, VetoName, RTL_NUMBER_OF(VetoName), CM_REMOVE_UI_NOT_OK),
            (ULONG)CR_SUCCESS);
    Status = RtlAdjustPrivilege(SE_LOAD_DRIVER_PRIVILEGE, TRUE, FALSE, &Enabled);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(WaitValue(L"DriverUnloaded", TEST_WAIT_MS), "The fixture driver was not unloaded when its devices were removed\n");

    SetRequest(L"HoldEntry", 1);
    Thread = CreateThread(NULL, 0, LoadFixtureDriver, &Loaded, 0, NULL);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (Thread != NULL)
    {
        ok(WaitValue(L"EntryHeld", TEST_WAIT_MS), "The fixture driver's entry was not reached\n");
        ok_once(CM_Setup_DevNode(Bus, CM_SETUP_DEVNODE_READY), (ULONG)CR_SUCCESS);
        ok_once(WaitForSingleObject(Thread, TEST_WAIT_MS), WAIT_OBJECT_0);
        CloseHandle(Thread);
    }
    SetRequest(L"HoldEntry", 0);

    ok_eq_hex(Loaded, STATUS_SUCCESS);
    ok(ChildStarted(Bus, TEST_WAIT_MS), "The bus did not start again with its driver loaded again\n");
}

/* Returns FALSE when the allocated resources could not be read; an overlap with the test's range is in Start and End */
static BOOL ReadHighMemory(DEVINST Node, RESOURCEID Type, BOOL *Holds, DWORDLONG *Start, DWORDLONG *End)
{
    DWORDLONG First, Last;
    LOG_CONF LogConf;
    RES_DES ResDes, Next;
    CONFIGRET Result, DataResult;
    BYTE Data[512];
    ULONG Size, Header = Type == ResType_MemLarge ? sizeof(MEM_LARGE_DES) : sizeof(MEM_DES);
    BOOL Read = TRUE;

    *Holds = FALSE;
    Result = CM_Get_First_Log_Conf(&LogConf, Node, ALLOC_LOG_CONF);
    if (Result == CR_NO_MORE_LOG_CONF)
        return TRUE;
    ok(Result == CR_SUCCESS, "CM_Get_First_Log_Conf failed: %lu\n", Result);
    if (Result != CR_SUCCESS)
        return FALSE;
    Result = CM_Get_Next_Res_Des(&ResDes, LogConf, Type, NULL, 0);
    while (Result == CR_SUCCESS)
    {
        Size = 0;
        DataResult = CM_Get_Res_Des_Data_Size(&Size, ResDes, 0);
        if (DataResult == CR_SUCCESS && Size >= Header && Size <= sizeof(Data))
            DataResult = CM_Get_Res_Des_Data(ResDes, Data, Size, 0);
        if (DataResult != CR_SUCCESS || Size < Header || Size > sizeof(Data))
        {
            ok(FALSE, "Reading a memory descriptor of %lu bytes failed: %lu\n", Size, DataResult);
            Read = FALSE;
        }
        else
        {
            First = Type == ResType_MemLarge ? ((PMEM_LARGE_DES)Data)->MLD_Alloc_Base : ((PMEM_DES)Data)->MD_Alloc_Base;
            Last = Type == ResType_MemLarge ? ((PMEM_LARGE_DES)Data)->MLD_Alloc_End : ((PMEM_DES)Data)->MD_Alloc_End;
            if (!*Holds && First <= TEST_HIGH_MEMORY_END && Last >= TEST_HIGH_MEMORY_START)
            {
                *Holds = TRUE;
                *Start = First;
                *End = Last;
            }
        }
        Result = CM_Get_Next_Res_Des(&Next, ResDes, Type, NULL, 0);
        CM_Free_Res_Des_Handle(ResDes);
        ResDes = Next;
    }
    ok(Result == CR_NO_MORE_RES_DES, "CM_Get_Next_Res_Des failed: %lu\n", Result);
    CM_Free_Log_Conf_Handle(LogConf);
    return Read && Result == CR_NO_MORE_RES_DES;
}

/* A PCI host bridge may own the addresses three checks ask for, and they are free for no device outside PCI then */
static BOOL HighMemoryFree(VOID)
{
    static const RESOURCEID Types[] = { ResType_Mem, ResType_MemLarge };
    SP_DEVINFO_DATA Device = { sizeof(Device) };
    WCHAR InstanceId[MAX_DEVICE_ID_LEN];
    DWORDLONG Start = 0, End = 0;
    HDEVINFO Devices;
    BOOL Read = TRUE, Holds = FALSE;
    DWORD Index, Error;
    ULONG i;

    Devices = SetupDiGetClassDevsW(NULL, NULL, NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    ok(Devices != INVALID_HANDLE_VALUE, "SetupDiGetClassDevs failed: %lu\n", GetLastError());
    if (Devices == INVALID_HANDLE_VALUE)
        return FALSE;
    for (Index = 0; Read && !Holds; Index++)
    {
        if (!SetupDiEnumDeviceInfo(Devices, Index, &Device))
        {
            Error = GetLastError();
            ok(Error == ERROR_NO_MORE_ITEMS, "SetupDiEnumDeviceInfo failed: %lu\n", Error);
            Read = Error == ERROR_NO_MORE_ITEMS;
            break;
        }
        for (i = 0; Read && !Holds && i < RTL_NUMBER_OF(Types); i++)
            Read = ReadHighMemory(Device.DevInst, Types[i], &Holds, &Start, &End);
    }
    if (!Read || Holds)
    {
        if (CM_Get_Device_IDW(Device.DevInst, InstanceId, RTL_NUMBER_OF(InstanceId), 0) != CR_SUCCESS)
            InstanceId[0] = UNICODE_NULL;
        if (Holds)
            skip(FALSE, "%ls owns 0x%I64x-0x%I64x, which overlaps 0x%I64x-0x%I64x\n", InstanceId, Start, End,
                 TEST_HIGH_MEMORY_START, TEST_HIGH_MEMORY_END);
        else
            trace("The resources of %ls could not be read\n", InstanceId);
    }
    SetupDiDestroyDeviceInfoList(Devices);
    return Read && !Holds;
}

/* Without PAE an x86 kernel maps 32-bit physical addresses only; the memory windows of three checks are above 4 GB */
static BOOL HighMemoryReachable(VOID)
{
#ifdef _M_IX86
    return IsProcessorFeaturePresent(PF_PAE_ENABLED);
#else
    return TRUE;
#endif
}

/* The child, installed with no requirement but its message interrupts, checks only those; the knob is set before
 * the fixture is installed, since a child that conflicts at its first start needs a restart */
static VOID RunMessageChecks(DEVINST Bus)
{
    DEVINST Child;

    if (CM_Get_Child(&Child, Bus, 0) != CR_SUCCESS)
    {
        ok(FALSE, "The bus has no child\n");
        return;
    }
    if (!ChildStarted(Bus, TEST_WAIT_MS))
    {
        ULONG Status = 0, Problem = 0;

        CM_Get_DevNode_Status(&Status, &Problem, Child, 0);
        ok(FALSE, "The child that asks only for message interrupts did not start: status 0x%lx, problem %lu\n", Status,
           Problem);
        return;
    }
    CheckMessageBlock(Bus);
    CheckMessageFallback(Bus);
}

/* An uninstalled bus is no device any more: the device next registered under its instance path starts with no driver
 * and no child of the old one */
static VOID CheckReregister(HDEVINFO Devices, PSP_DEVINFO_DATA Device)
{
    WCHAR Instance[MAX_DEVICE_ID_LEN];
    ULONG Status = 0, Problem = 0;
    DWORD Before = 0, After = 0;
    DEVINST Child;
    BOOL Success;

    if (CM_Get_Child(&Child, Device->DevInst, 0) != CR_SUCCESS ||
        CM_Get_Device_IDW(Child, Instance, RTL_NUMBER_OF(Instance), 0) != CR_SUCCESS)
    {
        ok(FALSE, "The bus has no child\n");
        return;
    }

    Success = SetupDiCallClassInstaller(DIF_REMOVE, Devices, Device);
    ok(Success, "Removing the bus failed: %lu\n", GetLastError());
    if (!Success)
        return;
    ReadValue(L"ChildFdoRemoves", &Before);

    Device->cbSize = sizeof(*Device);
    Success = SetupDiCreateDeviceInfoW(Devices, L"KmtestFilterReq", &TestClass, L"Kmtest filter requirements bus", NULL,
                                       DICD_GENERATE_ID, Device);
    ok(Success, "SetupDiCreateDeviceInfo failed: %lu\n", GetLastError());
    if (Success)
        Success = SetupDiSetDeviceRegistryPropertyW(Devices, Device, SPDRP_HARDWAREID, (const BYTE *)BusHardwareIds,
                                                    sizeof(BusHardwareIds));
    if (Success)
        Success = SetupDiCallClassInstaller(DIF_REGISTERDEVICE, Devices, Device);
    ok(Success, "Registering the bus again failed: %lu\n", GetLastError());
    if (Success)
    {
        WCHAR Value[MAX_PATH];
        ULONG Length = sizeof(Value);

        ok_once(CM_Get_DevNode_Registry_PropertyW(Device->DevInst, CM_DRP_SERVICE, NULL, Value, &Length, 0),
                (ULONG)CR_NO_SUCH_VALUE);
        Length = sizeof(Value);
        ok_once(CM_Get_DevNode_Registry_PropertyW(Device->DevInst, CM_DRP_DRIVER, NULL, Value, &Length, 0),
                (ULONG)CR_NO_SUCH_VALUE);
        ok_once(CM_Get_DevNode_Status(&Status, &Problem, Device->DevInst, 0), (ULONG)CR_SUCCESS);
        ok(!(Status & DN_STARTED), "The device registered after the uninstalled bus started: status 0x%lx, problem %lu\n",
           Status, Problem);
        ok(CM_Get_Child(&Child, Device->DevInst, 0) != CR_SUCCESS,
           "The device registered after the uninstalled bus has a child\n");
        ReadValue(L"ChildFdoRemoves", &After);
        ok(After == Before, "The child of the uninstalled bus was removed again (%lu, then %lu)\n", Before, After);
    }

    RemoveInstance(Instance);
}

static VOID RunFixture(HDEVINFO Devices, PSP_DEVINFO_DATA Device, PCWSTR InfPath, ULONG Mode)
{
    BOOL Success, Staged, HighMemory, Started, Reboot = FALSE;
    WCHAR OemInf[MAX_PATH];
    PWSTR OemName = NULL;

    /* The child's driver package is only staged: the child is installed when its bus reports it */
    Staged = SetupCopyOEMInfW(InfPath, NULL, SPOST_PATH, 0, OemInf, RTL_NUMBER_OF(OemInf), NULL, &OemName);
    ok(Staged, "Staging the fixture INF failed: %lu\n", GetLastError());

    Success = SetupDiSetDeviceRegistryPropertyW(Devices, Device, SPDRP_HARDWAREID, (const BYTE *)BusHardwareIds, sizeof(BusHardwareIds));
    ok(Success, "Setting hardware ID failed: %lu\n", GetLastError());
    if (!Success)
        return;
    Success = SetupDiCallClassInstaller(DIF_REGISTERDEVICE, Devices, Device);
    ok(Success, "Registering test devnode failed: %lu\n", GetLastError());
    if (!Success)
        return;

    Success = UpdateDriverForPlugAndPlayDevicesW(NULL, BusHardwareIds, InfPath, INSTALLFLAG_FORCE | INSTALLFLAG_NONINTERACTIVE, &Reboot);
    ok(Success, "Installing the bus fixture failed: %lu\n", GetLastError());
    if (Success && Mode == FixtureReregister)
    {
        ok(ChildStarted(Device->DevInst, TEST_WAIT_MS), "The child the bus reported was not installed and started\n");
        if (ChildStarted(Device->DevInst, 0))
            CheckReregister(Devices, Device);
    }
    else if (Success && Mode == FixtureMessages)
        RunMessageChecks(Device->DevInst);
    else if (Success)
    {
        ok(ChildStarted(Device->DevInst, TEST_WAIT_MS), "The child the bus reported was not installed and started\n");
        if (!ChildStarted(Device->DevInst, 0))
            ok(InstallChild(InfPath), "Installing the child fixture failed\n");
    }
    if (Success && Mode == FixtureFull && ChildStarted(Device->DevInst, TEST_WAIT_MS))
    {
        CheckRecorded();
        CheckRestart();
        CheckReenumerate(Device->DevInst);
        CheckSurpriseRemoval(Device->DevInst);
        CheckReinstall(Device->DevInst, InfPath);
        CheckReplug(Device->DevInst);
        CheckRemoveTwice(Device->DevInst);
        CheckEarlyInterface(Device->DevInst);
        CheckDeviceSecurity(Device->DevInst);
        CheckEarlySecurity(Device->DevInst);
        CheckFailedStack(Device->DevInst);
        CheckTargetRemoval(Device->DevInst);
        CheckApplicationRemoval(Device->DevInst);
        HighMemory = !skip(HighMemoryReachable(), "No physical addresses above 4 GB\n") && HighMemoryFree();
        if (HighMemory)
            CheckLargeMemory(Device->DevInst);
        CheckNoRequirements(Device->DevInst);
        CheckMessageBlock(Device->DevInst);
        CheckMessageFallback(Device->DevInst);
        Started = TRUE;
        if (HighMemory)
            Started = CheckOccupiedMemory(Device->DevInst) && CheckBootSetting(Device->DevInst);
        if (Started)
        {
            CheckNullChild(Device->DevInst);
            CheckEject(Device->DevInst);
            CheckFailed(Device->DevInst);
            CheckDriverReload(Device->DevInst);
            CheckReinstallDisabled(Device->DevInst);
        }
    }

    Success = SetupDiCallClassInstaller(DIF_REMOVE, Devices, Device);
    ok(Success, "Removing the test devnode failed: %lu\n", GetLastError());
    RemoveChildInstances();

    if (Staged)
        ok(SetupUninstallOEMInfW(OemName, SUOI_FORCEDELETE, NULL), "Removing the staged INF failed: %lu\n", GetLastError());
}

/* A run that was cut off leaves its bus behind, whose child holds the exclusive resources this run asks for */
static BOOL RemoveLeftovers(VOID)
{
    SP_DEVINFO_DATA Device = { sizeof(Device) };
    WCHAR HardwareIds[64];
    HDEVINFO Devices;
    BOOL Removed = TRUE;
    DWORD Index;

    Devices = SetupDiGetClassDevsW(&TestClass, L"ROOT", NULL, 0);
    ok(Devices != INVALID_HANDLE_VALUE, "SetupDiGetClassDevs failed: %lu\n", GetLastError());
    if (Devices == INVALID_HANDLE_VALUE)
        return FALSE;
    for (Index = 0; Removed && SetupDiEnumDeviceInfo(Devices, Index, &Device); Index++)
    {
        if (!SetupDiGetDeviceRegistryPropertyW(Devices, &Device, SPDRP_HARDWAREID, NULL, (BYTE *)HardwareIds,
                                               sizeof(HardwareIds), NULL) ||
            _wcsicmp(HardwareIds, BusHardwareIds) != 0)
        {
            continue;
        }
        trace("Removing the bus an earlier run left\n");
        Removed = SetupDiCallClassInstaller(DIF_REMOVE, Devices, &Device);
        ok(Removed, "Removing the left bus failed: %lu\n", GetLastError());
    }
    SetupDiDestroyDeviceInfoList(Devices);
    return Removed;
}

static VOID RunTest(ULONG Mode)
{
    SP_DEVINFO_DATA Device = { sizeof(Device) };
    WCHAR InfPath[MAX_PATH];
    HDEVINFO Devices;
    BOOL Success;

    if (!FixtureInf(InfPath, RTL_NUMBER_OF(InfPath)))
        return;
    if (!RemoveLeftovers())
        return;
    ClearValues();
    if (Mode != FixtureFull)
    {
        HKEY Key;

        if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, ServiceKey, 0, NULL, 0, KEY_SET_VALUE, NULL, &Key, NULL) != ERROR_SUCCESS)
        {
            ok(FALSE, "Cannot create the fixture service key\n");
            return;
        }
        RegCloseKey(Key);
        SetRequest(L"MessagesOnly", 1);
    }

    Devices = SetupDiCreateDeviceInfoList(&TestClass, NULL);
    ok(Devices != INVALID_HANDLE_VALUE, "SetupDiCreateDeviceInfoList failed: %lu\n", GetLastError());
    if (Devices == INVALID_HANDLE_VALUE)
        return;
    Success = SetupDiCreateDeviceInfoW(Devices, L"KmtestFilterReq", &TestClass, L"Kmtest filter requirements bus", NULL, DICD_GENERATE_ID, &Device);
    ok(Success, "SetupDiCreateDeviceInfo failed: %lu\n", GetLastError());
    if (Success)
        RunFixture(Devices, &Device, InfPath, Mode);
    Success = SetupDiDestroyDeviceInfoList(Devices);
    ok(Success, "SetupDiDestroyDeviceInfoList failed: %lu\n", GetLastError());
}

START_TEST(IoFilterRequirements)
{
    RunTest(FixtureFull);
}

START_TEST(IoFilterMessages)
{
    CheckFixtureNames();
    RunTest(FixtureMessages);
}

START_TEST(IoFilterReregister)
{
    RunTest(FixtureReregister);
}
