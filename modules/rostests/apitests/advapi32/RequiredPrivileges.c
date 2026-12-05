/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     SERVICE_CONFIG_REQUIRED_PRIVILEGES_INFO through ChangeServiceConfig2 and sc privs
 * COPYRIGHT:   Copyright 2026 Anton Gerber <cagerber@gmail.com>
 */

#include "precomp.h"

static SC_HANDLE create_service(SC_HANDLE scm, WCHAR *name, SIZE_T size)
{
    WCHAR path[MAX_PATH];
    SC_HANDLE service;

    GetModuleFileNameW(NULL, path, ARRAYSIZE(path));
    StringCbPrintfW(name, size, L"LntPrivsTest%lu", GetTickCount());
    service = CreateServiceW(scm, name, name, SERVICE_ALL_ACCESS, SERVICE_WIN32_OWN_PROCESS, SERVICE_DEMAND_START,
                             SERVICE_ERROR_IGNORE, path, NULL, NULL, NULL, NULL, NULL);
    ok(service != NULL, "CreateServiceW failed: %lu\n", GetLastError());
    return service;
}

static LPSERVICE_REQUIRED_PRIVILEGES_INFOW query_privileges(SC_HANDLE service)
{
    LPSERVICE_REQUIRED_PRIVILEGES_INFOW info;
    DWORD needed = 0;
    BOOL res;

    SetLastError(0xdeadbeef);
    res = QueryServiceConfig2W(service, SERVICE_CONFIG_REQUIRED_PRIVILEGES_INFO, NULL, 0, &needed);
    ok(!res && GetLastError() == ERROR_INSUFFICIENT_BUFFER && needed >= sizeof(*info),
       "size query: %d error %lu needed %lu\n", res, GetLastError(), needed);
    if (res || needed < sizeof(*info))
        return NULL;
    info = HeapAlloc(GetProcessHeap(), 0, needed);
    if (!info)
        return NULL;
    res = QueryServiceConfig2W(service, SERVICE_CONFIG_REQUIRED_PRIVILEGES_INFO, (BYTE *)info, needed, &needed);
    ok(res, "QueryServiceConfig2W failed: %lu\n", GetLastError());
    if (!res)
    {
        HeapFree(GetProcessHeap(), 0, info);
        return NULL;
    }
    return info;
}

static BOOL multi_sz_equal(PCWSTR value, PCWSTR expected)
{
    if (!value)
        return FALSE;
    while (*expected)
    {
        if (wcscmp(value, expected))
            return FALSE;
        value += wcslen(value) + 1;
        expected += wcslen(expected) + 1;
    }
    return *value == UNICODE_NULL;
}

static void test_registry(PCWSTR name, PCWSTR expected)
{
    WCHAR key[MAX_PATH], value[256];
    DWORD type = REG_NONE, size = sizeof(value) - 2 * sizeof(WCHAR);
    LONG error;

    ZeroMemory(value, sizeof(value));
    StringCbPrintfW(key, sizeof(key), L"SYSTEM\\CurrentControlSet\\Services\\%ls", name);
    error = RegGetValueW(HKEY_LOCAL_MACHINE, key, L"RequiredPrivileges", RRF_RT_ANY, &type, value, &size);
    ok(error == ERROR_SUCCESS && type == REG_MULTI_SZ, "RequiredPrivileges value: error %ld type %lu\n", error, type);
    ok(multi_sz_equal(value, expected), "RequiredPrivileges value starts with %ls\n", value);
}

static void test_round_trip(SC_HANDLE service, PCWSTR name)
{
    WCHAR privilegesW[] = L"SeTcbPrivilege\0SeChangeNotifyPrivilege\0";
    CHAR privilegesA[] = "SeAssignPrimaryTokenPrivilege\0SeTcbPrivilege\0";
    SERVICE_REQUIRED_PRIVILEGES_INFOW setW = { privilegesW };
    SERVICE_REQUIRED_PRIVILEGES_INFOA setA = { privilegesA };
    LPSERVICE_REQUIRED_PRIVILEGES_INFOW out;
    LPSERVICE_REQUIRED_PRIVILEGES_INFOA outA;
    DWORD needed = 0;
    BOOL res;

    out = query_privileges(service);
    ok(out && (!out->pmszRequiredPrivileges || !*out->pmszRequiredPrivileges), "Privileges before any change\n");
    if (out)
        HeapFree(GetProcessHeap(), 0, out);

    SetLastError(0xdeadbeef);
    res = ChangeServiceConfig2W(service, SERVICE_CONFIG_REQUIRED_PRIVILEGES_INFO, &setW);
    ok(res, "ChangeServiceConfig2W failed: %lu\n", GetLastError());
    out = query_privileges(service);
    ok(out && multi_sz_equal(out->pmszRequiredPrivileges, privilegesW), "Unicode privileges did not round trip\n");
    if (out)
        HeapFree(GetProcessHeap(), 0, out);
    test_registry(name, privilegesW);

    SetLastError(0xdeadbeef);
    res = ChangeServiceConfig2A(service, SERVICE_CONFIG_REQUIRED_PRIVILEGES_INFO, &setA);
    ok(res, "ChangeServiceConfig2A failed: %lu\n", GetLastError());
    test_registry(name, L"SeAssignPrimaryTokenPrivilege\0SeTcbPrivilege\0");

    SetLastError(0xdeadbeef);
    res = QueryServiceConfig2A(service, SERVICE_CONFIG_REQUIRED_PRIVILEGES_INFO, NULL, 0, &needed);
    ok(!res && GetLastError() == ERROR_INSUFFICIENT_BUFFER && needed >= sizeof(*outA),
       "ANSI size query: %d error %lu needed %lu\n", res, GetLastError(), needed);
    if (res || needed < sizeof(*outA))
        return;
    outA = HeapAlloc(GetProcessHeap(), 0, needed);
    if (!outA)
        return;
    res = QueryServiceConfig2A(service, SERVICE_CONFIG_REQUIRED_PRIVILEGES_INFO, (BYTE *)outA, needed, &needed);
    ok(res, "QueryServiceConfig2A failed: %lu\n", GetLastError());
    if (res)
    {
        ok(outA->pmszRequiredPrivileges && !strcmp(outA->pmszRequiredPrivileges, "SeAssignPrimaryTokenPrivilege") &&
           !strcmp(outA->pmszRequiredPrivileges + sizeof("SeAssignPrimaryTokenPrivilege"), "SeTcbPrivilege"),
           "ANSI privileges did not round trip\n");
    }
    HeapFree(GetProcessHeap(), 0, outA);
}

/* sc.exe must finish: install-sshd.ps1 waits for sc privs. */
static DWORD run_sc(PCWSTR arguments)
{
    WCHAR system[MAX_PATH], command[1024];
    STARTUPINFOW startup = { sizeof(startup) };
    PROCESS_INFORMATION info;
    DWORD code = 0xffffffff;

    GetSystemDirectoryW(system, ARRAYSIZE(system));
    StringCbPrintfW(command, sizeof(command), L"\"%ls\\sc.exe\" %ls", system, arguments);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = INVALID_HANDLE_VALUE;
    if (!CreateProcessW(NULL, command, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &startup, &info))
        return code;
    if (WaitForSingleObject(info.hProcess, 10000) == WAIT_OBJECT_0)
        GetExitCodeProcess(info.hProcess, &code);
    else
        TerminateProcess(info.hProcess, 1);
    CloseHandle(info.hThread);
    CloseHandle(info.hProcess);
    return code;
}

static void test_sc(SC_HANDLE service, PCWSTR name)
{
    LPSERVICE_REQUIRED_PRIVILEGES_INFOW out;
    WCHAR arguments[512];
    DWORD code;

    StringCbPrintfW(arguments, sizeof(arguments),
                    L"privs %ls SeAssignPrimaryTokenPrivilege/SeTcbPrivilege/SeBackupPrivilege", name);
    code = run_sc(arguments);
    ok(code == 0, "sc privs: exit code %lu\n", code);
    out = query_privileges(service);
    ok(out && multi_sz_equal(out->pmszRequiredPrivileges,
                             L"SeAssignPrimaryTokenPrivilege\0SeTcbPrivilege\0SeBackupPrivilege\0"),
       "Privileges set by sc privs\n");
    if (out)
        HeapFree(GetProcessHeap(), 0, out);

    StringCbPrintfW(arguments, sizeof(arguments), L"qprivs %ls", name);
    code = run_sc(arguments);
    ok(code == 0, "sc qprivs: exit code %lu\n", code);
}

START_TEST(RequiredPrivileges)
{
    WCHAR name[64];
    SC_HANDLE scm, service;

    scm = OpenSCManagerW(NULL, NULL, SC_MANAGER_ALL_ACCESS);
    if (!scm)
    {
        skip("OpenSCManagerW failed with error %lu\n", GetLastError());
        return;
    }
    service = create_service(scm, name, sizeof(name));
    if (service)
    {
        test_round_trip(service, name);
        test_sc(service, name);
        ok(DeleteService(service), "DeleteService failed: %lu\n", GetLastError());
        CloseServiceHandle(service);
    }
    CloseServiceHandle(scm);
}
