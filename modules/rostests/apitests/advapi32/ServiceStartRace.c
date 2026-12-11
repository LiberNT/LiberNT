/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a service process connects as its own service while another service starts
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

static WCHAR FirstName[] = L"LntStartRaceFirst";
static WCHAR SecondName[] = L"LntStartRaceSecond";
static SERVICE_STATUS_HANDLE StatusHandle;
static HANDLE StopEvent;
static PWSTR CurrentName;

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

    UNREFERENCED_PARAMETER(Argc);
    UNREFERENCED_PARAMETER(Argv);

    StatusHandle = RegisterServiceCtrlHandlerExW(CurrentName, Handler, NULL);
    if (!StatusHandle)
        return;
    SetServiceStatus(StatusHandle, &Status);
    WaitForSingleObject(StopEvent, INFINITE);
    Status.dwCurrentState = SERVICE_STOPPED;
    Status.dwControlsAccepted = 0;
    SetServiceStatus(StatusHandle, &Status);
}

static
VOID
RunService(
    PWSTR Name)
{
    SERVICE_TABLE_ENTRYW Table[] = { { Name, ServiceMainW }, { NULL, NULL } };

    CurrentName = Name;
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
    RunService(FirstName);
}

static
SC_HANDLE
CreateTestService(
    SC_HANDLE Manager,
    PCWSTR Name,
    PCSTR Mode)
{
    WCHAR Command[MAX_PATH + 64];
    SC_HANDLE Service;

    Service = OpenServiceW(Manager, Name, SERVICE_ALL_ACCESS);
    if (Service)
    {
        DeleteService(Service);
        CloseServiceHandle(Service);
    }

    Command[0] = L'"';
    GetModuleFileNameW(NULL, Command + 1, MAX_PATH);
    StringCchCatW(Command, _countof(Command), L"\" ServiceStartRace ");
    StringCchPrintfW(Command + wcslen(Command), _countof(Command) - wcslen(Command), L"%S", Mode);
    Service = CreateServiceW(Manager, Name, Name, SERVICE_ALL_ACCESS, SERVICE_WIN32_OWN_PROCESS,
                             SERVICE_DEMAND_START, SERVICE_ERROR_IGNORE, Command, NULL, NULL, NULL, NULL, NULL);
    ok(Service != NULL, "CreateServiceW(%ls) failed: %lu\n", Name, GetLastError());
    return Service;
}

static
VOID
StopAndDelete(
    SC_HANDLE Service)
{
    SERVICE_STATUS_PROCESS Status;
    SERVICE_STATUS Ignored;
    HANDLE Process = NULL;
    DWORD Size;

    if (!Service)
        return;
    if (QueryServiceStatusEx(Service, SC_STATUS_PROCESS_INFO, (LPBYTE)&Status, sizeof(Status), &Size) &&
        Status.dwProcessId != 0)
    {
        Process = OpenProcess(SYNCHRONIZE, FALSE, Status.dwProcessId);
    }
    ControlService(Service, SERVICE_CONTROL_STOP, &Ignored);
    if (Process)
    {
        WaitForSingleObject(Process, INFINITE);
        CloseHandle(Process);
    }
    DeleteService(Service);
    CloseServiceHandle(Service);
}

START_TEST(ServiceStartRace)
{
    SERVICE_STATUS_PROCESS First, Second;
    SC_HANDLE Manager, FirstService, SecondService;
    DWORD Size;
    char **Argv;
    int Argc;
    BOOL Result;

    Argc = winetest_get_mainargs(&Argv);
    if (Argc >= 3 && !strcmp(Argv[2], "first"))
    {
        RunFirstService();
        return;
    }
    if (Argc >= 3 && !strcmp(Argv[2], "second"))
    {
        RunService(SecondName);
        return;
    }

    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_ALL_ACCESS);
    if (!Manager)
    {
        skip("Cannot open the service manager: %lu\n", GetLastError());
        return;
    }
    FirstService = CreateTestService(Manager, FirstName, "first");
    SecondService = CreateTestService(Manager, SecondName, "second");
    if (!FirstService || !SecondService)
    {
        StopAndDelete(FirstService);
        StopAndDelete(SecondService);
        CloseServiceHandle(Manager);
        return;
    }

    SetLastError(0xdeadbeef);
    Result = StartServiceW(FirstService, 0, NULL);
    ok(Result, "StartServiceW failed: %lu\n", GetLastError());

    ok(QueryServiceStatusEx(FirstService, SC_STATUS_PROCESS_INFO, (LPBYTE)&First, sizeof(First), &Size),
       "QueryServiceStatusEx failed: %lu\n", GetLastError());
    ok(QueryServiceStatusEx(SecondService, SC_STATUS_PROCESS_INFO, (LPBYTE)&Second, sizeof(Second), &Size),
       "QueryServiceStatusEx failed: %lu\n", GetLastError());
    ok(First.dwCurrentState == SERVICE_RUNNING, "first service state %lu, exit code %lu\n", First.dwCurrentState,
       First.dwWin32ExitCode);
    ok(Second.dwCurrentState == SERVICE_RUNNING, "second service state %lu, exit code %lu\n", Second.dwCurrentState,
       Second.dwWin32ExitCode);
    ok(First.dwProcessId != 0 && First.dwProcessId != Second.dwProcessId,
       "the services run in processes %lu and %lu\n", First.dwProcessId, Second.dwProcessId);

    StopAndDelete(FirstService);
    StopAndDelete(SecondService);
    CloseServiceHandle(Manager);
}
