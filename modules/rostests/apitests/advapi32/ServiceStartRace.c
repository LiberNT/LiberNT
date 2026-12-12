/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a service process connects as its own service while another service starts
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define READY_DEADLINE_MS 60000

static WCHAR FirstName[64];
static WCHAR SecondName[64];
static WCHAR FirstReady[96];
static WCHAR SecondReady[96];
static SERVICE_STATUS_HANDLE StatusHandle;
static HANDLE StopEvent;
static PWSTR CurrentName;
static PWSTR CurrentReady;

static
VOID
SetNames(
    DWORD RunId)
{
    StringCchPrintfW(FirstName, _countof(FirstName), L"LntStartRaceFirst%lu", RunId);
    StringCchPrintfW(SecondName, _countof(SecondName), L"LntStartRaceSecond%lu", RunId);
    StringCchPrintfW(FirstReady, _countof(FirstReady), L"Global\\LntStartRaceFirstReady%lu", RunId);
    StringCchPrintfW(SecondReady, _countof(SecondReady), L"Global\\LntStartRaceSecondReady%lu", RunId);
}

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

    StatusHandle = RegisterServiceCtrlHandlerExW(CurrentName, Handler, NULL);
    if (!StatusHandle)
        return;
    if (SetServiceStatus(StatusHandle, &Status))
    {
        Ready = OpenEventW(EVENT_MODIFY_STATE, FALSE, CurrentReady);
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
RunService(
    PWSTR Name,
    PWSTR Ready)
{
    SERVICE_TABLE_ENTRYW Table[] = { { Name, ServiceMainW }, { NULL, NULL } };

    CurrentName = Name;
    CurrentReady = Ready;
    StopEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    StartServiceCtrlDispatcherW(Table);
}

/* The first service's process starts the second service before it connects as the first one: the second start runs
   while the first one waits for its process. */
static
VOID
RunFirstService(VOID)
{
    SC_HANDLE Manager, Second;

    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    Second = Manager ? OpenServiceW(Manager, SecondName, SERVICE_START) : NULL;
    if (Second)
    {
        StartServiceW(Second, 0, NULL);
        CloseServiceHandle(Second);
    }
    if (Manager)
        CloseServiceHandle(Manager);
    RunService(FirstName, FirstReady);
}

static
SC_HANDLE
CreateTestService(
    SC_HANDLE Manager,
    PCWSTR Name,
    PCSTR Mode,
    DWORD RunId)
{
    WCHAR Command[MAX_PATH + 64];
    SC_HANDLE Service;

    Command[0] = L'"';
    GetModuleFileNameW(NULL, Command + 1, MAX_PATH);
    StringCchCatW(Command, _countof(Command), L"\" ServiceStartRace ");
    StringCchPrintfW(Command + wcslen(Command), _countof(Command) - wcslen(Command), L"%S %lu", Mode, RunId);
    Service = CreateServiceW(Manager, Name, Name, SERVICE_ALL_ACCESS, SERVICE_WIN32_OWN_PROCESS,
                             SERVICE_DEMAND_START, SERVICE_ERROR_IGNORE, Command, NULL, NULL, NULL, NULL, NULL);
    ok(Service != NULL, "CreateServiceW(%ls) failed: %lu\n", Name, GetLastError());
    return Service;
}

static
VOID
StopAndDelete(
    SC_HANDLE Service,
    BOOL Running)
{
    SERVICE_STATUS_PROCESS Status;
    SERVICE_STATUS Ignored;
    HANDLE Process = NULL;
    DWORD Size;
    BOOL Stopped;

    if (!Service)
        return;
    if (QueryServiceStatusEx(Service, SC_STATUS_PROCESS_INFO, (LPBYTE)&Status, sizeof(Status), &Size) &&
        Status.dwProcessId != 0)
    {
        Process = OpenProcess(SYNCHRONIZE, FALSE, Status.dwProcessId);
    }
    Stopped = ControlService(Service, SERVICE_CONTROL_STOP, &Ignored);
    if (Running)
        ok(Stopped, "ControlService(SERVICE_CONTROL_STOP) failed: %lu\n", GetLastError());
    if (Stopped && Process)
        ok(WaitForSingleObject(Process, READY_DEADLINE_MS) == WAIT_OBJECT_0, "the stopped service process did not exit\n");
    if (Process)
        CloseHandle(Process);
    ok(DeleteService(Service), "DeleteService failed: %lu\n", GetLastError());
    CloseServiceHandle(Service);
}

START_TEST(ServiceStartRace)
{
    SERVICE_STATUS_PROCESS First, Second;
    SC_HANDLE Manager, FirstService, SecondService;
    HANDLE Ready[2];
    DWORD Size, RunId, Wait;
    char **Argv;
    int Argc;
    BOOL Result, FirstQueried, SecondQueried, Running = FALSE;

    Argc = winetest_get_mainargs(&Argv);
    if (Argc >= 4 && (!strcmp(Argv[2], "first") || !strcmp(Argv[2], "second")))
    {
        SetNames(strtoul(Argv[3], NULL, 10));
        if (!strcmp(Argv[2], "first"))
            RunFirstService();
        else
            RunService(SecondName, SecondReady);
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
    Ready[0] = CreateEventW(NULL, TRUE, FALSE, FirstReady);
    Ready[1] = CreateEventW(NULL, TRUE, FALSE, SecondReady);
    ok(Ready[0] != NULL && Ready[1] != NULL, "CreateEventW failed: %lu\n", GetLastError());
    FirstService = CreateTestService(Manager, FirstName, "first", RunId);
    SecondService = CreateTestService(Manager, SecondName, "second", RunId);
    if (!FirstService || !SecondService || !Ready[0] || !Ready[1])
        goto Cleanup;

    SetLastError(0xdeadbeef);
    Result = StartServiceW(FirstService, 0, NULL);
    ok(Result, "StartServiceW failed: %lu\n", GetLastError());
    if (!Result)
        goto Cleanup;

    /* StartServiceW may return while a service still reports SERVICE_START_PENDING */
    Wait = WaitForMultipleObjects(2, Ready, TRUE, READY_DEADLINE_MS);
    ok(Wait == WAIT_OBJECT_0, "the services did not both report running: wait %lu\n", Wait);

    FirstQueried = QueryServiceStatusEx(FirstService, SC_STATUS_PROCESS_INFO, (LPBYTE)&First, sizeof(First), &Size);
    ok(FirstQueried, "QueryServiceStatusEx(first) failed: %lu\n", GetLastError());
    SecondQueried = QueryServiceStatusEx(SecondService, SC_STATUS_PROCESS_INFO, (LPBYTE)&Second, sizeof(Second), &Size);
    ok(SecondQueried, "QueryServiceStatusEx(second) failed: %lu\n", GetLastError());
    if (FirstQueried && SecondQueried)
    {
        ok(First.dwCurrentState == SERVICE_RUNNING, "first service state %lu, exit code %lu\n", First.dwCurrentState,
           First.dwWin32ExitCode);
        ok(Second.dwCurrentState == SERVICE_RUNNING, "second service state %lu, exit code %lu\n",
           Second.dwCurrentState, Second.dwWin32ExitCode);
        ok(First.dwProcessId != 0 && First.dwProcessId != Second.dwProcessId,
           "the services run in processes %lu and %lu\n", First.dwProcessId, Second.dwProcessId);
        Running = First.dwCurrentState == SERVICE_RUNNING && Second.dwCurrentState == SERVICE_RUNNING;
    }

Cleanup:
    StopAndDelete(FirstService, Running);
    StopAndDelete(SecondService, Running);
    if (Ready[0])
        CloseHandle(Ready[0]);
    if (Ready[1])
        CloseHandle(Ready[1]);
    CloseServiceHandle(Manager);
}
