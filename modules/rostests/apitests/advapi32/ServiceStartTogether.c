/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that two services started at the same time each get their own process connected
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define SERVICE_COUNT 2

static WCHAR ServiceNames[SERVICE_COUNT][32] = { L"LntStartTogetherA", L"LntStartTogetherB" };
static const WCHAR RunningEventNames[SERVICE_COUNT][40] =
{
    L"Global\\LntStartTogetherARunning",
    L"Global\\LntStartTogetherBRunning"
};

static SERVICE_STATUS_HANDLE StatusHandle;
static HANDLE StopEvent;
static ULONG HostedIndex;

typedef struct _START_CALL
{
    SC_HANDLE Service;
    HANDLE Go;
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
    HANDLE Running;

    UNREFERENCED_PARAMETER(Argc);
    UNREFERENCED_PARAMETER(Argv);

    StatusHandle = RegisterServiceCtrlHandlerExW(ServiceNames[HostedIndex], Handler, NULL);
    if (!StatusHandle)
        return;
    ReportState(SERVICE_RUNNING, SERVICE_ACCEPT_STOP);
    Running = OpenEventW(EVENT_MODIFY_STATE, FALSE, RunningEventNames[HostedIndex]);
    if (Running)
    {
        SetEvent(Running);
        CloseHandle(Running);
    }
    WaitForSingleObject(StopEvent, INFINITE);
    ReportState(SERVICE_STOPPED, 0);
}

static
VOID
RunService(
    ULONG Index)
{
    SERVICE_TABLE_ENTRYW Table[] = { { ServiceNames[Index], ServiceMainW }, { NULL, NULL } };

    HostedIndex = Index;
    StopEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    /* Connect late, so the other start has made its own control pipe before this process looks for one */
    Sleep(1500);
    StartServiceCtrlDispatcherW(Table);
}

static
DWORD
WINAPI
StartThread(
    PVOID Parameter)
{
    PSTART_CALL Call = Parameter;

    WaitForSingleObject(Call->Go, INFINITE);
    Call->Result = StartServiceW(Call->Service, 0, NULL);
    Call->Error = GetLastError();
    return 0;
}

static
SC_HANDLE
CreateTestService(
    SC_HANDLE Manager,
    ULONG Index)
{
    WCHAR Command[MAX_PATH + 64], Suffix[64];
    SC_HANDLE Service;

    Service = OpenServiceW(Manager, ServiceNames[Index], SERVICE_ALL_ACCESS);
    if (Service)
    {
        DeleteService(Service);
        CloseServiceHandle(Service);
    }
    Command[0] = L'"';
    GetModuleFileNameW(NULL, Command + 1, MAX_PATH);
    StringCchPrintfW(Suffix, _countof(Suffix), L"\" ServiceStartTogether %lu", Index);
    StringCchCatW(Command, _countof(Command), Suffix);
    return CreateServiceW(Manager, ServiceNames[Index], ServiceNames[Index], SERVICE_ALL_ACCESS,
                          SERVICE_WIN32_OWN_PROCESS, SERVICE_DEMAND_START, SERVICE_ERROR_IGNORE, Command,
                          NULL, NULL, NULL, NULL, NULL);
}

static
VOID
StartTogether(
    SC_HANDLE Services[SERVICE_COUNT],
    HANDLE RunningEvents[SERVICE_COUNT])
{
    START_CALL Calls[SERVICE_COUNT] = { { 0 } };
    HANDLE Threads[SERVICE_COUNT] = { NULL };
    SERVICE_STATUS_PROCESS Status[SERVICE_COUNT] = { { 0 } };
    HANDLE Go;
    DWORD Needed;
    ULONG i;

    Go = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Go != NULL, "CreateEventW failed: %lu\n", GetLastError());
    if (!Go)
        return;
    for (i = 0; i < SERVICE_COUNT; i++)
    {
        Calls[i].Service = Services[i];
        Calls[i].Go = Go;
        Threads[i] = CreateThread(NULL, 0, StartThread, &Calls[i], 0, NULL);
        ok(Threads[i] != NULL, "CreateThread failed: %lu\n", GetLastError());
    }
    SetEvent(Go);

    for (i = 0; i < SERVICE_COUNT; i++)
    {
        if (!Threads[i])
            continue;
        ok(WaitForSingleObject(Threads[i], 60000) == WAIT_OBJECT_0, "StartServiceW(%S) did not return\n",
           ServiceNames[i]);
        CloseHandle(Threads[i]);
        ok(Calls[i].Result, "StartServiceW(%S) failed: %lu\n", ServiceNames[i], Calls[i].Error);
        ok(WaitForSingleObject(RunningEvents[i], 5000) == WAIT_OBJECT_0, "%S did not report running\n",
           ServiceNames[i]);
        ok(QueryServiceStatusEx(Services[i], SC_STATUS_PROCESS_INFO, (LPBYTE)&Status[i], sizeof(Status[i]), &Needed),
           "QueryServiceStatusEx(%S) failed: %lu\n", ServiceNames[i], GetLastError());
        ok(Status[i].dwCurrentState == SERVICE_RUNNING, "%S reports state %lu\n", ServiceNames[i],
           Status[i].dwCurrentState);
    }
    ok(Status[0].dwProcessId != 0 && Status[0].dwProcessId != Status[1].dwProcessId,
       "The services run in processes %lu and %lu\n", Status[0].dwProcessId, Status[1].dwProcessId);
    CloseHandle(Go);
}

START_TEST(ServiceStartTogether)
{
    SC_HANDLE Manager, Services[SERVICE_COUNT] = { NULL };
    HANDLE RunningEvents[SERVICE_COUNT] = { NULL };
    SERVICE_STATUS Status;
    BOOL Ready = TRUE;
    char **Argv;
    int Argc;
    ULONG i;

    Argc = winetest_get_mainargs(&Argv);
    if (Argc >= 3)
    {
        i = strtoul(Argv[2], NULL, 10);
        if (i < SERVICE_COUNT)
            RunService(i);
        return;
    }

    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_ALL_ACCESS);
    if (!Manager)
    {
        skip("Cannot open the service manager: %lu\n", GetLastError());
        return;
    }
    for (i = 0; i < SERVICE_COUNT; i++)
    {
        RunningEvents[i] = CreateEventW(NULL, TRUE, FALSE, RunningEventNames[i]);
        Services[i] = CreateTestService(Manager, i);
        Ready = Ready && RunningEvents[i] && Services[i];
    }

    if (Ready)
        StartTogether(Services, RunningEvents);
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
        if (RunningEvents[i])
            CloseHandle(RunningEvents[i]);
    }
    CloseServiceHandle(Manager);
}
