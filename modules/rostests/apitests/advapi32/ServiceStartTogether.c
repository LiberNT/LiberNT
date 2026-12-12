/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that two services started at the same time each get their own process connected
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define SERVICE_COUNT 2
#define GATE_OPENED   1
#define GATE_NEVER    2
#define NESTED_START  3

/* Longer than the time the service manager gives a process to connect */
#define START_DEADLINE_MS 90000
#define EXIT_DEADLINE_MS  10000

/* The first service's process stops before it connects to its control pipe until the test opens its gate, so the
 * second start runs while the first process is still looking for its pipe. In the nested case the first process
 * itself starts the second service before it connects. */
static WCHAR ServiceNames[SERVICE_COUNT][64];
static WCHAR StartedEventNames[SERVICE_COUNT][80];
static WCHAR RunningEventNames[SERVICE_COUNT][80];
static WCHAR GateEventName[80];
static WCHAR NestedEventName[80];

static SERVICE_STATUS_HANDLE StatusHandle;
static HANDLE StopEvent;
static ULONG HostedIndex;

static
VOID
SignalNamedEvent(
    PCWSTR Name);

static
VOID
MakeNames(
    DWORD Owner)
{
    ULONG i;

    for (i = 0; i < SERVICE_COUNT; i++)
    {
        StringCchPrintfW(ServiceNames[i], _countof(ServiceNames[i]), L"LntStartTogether%lu%c", Owner, L'A' + i);
        StringCchPrintfW(StartedEventNames[i], _countof(StartedEventNames[i]), L"Global\\%sStarted",
                         ServiceNames[i]);
        StringCchPrintfW(RunningEventNames[i], _countof(RunningEventNames[i]), L"Global\\%sRunning",
                         ServiceNames[i]);
    }
    StringCchPrintfW(GateEventName, _countof(GateEventName), L"Global\\LntStartTogether%luGate", Owner);
    StringCchPrintfW(NestedEventName, _countof(NestedEventName), L"Global\\LntStartTogether%luNested", Owner);
}

/* In the first service's process: start the second service, and tell the test when that start succeeded */
static
VOID
StartNested(VOID)
{
    SC_HANDLE Manager, Service;

    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    Service = Manager ? OpenServiceW(Manager, ServiceNames[1], SERVICE_START) : NULL;
    if (Service && StartServiceW(Service, 0, NULL))
        SignalNamedEvent(NestedEventName);
    if (Service)
        CloseServiceHandle(Service);
    if (Manager)
        CloseServiceHandle(Manager);
}

static
VOID
SignalNamedEvent(
    PCWSTR Name)
{
    HANDLE Event = OpenEventW(EVENT_MODIFY_STATE, FALSE, Name);

    if (Event)
    {
        SetEvent(Event);
        CloseHandle(Event);
    }
}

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
    UNREFERENCED_PARAMETER(Argc);
    UNREFERENCED_PARAMETER(Argv);

    StatusHandle = RegisterServiceCtrlHandlerExW(ServiceNames[HostedIndex], Handler, NULL);
    if (!StatusHandle)
        return;
    ReportState(SERVICE_RUNNING, SERVICE_ACCEPT_STOP);
    SignalNamedEvent(RunningEventNames[HostedIndex]);
    WaitForSingleObject(StopEvent, INFINITE);
    ReportState(SERVICE_STOPPED, 0);
}

static
VOID
RunService(
    DWORD Owner,
    ULONG Index)
{
    SERVICE_TABLE_ENTRYW Table[] = { { NULL, ServiceMainW }, { NULL, NULL } };
    HANDLE Gate;

    MakeNames(Owner);
    Table[0].lpServiceName = ServiceNames[Index];
    HostedIndex = Index;
    StopEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    SignalNamedEvent(StartedEventNames[Index]);
    if (Index == 0 && Owner % 4 == NESTED_START)
    {
        StartNested();
    }
    else if (Index == 0)
    {
        /* Connect only once the test opens the gate; give up when it never does */
        Gate = OpenEventW(SYNCHRONIZE, FALSE, GateEventName);
        if (!Gate || WaitForSingleObject(Gate, 120000) != WAIT_OBJECT_0)
            return;
        CloseHandle(Gate);
    }
    StartServiceCtrlDispatcherW(Table);
}

/* In a process of its own, so that the test can end a start that never returns: the exit code is the start's error */
static
DWORD
StartFromProcess(
    DWORD Owner,
    ULONG Index)
{
    SC_HANDLE Manager, Service;

    MakeNames(Owner);
    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    Service = Manager ? OpenServiceW(Manager, ServiceNames[Index], SERVICE_START) : NULL;
    return Service && StartServiceW(Service, 0, NULL) ? ERROR_SUCCESS : GetLastError();
}

static
VOID
GetTestCommand(
    PWSTR Command,
    SIZE_T Count,
    DWORD Owner,
    ULONG Index,
    PCWSTR Mode)
{
    WCHAR Suffix[64];

    Command[0] = L'"';
    GetModuleFileNameW(NULL, Command + 1, MAX_PATH);
    StringCchPrintfW(Suffix, _countof(Suffix), L"\" ServiceStartTogether %lu %lu%s", Owner, Index, Mode);
    StringCchCatW(Command, Count, Suffix);
}

static
SC_HANDLE
CreateTestService(
    SC_HANDLE Manager,
    DWORD Owner,
    ULONG Index)
{
    WCHAR Command[MAX_PATH + 64];

    GetTestCommand(Command, _countof(Command), Owner, Index, L"");
    return CreateServiceW(Manager, ServiceNames[Index], ServiceNames[Index], SERVICE_ALL_ACCESS,
                          SERVICE_WIN32_OWN_PROCESS, SERVICE_DEMAND_START, SERVICE_ERROR_IGNORE, Command,
                          NULL, NULL, NULL, NULL, NULL);
}

static
HANDLE
BeginStart(
    DWORD Owner,
    ULONG Index)
{
    STARTUPINFOW StartupInfo = { sizeof(StartupInfo) };
    PROCESS_INFORMATION Information;
    WCHAR Command[MAX_PATH + 64];
    BOOL Created;

    GetTestCommand(Command, _countof(Command), Owner, Index, L" start");
    Created = CreateProcessW(NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &StartupInfo, &Information);
    ok(Created, "CreateProcessW failed: %lu\n", GetLastError());
    if (!Created)
        return NULL;
    CloseHandle(Information.hThread);
    return Information.hProcess;
}

/* Returns the error of the start, or WAIT_TIMEOUT when it had to be ended */
static
DWORD
EndStart(
    HANDLE Process,
    ULONG Index)
{
    DWORD Error = WAIT_TIMEOUT;
    BOOL Returned;

    if (!Process)
        return ERROR_INVALID_HANDLE;
    Returned = WaitForSingleObject(Process, START_DEADLINE_MS) == WAIT_OBJECT_0;
    ok(Returned, "StartServiceW(%S) did not return\n", ServiceNames[Index]);
    if (Returned)
    {
        GetExitCodeProcess(Process, &Error);
    }
    else
    {
        ok(TerminateProcess(Process, WAIT_TIMEOUT), "TerminateProcess failed: %lu\n", GetLastError());
        ok(WaitForSingleObject(Process, EXIT_DEADLINE_MS) == WAIT_OBJECT_0,
           "The start of %S did not end after it was terminated\n", ServiceNames[Index]);
    }
    CloseHandle(Process);
    return Error;
}

static
VOID
StartTogether(
    SC_HANDLE Services[SERVICE_COUNT],
    HANDLE StartedEvents[SERVICE_COUNT],
    HANDLE RunningEvents[SERVICE_COUNT],
    HANDLE Gate,
    DWORD Owner,
    ULONG Mode)
{
    HANDLE Starts[SERVICE_COUNT];
    DWORD Errors[SERVICE_COUNT];
    SERVICE_STATUS_PROCESS Status[SERVICE_COUNT] = { { 0 } };
    BOOL Queried[SERVICE_COUNT] = { FALSE };
    DWORD Needed, Wait;
    ULONG i;

    /* The first process starts and stops before its control pipe */
    Starts[0] = BeginStart(Owner, 0);
    if (!Starts[0])
        return;
    ok(WaitForSingleObject(StartedEvents[0], 30000) == WAIT_OBJECT_0, "%S's process did not start\n",
       ServiceNames[0]);

    /* A second, unrelated start meanwhile */
    Starts[1] = BeginStart(Owner, 1);
    Wait = WaitForSingleObject(StartedEvents[1], 3000);
    trace("mode %lu: the second process %s while the first had not connected\n", Mode,
          Wait == WAIT_OBJECT_0 ? "started" : "did not start");
    /* Windows 11 starts it without waiting for the first process to connect */
    ok(Wait == WAIT_OBJECT_0, "%S's process did not start while %S's process had not connected\n", ServiceNames[1],
       ServiceNames[0]);

    if (Mode != GATE_NEVER)
        SetEvent(Gate);

    for (i = 0; i < SERVICE_COUNT; i++)
        Errors[i] = EndStart(Starts[i], i);
    trace("mode %lu: StartServiceW errors %lu and %lu\n", Mode, Errors[0], Errors[1]);

    if (Mode == GATE_NEVER)
    {
        /* The first start fails at the pipe timeout, and the second one then goes ahead */
        ok(Errors[0] == ERROR_SERVICE_REQUEST_TIMEOUT, "StartServiceW(%S) returned error %lu\n", ServiceNames[0],
           Errors[0]);
        ok(Errors[1] == ERROR_SUCCESS, "StartServiceW(%S) failed: %lu\n", ServiceNames[1], Errors[1]);
        ok(WaitForSingleObject(RunningEvents[1], 5000) == WAIT_OBJECT_0, "%S did not report running\n",
           ServiceNames[1]);
        SetEvent(Gate);
        return;
    }

    for (i = 0; i < SERVICE_COUNT; i++)
    {
        ok(Errors[i] == ERROR_SUCCESS, "StartServiceW(%S) failed: %lu\n", ServiceNames[i], Errors[i]);
        ok(WaitForSingleObject(RunningEvents[i], 5000) == WAIT_OBJECT_0, "%S did not report running\n",
           ServiceNames[i]);
        Queried[i] = QueryServiceStatusEx(Services[i], SC_STATUS_PROCESS_INFO, (LPBYTE)&Status[i], sizeof(Status[i]),
                                          &Needed);
        ok(Queried[i], "QueryServiceStatusEx(%S) failed: %lu\n", ServiceNames[i], GetLastError());
        ok(!Queried[i] || Status[i].dwCurrentState == SERVICE_RUNNING, "%S reports state %lu\n", ServiceNames[i],
           Status[i].dwCurrentState);
    }
    ok(Queried[0] && Queried[1] && Status[0].dwProcessId != 0 && Status[0].dwProcessId != Status[1].dwProcessId,
       "The services run in processes %lu and %lu\n", Status[0].dwProcessId, Status[1].dwProcessId);
}

/* The first service's process starts the second service before it connects */
static
VOID
StartNestedCase(
    SC_HANDLE Services[SERVICE_COUNT],
    HANDLE RunningEvents[SERVICE_COUNT],
    HANDLE Nested,
    DWORD Owner)
{
    HANDLE Start;
    SERVICE_STATUS_PROCESS Status[SERVICE_COUNT] = { { 0 } };
    BOOL Queried[SERVICE_COUNT];
    DWORD Needed, Error;
    ULONG i;

    Start = BeginStart(Owner, 0);
    if (!Start)
        return;
    Error = EndStart(Start, 0);
    ok(Error == ERROR_SUCCESS, "StartServiceW(%S) failed: %lu\n", ServiceNames[0], Error);
    ok(WaitForSingleObject(Nested, 5000) == WAIT_OBJECT_0, "%S's process could not start %S\n", ServiceNames[0],
       ServiceNames[1]);
    for (i = 0; i < SERVICE_COUNT; i++)
    {
        ok(WaitForSingleObject(RunningEvents[i], 5000) == WAIT_OBJECT_0, "%S did not report running\n",
           ServiceNames[i]);
        Queried[i] = QueryServiceStatusEx(Services[i], SC_STATUS_PROCESS_INFO, (LPBYTE)&Status[i], sizeof(Status[i]),
                                          &Needed);
        ok(Queried[i], "QueryServiceStatusEx(%S) failed: %lu\n", ServiceNames[i], GetLastError());
        ok(!Queried[i] || Status[i].dwCurrentState == SERVICE_RUNNING, "%S reports state %lu\n", ServiceNames[i],
           Status[i].dwCurrentState);
    }
    ok(Queried[0] && Queried[1] && Status[0].dwProcessId != 0 && Status[0].dwProcessId != Status[1].dwProcessId,
       "The services run in processes %lu and %lu\n", Status[0].dwProcessId, Status[1].dwProcessId);
}

static
VOID
RunCase(
    SC_HANDLE Manager,
    ULONG Mode)
{
    SC_HANDLE Services[SERVICE_COUNT] = { NULL };
    HANDLE StartedEvents[SERVICE_COUNT] = { NULL }, RunningEvents[SERVICE_COUNT] = { NULL };
    HANDLE Gate, Nested;
    SERVICE_STATUS Status;
    DWORD Owner = GetCurrentProcessId() * 4 + Mode;
    BOOL Ready;
    ULONG i;

    MakeNames(Owner);
    Gate = CreateEventW(NULL, TRUE, FALSE, GateEventName);
    Nested = CreateEventW(NULL, TRUE, FALSE, NestedEventName);
    Ready = (Gate != NULL && Nested != NULL);
    for (i = 0; i < SERVICE_COUNT; i++)
    {
        StartedEvents[i] = CreateEventW(NULL, TRUE, FALSE, StartedEventNames[i]);
        RunningEvents[i] = CreateEventW(NULL, TRUE, FALSE, RunningEventNames[i]);
        Services[i] = CreateTestService(Manager, Owner, i);
        Ready = Ready && StartedEvents[i] && RunningEvents[i] && Services[i];
    }

    if (Ready && Mode == NESTED_START)
        StartNestedCase(Services, RunningEvents, Nested, Owner);
    else if (Ready)
        StartTogether(Services, StartedEvents, RunningEvents, Gate, Owner, Mode);
    else
        skip("Cannot create the test services: %lu\n", GetLastError());

    for (i = 0; i < SERVICE_COUNT; i++)
    {
        if (Services[i])
        {
            if (!ControlService(Services[i], SERVICE_CONTROL_STOP, &Status))
                ok(GetLastError() == ERROR_SERVICE_NOT_ACTIVE, "Stopping %S failed: %lu\n",
                   ServiceNames[i], GetLastError());
            ok(DeleteService(Services[i]), "Deleting %S failed: %lu\n", ServiceNames[i], GetLastError());
            CloseServiceHandle(Services[i]);
        }
        if (StartedEvents[i])
            CloseHandle(StartedEvents[i]);
        if (RunningEvents[i])
            CloseHandle(RunningEvents[i]);
    }
    if (Gate)
        CloseHandle(Gate);
    if (Nested)
        CloseHandle(Nested);
}

START_TEST(ServiceStartTogether)
{
    SC_HANDLE Manager;
    char **Argv;
    int Argc;
    ULONG Index;

    Argc = winetest_get_mainargs(&Argv);
    if (Argc >= 4)
    {
        Index = strtoul(Argv[3], NULL, 10);
        if (Index < SERVICE_COUNT && Argc >= 5 && !strcmp(Argv[4], "start"))
            ExitProcess(StartFromProcess(strtoul(Argv[2], NULL, 10), Index));
        if (Index < SERVICE_COUNT)
            RunService(strtoul(Argv[2], NULL, 10), Index);
        return;
    }

    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_ALL_ACCESS);
    if (!Manager)
    {
        skip("Cannot open the service manager: %lu\n", GetLastError());
        return;
    }
    RunCase(Manager, GATE_OPENED);
    RunCase(Manager, GATE_NEVER);
    RunCase(Manager, NESTED_START);
    CloseServiceHandle(Manager);
}
