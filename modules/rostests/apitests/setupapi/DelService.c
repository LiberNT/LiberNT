/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DelService directives of an INF services section
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <winuser.h>
#include <winreg.h>
#include <winsvc.h>
#include <setupapi.h>
#include <strsafe.h>

static const char Inf[] =
    "[Version]\r\nSignature=\"$Windows NT$\"\r\n"
    "[Add.Services]\r\nAddService=LntDelService,,Service,Event\r\n"
    "[Service]\r\nServiceType=1\r\nStartType=3\r\nErrorControl=1\r\nServiceBinary=%12%\\LntDelService.sys\r\n"
    "[Event]\r\nAddReg=Event.Reg\r\n[Event.Reg]\r\nHKR,,TypesSupported,0x10001,7\r\n"
    "[Keep.Services]\r\nDelService=LntDelService,0x200\r\n"
    "[Remove.Services]\r\nDelService=LntDelService,0x204\r\n"
    "[Both.Services]\r\nAddService=LntDelService,,Service\r\nDelService=LntDelService\r\n";

static const WCHAR EventKey[] = L"SYSTEM\\CurrentControlSet\\Services\\EventLog\\System\\LntDelService";

static BOOL ServiceExists(void)
{
    SC_HANDLE Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    SC_HANDLE Service = OpenServiceW(Manager, L"LntDelService", SERVICE_QUERY_CONFIG);
    BOOL Exists = Service != NULL;

    if (Service)
        CloseServiceHandle(Service);
    CloseServiceHandle(Manager);
    return Exists;
}

static BOOL MakeEventKey(void)
{
    HKEY Key;

    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, EventKey, 0, NULL, 0, KEY_WRITE, NULL, &Key, NULL))
        return FALSE;
    RegCloseKey(Key);
    return TRUE;
}

static BOOL EventKeyExists(void)
{
    HKEY Key;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, EventKey, 0, KEY_READ, &Key))
        return FALSE;
    RegCloseKey(Key);
    return TRUE;
}

START_TEST(DelService)
{
    WCHAR Path[MAX_PATH];
    SC_HANDLE Manager;
    DWORD Written;
    HANDLE File;
    HINF Handle;
    BOOL Ret;

    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_ALL_ACCESS);
    if (!Manager)
    {
        skip("An administrator is needed\n");
        return;
    }
    CloseServiceHandle(Manager);

    GetTempPathW(ARRAYSIZE(Path), Path);
    StringCchCatW(Path, ARRAYSIZE(Path), L"lntdelservice.inf");
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE && WriteFile(File, Inf, sizeof(Inf) - 1, &Written, NULL), "No INF\n");
    CloseHandle(File);
    Handle = SetupOpenInfFileW(Path, NULL, INF_STYLE_WIN4, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "Error %lu\n", GetLastError());
    if (Handle == INVALID_HANDLE_VALUE)
        return;

    ok(SetupInstallServicesFromInfSectionW(Handle, L"Add.Services", 0), "Error %lu\n", GetLastError());
    ok(ServiceExists(), "The service was not added\n");
    ok(MakeEventKey(), "No event log key\n");

    ok(SetupInstallServicesFromInfSectionW(Handle, L"Keep.Services", 0), "Error %lu\n", GetLastError());
    ok(!ServiceExists(), "The service is still there\n");
    ok(EventKeyExists(), "The event log key is gone\n");

    ok(SetupInstallServicesFromInfSectionW(Handle, L"Add.Services", 0), "Error %lu\n", GetLastError());
    ok(MakeEventKey(), "No event log key\n");
    ok(SetupInstallServicesFromInfSectionW(Handle, L"Remove.Services", 0), "Error %lu\n", GetLastError());
    ok(!ServiceExists(), "The service is still there\n");
    ok(!EventKeyExists(), "The event log key is still there\n");

    SetLastError(0xdeadbeef);
    Ret = SetupInstallServicesFromInfSectionW(Handle, L"Remove.Services", 0);
    ok(Ret, "Removing a missing service: error %lu\n", GetLastError());

    ok(SetupInstallServicesFromInfSectionW(Handle, L"Both.Services", 0), "Error %lu\n", GetLastError());
    ok(ServiceExists(), "The service was deleted after it was added\n");
    SetupInstallServicesFromInfSectionW(Handle, L"Remove.Services", 0);

    SetupCloseInfFile(Handle);
    DeleteFileW(Path);
}
