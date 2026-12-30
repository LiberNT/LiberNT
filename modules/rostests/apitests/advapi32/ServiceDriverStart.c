/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Driver start types when changing only part of a service configuration
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static void
CheckConfig(SC_HANDLE Service, PCSTR Step, DWORD Type, DWORD Start)
{
    DECLSPEC_ALIGN(8) BYTE Buffer[8192];
    LPQUERY_SERVICE_CONFIGW Config = (LPQUERY_SERVICE_CONFIGW)Buffer;
    DWORD Needed;
    BOOL Result;

    Result = QueryServiceConfigW(Service, Config, sizeof(Buffer), &Needed);
    ok(Result, "%s: QueryServiceConfigW failed, error %lu\n", Step, GetLastError());
    if (!Result)
        return;

    ok(Config->dwServiceType == Type, "%s: type %#lx, expected %#lx\n", Step, Config->dwServiceType, Type);
    ok(Config->dwStartType == Start, "%s: start %lu, expected %lu\n", Step, Config->dwStartType, Start);
    ok(Config->dwErrorControl == SERVICE_ERROR_IGNORE, "%s: error control %lu\n", Step, Config->dwErrorControl);
}

static void
CheckStartChanges(SC_HANDLE Service)
{
    BOOL Result;
    DWORD Error;

    CheckConfig(Service, "initial", SERVICE_KERNEL_DRIVER, SERVICE_DISABLED);

    Result = ChangeServiceConfigW(Service, SERVICE_NO_CHANGE, SERVICE_BOOT_START, SERVICE_NO_CHANGE, NULL, NULL, NULL, NULL, NULL, NULL, NULL);
    ok(Result, "W: boot with unchanged type failed, error %lu\n", GetLastError());
    CheckConfig(Service, "W boot", SERVICE_KERNEL_DRIVER, SERVICE_BOOT_START);

    Result = ChangeServiceConfigA(Service, SERVICE_NO_CHANGE, SERVICE_SYSTEM_START, SERVICE_NO_CHANGE, NULL, NULL, NULL, NULL, NULL, NULL, NULL);
    ok(Result, "A: system with unchanged type failed, error %lu\n", GetLastError());
    CheckConfig(Service, "A system", SERVICE_KERNEL_DRIVER, SERVICE_SYSTEM_START);

    Result = ChangeServiceConfigW(Service, SERVICE_KERNEL_DRIVER, SERVICE_BOOT_START, SERVICE_NO_CHANGE, NULL, NULL, NULL, NULL, NULL, NULL, NULL);
    ok(Result, "W: explicit kernel driver boot start failed, error %lu\n", GetLastError());
    if (!Result)
        return;
    CheckConfig(Service, "explicit boot", SERVICE_KERNEL_DRIVER, SERVICE_BOOT_START);

    Result = ChangeServiceConfigA(Service, SERVICE_NO_CHANGE, SERVICE_NO_CHANGE, SERVICE_NO_CHANGE, NULL, NULL, NULL, NULL, NULL, NULL, NULL);
    ok(Result, "A: unchanged configuration failed, error %lu\n", GetLastError());
    CheckConfig(Service, "unchanged", SERVICE_KERNEL_DRIVER, SERVICE_BOOT_START);

    SetLastError(0xdeadbeef);
    Result = ChangeServiceConfigA(Service, SERVICE_WIN32_OWN_PROCESS, SERVICE_SYSTEM_START, SERVICE_NO_CHANGE, NULL, NULL, NULL, NULL, NULL, NULL, NULL);
    Error = GetLastError();
    ok(!Result && Error == ERROR_INVALID_PARAMETER, "A: Win32 system start returned %d, error %lu\n", Result, Error);
    CheckConfig(Service, "invalid system start", SERVICE_KERNEL_DRIVER, SERVICE_BOOT_START);

    SetLastError(0xdeadbeef);
    Result = ChangeServiceConfigW(Service, SERVICE_WIN32_OWN_PROCESS, SERVICE_NO_CHANGE, SERVICE_NO_CHANGE, NULL, NULL, NULL, NULL, NULL, NULL, NULL);
    Error = GetLastError();
    ok(!Result && Error == ERROR_INVALID_PARAMETER, "W: Win32 with retained boot start returned %d, error %lu\n", Result, Error);
    CheckConfig(Service, "retained boot", SERVICE_KERNEL_DRIVER, SERVICE_BOOT_START);
}

START_TEST(ServiceDriverStart)
{
    WCHAR Directory[MAX_PATH], Path[MAX_PATH], Name[64];
    SC_HANDLE Manager, Service;
    DWORD Length, Error;
    BOOL Result;

    Length = GetSystemDirectoryW(Directory, ARRAYSIZE(Directory));
    ok(Length && Length < ARRAYSIZE(Directory), "GetSystemDirectoryW returned %lu\n", Length);
    if (!Length || Length >= ARRAYSIZE(Directory))
        return;

    StringCchPrintfW(Name, ARRAYSIZE(Name), L"LntDriverStart%lu", GetCurrentProcessId());
    if (FAILED(StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\drivers\\%s.sys", Directory, Name)))
    {
        ok(0, "Driver path too long\n");
        return;
    }

    Result = GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES;
    Error = GetLastError();
    ok(Result && Error == ERROR_FILE_NOT_FOUND, "Expected a missing image at %ls, error %lu\n", Path, Error);
    if (!Result || Error != ERROR_FILE_NOT_FOUND)
        return;

    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CREATE_SERVICE);
    ok(Manager != NULL, "OpenSCManagerW failed, error %lu\n", GetLastError());
    if (!Manager)
        return;

    Service = CreateServiceW(Manager, Name, NULL, SERVICE_QUERY_CONFIG | SERVICE_CHANGE_CONFIG | DELETE,
                             SERVICE_KERNEL_DRIVER, SERVICE_DISABLED, SERVICE_ERROR_IGNORE, Path, NULL, NULL, NULL, NULL, NULL);
    ok(Service != NULL, "CreateServiceW failed, error %lu\n", GetLastError());
    if (Service)
    {
        CheckStartChanges(Service);
        Result = ChangeServiceConfigW(Service, SERVICE_NO_CHANGE, SERVICE_DISABLED, SERVICE_NO_CHANGE, NULL, NULL, NULL, NULL, NULL, NULL, NULL);
        ok(Result, "Disabling the test service failed, error %lu\n", GetLastError());
        Result = DeleteService(Service);
        ok(Result, "DeleteService failed, error %lu\n", GetLastError());
        CloseServiceHandle(Service);
    }
    CloseServiceHandle(Manager);
}
