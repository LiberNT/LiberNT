/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the access an administrator gets to a LocalSystem service process
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define READY_DEADLINE_MS 60000

static WCHAR ServiceName[64];
static WCHAR ReadyName[96];
static SERVICE_STATUS_HANDLE StatusHandle;
static HANDLE StopEvent;

static
DWORD
WINAPI
Handler(
    DWORD Control,
    DWORD EventType,
    LPVOID EventData,
    LPVOID Context)
{
    UNREFERENCED_PARAMETER(EventType);
    UNREFERENCED_PARAMETER(EventData);
    UNREFERENCED_PARAMETER(Context);

    if (Control == SERVICE_CONTROL_STOP)
    {
        SetEvent(StopEvent);
        return NO_ERROR;
    }
    return Control == SERVICE_CONTROL_INTERROGATE ? NO_ERROR : ERROR_CALL_NOT_IMPLEMENTED;
}

static
VOID
WINAPI
ServiceMainW(
    DWORD Argc,
    LPWSTR *Argv)
{
    SERVICE_STATUS Status = { SERVICE_WIN32_OWN_PROCESS, SERVICE_RUNNING, SERVICE_ACCEPT_STOP, NO_ERROR, 0, 0, 0 };
    HANDLE Ready;

    UNREFERENCED_PARAMETER(Argc);
    UNREFERENCED_PARAMETER(Argv);

    StatusHandle = RegisterServiceCtrlHandlerExW(ServiceName, Handler, NULL);
    if (!StatusHandle)
        return;
    if (SetServiceStatus(StatusHandle, &Status))
    {
        Ready = OpenEventW(EVENT_MODIFY_STATE, FALSE, ReadyName);
        if (Ready)
        {
            SetEvent(Ready);
            CloseHandle(Ready);
        }
    }
    WaitForSingleObject(StopEvent, INFINITE);
    Status.dwCurrentState = SERVICE_STOPPED;
    Status.dwControlsAccepted = 0;
    SetServiceStatus(StatusHandle, &Status);
}

static
VOID
SetNames(
    DWORD RunId)
{
    StringCchPrintfW(ServiceName, _countof(ServiceName), L"LntServiceAccess%lu", RunId);
    StringCchPrintfW(ReadyName, _countof(ReadyName), L"Global\\LntServiceAccessReady%lu", RunId);
}

static
VOID
TestAccess(
    DWORD ProcessId,
    ACCESS_MASK Access,
    PCSTR Name)
{
    HANDLE Process;

    SetLastError(0xdeadbeef);
    Process = OpenProcess(Access, FALSE, ProcessId);
    ok(Process != NULL, "OpenProcess(%s) on the service process failed: %lu\n", Name, GetLastError());
    if (Process)
        CloseHandle(Process);
}

START_TEST(ServiceProcessAccess)
{
    SERVICE_TABLE_ENTRYW Table[] = { { ServiceName, ServiceMainW }, { NULL, NULL } };
    WCHAR Command[MAX_PATH + 64];
    SERVICE_STATUS_PROCESS Status;
    SERVICE_STATUS Ignored;
    SC_HANDLE Manager, Service;
    HANDLE Ready, Process = NULL;
    DWORD Size, RunId, Wait;
    char **Argv;
    int Argc;
    BOOL Queried, Stopped;

    Argc = winetest_get_mainargs(&Argv);
    if (Argc >= 4 && !strcmp(Argv[2], "service"))
    {
        SetNames(strtoul(Argv[3], NULL, 10));
        StopEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
        StartServiceCtrlDispatcherW(Table);
        return;
    }

    RunId = GetCurrentProcessId();
    SetNames(RunId);
    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_ALL_ACCESS);
    if (!Manager)
    {
        skip("Cannot open the service manager: %lu\n", GetLastError());
        return;
    }
    Ready = CreateEventW(NULL, TRUE, FALSE, ReadyName);
    ok(Ready != NULL, "CreateEventW failed: %lu\n", GetLastError());

    Command[0] = L'"';
    GetModuleFileNameW(NULL, Command + 1, MAX_PATH);
    StringCchCatW(Command, _countof(Command), L"\" ServiceProcessAccess service ");
    StringCchPrintfW(Command + wcslen(Command), _countof(Command) - wcslen(Command), L"%lu", RunId);
    Service = CreateServiceW(Manager, ServiceName, ServiceName, SERVICE_ALL_ACCESS, SERVICE_WIN32_OWN_PROCESS,
                             SERVICE_DEMAND_START, SERVICE_ERROR_IGNORE, Command, NULL, NULL, NULL, NULL, NULL);
    ok(Service != NULL, "CreateServiceW failed: %lu\n", GetLastError());
    if (!Service || !Ready)
        goto Cleanup;

    ok(StartServiceW(Service, 0, NULL), "StartServiceW failed: %lu\n", GetLastError());
    Wait = WaitForSingleObject(Ready, READY_DEADLINE_MS);
    ok(Wait == WAIT_OBJECT_0, "the service did not report running: wait %lu\n", Wait);
    Queried = QueryServiceStatusEx(Service, SC_STATUS_PROCESS_INFO, (LPBYTE)&Status, sizeof(Status), &Size);
    ok(Queried, "QueryServiceStatusEx failed: %lu\n", GetLastError());
    if (Wait == WAIT_OBJECT_0 && Queried)
    {
        ok(Status.dwCurrentState == SERVICE_RUNNING, "service state %lu\n", Status.dwCurrentState);
        ok(Status.dwProcessId != 0, "the service has no process\n");
        TestAccess(Status.dwProcessId, SYNCHRONIZE, "SYNCHRONIZE");
        TestAccess(Status.dwProcessId, PROCESS_QUERY_LIMITED_INFORMATION, "PROCESS_QUERY_LIMITED_INFORMATION");
        TestAccess(Status.dwProcessId, PROCESS_TERMINATE, "PROCESS_TERMINATE");
        Process = OpenProcess(SYNCHRONIZE, FALSE, Status.dwProcessId);
    }

    Stopped = ControlService(Service, SERVICE_CONTROL_STOP, &Ignored);
    ok(Stopped, "ControlService(SERVICE_CONTROL_STOP) failed: %lu\n", GetLastError());
    if (Stopped && Process)
        ok(WaitForSingleObject(Process, READY_DEADLINE_MS) == WAIT_OBJECT_0, "the stopped service process did not exit\n");

Cleanup:
    if (Process)
        CloseHandle(Process);
    if (Service)
    {
        ok(DeleteService(Service), "DeleteService failed: %lu\n", GetLastError());
        CloseServiceHandle(Service);
    }
    if (Ready)
        CloseHandle(Ready);
    CloseServiceHandle(Manager);
}
