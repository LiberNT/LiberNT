/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that only the process the service manager started connects as the service
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

static WCHAR ServiceName[] = L"LntControlPipeTest";
static WCHAR BusyServiceName[] = L"LntControlPipeBusyTest";
static WCHAR InstanceServiceName[] = L"LntControlPipeInstanceTest";
static WCHAR InstanceEventName[] = L"Global\\LntControlPipeInstanceTest";
static SERVICE_STATUS_HANDLE StatusHandle;
static DWORD InstanceResult;

typedef struct _CALL_RESULT
{
    SC_HANDLE Service;
    BOOL Result;
    DWORD Error;
} CALL_RESULT, *PCALL_RESULT;

static
DWORD
WINAPI
Handler(
    DWORD Control,
    DWORD EventType,
    LPVOID EventData,
    LPVOID Context)
{
    UNREFERENCED_PARAMETER(Control);
    UNREFERENCED_PARAMETER(EventType);
    UNREFERENCED_PARAMETER(EventData);
    UNREFERENCED_PARAMETER(Context);
    return NO_ERROR;
}

static
VOID
WINAPI
ServiceMainW(
    DWORD Argc,
    LPWSTR *Argv)
{
    SERVICE_STATUS Status = { SERVICE_WIN32_OWN_PROCESS, SERVICE_STOPPED, 0, NO_ERROR, 0, 0, 0 };

    UNREFERENCED_PARAMETER(Argc);
    UNREFERENCED_PARAMETER(Argv);

    StatusHandle = RegisterServiceCtrlHandlerExW(ServiceName, Handler, NULL);
    if (StatusHandle)
        SetServiceStatus(StatusHandle, &Status);
}

static
DWORD
TryAddControlPipeInstance(VOID)
{
    WCHAR PipeName[64];
    HANDLE Pipe;

    StringCchPrintfW(PipeName, _countof(PipeName), L"\\\\.\\pipe\\net\\NtControlPipe%lu", GetCurrentProcessId());

    Pipe = CreateNamedPipeW(PipeName, PIPE_ACCESS_DUPLEX | FILE_FLAG_FIRST_PIPE_INSTANCE,
                            PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_WAIT, PIPE_UNLIMITED_INSTANCES, 8000, 4, 0,
                            NULL);
    if (Pipe != INVALID_HANDLE_VALUE)
    {
        CloseHandle(Pipe);
        return ERROR_NOT_FOUND;
    }

    Pipe = CreateNamedPipeW(PipeName, PIPE_ACCESS_DUPLEX, PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_WAIT,
                            PIPE_UNLIMITED_INSTANCES, 8000, 4, 0, NULL);
    if (Pipe == INVALID_HANDLE_VALUE)
        return GetLastError();

    CloseHandle(Pipe);
    return NO_ERROR;
}

static
VOID
WINAPI
InstanceServiceMainW(
    DWORD Argc,
    LPWSTR *Argv)
{
    SERVICE_STATUS Status = { SERVICE_WIN32_OWN_PROCESS, SERVICE_STOPPED, 0, ERROR_SERVICE_SPECIFIC_ERROR, 0, 0, 0 };
    SERVICE_STATUS_HANDLE Handle;

    UNREFERENCED_PARAMETER(Argc);
    UNREFERENCED_PARAMETER(Argv);

    Status.dwServiceSpecificExitCode = InstanceResult;
    Handle = RegisterServiceCtrlHandlerExW(InstanceServiceName, Handler, NULL);
    if (Handle)
        SetServiceStatus(Handle, &Status);
}

static
DWORD
WINAPI
StartThread(
    PVOID Parameter)
{
    PCALL_RESULT Call = Parameter;

    Call->Result = StartServiceW(Call->Service, 0, NULL);
    Call->Error = GetLastError();
    return 0;
}

static
DWORD
WINAPI
ImpostorThread(
    PVOID Parameter)
{
    SERVICE_TABLE_ENTRYW Table[] = { { ServiceName, ServiceMainW }, { NULL, NULL } };
    PCALL_RESULT Call = Parameter;

    SetLastError(0xdeadbeef);
    Call->Result = StartServiceCtrlDispatcherW(Table);
    Call->Error = GetLastError();
    return 0;
}

/* Connect to the control pipe of the service being started as a plain client, before its process does, the way
 * another program calling StartServiceCtrlDispatcher at that moment would; hold it for 1.5 s, then hand the
 * manager this process's id so that it drops the connection (event 7039). */
static
BOOL
HoldControlPipe(VOID)
{
    WCHAR PipeName[64];
    DWORD Current, Size, Mode = PIPE_READMODE_MESSAGE, Written, ProcessId = GetCurrentProcessId();
    DWORD Start = GetTickCount();
    HANDLE Pipe = INVALID_HANDLE_VALUE;
    HKEY Key;

    while (GetTickCount() - Start < 3000 && Pipe == INVALID_HANDLE_VALUE)
    {
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\ServiceCurrent", 0, KEY_READ,
                          &Key) == ERROR_SUCCESS)
        {
            Size = sizeof(Current);
            if (RegQueryValueExW(Key, NULL, NULL, NULL, (LPBYTE)&Current, &Size) == ERROR_SUCCESS)
            {
                StringCchPrintfW(PipeName, _countof(PipeName), L"\\\\.\\pipe\\net\\NtControlPipe%lu", Current);
                Pipe = CreateFileW(PipeName, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
            }
            RegCloseKey(Key);
        }
        if (Pipe == INVALID_HANDLE_VALUE)
            Sleep(1);
    }
    if (Pipe == INVALID_HANDLE_VALUE)
        return FALSE;

    Sleep(1500);
    SetNamedPipeHandleState(Pipe, &Mode, NULL, NULL);
    WriteFile(Pipe, &ProcessId, sizeof(ProcessId), &Written, NULL);
    Sleep(200);
    CloseHandle(Pipe);
    return TRUE;
}

/* The service's own process finds its control pipe busy while another process holds it: it must wait for the
 * manager to drop that one and still connect, instead of failing the start (vmware-gen2: VMTools stopped with 1053
 * after the user-session vmtoolsd took its pipe). */
static
VOID
TestBusyControlPipe(
    SC_HANDLE Manager)
{
    WCHAR Command[MAX_PATH + 64];
    CALL_RESULT Start = { 0 };
    SERVICE_STATUS Status;
    SC_HANDLE Service;
    HANDLE Thread;
    int Round, Held = 0, Wait;

    Service = OpenServiceW(Manager, BusyServiceName, SERVICE_ALL_ACCESS);
    if (Service)
    {
        DeleteService(Service);
        CloseServiceHandle(Service);
    }

    Command[0] = L'"';
    GetModuleFileNameW(NULL, Command + 1, MAX_PATH);
    StringCchCatW(Command, _countof(Command), L"\" ServiceControlPipe service-now");
    Service = CreateServiceW(Manager, BusyServiceName, BusyServiceName, SERVICE_ALL_ACCESS, SERVICE_WIN32_OWN_PROCESS,
                             SERVICE_DEMAND_START, SERVICE_ERROR_IGNORE, Command, NULL, NULL, NULL, NULL, NULL);
    if (!Service)
    {
        skip("Cannot create the busy-pipe test service: %lu\n", GetLastError());
        return;
    }

    for (Round = 0; Round < 3; Round++)
    {
        Start.Service = Service;
        Start.Result = FALSE;
        Thread = CreateThread(NULL, 0, StartThread, &Start, 0, NULL);
        ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
        if (!Thread)
            break;
        if (HoldControlPipe())
            Held++;
        ok(WaitForSingleObject(Thread, 40000) == WAIT_OBJECT_0, "StartServiceW did not return\n");
        ok(Start.Result, "round %d: StartServiceW failed with %lu after another process held the control pipe\n",
           Round, Start.Error);
        CloseHandle(Thread);
        for (Wait = 0; Wait < 50; Wait++)
        {
            if (!QueryServiceStatus(Service, &Status) || Status.dwCurrentState == SERVICE_STOPPED)
                break;
            Sleep(100);
        }
    }
    trace("the control pipe was held before the service's process %d of %d time(s)\n", Held, Round);
    if (!Held)
        skip("never reached the control pipe before the service's process\n");

    DeleteService(Service);
    CloseServiceHandle(Service);
}

static
VOID
TestControlPipeInstance(
    SC_HANDLE Manager)
{
    WCHAR Command[MAX_PATH + 64];
    SERVICE_STATUS Status;
    SC_HANDLE Service;
    HANDLE Event;
    BOOL Result;

    Service = OpenServiceW(Manager, InstanceServiceName, SERVICE_ALL_ACCESS);
    if (Service)
    {
        DeleteService(Service);
        CloseServiceHandle(Service);
    }

    Event = CreateEventW(NULL, TRUE, FALSE, InstanceEventName);
    ok(Event != NULL, "CreateEventW failed: %lu\n", GetLastError());
    if (!Event)
        return;

    Command[0] = L'"';
    GetModuleFileNameW(NULL, Command + 1, MAX_PATH);
    StringCchCatW(Command, _countof(Command), L"\" ServiceControlPipe service-instance");
    Service = CreateServiceW(Manager, InstanceServiceName, InstanceServiceName, SERVICE_ALL_ACCESS,
                             SERVICE_WIN32_OWN_PROCESS, SERVICE_DEMAND_START, SERVICE_ERROR_IGNORE, Command, NULL, NULL,
                             NULL, NULL, NULL);
    if (!Service)
    {
        skip("Cannot create the pipe instance test service: %lu\n", GetLastError());
        CloseHandle(Event);
        return;
    }

    Result = StartServiceW(Service, 0, NULL);
    ok(Result, "StartServiceW failed: %lu\n", GetLastError());
    if (Result)
    {
        ok(WaitForSingleObject(Event, 40000) == WAIT_OBJECT_0, "The service process did not report\n");
        Result = QueryServiceStatus(Service, &Status);
        ok(Result, "QueryServiceStatus failed: %lu\n", GetLastError());
        if (Result && Status.dwServiceSpecificExitCode == ERROR_NOT_FOUND)
        {
            skip("The service process has no control pipe named by its process ID\n");
        }
        else if (Result)
        {
            ok(Status.dwCurrentState == SERVICE_STOPPED, "State %lu\n", Status.dwCurrentState);
            ok(Status.dwWin32ExitCode == ERROR_SERVICE_SPECIFIC_ERROR, "Exit code %lu\n", Status.dwWin32ExitCode);
            ok(Status.dwServiceSpecificExitCode == ERROR_ACCESS_DENIED,
               "Adding an instance to the control pipe: error %lu\n", Status.dwServiceSpecificExitCode);
        }
    }

    DeleteService(Service);
    CloseServiceHandle(Service);
    CloseHandle(Event);
}

START_TEST(ServiceControlPipe)
{
    SERVICE_TABLE_ENTRYW Table[] = { { ServiceName, ServiceMainW }, { NULL, NULL } };
    WCHAR Command[MAX_PATH + 64];
    CALL_RESULT Start = { 0 }, Impostor = { 0 };
    SERVICE_STATUS Status;
    HANDLE Threads[2] = { NULL, NULL };
    SC_HANDLE Manager, Service;
    char **Argv;
    int Argc;

    Argc = winetest_get_mainargs(&Argv);
    if (Argc >= 3 && !strcmp(Argv[2], "service"))
    {
        Sleep(2000);
        StartServiceCtrlDispatcherW(Table);
        return;
    }
    if (Argc >= 3 && !strcmp(Argv[2], "service-now"))
    {
        SERVICE_TABLE_ENTRYW BusyTable[] = { { BusyServiceName, ServiceMainW }, { NULL, NULL } };

        /* Connect while the test holds the pipe (it takes it at once and keeps it for 1.5 s). */
        Sleep(500);
        StartServiceCtrlDispatcherW(BusyTable);
        return;
    }
    if (Argc >= 3 && !strcmp(Argv[2], "service-instance"))
    {
        SERVICE_TABLE_ENTRYW InstanceTable[] = { { InstanceServiceName, InstanceServiceMainW }, { NULL, NULL } };
        HANDLE Event;

        InstanceResult = TryAddControlPipeInstance();
        StartServiceCtrlDispatcherW(InstanceTable);
        Event = OpenEventW(EVENT_MODIFY_STATE, FALSE, InstanceEventName);
        if (Event)
        {
            SetEvent(Event);
            CloseHandle(Event);
        }
        return;
    }

    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_ALL_ACCESS);
    if (!Manager)
    {
        skip("Cannot open the service manager: %lu\n", GetLastError());
        return;
    }

    Service = OpenServiceW(Manager, ServiceName, SERVICE_ALL_ACCESS);
    if (Service)
    {
        DeleteService(Service);
        CloseServiceHandle(Service);
    }

    Command[0] = L'"';
    GetModuleFileNameW(NULL, Command + 1, MAX_PATH);
    StringCchCatW(Command, _countof(Command), L"\" ServiceControlPipe service");
    Service = CreateServiceW(Manager, ServiceName, ServiceName, SERVICE_ALL_ACCESS, SERVICE_WIN32_OWN_PROCESS,
                             SERVICE_DEMAND_START, SERVICE_ERROR_IGNORE, Command, NULL, NULL, NULL, NULL, NULL);
    if (!Service)
    {
        skip("Cannot create the test service: %lu\n", GetLastError());
        CloseServiceHandle(Manager);
        return;
    }

    Start.Service = Service;
    Threads[0] = CreateThread(NULL, 0, StartThread, &Start, 0, NULL);
    ok(Threads[0] != NULL, "CreateThread failed: %lu\n", GetLastError());
    Sleep(500);
    Threads[1] = CreateThread(NULL, 0, ImpostorThread, &Impostor, 0, NULL);
    ok(Threads[1] != NULL, "CreateThread failed: %lu\n", GetLastError());

    if (Threads[1])
    {
        ok(WaitForSingleObject(Threads[1], 10000) == WAIT_OBJECT_0,
           "StartServiceCtrlDispatcherW from a process the service manager did not start did not return\n");
        ok(!Impostor.Result, "StartServiceCtrlDispatcherW succeeded in a process the service manager did not start\n");
        ok(Impostor.Error == ERROR_FAILED_SERVICE_CONTROLLER_CONNECT, "Error %lu\n", Impostor.Error);
    }
    if (Threads[0])
    {
        ok(WaitForSingleObject(Threads[0], 40000) == WAIT_OBJECT_0, "StartServiceW did not return\n");
        ok(Start.Result, "StartServiceW failed: %lu\n", Start.Error);
    }

    for (Argc = 0; Argc < 50; Argc++)
    {
        if (!QueryServiceStatus(Service, &Status) || Status.dwCurrentState == SERVICE_STOPPED)
            break;
        Sleep(100);
    }

    DeleteService(Service);
    CloseServiceHandle(Service);
    TestBusyControlPipe(Manager);
    TestControlPipeInstance(Manager);
    CloseServiceHandle(Manager);
    if (Threads[0])
        CloseHandle(Threads[0]);
    if (Threads[1])
        CloseHandle(Threads[1]);
}
