/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a control to a running service is answered while another service's start is pending
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

static WCHAR RunningName[] = L"LntCtlDuringStartRunning";
static WCHAR PendingName[] = L"LntCtlDuringStartPending";
static const WCHAR RunningEventName[] = L"Global\\LntCtlDuringStartRunning";
static const WCHAR ReadyEventName[] = L"Global\\LntCtlDuringStartReady";
static const WCHAR PidMapName[] = L"Global\\LntCtlDuringStartPid";
static const WCHAR RunningStoppedName[] = L"Global\\LntCtlDuringStartRunningStopped";

static SERVICE_STATUS_HANDLE StatusHandle;
static HANDLE StopEvent;
static PCWSTR HostedName;

typedef struct _PENDING_INFO
{
    DWORD TestPid;
    ULONG64 Process;
} PENDING_INFO, *PPENDING_INFO;

typedef struct _START_CALL
{
    SC_HANDLE Service;
    BOOL Result;
    DWORD Error;
} START_CALL, *PSTART_CALL;

static
VOID
ReportState(
    DWORD State,
    DWORD Accepted)
{
    SERVICE_STATUS Status = { SERVICE_WIN32_OWN_PROCESS, State, Accepted, NO_ERROR, 0, 0, 0 };

    SetServiceStatus(StatusHandle, &Status);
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
        ReportState(SERVICE_STOP_PENDING, 0);
        SetEvent(StopEvent);
    }
    return NO_ERROR;
}

static
VOID
WINAPI
ServiceMainW(
    DWORD Argc,
    LPWSTR *Argv)
{
    HANDLE Running, Stopped;

    UNREFERENCED_PARAMETER(Argc);
    UNREFERENCED_PARAMETER(Argv);

    StatusHandle = RegisterServiceCtrlHandlerExW(HostedName, Handler, NULL);
    if (!StatusHandle)
        return;
    ReportState(SERVICE_RUNNING, SERVICE_ACCEPT_STOP);
    if (HostedName == RunningName)
    {
        Running = OpenEventW(EVENT_MODIFY_STATE, FALSE, RunningEventName);
        if (Running)
        {
            SetEvent(Running);
            CloseHandle(Running);
        }
    }
    WaitForSingleObject(StopEvent, INFINITE);
    /* Signal first: the process may end as soon as the manager knows that the service stopped */
    Stopped = OpenEventW(EVENT_MODIFY_STATE, FALSE, RunningStoppedName);
    if (Stopped)
    {
        SetEvent(Stopped);
        CloseHandle(Stopped);
    }
    ReportState(SERVICE_STOPPED, 0);
}

static
VOID
RunService(
    PCWSTR Name,
    BOOL HoldPending)
{
    SERVICE_TABLE_ENTRYW Table[] = { { (PWSTR)Name, ServiceMainW }, { NULL, NULL } };
    HANDLE Ready, Map, Test, Self;
    PPENDING_INFO Info;

    HostedName = Name;
    StopEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (HoldPending)
    {
        /* Hold this start pending in the service manager: never connect, the test ends this process. */
        Ready = OpenEventW(EVENT_MODIFY_STATE, FALSE, ReadyEventName);
        Map = OpenFileMappingW(FILE_MAP_WRITE, FALSE, PidMapName);
        Info = Map ? MapViewOfFile(Map, FILE_MAP_WRITE, 0, 0, sizeof(*Info)) : NULL;
        Test = Info ? OpenProcess(PROCESS_DUP_HANDLE, FALSE, Info->TestPid) : NULL;
        if (!Ready || !Test)
            return;
        /* The test may run without the right to open this process: hand it a handle to end this process with */
        if (!DuplicateHandle(GetCurrentProcess(), GetCurrentProcess(), Test, &Self, PROCESS_TERMINATE, FALSE, 0))
            return;
        Info->Process = (ULONG_PTR)Self;
        CloseHandle(Test);
        SetEvent(Ready);
        WaitForSingleObject(StopEvent, INFINITE);
        return;
    }
    StartServiceCtrlDispatcherW(Table);
}

static
DWORD
WINAPI
StartThread(
    PVOID Parameter)
{
    PSTART_CALL Call = Parameter;

    Call->Result = StartServiceW(Call->Service, 0, NULL);
    Call->Error = GetLastError();
    return 0;
}

static
SC_HANDLE
CreateTestService(
    SC_HANDLE Manager,
    PCWSTR Name,
    PCSTR Mode)
{
    WCHAR Command[MAX_PATH + 64], Suffix[64];
    SC_HANDLE Service;

    Service = OpenServiceW(Manager, Name, SERVICE_ALL_ACCESS);
    if (Service)
    {
        DeleteService(Service);
        CloseServiceHandle(Service);
    }
    Command[0] = L'"';
    GetModuleFileNameW(NULL, Command + 1, MAX_PATH);
    StringCchPrintfW(Suffix, _countof(Suffix), L"\" ServiceControlDuringStart %S", Mode);
    StringCchCatW(Command, _countof(Command), Suffix);
    return CreateServiceW(Manager, Name, Name, SERVICE_ALL_ACCESS, SERVICE_WIN32_OWN_PROCESS, SERVICE_DEMAND_START,
                          SERVICE_ERROR_IGNORE, Command, NULL, NULL, NULL, NULL, NULL);
}

static
VOID
StopAndDelete(
    SC_HANDLE Service,
    HANDLE Stopped)
{
    SERVICE_STATUS Status;

    if (!Service)
        return;
    if (Stopped && ControlService(Service, SERVICE_CONTROL_STOP, &Status))
        ok(WaitForSingleObject(Stopped, 5000) == WAIT_OBJECT_0, "The service did not handle the stop\n");
    DeleteService(Service);
    CloseServiceHandle(Service);
}

/* With the running service up, start the pending one, whose process never connects, and control the running one
 * meanwhile. Returns once the pending start has finished. */
static
VOID
ControlWhileStartPending(
    SC_HANDLE Running,
    SC_HANDLE Pending,
    SC_HANDLE PendingQuery,
    HANDLE RunningEvent,
    HANDLE RunningStopped,
    HANDLE ReadyEvent,
    const PENDING_INFO *PendingInfo)
{
    START_CALL Start = { 0 };
    SERVICE_STATUS Status;
    HANDLE Thread, Process;
    DWORD Wait;
    BOOL Result;

    ok(StartServiceW(Running, 0, NULL), "StartServiceW(running) failed: %lu\n", GetLastError());
    ok(WaitForSingleObject(RunningEvent, 5000) == WAIT_OBJECT_0, "The running service did not report running\n");

    Start.Service = Pending;
    Thread = CreateThread(NULL, 0, StartThread, &Start, 0, NULL);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (!Thread)
        return;
    ok(WaitForSingleObject(ReadyEvent, 5000) == WAIT_OBJECT_0, "The pending service's process did not run\n");

    Result = ControlService(Running, SERVICE_CONTROL_INTERROGATE, &Status);
    ok(Result, "ControlService(INTERROGATE) failed: %lu\n", GetLastError());
    ok(Status.dwCurrentState == SERVICE_RUNNING, "The running service reports state %lu\n", Status.dwCurrentState);
    Wait = WaitForSingleObject(Thread, 0);
    ok(Wait == WAIT_TIMEOUT, "StartServiceW(pending) returned (%d, error %lu) before the control was answered\n",
       Start.Result, Start.Error);
    ok(QueryServiceStatus(PendingQuery, &Status), "QueryServiceStatus failed: %lu\n", GetLastError());
    ok(Status.dwCurrentState == SERVICE_START_PENDING, "The pending service reports state %lu\n", Status.dwCurrentState);
    ok(ControlService(Running, SERVICE_CONTROL_STOP, &Status), "ControlService(STOP) failed: %lu\n", GetLastError());
    ok(WaitForSingleObject(RunningStopped, 5000) == WAIT_OBJECT_0, "The running service did not handle the stop\n");

    /* The service manager also waits on the process: its end fails the pending start at once */
    Process = (HANDLE)(ULONG_PTR)PendingInfo->Process;
    ok(Process != NULL, "The pending process did not hand over its handle\n");
    if (Process)
    {
        /* A process that is already ending refuses termination with ERROR_ACCESS_DENIED */
        TerminateProcess(Process, 0);
        CloseHandle(Process);
    }
    ok(WaitForSingleObject(Thread, 5000) == WAIT_OBJECT_0, "StartServiceW(pending) did not return\n");
    ok(!Start.Result, "StartServiceW(pending) succeeded although its process ended\n");
    ok(Start.Error == ERROR_SERVICE_REQUEST_TIMEOUT, "StartServiceW(pending) failed with %lu\n", Start.Error);
    CloseHandle(Thread);
}

START_TEST(ServiceControlDuringStart)
{
    SC_HANDLE Manager, Running, Pending, PendingQuery = NULL;
    HANDLE RunningEvent, ReadyEvent, PidMap, RunningStopped;
    PPENDING_INFO PendingInfo;
    char **Argv;
    int Argc;

    Argc = winetest_get_mainargs(&Argv);
    if (Argc >= 3 && !strcmp(Argv[2], "running"))
    {
        RunService(RunningName, FALSE);
        return;
    }
    if (Argc >= 3 && !strcmp(Argv[2], "pending"))
    {
        RunService(PendingName, TRUE);
        return;
    }

    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_ALL_ACCESS);
    if (!Manager)
    {
        skip("Cannot open the service manager: %lu\n", GetLastError());
        return;
    }
    RunningEvent = CreateEventW(NULL, TRUE, FALSE, RunningEventName);
    ReadyEvent = CreateEventW(NULL, TRUE, FALSE, ReadyEventName);
    PidMap = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(*PendingInfo), PidMapName);
    PendingInfo = PidMap ? MapViewOfFile(PidMap, FILE_MAP_WRITE, 0, 0, sizeof(*PendingInfo)) : NULL;
    if (PendingInfo)
        PendingInfo->TestPid = GetCurrentProcessId();
    RunningStopped = CreateEventW(NULL, TRUE, FALSE, RunningStoppedName);
    ok(RunningEvent && ReadyEvent && PendingInfo && RunningStopped, "CreateEventW failed: %lu\n", GetLastError());
    Running = CreateTestService(Manager, RunningName, "running");
    Pending = CreateTestService(Manager, PendingName, "pending");

    if (Pending)
        PendingQuery = OpenServiceW(Manager, PendingName, SERVICE_QUERY_STATUS);
    if (Running && Pending && PendingQuery && RunningEvent && RunningStopped && ReadyEvent && PendingInfo)
        ControlWhileStartPending(Running, Pending, PendingQuery, RunningEvent, RunningStopped, ReadyEvent, PendingInfo);
    else
        skip("Cannot create the test services: %lu\n", GetLastError());

    if (PendingQuery)
        CloseServiceHandle(PendingQuery);
    if (Pending)
    {
        DeleteService(Pending);
        CloseServiceHandle(Pending);
    }
    StopAndDelete(Running, RunningStopped);
    if (PendingInfo)
        UnmapViewOfFile(PendingInfo);
    if (PidMap)
        CloseHandle(PidMap);
    if (RunningStopped)
        CloseHandle(RunningStopped);
    if (ReadyEvent)
        CloseHandle(ReadyEvent);
    if (RunningEvent)
        CloseHandle(RunningEvent);
    CloseServiceHandle(Manager);
}
