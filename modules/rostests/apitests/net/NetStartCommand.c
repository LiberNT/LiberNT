/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that NET START waits until the service has started or failed, and what it does with its arguments
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winsvc.h>
#include <strsafe.h>

#define START_ERROR ERROR_FILE_NOT_FOUND
#define ARGUMENTS_LENGTH 256

static WCHAR ServiceName[] = L"LntNetStart";
static const WCHAR ReleaseName[] = L"Global\\LntNetStartRelease";
static const WCHAR ArgumentsName[] = L"Global\\LntNetStartArguments";

static SERVICE_STATUS_HANDLE StatusHandle;
static HANDLE StopEvent;
static BOOL FailStart;

static VOID
ReportState(DWORD State, DWORD Accepted, DWORD Error)
{
    SERVICE_STATUS Status = { SERVICE_WIN32_OWN_PROCESS, State, Accepted, Error, 0, 0, 0 };

    SetServiceStatus(StatusHandle, &Status);
}

static VOID
ReportArguments(DWORD Argc, PWSTR *Argv)
{
    HANDLE Section = OpenFileMappingW(FILE_MAP_WRITE, FALSE, ArgumentsName);
    PWSTR Arguments = Section ? MapViewOfFile(Section, FILE_MAP_WRITE, 0, 0, 0) : NULL;
    DWORD i;

    if (Arguments)
    {
        for (i = 0; i < Argc; i++)
        {
            StringCchCatW(Arguments, ARGUMENTS_LENGTH, Argv[i]);
            StringCchCatW(Arguments, ARGUMENTS_LENGTH, L"|");
        }
        UnmapViewOfFile(Arguments);
    }
    if (Section)
        CloseHandle(Section);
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
    ReportArguments(Argc, Argv);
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
RunNetStart(PCWSTR Line, HANDLE *Output)
{
    SECURITY_ATTRIBUTES Inherit = { sizeof(Inherit), NULL, TRUE };
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    WCHAR Command[MAX_PATH * 2];
    HANDLE Write;
    BOOL Result;

    GetSystemDirectoryW(Command, MAX_PATH);
    StringCchCatW(Command, ARRAYSIZE(Command), L"\\net.exe start ");
    StringCchCatW(Command, ARRAYSIZE(Command), Line);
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
TestStart(SC_HANDLE Manager, BOOL Fail, PCWSTR Line, DWORD Expected, PCWSTR Text)
{
    WCHAR Command[MAX_PATH + 64], File[MAX_PATH];
    SERVICE_STATUS_PROCESS Status = { 0 };
    HANDLE Release, Section, Net, Output, Host = NULL;
    BOOL Starts = *Text != UNICODE_NULL;
    PWSTR Arguments;
    DWORD Size, Code = MAXDWORD;
    SC_HANDLE Service;
    CHAR Buffer[256];
    BOOL Waits, Started;

    winetest_push_context("%s, %ls", Fail ? "failing service" : "slow service", Line);
    GetModuleFileNameW(NULL, File, ARRAYSIZE(File));
    StringCchPrintfW(Command, ARRAYSIZE(Command), L"\"%ls\" NetStartCommand %ls", File, Fail ? L"fail" : L"run");
    Release = CreateEventW(NULL, TRUE, FALSE, ReleaseName);
    Section = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, ARGUMENTS_LENGTH * sizeof(WCHAR),
                                 ArgumentsName);
    Arguments = Section ? MapViewOfFile(Section, FILE_MAP_WRITE, 0, 0, 0) : NULL;
    ok(Arguments != NULL, "the arguments section was not created, error %lu\n", GetLastError());
    Service = CreateServiceW(Manager, ServiceName, ServiceName, SERVICE_ALL_ACCESS, SERVICE_WIN32_OWN_PROCESS,
                             SERVICE_DEMAND_START, SERVICE_ERROR_IGNORE, Command, NULL, NULL, NULL, NULL, NULL);
    ok(Release && Service, "the service was not created, error %lu\n", GetLastError());
    Net = Release && Arguments && Service ? RunNetStart(Line, &Output) : NULL;
    Started = Net != NULL;
    if (Net)
    {
        Waits = ReadFile(Output, Buffer, sizeof(Buffer), &Size, NULL);
        ok(Waits, "NET START ended before the service had started\n");
        ok(QueryServiceStatusEx(Service, SC_STATUS_PROCESS_INFO, (BYTE *)&Status, sizeof(Status), &Size),
           "QueryServiceStatusEx failed with %lu\n", GetLastError());
        ok(Status.dwCurrentState == (Starts ? SERVICE_START_PENDING : SERVICE_STOPPED),
           "the held service is in state %lu\n", Status.dwCurrentState);
        if (Starts || Status.dwProcessId)
        {
            Host = OpenProcess(SYNCHRONIZE, FALSE, Status.dwProcessId);
            ok(Host != NULL, "OpenProcess failed with %lu\n", GetLastError());
        }

        SetEvent(Release);
        while (ReadFile(Output, Buffer, sizeof(Buffer), &Size, NULL))
            ;
        WaitForSingleObject(Net, INFINITE);
        ok(GetExitCodeProcess(Net, &Code), "GetExitCodeProcess failed with %lu\n", GetLastError());
        if (Fail)
            ok(Code != 0, "NET START reported success for a service that failed\n");
        else
            ok(Code == Expected, "NET START returned %lu, expected %lu\n", Code, Expected);
        if (Waits)
        {
            ok(QueryServiceStatusEx(Service, SC_STATUS_PROCESS_INFO, (BYTE *)&Status, sizeof(Status), &Size),
               "QueryServiceStatusEx failed with %lu\n", GetLastError());
            ok(Status.dwCurrentState == (Starts && !Fail ? SERVICE_RUNNING : SERVICE_STOPPED),
               "the service is in state %lu when NET START ends\n", Status.dwCurrentState);
        }
        ok(!wcscmp(Arguments, Text), "the service got '%ls', expected '%ls'\n", Arguments, Text);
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
    if (Arguments)
        UnmapViewOfFile(Arguments);
    if (Section)
        CloseHandle(Section);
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
    TestStart(Manager, FALSE, L"LntNetStart", 0, L"LntNetStart|");
    TestStart(Manager, TRUE, L"LntNetStart", 1, L"LntNetStart|");
    TestStart(Manager, FALSE, L"LntNetStart one", 0, L"LntNetStart|");
    TestStart(Manager, FALSE, L"LntNetStart /y /YES", 0, L"LntNetStart|");
    TestStart(Manager, FALSE, L"/n LntNetStart", 0, L"LntNetStart|");
    TestStart(Manager, FALSE, L"/foo LntNetStart /bar", 0, L"LntNetStart|/foo|/bar|");
    TestStart(Manager, FALSE, L"LntNetStart /help", 0, L"LntNetStart|/help|");
    TestStart(Manager, FALSE, L"LntNetStart one two", 1, L"");
    TestStart(Manager, FALSE, L"LntNetStart \"\"", 1, L"");
    TestStart(Manager, FALSE, L"LntNetStart one two /ye /no", 2, L"");
    TestStart(Manager, FALSE, L"/y", 0, L"");
    TestStart(Manager, FALSE, L"/foo", 1, L"");
    TestStart(Manager, FALSE, L"/help", 1, L"");
    CloseServiceHandle(Manager);
}
