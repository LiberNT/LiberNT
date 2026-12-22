/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test what a device records of its INF after the forced removal of that INF
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#include <winreg.h>
#include <winuser.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <newdev.h>
#include <swdevice.h>
#include <stdio.h>
#include <initguid.h>
#include <devpkey.h>

#define TEST_ENUMERATOR L"LntInfReuse"
#define TEST_INSTANCE   L"0001"
#define TEST_DEVICE_ID  L"SWD\\" TEST_ENUMERATOR L"\\" TEST_INSTANCE

static const WCHAR HardwareIds[] = L"LNTINFREUSE1\0";

typedef struct _CREATE_RESULT
{
    HANDLE Event;
    HRESULT Result;
} CREATE_RESULT, *PCREATE_RESULT;

static VOID WINAPI
CreateCallback(HSWDEVICE Device, HRESULT CreateResult, PVOID Context, PCWSTR InstanceId)
{
    PCREATE_RESULT Result = Context;

    Result->Result = CreateResult;
    SetEvent(Result->Event);
}

static BOOL
WritePackage(PCWSTR Dir, ULONG Number, PWSTR Inf)
{
    static const char Format[] =
        "[Version]\r\nSignature=\"$WINDOWS NT$\"\r\nClass=System\r\n"
        "ClassGuid={4d36e97d-e325-11ce-bfc1-08002be10318}\r\nProvider=%%P%%\r\nDriverVer=01/01/2026,1.0.0.%lu\r\n"
        "CatalogFile=lntreuse%lu.cat\r\nPnpLockdown=1\r\n"
        "[Manufacturer]\r\n%%P%%=Models,NTamd64,NTarm64,NTx86\r\n"
        "[Models.NTamd64]\r\n%%D%%=Install,LNTINFREUSE%lu\r\n"
        "[Models.NTarm64]\r\n%%D%%=Install,LNTINFREUSE%lu\r\n"
        "[Models.NTx86]\r\n%%D%%=Install,LNTINFREUSE%lu\r\n"
        "[Install.NT]\r\n[Install.NT.Services]\r\nAddService=,2\r\n"
        "[Strings]\r\nP=\"LiberNT\"\r\nD=\"LiberNT INF name test %lu\"\r\n";
    WCHAR Source[MAX_PATH], Catalog[MAX_PATH];
    char Text[1024];
    HANDLE File;
    DWORD Written;
    PWSTR Name;
    BOOL Success;

    sprintf(Text, Format, Number, Number, Number, Number, Number, Number);
    swprintf(Inf, MAX_PATH, L"%ls\\lntreuse%lu.inf", Dir, Number);
    File = CreateFileW(Inf, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Success = WriteFile(File, Text, (DWORD)strlen(Text), &Written, NULL) && Written == strlen(Text);
    CloseHandle(File);

    /* A signed catalog next to the test lets the package in where unsigned ones are refused */
    if (GetModuleFileNameW(NULL, Source, RTL_NUMBER_OF(Source)) && (Name = wcsrchr(Source, L'\\')) != NULL &&
        Name - Source < RTL_NUMBER_OF(Source) - 16)
    {
        swprintf(Name + 1, 16, L"lntreuse%lu.cat", Number);
        swprintf(Catalog, RTL_NUMBER_OF(Catalog), L"%ls\\lntreuse%lu.cat", Dir, Number);
        CopyFileW(Source, Catalog, FALSE);
    }
    return Success;
}

static VOID
DeletePackage(PCWSTR Dir, ULONG Number)
{
    WCHAR Path[MAX_PATH];

    swprintf(Path, RTL_NUMBER_OF(Path), L"%ls\\lntreuse%lu.inf", Dir, Number);
    DeleteFileW(Path);
    swprintf(Path, RTL_NUMBER_OF(Path), L"%ls\\lntreuse%lu.cat", Dir, Number);
    DeleteFileW(Path);
}

static VOID
CheckInfPath(PCWSTR Expected)
{
    SP_DEVINFO_DATA Data = { sizeof(Data) };
    WCHAR InfPath[MAX_PATH] = L"";
    DEVPROPTYPE Type = DEVPROP_TYPE_EMPTY;
    ULONG Size = sizeof(InfPath);
    DEVINST DevInst;
    CONFIGRET Result;
    HDEVINFO Set;
    BOOL Success;

    Set = SetupDiCreateDeviceInfoList(NULL, NULL);
    ok(Set != INVALID_HANDLE_VALUE, "No device list: 0x%lx\n", GetLastError());
    if (Set != INVALID_HANDLE_VALUE)
    {
        Success = SetupDiOpenDeviceInfoW(Set, TEST_DEVICE_ID, NULL, 0, &Data) &&
                  SetupDiGetDevicePropertyW(Set, &Data, &DEVPKEY_Device_DriverInfPath, &Type,
                                            (PBYTE)InfPath, sizeof(InfPath), NULL, 0);
        ok(Success && Type == DEVPROP_TYPE_STRING, "Error 0x%lx, type 0x%lx\n", GetLastError(), Type);
        ok(!_wcsicmp(InfPath, Expected), "The device records '%ls', not '%ls'\n", InfPath, Expected);
        SetupDiDestroyDeviceInfoList(Set);
    }

    InfPath[0] = UNICODE_NULL;
    Type = DEVPROP_TYPE_EMPTY;
    Result = CM_Locate_DevNodeW(&DevInst, (DEVINSTID_W)TEST_DEVICE_ID, CM_LOCATE_DEVNODE_PHANTOM);
    if (Result == CR_SUCCESS)
        Result = CM_Get_DevNode_PropertyW(DevInst, &DEVPKEY_Device_DriverInfPath, &Type, (PBYTE)InfPath, &Size, 0);
    ok(Result == CR_SUCCESS && Type == DEVPROP_TYPE_STRING, "Result 0x%lx, type 0x%lx\n", Result, Type);
    ok(!_wcsicmp(InfPath, Expected), "The device node records '%ls', not '%ls'\n", InfPath, Expected);
}

static VOID
UninstallDevice(VOID)
{
    DEVINST DevInst;

    if (CM_Locate_DevNodeW(&DevInst, (DEVINSTID_W)TEST_DEVICE_ID, CM_LOCATE_DEVNODE_PHANTOM) == CR_SUCCESS)
        CM_Uninstall_DevNode(DevInst, 0);
}

static HSWDEVICE
InstallDevice(PCWSTR Inf)
{
    SW_DEVICE_CREATE_INFO Info = { sizeof(Info) };
    CREATE_RESULT Created;
    HSWDEVICE Device = NULL;
    BOOL Reboot, Success;
    HRESULT hr;

    Info.pszInstanceId = TEST_INSTANCE;
    Info.pszzHardwareIds = HardwareIds;
    Info.CapabilityFlags = SWDeviceCapabilitiesSilentInstall | SWDeviceCapabilitiesNoDisplayInUI;
    Info.pszDeviceDescription = L"LiberNT INF name test";
    Created.Result = E_PENDING;
    Created.Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Created.Event != NULL, "No event: 0x%lx\n", GetLastError());
    if (!Created.Event)
        return NULL;

    hr = SwDeviceCreate(TEST_ENUMERATOR, L"HTREE\\ROOT\\0", &Info, 0, NULL, CreateCallback, &Created, &Device);
    ok(hr == S_OK, "SwDeviceCreate returned 0x%lx\n", hr);
    if (FAILED(hr))
    {
        CloseHandle(Created.Event);
        return NULL;
    }

    Success = WaitForSingleObject(Created.Event, 15000) == WAIT_OBJECT_0 && Created.Result == S_OK;
    ok(Success, "The device was not created: 0x%lx\n", Created.Result);
    if (Success)
    {
        Success = UpdateDriverForPlugAndPlayDevicesW(NULL, HardwareIds, Inf,
                                                     INSTALLFLAG_FORCE | INSTALLFLAG_NONINTERACTIVE, &Reboot);
        ok(Success, "Installing the package failed: 0x%lx\n", GetLastError());
    }
    if (!Success)
    {
        SwDeviceClose(Device);
        Device = NULL;
    }
    CloseHandle(Created.Event);
    return Device;
}

static VOID
TestUnusedPackage(PCWSTR Inf)
{
    WCHAR Published[MAX_PATH];
    PWSTR Name = NULL;
    BOOL Success;

    Success = SetupCopyOEMInfW(Inf, NULL, SPOST_PATH, 0, Published, RTL_NUMBER_OF(Published), NULL, &Name);
    ok(Success, "The package was not published: 0x%lx\n", GetLastError());
    if (!Success)
        return;

    Success = SetupUninstallOEMInfW(Name, 0, NULL);
    ok(Success, "Removing %ls, the INF of no device, failed: 0x%lx\n", Name, GetLastError());
    if (!Success)
        SetupUninstallOEMInfW(Name, SUOI_FORCEDELETE, NULL);
}

static VOID
TestForcedRemoval(PCWSTR First, PCWSTR Second, BOOL Present)
{
    WCHAR Published[MAX_PATH], Removed[MAX_PATH];
    HSWDEVICE Device;
    PWSTR Name = NULL;

    if (!SetupCopyOEMInfW(First, NULL, SPOST_PATH, 0, Published, RTL_NUMBER_OF(Published), NULL, &Name))
    {
        skip("The first package cannot be published: 0x%lx\n", GetLastError());
        return;
    }

    Device = InstallDevice(First);
    if (!Device)
    {
        SetupUninstallOEMInfW(Name, SUOI_FORCEDELETE, NULL);
        UninstallDevice();
        return;
    }
    if (!Present)
        SwDeviceClose(Device);

    CheckInfPath(Name);
    SetLastError(0xdeadbeef);
    ok(!SetupUninstallOEMInfW(Name, 0, NULL), "The INF of a device was removed\n");
    ok(GetLastError() == ERROR_INF_IN_USE_BY_DEVICES, "Error 0x%lx\n", GetLastError());
    CheckInfPath(Name);

    ok(SetupUninstallOEMInfW(Name, SUOI_FORCEDELETE, NULL), "Error 0x%lx\n", GetLastError());
    wcscpy(Removed, Name);
    wcscpy(wcsrchr(Removed, L'.'), L".---");
    CheckInfPath(Removed);

    TestUnusedPackage(Second);
    TestUnusedPackage(First);
    CheckInfPath(Removed);

    if (Present)
        SwDeviceClose(Device);
    UninstallDevice();
}

START_TEST(PublishedInfReuse)
{
    WCHAR Dir[MAX_PATH], First[MAX_PATH], Second[MAX_PATH];
    BOOL Success;

    UninstallDevice();
    GetTempPathW(RTL_NUMBER_OF(Dir), Dir);
    wcscat(Dir, L"lntreuse");
    CreateDirectoryW(Dir, NULL);
    Success = WritePackage(Dir, 1, First) && WritePackage(Dir, 2, Second);
    ok(Success, "Writing the packages failed: %lu\n", GetLastError());
    if (Success)
    {
        TestForcedRemoval(First, Second, FALSE);
        TestForcedRemoval(First, Second, TRUE);
    }

    DeletePackage(Dir, 1);
    DeletePackage(Dir, 2);
    RemoveDirectoryW(Dir);
}
