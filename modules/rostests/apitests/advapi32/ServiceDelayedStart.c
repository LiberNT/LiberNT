/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the delayed automatic start setting of a service
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define SERVICES_KEY L"SYSTEM\\CurrentControlSet\\Services\\"

static WCHAR Names[2][64];

static SC_HANDLE
CreateTestService(SC_HANDLE Manager, DWORD Index, DWORD ServiceType, DWORD StartType)
{
    SC_HANDLE Service;

    Service = CreateServiceW(Manager, Names[Index], NULL, SERVICE_ALL_ACCESS, ServiceType,
                             StartType, SERVICE_ERROR_NORMAL, L"unused.exe", NULL, NULL, NULL, NULL, NULL);
    ok(Service != NULL, "CreateServiceW(%lu) failed: %lu\n", Index, GetLastError());
    return Service;
}

static void
DeleteTestService(SC_HANDLE Service)
{
    BOOL Ret;

    if (!Service)
        return;
    Ret = DeleteService(Service);
    ok(Ret, "DeleteService failed: %lu\n", GetLastError());
    CloseServiceHandle(Service);
}

static DWORD
ReadDelayedValue(PCWSTR Name, DWORD *Type)
{
    WCHAR Path[160];
    DWORD Value = 0xdeadbeef, Size = sizeof(Value);
    HKEY Key;

    *Type = REG_NONE;
    StringCchPrintfW(Path, ARRAYSIZE(Path), SERVICES_KEY L"%ls", Name);
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_QUERY_VALUE, &Key) != ERROR_SUCCESS)
        return Value;
    if (RegQueryValueExW(Key, L"DelayedAutostart", NULL, Type, (BYTE *)&Value, &Size) != ERROR_SUCCESS)
        *Type = REG_NONE;
    RegCloseKey(Key);
    return Value;
}

static void
CheckDelayed(int Line, SC_HANDLE Service, BOOL Expected)
{
    static BOOL (WINAPI * const Query[])(SC_HANDLE, DWORD, LPBYTE, DWORD, LPDWORD) =
    {
        QueryServiceConfig2A, QueryServiceConfig2W
    };
    SERVICE_DELAYED_AUTO_START_INFO Info;
    DWORD i, Needed;
    BOOL Ret;

    for (i = 0; i < ARRAYSIZE(Query); i++)
    {
        Needed = 0;
        Ret = Query[i](Service, SERVICE_CONFIG_DELAYED_AUTO_START_INFO, NULL, 0, &Needed);
        ok(!Ret && GetLastError() == ERROR_INSUFFICIENT_BUFFER, "line %d: size query %lu: %d, error %lu\n", Line, i, Ret, GetLastError());
        ok(Needed == sizeof(Info), "line %d: size query %lu: %lu bytes\n", Line, i, Needed);
        Needed = 0;
        Ret = Query[i](Service, SERVICE_CONFIG_DELAYED_AUTO_START_INFO, (BYTE *)&Info, sizeof(Info) - 1, &Needed);
        ok(!Ret && GetLastError() == ERROR_INSUFFICIENT_BUFFER, "line %d: short query %lu: %d, error %lu\n", Line, i, Ret, GetLastError());
        Info.fDelayedAutostart = 0xabababab;
        Ret = Query[i](Service, SERVICE_CONFIG_DELAYED_AUTO_START_INFO, (BYTE *)&Info, sizeof(Info), &Needed);
        ok(Ret, "line %d: query %lu failed: %lu\n", Line, i, GetLastError());
        if (Ret)
            ok(Info.fDelayedAutostart == Expected, "line %d: query %lu: %d, expected %d\n", Line, i, Info.fDelayedAutostart, Expected);
    }
}

static void
SetDelayed(int Line, SC_HANDLE Service, BOOL Value, DWORD Expected)
{
    static BOOL (WINAPI * const Change[])(SC_HANDLE, DWORD, LPVOID) = { ChangeServiceConfig2A, ChangeServiceConfig2W };
    SERVICE_DELAYED_AUTO_START_INFO Info = { Value };
    DWORD i, Error;

    for (i = 0; i < ARRAYSIZE(Change); i++)
    {
        SetLastError(0xdeadbeef);
        Error = Change[i](Service, SERVICE_CONFIG_DELAYED_AUTO_START_INFO, &Info) ? ERROR_SUCCESS : GetLastError();
        ok(Error == Expected, "line %d: change %lu to %d returned %lu, expected %lu\n", Line, i, Value, Error, Expected);
    }
}

START_TEST(ServiceDelayedStart)
{
    SC_HANDLE Manager, Service, Driver, Limited;
    DWORD Type, Value;
    BOOL Ret;

    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT | SC_MANAGER_CREATE_SERVICE);
    ok(Manager != NULL, "OpenSCManagerW failed: %lu\n", GetLastError());
    if (!Manager)
        return;
    StringCchPrintfW(Names[0], ARRAYSIZE(Names[0]), L"LntDelay%lu", GetCurrentProcessId());
    StringCchPrintfW(Names[1], ARRAYSIZE(Names[1]), L"LntDelayDrv%lu", GetCurrentProcessId());

    Service = CreateTestService(Manager, 0, SERVICE_WIN32_OWN_PROCESS, SERVICE_AUTO_START);
    if (Service)
    {
        CheckDelayed(__LINE__, Service, FALSE);
        Value = ReadDelayedValue(Names[0], &Type);
        ok(Type == REG_NONE, "a new service has the value %lu of type %lu\n", Value, Type);

        SetDelayed(__LINE__, Service, TRUE, ERROR_SUCCESS);
        CheckDelayed(__LINE__, Service, TRUE);
        Value = ReadDelayedValue(Names[0], &Type);
        ok(Type == REG_DWORD && Value == 1, "delayed: value %lu of type %lu\n", Value, Type);

        SetDelayed(__LINE__, Service, FALSE, ERROR_SUCCESS);
        CheckDelayed(__LINE__, Service, FALSE);
        Value = ReadDelayedValue(Names[0], &Type);
        ok(Type == REG_DWORD && Value == 0, "cleared: value %lu of type %lu\n", Value, Type);

        SetDelayed(__LINE__, Service, TRUE, ERROR_SUCCESS);
        SetDelayed(__LINE__, Service, 5, ERROR_INVALID_PARAMETER);
        SetDelayed(__LINE__, Service, -1, ERROR_INVALID_PARAMETER);
        CheckDelayed(__LINE__, Service, TRUE);

        Ret = ChangeServiceConfigW(Service, SERVICE_NO_CHANGE, SERVICE_DEMAND_START, SERVICE_NO_CHANGE, NULL, NULL, NULL, NULL, NULL, NULL, NULL);
        ok(Ret, "ChangeServiceConfigW failed: %lu\n", GetLastError());
        Value = ReadDelayedValue(Names[0], &Type);
        ok(Type == REG_DWORD && Value == 1, "after demand start: value %lu of type %lu\n", Value, Type);
        CheckDelayed(__LINE__, Service, TRUE);
        SetDelayed(__LINE__, Service, FALSE, ERROR_SUCCESS);
        SetDelayed(__LINE__, Service, TRUE, ERROR_SUCCESS);
        CheckDelayed(__LINE__, Service, TRUE);

        Ret = ChangeServiceConfigW(Service, SERVICE_NO_CHANGE, SERVICE_AUTO_START, SERVICE_NO_CHANGE, NULL, L"LntDelayGroup", NULL, NULL, NULL, NULL, NULL);
        ok(Ret, "ChangeServiceConfigW(group) failed: %lu\n", GetLastError());
        CheckDelayed(__LINE__, Service, TRUE);
        SetDelayed(__LINE__, Service, FALSE, ERROR_SUCCESS);
        SetDelayed(__LINE__, Service, TRUE, ERROR_SUCCESS);
        CheckDelayed(__LINE__, Service, TRUE);

        Limited = OpenServiceW(Manager, Names[0], SERVICE_QUERY_CONFIG);
        ok(Limited != NULL, "OpenServiceW failed: %lu\n", GetLastError());
        if (Limited)
        {
            SetDelayed(__LINE__, Limited, TRUE, ERROR_ACCESS_DENIED);
            CloseServiceHandle(Limited);
        }
        Ret = ChangeServiceConfig2W(Service, SERVICE_CONFIG_DELAYED_AUTO_START_INFO, NULL);
        ok(Ret, "a missing structure failed: %lu\n", GetLastError());
        DeleteTestService(Service);
    }

    Driver = CreateTestService(Manager, 1, SERVICE_KERNEL_DRIVER, SERVICE_DEMAND_START);
    if (Driver)
    {
        SetDelayed(__LINE__, Driver, TRUE, ERROR_SUCCESS);
        CheckDelayed(__LINE__, Driver, TRUE);
        DeleteTestService(Driver);
    }
    CloseServiceHandle(Manager);
}
