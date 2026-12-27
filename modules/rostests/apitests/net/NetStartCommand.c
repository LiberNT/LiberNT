/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that NET START waits until the service has started or failed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winsvc.h>
#include <strsafe.h>

#define START_ERROR ERROR_FILE_NOT_FOUND

static WCHAR ServiceName[] = L"LntNetStart";
static const WCHAR ReleaseName[] = L"Global\\LntNetStartRelease";

static SERVICE_STATUS_HANDLE StatusHandle;
static HANDLE StopEvent;
static BOOL FailStart;

static VOID
ReportState(DWORD State, DWORD Accepted, DWORD Error)
{
    SERVICE_STATUS Status = { SERVICE_WIN32_OWN_PROCESS, State, Accepted, Error, 0, 0, 0 };

    SetServiceStatus(StatusHandle, &Status);
}

static DWORD WINAPI
Handler(DWORD Control, DWORD EventType, PVOID EventData, PVOID Context)
{
    if (Control == SERVICE_CONTROL_STOP)
        SetEvent(StopEvent);
    return NO_ERROR;
}

static VOID WINAPI
ServiceMain(DWORD Argc, PWSTR *Argv)
{
    HANDLE Release;

    StatusHandle = RegisterServiceCtrlHandlerExW(ServiceName, Handler, NULL);
    if (!StatusHandle)
        return;
    ReportState(SERVICE_START_PENDING, 0, NO_ERROR);
    Release = OpenEventW(SYNCHRONIZE, FALSE, ReleaseName);
    if (Release)
        WaitForSingleObject(Release, INFINITE);
    if (Release && !FailStart)
    {
        ReportState(SERVICE_RUNNING, SERVICE_ACCEPT_STOP, NO_ERROR);
        WaitForSingleObject(StopEvent, INFINITE);
    }
    ReportState(SERVICE_STOPPED, 0, FailStart ? START_ERROR : NO_ERROR);
}

static HANDLE
RunNetStart(HANDLE *Output)
{
    SECURITY_ATTRIBUTES Inherit = { sizeof(Inherit), NULL, TRUE };
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    WCHAR Command[MAX_PATH * 2];
    HANDLE Write;
    BOOL Result;

    GetSystemDirectoryW(Command, MAX_PATH);
    StringCchCatW(Command, ARRAYSIZE(Command), L"\\net.exe start ");
    StringCchCatW(Command, ARRAYSIZE(Command), ServiceName);
    Result = CreatePipe(Output, &Write, &Inherit, 0);
    ok(Result, "CreatePipe failed with %lu\n", GetLastError());
    if (!Result)
        return NULL;
    SetHandleInformation(*Output, HANDLE_FLAG_INHERIT, 0);
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdOutput = Startup.hStdError = Write;
    Result = CreateProcessW(NULL, Command, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &Startup, &Process);
    ok(Result, "CreateProcessW failed with %lu\n", GetLastError());
    CloseHandle(Write);
    if (!Result)
    {
        CloseHandle(*Output);
        return NULL;
    }
    CloseHandle(Process.hThread);
    return Process.hProcess;
}

/* The service stays pending until Release is set: NET START either prints that it waits, or ends and closes the pipe */
static VOID
TestStart(SC_HANDLE Manager, BOOL Fail)
{
    WCHAR Command[MAX_PATH + 64], File[MAX_PATH];
    SERVICE_STATUS_PROCESS Status = { 0 };
    HANDLE Release, Net, Output, Host = NULL;
    DWORD Size, Code = MAXDWORD;
    SC_HANDLE Service;
    CHAR Text[256];
    BOOL Waits, Started;

    winetest_push_context("%s", Fail ? "failing service" : "slow service");
    GetModuleFileNameW(NULL, File, ARRAYSIZE(File));
    StringCchPrintfW(Command, ARRAYSIZE(Command), L"\"%ls\" NetStartCommand %ls", File, Fail ? L"fail" : L"run");
    Release = CreateEventW(NULL, TRUE, FALSE, ReleaseName);
    Service = CreateServiceW(Manager, ServiceName, ServiceName, SERVICE_ALL_ACCESS, SERVICE_WIN32_OWN_PROCESS,
                             SERVICE_DEMAND_START, SERVICE_ERROR_IGNORE, Command, NULL, NULL, NULL, NULL, NULL);
    ok(Release && Service, "the service was not created, error %lu\n", GetLastError());
    Net = Release && Service ? RunNetStart(&Output) : NULL;
    Started = Net != NULL;
    if (Net)
    {
        Waits = ReadFile(Output, Text, sizeof(Text), &Size, NULL);
        ok(Waits, "NET START ended before the service had started\n");
        ok(QueryServiceStatusEx(Service, SC_STATUS_PROCESS_INFO, (BYTE *)&Status, sizeof(Status), &Size),
           "QueryServiceStatusEx failed with %lu\n", GetLastError());
        ok(Status.dwCurrentState == SERVICE_START_PENDING, "the held service is in state %lu\n", Status.dwCurrentState);
        Host = OpenProcess(SYNCHRONIZE, FALSE, Status.dwProcessId);
        ok(Host != NULL, "OpenProcess failed with %lu\n", GetLastError());

        SetEvent(Release);
        while (ReadFile(Output, Text, sizeof(Text), &Size, NULL))
            ;
        WaitForSingleObject(Net, INFINITE);
        ok(GetExitCodeProcess(Net, &Code), "GetExitCodeProcess failed with %lu\n", GetLastError());
        if (Fail)
            ok(Code != 0, "NET START reported success for a service that failed\n");
        else
            ok(Code == 0, "NET START returned %lu\n", Code);
        if (Waits)
        {
            ok(QueryServiceStatusEx(Service, SC_STATUS_PROCESS_INFO, (BYTE *)&Status, sizeof(Status), &Size),
               "QueryServiceStatusEx failed with %lu\n", GetLastError());
            ok(Status.dwCurrentState == (Fail ? SERVICE_STOPPED : SERVICE_RUNNING),
               "the service is in state %lu when NET START ends\n", Status.dwCurrentState);
        }
        CloseHandle(Output);
        CloseHandle(Net);
    }
    if (Service)
    {
        SERVICE_STATUS Stopped;

        while (Started && !ControlService(Service, SERVICE_CONTROL_STOP, &Stopped) &&
               GetLastError() == ERROR_SERVICE_CANNOT_ACCEPT_CTRL)
            SwitchToThread();
        if (Host)
        {
            WaitForSingleObject(Host, INFINITE);
            CloseHandle(Host);
        }
        ok(DeleteService(Service), "DeleteService failed with %lu\n", GetLastError());
        CloseServiceHandle(Service);
    }
    if (Release)
        CloseHandle(Release);
    winetest_pop_context();
}

START_TEST(NetStartCommand)
{
    SERVICE_TABLE_ENTRYW Table[] = { { ServiceName, ServiceMain }, { NULL, NULL } };
    SC_HANDLE Manager;
    char **Argv;

    if (winetest_get_mainargs(&Argv) >= 3)
    {
        FailStart = !strcmp(Argv[2], "fail");
        StopEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
        StartServiceCtrlDispatcherW(Table);
        return;
    }
    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_ALL_ACCESS);
    if (!Manager)
    {
        skip("Creating a service needs an administrator\n");
        return;
    }
    TestStart(Manager, FALSE);
    TestStart(Manager, TRUE);
    CloseServiceHandle(Manager);
}
