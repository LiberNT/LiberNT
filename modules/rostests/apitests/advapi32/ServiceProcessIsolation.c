/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check process sharing for two services with identical command lines
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static DWORD WINAPI
HandleControl(DWORD Control, DWORD EventType, PVOID EventData, PVOID Context)
{
    return Control == SERVICE_CONTROL_INTERROGATE ? NO_ERROR : ERROR_CALL_NOT_IMPLEMENTED;
}

static VOID WINAPI
ServiceMain(DWORD Argc, PWSTR *Argv)
{
    SERVICE_STATUS Status = { 0 };
    SERVICE_STATUS_HANDLE Handle;
    HANDLE Ready, Release;

    if (Argc != 4)
        return;
    Ready = OpenEventW(EVENT_MODIFY_STATE, FALSE, Argv[1]);
    Release = OpenEventW(SYNCHRONIZE, FALSE, Argv[2]);
    Handle = RegisterServiceCtrlHandlerExW(Argv[0], HandleControl, NULL);
    Status.dwServiceType = wcstoul(Argv[3], NULL, 10);
    Status.dwCurrentState = SERVICE_RUNNING;
    if (Handle && Release)
        SetServiceStatus(Handle, &Status);
    if (Ready)
    {
        SetEvent(Ready);
        CloseHandle(Ready);
    }
    if (Handle && Release)
    {
        WaitForSingleObject(Release, INFINITE);
        CloseHandle(Release);
        Status.dwCurrentState = SERVICE_STOPPED;
        SetServiceStatus(Handle, &Status);
    }
    else if (Release)
        CloseHandle(Release);
}

static VOID
MakeNames(WCHAR Names[2][80], DWORD Owner, DWORD Case)
{
    ULONG Index;

    for (Index = 0; Index < 2; ++Index)
        StringCchPrintfW(Names[Index], 80, L"LntServiceProcess%lu_%lu_%lu", Owner, Case, Index);
}

static VOID
CheckPair(SC_HANDLE Manager, PCWSTR Path, DWORD Owner, DWORD Case, DWORD FirstType, DWORD SecondType)
{
    DWORD Types[] = { FirstType, SecondType };
    BOOL Shared = FirstType == SERVICE_WIN32_SHARE_PROCESS && SecondType == SERVICE_WIN32_SHARE_PROCESS;
    WCHAR Names[2][80], Command[MAX_PATH + 96], ReleaseName[100], ReadyName[100], TypeName[12];
    const WCHAR *Args[] = { ReadyName, ReleaseName, TypeName };
    HANDLE Ready = NULL, Release;
    SC_HANDLE Services[2] = { NULL, NULL };
    DWORD Index, Size, Pids[2] = { 0, 0 };
    SERVICE_STATUS_PROCESS Status;
    BOOL Ret;

    MakeNames(Names, Owner, Case);
    StringCchPrintfW(Command, ARRAYSIZE(Command), L"\"%s\" ServiceProcessIsolation service %lu %lu", Path, Owner, Case);
    StringCchPrintfW(ReleaseName, ARRAYSIZE(ReleaseName), L"Global\\%sRelease", Names[0]);
    Release = CreateEventW(NULL, TRUE, FALSE, ReleaseName);
    ok(Release != NULL, "CreateEventW(release) failed: %lu\n", GetLastError());
    if (!Release)
        return;

    for (Index = 0; Index < 2; ++Index)
    {
        StringCchPrintfW(ReadyName, ARRAYSIZE(ReadyName), L"Global\\%sReady", Names[Index]);
        StringCchPrintfW(TypeName, ARRAYSIZE(TypeName), L"%lu", Types[Index]);
        Ready = CreateEventW(NULL, TRUE, FALSE, ReadyName);
        ok(Ready != NULL, "CreateEventW(ready) failed: %lu\n", GetLastError());
        if (!Ready)
            break;
        Services[Index] = CreateServiceW(Manager, Names[Index], NULL, SERVICE_START | SERVICE_QUERY_STATUS | DELETE,
                                         Types[Index], SERVICE_DEMAND_START, SERVICE_ERROR_NORMAL, Command,
                                         NULL, NULL, NULL, NULL, NULL);
        ok(Services[Index] != NULL, "CreateServiceW(%lu, %lu) failed: %lu\n", Case, Index, GetLastError());
        if (!Services[Index])
            break;
        Ret = StartServiceW(Services[Index], ARRAYSIZE(Args), Args);
        ok(Ret, "StartServiceW(%lu, %lu) failed: %lu\n", Case, Index, GetLastError());
        if (!Ret)
            break;
        WaitForSingleObject(Ready, INFINITE);
        CloseHandle(Ready);
        Ready = NULL;
        Ret = QueryServiceStatusEx(Services[Index], SC_STATUS_PROCESS_INFO, (BYTE *)&Status, sizeof(Status), &Size);
        ok(Ret, "QueryServiceStatusEx(%lu, %lu) failed: %lu\n", Case, Index, GetLastError());
        if (!Ret)
            break;
        ok(Status.dwCurrentState == SERVICE_RUNNING, "service %lu, %lu state %lu\n", Case, Index, Status.dwCurrentState);
        ok(Status.dwProcessId != 0, "service %lu, %lu has no process\n", Case, Index);
        Pids[Index] = Status.dwProcessId;
    }
    if (Pids[0] && Pids[1])
        ok((Pids[0] == Pids[1]) == Shared, "service types %#lx and %#lx ran in processes %lu and %lu\n",
           FirstType, SecondType, Pids[0], Pids[1]);

    SetEvent(Release);
    if (Ready)
        CloseHandle(Ready);
    for (Index = 0; Index < 2; ++Index)
    {
        if (Services[Index])
        {
            ok(DeleteService(Services[Index]), "DeleteService(%lu, %lu) failed: %lu\n", Case, Index, GetLastError());
            CloseServiceHandle(Services[Index]);
        }
    }
    CloseHandle(Release);
}

START_TEST(ServiceProcessIsolation)
{
    WCHAR Names[2][80], Path[MAX_PATH];
    SERVICE_TABLE_ENTRYW Table[] = { { Names[0], ServiceMain }, { Names[1], ServiceMain }, { NULL, NULL } };
    char **Argv;
    SC_HANDLE Manager;
    DWORD Owner = GetCurrentProcessId(), Length;

    if (winetest_get_mainargs(&Argv) == 5 && !strcmp(Argv[2], "service"))
    {
        MakeNames(Names, strtoul(Argv[3], NULL, 10), strtoul(Argv[4], NULL, 10));
        StartServiceCtrlDispatcherW(Table);
        return;
    }

    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT | SC_MANAGER_CREATE_SERVICE);
    if (!Manager)
    {
        skip("Cannot create test services: %lu\n", GetLastError());
        return;
    }
    Length = GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    ok(Length && Length < ARRAYSIZE(Path), "Cannot get the test executable path: %lu\n", GetLastError());
    if (Length && Length < ARRAYSIZE(Path))
    {
        CheckPair(Manager, Path, Owner, 0, SERVICE_WIN32_OWN_PROCESS, SERVICE_WIN32_OWN_PROCESS);
        CheckPair(Manager, Path, Owner, 1, SERVICE_WIN32_OWN_PROCESS, SERVICE_WIN32_SHARE_PROCESS);
        CheckPair(Manager, Path, Owner, 2, SERVICE_WIN32_SHARE_PROCESS, SERVICE_WIN32_OWN_PROCESS);
        CheckPair(Manager, Path, Owner, 3, SERVICE_WIN32_SHARE_PROCESS, SERVICE_WIN32_SHARE_PROCESS);
    }
    CloseServiceHandle(Manager);
}
