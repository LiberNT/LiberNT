/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for setting the service SID type with ChangeServiceConfig2A/W
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static BOOL (WINAPI * const Change[])(SC_HANDLE, DWORD, LPVOID) =
{
    ChangeServiceConfig2A, ChangeServiceConfig2W
};

static DWORD
QueryType(SC_HANDLE Service)
{
    DWORD Type = 0xabababab, Needed = 0;

    ok(QueryServiceConfig2W(Service, SERVICE_CONFIG_SERVICE_SID_INFO, (LPBYTE)&Type, sizeof(Type), &Needed),
       "QueryServiceConfig2W failed: %lu\n", GetLastError());
    return Type;
}

/* Returns 0xdeadbeef when the value does not exist */
static DWORD
StoredType(PCWSTR Name)
{
    WCHAR Path[128];
    DWORD Type = 0xabababab, Size = sizeof(Type), RegType = REG_NONE;
    LONG Error;

    StringCchPrintfW(Path, ARRAYSIZE(Path), L"SYSTEM\\CurrentControlSet\\Services\\%ls", Name);
    Error = RegGetValueW(HKEY_LOCAL_MACHINE, Path, L"ServiceSidType", RRF_RT_ANY, &RegType, &Type, &Size);
    if (Error == ERROR_FILE_NOT_FOUND)
        return 0xdeadbeef;
    ok(Error == ERROR_SUCCESS, "RegGetValueW returned %ld\n", Error);
    ok(RegType == REG_DWORD, "value type %lu\n", RegType);
    return Type;
}

static void
TestDriver(void)
{
    static const DWORD Types[] = { SERVICE_SID_TYPE_NONE, SERVICE_SID_TYPE_UNRESTRICTED, 2, SERVICE_SID_TYPE_RESTRICTED };
    WCHAR Name[64];
    SC_HANDLE Manager, Service, Other;
    DWORD Info; /* SERVICE_SID_INFO */
    DWORD i, j, Type;
    BOOL Ret;

    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT | SC_MANAGER_CREATE_SERVICE);
    ok(Manager != NULL, "OpenSCManagerW failed: %lu\n", GetLastError());
    StringCchPrintfW(Name, ARRAYSIZE(Name), L"LntApiTestSidDriver%lu", GetCurrentProcessId());
    Service = CreateServiceW(Manager, Name, NULL, SERVICE_QUERY_CONFIG | SERVICE_CHANGE_CONFIG | DELETE, SERVICE_KERNEL_DRIVER,
                             SERVICE_DEMAND_START, SERVICE_ERROR_NORMAL, L"unused.sys", NULL, NULL, NULL, NULL, NULL);
    ok(Service != NULL, "CreateServiceW failed: %lu\n", GetLastError());
    if (!Service)
    {
        CloseServiceHandle(Manager);
        return;
    }
    Other = OpenServiceW(Manager, Name, SERVICE_QUERY_CONFIG);
    ok(Other != NULL, "OpenServiceW failed: %lu\n", GetLastError());

    for (i = 0; i < ARRAYSIZE(Change); i++)
    {
        for (j = 0; j < ARRAYSIZE(Types); j++)
        {
            winetest_push_context("driver, %s, type %lu", i ? "W" : "A", Types[j]);
            Info = Types[j];
            SetLastError(0xdeadbeef);
            Ret = Change[i](Service, SERVICE_CONFIG_SERVICE_SID_INFO, &Info);
            ok(!Ret && GetLastError() == ERROR_INVALID_PARAMETER, "%d, error %lu\n", Ret, GetLastError());
            SetLastError(0xdeadbeef);
            Ret = Change[i](Other, SERVICE_CONFIG_SERVICE_SID_INFO, &Info);
            ok(!Ret && GetLastError() == ERROR_ACCESS_DENIED, "no access: %d, error %lu\n", Ret, GetLastError());
            Type = QueryType(Service);
            ok(Type == SERVICE_SID_TYPE_NONE, "changed to 0x%lx\n", Type);
            Type = StoredType(Name);
            ok(Type == 0xdeadbeef, "stored type 0x%lx\n", Type);
            winetest_pop_context();
        }
    }
    CloseServiceHandle(Other);

    ok(DeleteService(Service), "DeleteService failed: %lu\n", GetLastError());
    for (i = 0; i < ARRAYSIZE(Change); i++)
    {
        Info = SERVICE_SID_TYPE_UNRESTRICTED;
        SetLastError(0xdeadbeef);
        Ret = Change[i](Service, SERVICE_CONFIG_SERVICE_SID_INFO, &Info);
        ok(!Ret && GetLastError() == ERROR_SERVICE_MARKED_FOR_DELETE, "deleted driver %lu: %d, error %lu\n", i, Ret, GetLastError());
    }
    CloseServiceHandle(Service);
    CloseServiceHandle(Manager);
}

static void
TestType(DWORD ServiceType)
{
    static const DWORD Valid[] =
    {
        SERVICE_SID_TYPE_UNRESTRICTED, SERVICE_SID_TYPE_RESTRICTED, SERVICE_SID_TYPE_NONE
    };
    static const DWORD Invalid[] = { 2, 4, 0x80000001, 0xffffffff };
    WCHAR Name[64];
    SC_HANDLE Manager, Service, Other;
    DWORD Info; /* SERVICE_SID_INFO */
    DWORD i, j, Type;
    BOOL Ret;

    winetest_push_context("service type 0x%lx", ServiceType);
    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT | SC_MANAGER_CREATE_SERVICE);
    ok(Manager != NULL, "OpenSCManagerW failed: %lu\n", GetLastError());
    StringCchPrintfW(Name, ARRAYSIZE(Name), L"LntApiTestSetSid%lx_%lu", ServiceType, GetCurrentProcessId());
    Service = CreateServiceW(Manager, Name, NULL, SERVICE_QUERY_CONFIG | SERVICE_CHANGE_CONFIG | DELETE, ServiceType,
                             SERVICE_DEMAND_START, SERVICE_ERROR_NORMAL, L"unused.exe", NULL, NULL, NULL, NULL, NULL);
    ok(Service != NULL, "CreateServiceW failed: %lu\n", GetLastError());
    if (!Service)
    {
        CloseServiceHandle(Manager);
        winetest_pop_context();
        return;
    }
    Type = StoredType(Name);
    ok(Type == 0xdeadbeef, "new service has stored type 0x%lx\n", Type);

    for (i = 0; i < ARRAYSIZE(Change); i++)
    {
        winetest_push_context("%s", i ? "W" : "A");
        for (j = 0; j < ARRAYSIZE(Valid); j++)
        {
            Info = Valid[j];
            SetLastError(0xdeadbeef);
            Ret = Change[i](Service, SERVICE_CONFIG_SERVICE_SID_INFO, &Info);
            ok(Ret, "type %lu: error %lu\n", Valid[j], GetLastError());
            Type = QueryType(Service);
            ok(Type == Valid[j], "type %lu: same handle returns 0x%lx\n", Valid[j], Type);
            Type = StoredType(Name);
            ok(Type == Valid[j], "type %lu: stored type 0x%lx\n", Valid[j], Type);
            Other = OpenServiceW(Manager, Name, SERVICE_QUERY_CONFIG);
            ok(Other != NULL, "OpenServiceW failed: %lu\n", GetLastError());
            Type = QueryType(Other);
            ok(Type == Valid[j], "type %lu: new handle returns 0x%lx\n", Valid[j], Type);

            Info = SERVICE_SID_TYPE_UNRESTRICTED;
            SetLastError(0xdeadbeef);
            Ret = Change[i](Other, SERVICE_CONFIG_SERVICE_SID_INFO, &Info);
            ok(!Ret && GetLastError() == ERROR_ACCESS_DENIED, "no access: %d, error %lu\n", Ret, GetLastError());
            Info = 2;
            SetLastError(0xdeadbeef);
            Ret = Change[i](Other, SERVICE_CONFIG_SERVICE_SID_INFO, &Info);
            ok(!Ret && GetLastError() == ERROR_ACCESS_DENIED, "no access, bad type: %d, error %lu\n", Ret, GetLastError());
            CloseServiceHandle(Other);
        }

        Info = SERVICE_SID_TYPE_UNRESTRICTED;
        Ret = Change[i](Service, SERVICE_CONFIG_SERVICE_SID_INFO, &Info);
        ok(Ret, "error %lu\n", GetLastError());
        for (j = 0; j < ARRAYSIZE(Invalid); j++)
        {
            Info = Invalid[j];
            SetLastError(0xdeadbeef);
            Ret = Change[i](Service, SERVICE_CONFIG_SERVICE_SID_INFO, &Info);
            ok(!Ret && GetLastError() == ERROR_INVALID_PARAMETER, "type 0x%lx: %d, error %lu\n", Invalid[j], Ret, GetLastError());
            Type = QueryType(Service);
            ok(Type == SERVICE_SID_TYPE_UNRESTRICTED, "type 0x%lx: changed to 0x%lx\n", Invalid[j], Type);
            Type = StoredType(Name);
            ok(Type == SERVICE_SID_TYPE_UNRESTRICTED, "type 0x%lx: stored type 0x%lx\n", Invalid[j], Type);
        }

        SetLastError(0xdeadbeef);
        Ret = Change[i](Service, SERVICE_CONFIG_SERVICE_SID_INFO, NULL);
        ok(Ret, "NULL: error %lu\n", GetLastError());
        Type = QueryType(Service);
        ok(Type == SERVICE_SID_TYPE_UNRESTRICTED, "NULL: changed to 0x%lx\n", Type);
        winetest_pop_context();
    }

    ok(DeleteService(Service), "DeleteService failed: %lu\n", GetLastError());
    for (i = 0; i < ARRAYSIZE(Change); i++)
    {
        Info = SERVICE_SID_TYPE_RESTRICTED;
        SetLastError(0xdeadbeef);
        Ret = Change[i](Service, SERVICE_CONFIG_SERVICE_SID_INFO, &Info);
        ok(!Ret && GetLastError() == ERROR_SERVICE_MARKED_FOR_DELETE, "deleted service %lu: %d, error %lu\n", i, Ret, GetLastError());
        Info = 2;
        SetLastError(0xdeadbeef);
        Ret = Change[i](Service, SERVICE_CONFIG_SERVICE_SID_INFO, &Info);
        ok(!Ret && GetLastError() == ERROR_SERVICE_MARKED_FOR_DELETE, "deleted service, bad type %lu: %d, error %lu\n", i, Ret, GetLastError());
    }
    Type = QueryType(Service);
    ok(Type == SERVICE_SID_TYPE_UNRESTRICTED, "deleted service: changed to 0x%lx\n", Type);
    CloseServiceHandle(Service);
    CloseServiceHandle(Manager);
    winetest_pop_context();
}

START_TEST(ServiceSidType)
{
    TestType(SERVICE_WIN32_OWN_PROCESS);
    TestType(SERVICE_WIN32_SHARE_PROCESS);
    TestDriver();
}
