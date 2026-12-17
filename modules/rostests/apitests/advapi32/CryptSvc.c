/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the Cryptographic Services service registration and start
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

static LONG RunningNotified;

static void CALLBACK
RunningCallback(PVOID Parameter)
{
    PSERVICE_NOTIFYW Notify = Parameter;

    ok_eq_ulong(Notify->dwNotificationStatus, ERROR_SUCCESS);
    ok_eq_ulong(Notify->dwNotificationTriggered, SERVICE_NOTIFY_RUNNING);
    InterlockedIncrement(&RunningNotified);
}

static void
TestConfig(SC_HANDLE Service)
{
    LPQUERY_SERVICE_CONFIGW Config;
    WCHAR Expected[MAX_PATH];
    DWORD Needed = 0;
    BOOL Ret;

    ok(ExpandEnvironmentStringsW(L"%SystemRoot%\\system32\\svchost.exe -k NetworkService -p",
                                 Expected, RTL_NUMBER_OF(Expected)) != 0,
       "ExpandEnvironmentStringsW failed with %lu\n", GetLastError());

    SetLastError(0xdeadbeef);
    Ret = QueryServiceConfigW(Service, NULL, 0, &Needed);
    ok_eq_bool(Ret, FALSE);
    ok_eq_ulong(GetLastError(), ERROR_INSUFFICIENT_BUFFER);
    Config = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Needed);
    if (Config == NULL)
    {
        skip("out of memory\n");
        return;
    }

    Ret = QueryServiceConfigW(Service, Config, Needed, &Needed);
    ok(Ret, "QueryServiceConfigW failed with %lu\n", GetLastError());
    if (Ret)
    {
        ok_eq_ulong(Config->dwServiceType, SERVICE_WIN32_OWN_PROCESS);
        ok_eq_ulong(Config->dwStartType, SERVICE_AUTO_START);
        ok_eq_ulong(Config->dwErrorControl, SERVICE_ERROR_NORMAL);
        ok(!_wcsicmp(Config->lpBinaryPathName, Expected), "binary path %ls, expected %ls\n",
           Config->lpBinaryPathName, Expected);
        ok(!_wcsicmp(Config->lpDependencies, L"RpcSs") && Config->lpDependencies[6] == UNICODE_NULL,
           "dependencies %ls\n", Config->lpDependencies);
        ok(!_wcsicmp(Config->lpServiceStartName, L"NT Authority\\NetworkService"),
           "start name %ls\n", Config->lpServiceStartName);
    }
    HeapFree(GetProcessHeap(), 0, Config);
}

static void
TestParameters(void)
{
    WCHAR Value[MAX_PATH];
    DWORD Size, Type;
    LSTATUS Status;
    HMODULE Module;

    Size = sizeof(Value);
    Status = RegGetValueW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Services\\CryptSvc\\Parameters",
                          L"ServiceDll", RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND, &Type, Value, &Size);
    ok_eq_long(Status, ERROR_SUCCESS);
    if (Status == ERROR_SUCCESS)
        ok(!_wcsicmp(Value, L"%SystemRoot%\\system32\\cryptsvc.dll"), "ServiceDll %ls\n", Value);

    Size = sizeof(Value);
    Status = RegGetValueW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Services\\CryptSvc\\Parameters",
                          L"ServiceMain", RRF_RT_REG_SZ, &Type, Value, &Size);
    ok_eq_long(Status, ERROR_SUCCESS);
    if (Status == ERROR_SUCCESS)
        ok(!wcscmp(Value, L"CryptServiceMain"), "ServiceMain %ls\n", Value);

    Module = LoadLibraryExW(L"cryptsvc.dll", NULL, DONT_RESOLVE_DLL_REFERENCES);
    ok(Module != NULL, "LoadLibraryExW failed with %lu\n", GetLastError());
    if (Module != NULL)
    {
        ok(GetProcAddress(Module, "CryptServiceMain") != NULL, "CryptServiceMain is not exported\n");
        ok(GetProcAddress(Module, "SvchostPushServiceGlobals") != NULL, "SvchostPushServiceGlobals is not exported\n");
        FreeLibrary(Module);
    }
}

static void
TestRunning(SC_HANDLE Service)
{
    SERVICE_STATUS_PROCESS Status;
    SERVICE_NOTIFYW Notify;
    DWORD Needed, Error;
    BOOL Ret;

    ZeroMemory(&Notify, sizeof(Notify));
    Notify.dwVersion = SERVICE_NOTIFY_STATUS_CHANGE;
    Notify.pfnNotifyCallback = RunningCallback;
    Notify.pContext = &Notify;
    Error = NotifyServiceStatusChangeW(Service, SERVICE_NOTIFY_RUNNING, &Notify);
    ok_eq_ulong(Error, ERROR_SUCCESS);
    if (Error != ERROR_SUCCESS)
        return;

    SetLastError(0xdeadbeef);
    Ret = StartServiceW(Service, 0, NULL);
    Error = Ret ? ERROR_SUCCESS : GetLastError();
    ok(Error == ERROR_SUCCESS || Error == ERROR_SERVICE_ALREADY_RUNNING, "StartServiceW failed with %lu\n", Error);
    if (Error != ERROR_SUCCESS && Error != ERROR_SERVICE_ALREADY_RUNNING)
        return;

    while (RunningNotified == 0)
        SleepEx(INFINITE, TRUE);

    Ret = QueryServiceStatusEx(Service, SC_STATUS_PROCESS_INFO, (LPBYTE)&Status, sizeof(Status), &Needed);
    ok(Ret, "QueryServiceStatusEx failed with %lu\n", GetLastError());
    if (Ret)
    {
        ok_eq_ulong(Status.dwCurrentState, SERVICE_RUNNING);
        ok_eq_ulong(Status.dwServiceType, SERVICE_WIN32_OWN_PROCESS);
        ok(Status.dwProcessId != 0, "no process id\n");
        ok_eq_ulong(Status.dwControlsAccepted, SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN | SERVICE_ACCEPT_SESSIONCHANGE);
        ok_eq_ulong(Status.dwWin32ExitCode, ERROR_SUCCESS);
    }
}

START_TEST(CryptSvc)
{
    SC_HANDLE Scm, Service;

    Scm = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    ok(Scm != NULL, "OpenSCManagerW failed with %lu\n", GetLastError());
    if (Scm == NULL)
        return;

    Service = OpenServiceW(Scm, L"CryptSvc", SERVICE_QUERY_CONFIG | SERVICE_QUERY_STATUS | SERVICE_START);
    ok(Service != NULL, "OpenServiceW failed with %lu\n", GetLastError());
    if (Service != NULL)
    {
        TestConfig(Service);
        TestParameters();
        TestRunning(Service);
        CloseServiceHandle(Service);
    }
    CloseServiceHandle(Scm);
}
