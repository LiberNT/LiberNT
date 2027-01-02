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
QueryDevice(LPCWSTR InstanceId, DWORD Property, LPWSTR Value, DWORD Size)
{
    SP_DEVINFO_DATA Data = { sizeof(Data) };
    HDEVINFO Set;
    BOOL Result = FALSE;

    ZeroMemory(Value, Size);
    Set = SetupDiCreateDeviceInfoList(NULL, NULL);
    if (Set == INVALID_HANDLE_VALUE)
        return FALSE;
    if (SetupDiOpenDeviceInfoW(Set, InstanceId, NULL, 0, &Data))
        Result = SetupDiGetDeviceRegistryPropertyW(Set, &Data, Property, NULL, (BYTE *)Value, Size - sizeof(WCHAR), NULL);
    SetupDiDestroyDeviceInfoList(Set);
    return Result;
}

static
BOOL
FindFixturePackage(LPCWSTR Name, LPWSTR PublishedPath, DWORD Count)
{
    SP_ORIGINAL_FILE_INFO_W Original;
    PSP_INF_INFORMATION Info;
    WIN32_FIND_DATAW Find;
    WCHAR Dir[MAX_PATH], Path[MAX_PATH];
    DWORD Needed;
    HANDLE Handle;
    BOOL Match, Found = FALSE;
    UINT Length;

    Length = GetWindowsDirectoryW(Dir, ARRAYSIZE(Dir));
    if (!Length || Length + 5 >= ARRAYSIZE(Dir))
        return FALSE;
    lstrcatW(Dir, L"\\inf\\");
    lstrcpyW(Path, Dir);
    lstrcatW(Path, L"oem*.inf");
    Handle = FindFirstFileW(Path, &Find);
    if (Handle == INVALID_HANDLE_VALUE)
        return FALSE;
    do
    {
        if (wcslen(Dir) + wcslen(Find.cFileName) >= ARRAYSIZE(Path))
            continue;
        lstrcpyW(Path, Dir);
        lstrcatW(Path, Find.cFileName);
        Needed = 0;
        if (!SetupGetInfInformationW(Path, INFINFO_INF_NAME_IS_ABSOLUTE, NULL, 0, &Needed) || !Needed)
            continue;
        Info = HeapAlloc(GetProcessHeap(), 0, Needed);
        if (!Info)
            continue;
        Original.cbSize = sizeof(Original);
        Match = SetupGetInfInformationW(Path, INFINFO_INF_NAME_IS_ABSOLUTE, Info, Needed, NULL) &&
                SetupQueryInfOriginalFileInformationW(Info, 0, NULL, &Original) &&
                !_wcsicmp(Original.OriginalInfName, Name);
        HeapFree(GetProcessHeap(), 0, Info);
        if (Match)
        {
            ok(!Found, "Both %ls and %ls hold %ls\n", PublishedPath, Path, Name);
            if (!Found && wcslen(Path) < Count)
            {
                lstrcpyW(PublishedPath, Path);
                Found = TRUE;
            }
        }
    } while (FindNextFileW(Handle, &Find));
    FindClose(Handle);
    return Found;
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
    WCHAR Inf[MAX_PATH], InstanceId[MAX_DEVICE_ID_LEN], Service[64], Restored[64], PublishedPath[MAX_PATH] = L"";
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
    ok(QueryDevice(InstanceId, SPDRP_SERVICE, Service, sizeof(Service)), "%ls has no service\n", InstanceId);

    Reboot = 7;
    SetLastError(0xdeadbeef);
    Installed = DiInstallDriverW(NULL, Inf, 0, &Reboot);
    if (!Installed && GetLastError() == ERROR_ACCESS_DENIED)
    {
        skip("Installing a driver needs an administrator\n");
        return;
    }
    ok(Installed, "DiInstallDriverW failed: 0x%lx\n", GetLastError());
    if (!Installed)
        return;
    ok(Reboot == FALSE, "Reboot is %d\n", Reboot);
    GetStatus(InstanceId, &Status, &Problem);
    ok(HasTestInterface(InstanceId), "%ls still runs its previous driver: status 0x%lx, problem %lu\n", InstanceId,
       Status, Problem);
    ok(Status & DN_STARTED, "%ls did not start: status 0x%lx, problem %lu\n", InstanceId, Status, Problem);

    if (!FindFixturePackage(L"newdev_winusb.inf", PublishedPath, ARRAYSIZE(PublishedPath)))
    {
        ok(0, "No published package holds newdev_winusb.inf\n");
        return;
    }

    Reboot = 7;
    ok(DiUninstallDriverW(NULL, PublishedPath, 0, &Reboot), "DiUninstallDriverW(%ls) failed: 0x%lx\n", PublishedPath,
       GetLastError());
    ok(Reboot == FALSE, "Reboot is %d\n", Reboot);
    GetStatus(InstanceId, &Status, &Problem);
    ok(!HasTestInterface(InstanceId), "%ls still runs the test package\n", InstanceId);
    ok(Status & DN_STARTED, "%ls did not restart: status 0x%lx, problem %lu\n", InstanceId, Status, Problem);
    ok(QueryDevice(InstanceId, SPDRP_SERVICE, Restored, sizeof(Restored)) && !_wcsicmp(Restored, Service),
       "%ls uses service '%ls' instead of '%ls'\n", InstanceId, Restored, Service);
}
