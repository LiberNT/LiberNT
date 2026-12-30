/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Driver service status after a failed start and a retry
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winsvc.h>
#include <strsafe.h>

static void
CheckStatus(SC_HANDLE Service, const char *Step, DWORD State, DWORD ExitCode)
{
    SERVICE_STATUS Status;
    SERVICE_STATUS_PROCESS Extended;
    DWORD Needed;
    BOOL Result;

    memset(&Status, 0xcc, sizeof(Status));
    Result = QueryServiceStatus(Service, &Status);
    ok(Result, "%s: QueryServiceStatus failed, error %lu\n", Step, GetLastError());
    if (!Result)
        return;

    ok(Status.dwServiceType == SERVICE_KERNEL_DRIVER, "%s: type %#lx\n", Step, Status.dwServiceType);
    ok(Status.dwCurrentState == State, "%s: state %lu, expected %lu\n", Step, Status.dwCurrentState, State);
    ok(Status.dwControlsAccepted == (State == SERVICE_RUNNING ? SERVICE_ACCEPT_STOP : 0),
       "%s: controls %#lx\n", Step, Status.dwControlsAccepted);
    ok(Status.dwWin32ExitCode == ExitCode, "%s: exit code %lu, expected %lu\n", Step, Status.dwWin32ExitCode, ExitCode);
    ok(Status.dwServiceSpecificExitCode == 0, "%s: specific exit code %lu\n", Step, Status.dwServiceSpecificExitCode);
    ok(Status.dwCheckPoint == 0, "%s: checkpoint %lu\n", Step, Status.dwCheckPoint);
    ok(Status.dwWaitHint == 0, "%s: wait hint %lu\n", Step, Status.dwWaitHint);

    Result = QueryServiceStatusEx(Service, SC_STATUS_PROCESS_INFO, (BYTE *)&Extended, sizeof(Extended), &Needed);
    ok(Result, "%s: QueryServiceStatusEx failed, error %lu\n", Step, GetLastError());
    if (Result)
    {
        ok(!memcmp(&Status, &Extended, sizeof(Status)), "%s: different extended status, exit %lu\n", Step, Extended.dwWin32ExitCode);
        ok(Extended.dwProcessId == 0, "%s: process %lu\n", Step, Extended.dwProcessId);
    }
}

static void
CheckFailure(SC_HANDLE Service, const char *Step, DWORD StartError, DWORD ExitCode)
{
    BOOL Result = StartServiceW(Service, 0, NULL);
    DWORD Error = GetLastError();

    ok(!Result, "%s: start succeeded\n", Step);
    ok(Error == StartError, "%s: start error %lu, expected %lu\n", Step, Error, StartError);
    CheckStatus(Service, Step, SERVICE_STOPPED, ExitCode);
}

static SC_HANDLE
CreateDriver(SC_HANDLE Manager, PCWSTR Name, PCWSTR Path, DWORD Start)
{
    SC_HANDLE Service;

    Service = CreateServiceW(Manager, Name, NULL, SERVICE_ALL_ACCESS, SERVICE_KERNEL_DRIVER, Start,
                             SERVICE_ERROR_NORMAL, Path, NULL, NULL, NULL, NULL, NULL);
    ok(Service != NULL, "CreateServiceW(%S) failed, error %lu\n", Name, GetLastError());
    return Service;
}

static void
RemoveDriver(SC_HANDLE Service)
{
    ok(DeleteService(Service), "DeleteService failed, error %lu\n", GetLastError());
    CloseServiceHandle(Service);
}

static void
CheckSuccessfulRetry(SC_HANDLE Service, PCWSTR MissingPath)
{
    WCHAR Path[MAX_PATH];
    PWSTR Name;
    DWORD Length, Error;
    SERVICE_STATUS Status;
    BOOL Result;

    Length = GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    ok(Length && Length < ARRAYSIZE(Path), "GetModuleFileNameW returned %lu\n", Length);
    if (!Length || Length >= ARRAYSIZE(Path))
        return;
    Name = wcsrchr(Path, L'\\');
    if (!Name ||
        FAILED(StringCchCopyW(Name + 1, ARRAYSIZE(Path) - (Name + 1 - Path), L"MmUnload_drv.sys")) ||
        GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES)
    {
        skip("MmUnload_drv.sys is needed for the successful retry\n");
        return;
    }
    Result = ChangeServiceConfigW(Service, SERVICE_NO_CHANGE, SERVICE_NO_CHANGE, SERVICE_NO_CHANGE,
                                  Path, NULL, NULL, NULL, NULL, NULL, NULL);
    ok(Result, "ChangeServiceConfigW failed, error %lu\n", GetLastError());
    if (!Result)
        return;
    CheckStatus(Service, "after configuration", SERVICE_STOPPED, ERROR_FILE_NOT_FOUND);
    Result = StartServiceW(Service, 0, NULL);
    ok(Result, "StartServiceW failed, error %lu\n", GetLastError());
    if (!Result)
        return;
    CheckStatus(Service, "started", SERVICE_RUNNING, ERROR_SUCCESS);
    Result = StartServiceW(Service, 0, NULL);
    Error = GetLastError();
    ok(!Result && Error == ERROR_SERVICE_ALREADY_RUNNING, "Repeated start returned %d, error %lu\n", Result, Error);
    CheckStatus(Service, "already running", SERVICE_RUNNING, ERROR_SUCCESS);

    Result = ControlService(Service, SERVICE_CONTROL_STOP, &Status);
    ok(Result, "ControlService failed, error %lu\n", GetLastError());
    if (!Result)
        return;
    CheckStatus(Service, "stopped", SERVICE_STOPPED, ERROR_SUCCESS);

    Result = ChangeServiceConfigW(Service, SERVICE_NO_CHANGE, SERVICE_NO_CHANGE, SERVICE_NO_CHANGE,
                                  MissingPath, NULL, NULL, NULL, NULL, NULL, NULL);
    ok(Result, "Restoring the missing image failed, error %lu\n", GetLastError());
    if (Result)
        CheckFailure(Service, "after stop", ERROR_FILE_NOT_FOUND, ERROR_SUCCESS);
}

static void
CheckInvalidImage(SC_HANDLE Manager, SC_HANDLE Service, PCWSTR Path)
{
    static const BYTE Data[4096] = { 't', 'e', 's', 't' };
    SC_HANDLE Other = NULL;
    HANDLE File;
    DWORD Written;
    BOOL Result;

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed, error %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;

    Result = WriteFile(File, Data, sizeof(Data), &Written, NULL);
    ok(Result && Written == sizeof(Data), "WriteFile failed, error %lu\n", GetLastError());
    CloseHandle(File);
    if (Result && Written == sizeof(Data))
    {
        CheckFailure(Service, "non-image retry", ERROR_BAD_EXE_FORMAT, ERROR_FILE_NOT_FOUND);
        Other = CreateDriver(Manager, L"LntStatusBadImage", Path, SERVICE_DEMAND_START);
        if (Other)
            CheckFailure(Other, "non-image", ERROR_BAD_EXE_FORMAT, ERROR_BAD_EXE_FORMAT);
    }

    Result = DeleteFileW(Path);
    ok(Result, "DeleteFileW failed, error %lu\n", GetLastError());
    if (Other)
    {
        if (Result)
            CheckFailure(Other, "missing retry", ERROR_FILE_NOT_FOUND, ERROR_BAD_EXE_FORMAT);
        RemoveDriver(Other);
    }
    if (Result)
        CheckSuccessfulRetry(Service, Path);
}

START_TEST(ServiceDriverStatus)
{
    WCHAR Directory[MAX_PATH], Path[MAX_PATH];
    SC_HANDLE Manager, Service;
    DWORD Length;
    BOOL Result;

    Length = GetSystemDirectoryW(Directory, ARRAYSIZE(Directory));
    ok(Length && Length < ARRAYSIZE(Directory), "GetSystemDirectoryW returned %lu\n", Length);
    if (!Length || Length >= ARRAYSIZE(Directory))
        return;
    Result = GetTempFileNameW(Directory, L"scm", 0, Path) != 0;
    ok(Result, "GetTempFileNameW failed, error %lu\n", GetLastError());
    if (!Result)
        return;
    Result = DeleteFileW(Path);
    ok(Result, "DeleteFileW failed, error %lu\n", GetLastError());
    if (!Result)
        return;

    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CREATE_SERVICE);
    ok(Manager != NULL, "OpenSCManagerW failed, error %lu\n", GetLastError());
    if (!Manager)
        return;
    Service = CreateDriver(Manager, L"LntStatusDisabled", Path, SERVICE_DISABLED);
    if (Service)
    {
        CheckFailure(Service, "disabled", ERROR_SERVICE_DISABLED, ERROR_SERVICE_NEVER_STARTED);
        RemoveDriver(Service);
    }

    Service = CreateDriver(Manager, L"LntStatusRetry", Path, SERVICE_DEMAND_START);
    if (Service)
    {
        CheckStatus(Service, "initial", SERVICE_STOPPED, ERROR_SERVICE_NEVER_STARTED);
        CheckFailure(Service, "missing", ERROR_FILE_NOT_FOUND, ERROR_FILE_NOT_FOUND);
        CheckInvalidImage(Manager, Service, Path);
        RemoveDriver(Service);
    }
    CloseServiceHandle(Manager);
}
