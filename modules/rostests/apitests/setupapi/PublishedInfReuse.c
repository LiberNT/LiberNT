/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test what a device records of its INF after the forced removal of that INF
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#include <winreg.h>
#include <sddl.h>
#include <winuser.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <newdev.h>
#include <swdevice.h>
#include <stdio.h>
#include <initguid.h>
#include <devpkey.h>

#define TEST_ENUMERATOR L"LntInfReuse"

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
GetDeviceId(ULONG Number, PWSTR DeviceId, SIZE_T Count)
{
    swprintf(DeviceId, Count, L"SWD\\" TEST_ENUMERATOR L"\\%04lu", Number);
}

static VOID
CheckInfPath(ULONG Number, PCWSTR Expected, PCWSTR Installed)
{
    SP_DEVINFO_DATA Data = { sizeof(Data) };
    WCHAR InfPath[MAX_PATH] = L"", DeviceId[MAX_DEVICE_ID_LEN];
    DEVPROPTYPE Type = DEVPROP_TYPE_EMPTY;
    ULONG Size = sizeof(InfPath);
    LSTATUS Status = ERROR_KEY_DOES_NOT_EXIST;
    DEVINST DevInst;
    CONFIGRET Result;
    HDEVINFO Set;
    BOOL Success;
    HKEY Key;

    GetDeviceId(Number, DeviceId, RTL_NUMBER_OF(DeviceId));
    Set = SetupDiCreateDeviceInfoList(NULL, NULL);
    ok(Set != INVALID_HANDLE_VALUE, "No device list: 0x%lx\n", GetLastError());
    if (Set != INVALID_HANDLE_VALUE)
    {
        Success = SetupDiOpenDeviceInfoW(Set, DeviceId, NULL, 0, &Data) &&
                  SetupDiGetDevicePropertyW(Set, &Data, &DEVPKEY_Device_DriverInfPath, &Type,
                                            (PBYTE)InfPath, sizeof(InfPath), NULL, 0);
        ok(Success && Type == DEVPROP_TYPE_STRING, "Error 0x%lx, type 0x%lx\n", GetLastError(), Type);
        ok(!_wcsicmp(InfPath, Expected), "Device %lu records '%ls', not '%ls'\n", Number, InfPath, Expected);

        ZeroMemory(InfPath, sizeof(InfPath));
        Size = sizeof(InfPath) - sizeof(WCHAR);
        Key = SetupDiOpenDevRegKey(Set, &Data, DICS_FLAG_GLOBAL, 0, DIREG_DRV, KEY_QUERY_VALUE);
        if (Key != INVALID_HANDLE_VALUE)
        {
            Status = RegQueryValueExW(Key, L"InfPath", NULL, NULL, (PBYTE)InfPath, &Size);
            RegCloseKey(Key);
        }
        ok(Status == ERROR_SUCCESS, "No InfPath value: %ld\n", Status);
        /* FIXME: LiberNT keeps the property in this value, so a forced removal changes both */
        todo_if(is_reactos() && _wcsicmp(Expected, Installed))
        ok(!_wcsicmp(InfPath, Installed), "The driver key of device %lu has '%ls', not '%ls'\n", Number, InfPath, Installed);
        SetupDiDestroyDeviceInfoList(Set);
    }

    InfPath[0] = UNICODE_NULL;
    Size = sizeof(InfPath);
    Type = DEVPROP_TYPE_EMPTY;
    Result = CM_Locate_DevNodeW(&DevInst, DeviceId, CM_LOCATE_DEVNODE_PHANTOM);
    if (Result == CR_SUCCESS)
        Result = CM_Get_DevNode_PropertyW(DevInst, &DEVPKEY_Device_DriverInfPath, &Type, (PBYTE)InfPath, &Size, 0);
    ok(Result == CR_SUCCESS && Type == DEVPROP_TYPE_STRING, "Result 0x%lx, type 0x%lx\n", Result, Type);
    ok(!_wcsicmp(InfPath, Expected), "Device node %lu records '%ls', not '%ls'\n", Number, InfPath, Expected);
}

static VOID
UninstallDevice(ULONG Number)
{
    WCHAR DeviceId[MAX_DEVICE_ID_LEN];
    DEVINST DevInst;

    GetDeviceId(Number, DeviceId, RTL_NUMBER_OF(DeviceId));
    if (CM_Locate_DevNodeW(&DevInst, DeviceId, CM_LOCATE_DEVNODE_PHANTOM) == CR_SUCCESS)
        CM_Uninstall_DevNode(DevInst, 0);
}

static HSWDEVICE
InstallDevice(ULONG Number, PCWSTR Inf)
{
    WCHAR Instance[8], HardwareIds[24] = { 0 };
    SW_DEVICE_CREATE_INFO Info = { sizeof(Info) };
    CREATE_RESULT Created;
    HSWDEVICE Device = NULL;
    BOOL Reboot, Success;
    HRESULT hr;

    swprintf(Instance, RTL_NUMBER_OF(Instance), L"%04lu", Number);
    swprintf(HardwareIds, RTL_NUMBER_OF(HardwareIds) - 1, L"LNTINFREUSE%lu", Number);
    Info.pszInstanceId = Instance;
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

static BOOL
Publish(PCWSTR Inf, PWSTR Name)
{
    WCHAR Published[MAX_PATH];
    PWSTR FileName = NULL;

    if (!SetupCopyOEMInfW(Inf, NULL, SPOST_PATH, 0, Published, RTL_NUMBER_OF(Published), NULL, &FileName))
        return FALSE;
    wcscpy(Name, FileName);
    return TRUE;
}

static VOID
TestUnrelatedReadOnlyKey(PCWSTR Inf)
{
    SP_DEVINFO_DATA Data = { sizeof(Data) };
    WCHAR Id[MAX_DEVICE_ID_LEN], Name[MAX_PATH];
    PSECURITY_DESCRIPTOR Saved = NULL, ReadOnly = NULL;
    DWORD Size = 0;
    HDEVINFO Set;
    HKEY Key, Probe;
    LSTATUS Status;
    BOOL Success;

    GetDeviceId(3, Id, RTL_NUMBER_OF(Id));
    Set = SetupDiCreateDeviceInfoList(NULL, NULL);
    ok(Set != INVALID_HANDLE_VALUE, "No device list: %lu\n", GetLastError());
    if (Set == INVALID_HANDLE_VALUE)
        return;

    Success = SetupDiOpenDeviceInfoW(Set, Id, NULL, 0, &Data);
    ok(Success, "Cannot open the control device: %lu\n", GetLastError());
    if (!Success)
        goto done;

    Key = SetupDiOpenDevRegKey(Set, &Data, DICS_FLAG_GLOBAL, 0, DIREG_DRV, READ_CONTROL | WRITE_DAC);
    ok(Key != INVALID_HANDLE_VALUE, "Cannot open the control key: %lu\n", GetLastError());
    if (Key == INVALID_HANDLE_VALUE)
        goto done;

    Status = RegGetKeySecurity(Key, DACL_SECURITY_INFORMATION, NULL, &Size);
    ok(Status == ERROR_INSUFFICIENT_BUFFER && Size, "DACL size: %lu, error %ld\n", Size, Status);
    if (Status != ERROR_INSUFFICIENT_BUFFER || !Size)
        goto close;
    Saved = HeapAlloc(GetProcessHeap(), 0, Size);
    ok(Saved != NULL, "Cannot save the control DACL\n");
    if (!Saved)
        goto close;
    Status = RegGetKeySecurity(Key, DACL_SECURITY_INFORMATION, Saved, &Size);
    ok(Status == ERROR_SUCCESS, "Reading control DACL: %ld\n", Status);
    if (Status != ERROR_SUCCESS)
        goto close;
    Success = ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(A;;KR;;;SY)(A;;KR;;;BA)", SDDL_REVISION_1, &ReadOnly, NULL);
    ok(Success, "Cannot build read-only DACL: %lu\n", GetLastError());
    if (!Success)
        goto close;

    Success = Publish(Inf, Name);
    ok(Success, "Publishing unused INF: %lu\n", GetLastError());
    if (!Success)
        goto close;
    Status = RegSetKeySecurity(Key, DACL_SECURITY_INFORMATION, ReadOnly);
    ok(Status == ERROR_SUCCESS, "Setting read-only DACL: %ld\n", Status);
    if (Status == ERROR_SUCCESS)
    {
        Probe = SetupDiOpenDevRegKey(Set, &Data, DICS_FLAG_GLOBAL, 0, DIREG_DRV, KEY_QUERY_VALUE);
        ok(Probe != INVALID_HANDLE_VALUE, "Cannot read the control key: %lu\n", GetLastError());
        if (Probe != INVALID_HANDLE_VALUE)
            RegCloseKey(Probe);
        Probe = SetupDiOpenDevRegKey(Set, &Data, DICS_FLAG_GLOBAL, 0, DIREG_DRV, KEY_SET_VALUE);
        ok(Probe == INVALID_HANDLE_VALUE && GetLastError() == ERROR_ACCESS_DENIED, "Expected access denied, got %lu\n", GetLastError());
        if (Probe != INVALID_HANDLE_VALUE)
            RegCloseKey(Probe);

        Success = SetupUninstallOEMInfW(Name, SUOI_FORCEDELETE, NULL);
        ok(Success, "Unrelated read-only driver key blocked removal of %ls: %lu\n", Name, GetLastError());
        Status = RegSetKeySecurity(Key, DACL_SECURITY_INFORMATION, Saved);
        ok(Status == ERROR_SUCCESS, "Restoring the control DACL: %ld\n", Status);
        if (Success)
            goto close;
    }
    SetupUninstallOEMInfW(Name, 0, NULL);

close:
    if (ReadOnly)
        LocalFree(ReadOnly);
    if (Saved)
        HeapFree(GetProcessHeap(), 0, Saved);
    RegCloseKey(Key);
done:
    SetupDiDestroyDeviceInfoList(Set);
}

static VOID
TestUnusedPackage(PCWSTR Inf, PCWSTR ReusedName)
{
    WCHAR Name[MAX_PATH];
    BOOL Success;

    Success = Publish(Inf, Name);
    ok(Success, "The package was not published: 0x%lx\n", GetLastError());
    if (!Success)
        return;
    ok(!_wcsicmp(Name, ReusedName), "The package is %ls, not %ls\n", Name, ReusedName);

    Success = SetupUninstallOEMInfW(Name, 0, NULL);
    ok(Success, "Removing %ls, the INF of no device, failed: 0x%lx\n", Name, GetLastError());
    if (!Success)
        SetupUninstallOEMInfW(Name, SUOI_FORCEDELETE, NULL);
}

static VOID
TestFailedRemoval(PCWSTR Name, BOOL ForceSupported)
{
    WCHAR Path[MAX_PATH], Removed[MAX_PATH];
    HANDLE File;

    GetWindowsDirectoryW(Path, RTL_NUMBER_OF(Path));
    wcscat(Path, L"\\inf\\");
    wcscat(Path, Name);
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "%ls was not opened: %lu\n", Path, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;

    SetLastError(0xdeadbeef);
    ok(!SetupUninstallOEMInfW(Name, SUOI_FORCEDELETE, NULL), "An open INF was removed\n");
    ok(GetLastError() == (ForceSupported ? ERROR_SHARING_VIOLATION : ERROR_INF_IN_USE_BY_DEVICES), "Error 0x%lx\n", GetLastError());
    CloseHandle(File);
    ok(GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES, "%ls is gone\n", Path);

    wcscpy(Removed, Name);
    wcscpy(wcsrchr(Removed, L'.'), L".---");
    CheckInfPath(1, ForceSupported ? Removed : Name, Name);
}

static VOID
TestForcedRemoval(PCWSTR First, PCWSTR Second, BOOL Present)
{
    WCHAR Name[MAX_PATH], Removed[MAX_PATH];
    HSWDEVICE Device;
    SYSTEM_INFO System;
    BOOL ForceSupported;

    GetNativeSystemInfo(&System);
    ForceSupported = System.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_INTEL ||
                     System.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_AMD64 ||
                     System.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_IA64;

    if (!Publish(First, Name))
    {
        skip("The first package cannot be published: 0x%lx\n", GetLastError());
        return;
    }

    Device = InstallDevice(1, First);
    if (!Device)
    {
        SetupUninstallOEMInfW(Name, SUOI_FORCEDELETE, NULL);
        UninstallDevice(1);
        return;
    }
    if (!Present)
        SwDeviceClose(Device);

    CheckInfPath(1, Name, Name);
    SetLastError(0xdeadbeef);
    ok(!SetupUninstallOEMInfW(Name, 0, NULL), "The INF of a device was removed\n");
    ok(GetLastError() == ERROR_INF_IN_USE_BY_DEVICES, "Error 0x%lx\n", GetLastError());
    CheckInfPath(1, Name, Name);
    TestFailedRemoval(Name, ForceSupported);

    if (ForceSupported)
    {
        ok(SetupUninstallOEMInfW(Name, SUOI_FORCEDELETE, NULL), "Error 0x%lx\n", GetLastError());
        wcscpy(Removed, Name);
        wcscpy(wcsrchr(Removed, L'.'), L".---");
        CheckInfPath(1, Removed, Name);
    }
    else
    {
        SetLastError(0xdeadbeef);
        ok(!SetupUninstallOEMInfW(Name, SUOI_FORCEDELETE, NULL), "An in-use INF was removed\n");
        ok(GetLastError() == ERROR_INF_IN_USE_BY_DEVICES, "Error 0x%lx\n", GetLastError());
        CheckInfPath(1, Name, Name);
        if (Present)
            SwDeviceClose(Device);
        UninstallDevice(1);
        ok(SetupUninstallOEMInfW(Name, 0, NULL), "Error 0x%lx\n", GetLastError());
    }

    TestUnusedPackage(Second, Name);
    TestUnusedPackage(First, Name);
    if (ForceSupported)
    {
        CheckInfPath(1, Removed, Name);
        if (Present)
            SwDeviceClose(Device);
        UninstallDevice(1);
    }
}

START_TEST(PublishedInfReuse)
{
    WCHAR Dir[MAX_PATH], First[MAX_PATH], Second[MAX_PATH], Control[MAX_PATH], ControlName[MAX_PATH];
    HSWDEVICE ControlDevice = NULL;
    BOOL Success;

    UninstallDevice(1);
    UninstallDevice(3);
    GetTempPathW(RTL_NUMBER_OF(Dir), Dir);
    wcscat(Dir, L"lntreuse");
    CreateDirectoryW(Dir, NULL);
    Success = WritePackage(Dir, 1, First) && WritePackage(Dir, 2, Second) && WritePackage(Dir, 3, Control);
    ok(Success, "Writing the packages failed: %lu\n", GetLastError());
    if (Success && !Publish(Control, ControlName))
    {
        skip("The control package cannot be published: 0x%lx\n", GetLastError());
        Success = FALSE;
    }
    if (Success)
    {
        ControlDevice = InstallDevice(3, Control);
        if (ControlDevice)
        {
            TestForcedRemoval(First, Second, FALSE);
            TestForcedRemoval(First, Second, TRUE);
            TestUnrelatedReadOnlyKey(Second);
            CheckInfPath(3, ControlName, ControlName);
            SwDeviceClose(ControlDevice);
        }
        UninstallDevice(3);
        ok(SetupUninstallOEMInfW(ControlName, 0, NULL), "Removing the control package failed: 0x%lx\n", GetLastError());
    }

    DeletePackage(Dir, 1);
    DeletePackage(Dir, 2);
    DeletePackage(Dir, 3);
    RemoveDirectoryW(Dir);
}
