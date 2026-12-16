/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that DiInstallDriverW moves a running device to the driver it installs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#include <winreg.h>
#include <winuser.h>
#include <cfgmgr32.h>
#include <setupapi.h>
#include <newdev.h>

static const GUID TestInterface = { 0x7270f67f, 0x2495, 0x4bdd, { 0xa9, 0x03, 0x8a, 0x01, 0x46, 0xc3, 0xef, 0x75 } };

static const PCWSTR TabletIds[] = { L"USB\\VID_0627&PID_0001", L"USB\\VID_80EE&PID_0021" };

static
BOOL
GetTestInf(LPCWSTR Name, LPWSTR Path)
{
    DWORD Length;
    PWSTR Slash;

    Length = GetModuleFileNameW(NULL, Path, MAX_PATH);
    if (!Length || Length >= MAX_PATH)
        return FALSE;
    Slash = wcsrchr(Path, L'\\');
    if (!Slash)
        return FALSE;
    lstrcpynW(Slash + 1, Name, (int)(MAX_PATH - (Slash + 1 - Path)));
    return GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES;
}

static
BOOL
IsTablet(HDEVINFO Set, PSP_DEVINFO_DATA Data)
{
    WCHAR Ids[512];
    PCWSTR Id;
    ULONG Index;

    ZeroMemory(Ids, sizeof(Ids));
    if (!SetupDiGetDeviceRegistryPropertyW(Set, Data, SPDRP_HARDWAREID, NULL, (BYTE *)Ids, sizeof(Ids) - 2 * sizeof(WCHAR),
                                           NULL))
    {
        return FALSE;
    }
    for (Id = Ids; *Id; Id += wcslen(Id) + 1)
    {
        for (Index = 0; Index < ARRAYSIZE(TabletIds); Index++)
        {
            if (!_wcsicmp(Id, TabletIds[Index]))
                return TRUE;
        }
    }
    return FALSE;
}

static
BOOL
FindRunningTablet(LPWSTR InstanceId, DWORD Count)
{
    SP_DEVINFO_DATA Data = { sizeof(Data) };
    ULONG Status, Problem;
    HDEVINFO Set;
    DWORD Index;
    BOOL Found = FALSE;

    Set = SetupDiGetClassDevsW(NULL, NULL, NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    if (Set == INVALID_HANDLE_VALUE)
        return FALSE;
    for (Index = 0; !Found && SetupDiEnumDeviceInfo(Set, Index, &Data); Index++)
    {
        Found = IsTablet(Set, &Data) &&
                CM_Get_DevNode_Status(&Status, &Problem, Data.DevInst, 0) == CR_SUCCESS &&
                (Status & DN_STARTED) &&
                SetupDiGetDeviceInstanceIdW(Set, &Data, InstanceId, Count, NULL);
    }
    SetupDiDestroyDeviceInfoList(Set);
    return Found;
}

static
BOOL
HasTestInterface(LPCWSTR InstanceId)
{
    HDEVINFO Set;
    BOOL Found;

    Set = SetupDiGetClassDevsW(&TestInterface, InstanceId, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (Set == INVALID_HANDLE_VALUE)
        return FALSE;
    Found = SetupDiEnumDeviceInterfaces(Set, NULL, &TestInterface, 0,
                                        &(SP_DEVICE_INTERFACE_DATA){ sizeof(SP_DEVICE_INTERFACE_DATA) });
    SetupDiDestroyDeviceInfoList(Set);
    return Found;
}

static
BOOL
QueryDevice(LPCWSTR InstanceId, BOOL InfPath, DWORD Property, LPWSTR Value, DWORD Size)
{
    SP_DEVINFO_DATA Data = { sizeof(Data) };
    DWORD Type = REG_NONE, Length = Size - sizeof(WCHAR);
    HDEVINFO Set;
    BOOL Result = FALSE;
    HKEY Key;

    ZeroMemory(Value, Size);
    Set = SetupDiCreateDeviceInfoList(NULL, NULL);
    if (Set == INVALID_HANDLE_VALUE)
        return FALSE;
    if (SetupDiOpenDeviceInfoW(Set, InstanceId, NULL, 0, &Data))
    {
        if (!InfPath)
        {
            Result = SetupDiGetDeviceRegistryPropertyW(Set, &Data, Property, NULL, (BYTE *)Value, Length, NULL);
        }
        else
        {
            Key = SetupDiOpenDevRegKey(Set, &Data, DICS_FLAG_GLOBAL, 0, DIREG_DRV, KEY_READ);
            if (Key != INVALID_HANDLE_VALUE)
            {
                Result = RegQueryValueExW(Key, L"InfPath", NULL, &Type, (BYTE *)Value, &Length) == ERROR_SUCCESS &&
                         Type == REG_SZ;
                RegCloseKey(Key);
            }
        }
    }
    SetupDiDestroyDeviceInfoList(Set);
    return Result;
}

static
VOID
GetStatus(LPCWSTR InstanceId, PULONG Status, PULONG Problem)
{
    DEVINST DevInst;

    *Status = *Problem = 0;
    if (CM_Locate_DevNodeW(&DevInst, (DEVINSTID_W)InstanceId, CM_LOCATE_DEVNODE_NORMAL) == CR_SUCCESS)
        CM_Get_DevNode_Status(Status, Problem, DevInst, 0);
}

START_TEST(InstallDriverRestart)
{
    WCHAR Inf[MAX_PATH], InstanceId[MAX_DEVICE_ID_LEN], Service[64], Restored[64], Published[MAX_PATH];
    WCHAR PublishedPath[MAX_PATH];
    ULONG Status, Problem;
    BOOL Reboot, Installed;

    if (!GetTestInf(L"newdev_winusb.inf", Inf))
    {
        skip("newdev_winusb.inf is not next to the test\n");
        return;
    }
    if (!FindRunningTablet(InstanceId, ARRAYSIZE(InstanceId)))
    {
        skip("No running QEMU or VirtualBox USB tablet\n");
        return;
    }
    if (HasTestInterface(InstanceId))
    {
        skip("%ls already runs the test package\n", InstanceId);
        return;
    }
    ok(QueryDevice(InstanceId, FALSE, SPDRP_SERVICE, Service, sizeof(Service)), "%ls has no service\n", InstanceId);

    Reboot = 7;
    SetLastError(0xdeadbeef);
    Installed = DiInstallDriverW(NULL, Inf, 0, &Reboot);
    if (!Installed && GetLastError() == ERROR_ACCESS_DENIED)
    {
        skip("Installing a driver needs an administrator\n");
        return;
    }
    ok(Installed, "DiInstallDriverW failed: 0x%lx\n", GetLastError());
    ok(Reboot == FALSE || Reboot == TRUE, "Reboot is %d\n", Reboot);
    if (!Installed)
        return;
    GetStatus(InstanceId, &Status, &Problem);
    ok(Reboot || HasTestInterface(InstanceId),
       "%ls still runs its previous driver: status 0x%lx, problem %lu, reboot %d\n", InstanceId, Status, Problem,
       Reboot);
    ok(Reboot || (Status & DN_STARTED), "%ls did not start: status 0x%lx, problem %lu\n", InstanceId, Status, Problem);

    if (!QueryDevice(InstanceId, TRUE, 0, Published, sizeof(Published)) ||
        _wcsnicmp(Published, L"oem", 3) != 0)
    {
        ok(0, "%ls does not use a published package: '%ls'\n", InstanceId, Published);
        return;
    }
    GetWindowsDirectoryW(PublishedPath, ARRAYSIZE(PublishedPath));
    lstrcatW(PublishedPath, L"\\inf\\");
    lstrcatW(PublishedPath, Published);

    Reboot = 7;
    ok(DiUninstallDriverW(NULL, PublishedPath, 0, &Reboot), "DiUninstallDriverW(%ls) failed: 0x%lx\n", PublishedPath,
       GetLastError());
    GetStatus(InstanceId, &Status, &Problem);
    ok(Reboot || !HasTestInterface(InstanceId), "%ls still runs the test package\n", InstanceId);
    ok(Reboot || (Status & DN_STARTED), "%ls did not restart: status 0x%lx, problem %lu\n", InstanceId, Status,
       Problem);
    ok(QueryDevice(InstanceId, FALSE, SPDRP_SERVICE, Restored, sizeof(Restored)) && !_wcsicmp(Restored, Service),
       "%ls uses service '%ls' instead of '%ls'\n", InstanceId, Restored, Service);
}
