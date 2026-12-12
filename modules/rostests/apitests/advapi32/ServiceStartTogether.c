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

typedef struct _START_CALL
{
    SC_HANDLE Service;
    BOOL Result;
    DWORD Error;
    DWORD Elapsed;
} START_CALL, *PSTART_CALL;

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

static
DWORD
WINAPI
StartThread(
    PVOID Parameter)
{
    PSTART_CALL Call = Parameter;
    DWORD Begin = GetTickCount();

    Call->Result = StartServiceW(Call->Service, 0, NULL);
    Call->Error = GetLastError();
    Call->Elapsed = GetTickCount() - Begin;
    return 0;
}

static
SC_HANDLE
CreateTestService(
    SC_HANDLE Manager,
    DWORD Owner,
    ULONG Index)
{
    WCHAR Command[MAX_PATH + 64], Suffix[64];

    Command[0] = L'"';
    GetModuleFileNameW(NULL, Command + 1, MAX_PATH);
    StringCchPrintfW(Suffix, _countof(Suffix), L"\" ServiceStartTogether %lu %lu", Owner, Index);
    StringCchCatW(Command, _countof(Command), Suffix);
    return CreateServiceW(Manager, ServiceNames[Index], ServiceNames[Index], SERVICE_ALL_ACCESS,
                          SERVICE_WIN32_OWN_PROCESS, SERVICE_DEMAND_START, SERVICE_ERROR_IGNORE, Command,
                          NULL, NULL, NULL, NULL, NULL);
}

/* Joins a start thread for good: its call and the service handle it uses must outlive it */
static
VOID
JoinStart(
    HANDLE Thread,
    ULONG Index)
{
    if (!Thread)
        return;
    ok(WaitForSingleObject(Thread, 90000) == WAIT_OBJECT_0, "StartServiceW(%S) did not return\n",
       ServiceNames[Index]);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
}

static
VOID
StartTogether(
    SC_HANDLE Services[SERVICE_COUNT],
    HANDLE StartedEvents[SERVICE_COUNT],
    HANDLE RunningEvents[SERVICE_COUNT],
    HANDLE Gate,
    ULONG Mode)
{
    START_CALL Calls[SERVICE_COUNT] = { { 0 } };
    HANDLE Threads[SERVICE_COUNT] = { NULL };
    SERVICE_STATUS_PROCESS Status[SERVICE_COUNT] = { { 0 } };
    BOOL Queried[SERVICE_COUNT] = { FALSE };
    DWORD Needed, Wait;
    ULONG i;

    for (i = 0; i < SERVICE_COUNT; i++)
        Calls[i].Service = Services[i];

    /* The first process starts and stops before its control pipe */
    Threads[0] = CreateThread(NULL, 0, StartThread, &Calls[0], 0, NULL);
    ok(Threads[0] != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (!Threads[0])
        return;
    ok(WaitForSingleObject(StartedEvents[0], 30000) == WAIT_OBJECT_0, "%S's process did not start\n",
       ServiceNames[0]);

    /* A second, unrelated start meanwhile */
    Threads[1] = CreateThread(NULL, 0, StartThread, &Calls[1], 0, NULL);
    ok(Threads[1] != NULL, "CreateThread failed: %lu\n", GetLastError());
    Wait = WaitForSingleObject(StartedEvents[1], 3000);
    trace("mode %lu: the second process %s while the first had not connected\n", Mode,
          Wait == WAIT_OBJECT_0 ? "started" : "did not start");
    /* Windows 11 starts it without waiting for the first process to connect */
    ok(Wait == WAIT_OBJECT_0, "%S's process did not start while %S's process had not connected\n", ServiceNames[1],
       ServiceNames[0]);

    if (Mode != GATE_NEVER)
        SetEvent(Gate);

    for (i = 0; i < SERVICE_COUNT; i++)
        JoinStart(Threads[i], i);
    trace("mode %lu: StartServiceW took %lu and %lu ms, errors %lu and %lu\n", Mode, Calls[0].Elapsed,
          Calls[1].Elapsed, Calls[0].Result ? 0 : Calls[0].Error, Calls[1].Result ? 0 : Calls[1].Error);

    if (Mode == GATE_NEVER)
    {
        /* The first start fails at the pipe timeout, and the second one then goes ahead */
        ok(!Calls[0].Result && Calls[0].Error == ERROR_SERVICE_REQUEST_TIMEOUT,
           "StartServiceW(%S) returned %d, error %lu\n", ServiceNames[0], Calls[0].Result, Calls[0].Error);
        ok(Calls[1].Result, "StartServiceW(%S) failed: %lu\n", ServiceNames[1], Calls[1].Error);
        ok(WaitForSingleObject(RunningEvents[1], 5000) == WAIT_OBJECT_0, "%S did not report running\n",
           ServiceNames[1]);
        SetEvent(Gate);
        return;
    }

    for (i = 0; i < SERVICE_COUNT; i++)
    {
        ok(Calls[i].Result, "StartServiceW(%S) failed: %lu\n", ServiceNames[i], Calls[i].Error);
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
    HANDLE Nested)
{
    START_CALL Call = { 0 };
    HANDLE Thread;
    SERVICE_STATUS_PROCESS Status[SERVICE_COUNT] = { { 0 } };
    BOOL Queried[SERVICE_COUNT];
    DWORD Needed;
    ULONG i;

    Call.Service = Services[0];
    Thread = CreateThread(NULL, 0, StartThread, &Call, 0, NULL);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (!Thread)
        return;
    JoinStart(Thread, 0);
    trace("mode %lu: StartServiceW took %lu ms, error %lu\n", (ULONG)NESTED_START, Call.Elapsed,
          Call.Result ? 0 : Call.Error);

    ok(Call.Result, "StartServiceW(%S) failed: %lu\n", ServiceNames[0], Call.Error);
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
        StartNestedCase(Services, RunningEvents, Nested);
    else if (Ready)
        StartTogether(Services, StartedEvents, RunningEvents, Gate, Mode);
    else
        skip("Cannot create the test services: %lu\n", GetLastError());

    for (i = 0; i < SERVICE_COUNT; i++)
    {
        if (Services[i])
        {
            ControlService(Services[i], SERVICE_CONTROL_STOP, &Status);
            DeleteService(Services[i]);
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
