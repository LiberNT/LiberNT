/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a driver with an AddDevice routine cannot be stopped through its service
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <kmt_test.h>
#include <winreg.h>
#include <winsvc.h>
#include <strsafe.h>

static VOID TestStop(SC_HANDLE Manager, PCWSTR DriverPath, ULONGLONG Run, BOOL Pnp)
{
    WCHAR Name[64], KeyName[128];
    SC_HANDLE Service;
    SERVICE_STATUS Status;
    DWORD Error, Value, Size;
    BOOL Success;
    HKEY Key;

    StringCbPrintfW(Name, sizeof(Name), L"KmtestStop%ls%I64x", Pnp ? L"Pnp" : L"Legacy", Run);
    StringCbPrintfW(KeyName, sizeof(KeyName), L"SYSTEM\\CurrentControlSet\\Services\\%ls", Name);

    Service = CreateServiceW(Manager, Name, NULL, SERVICE_ALL_ACCESS, SERVICE_KERNEL_DRIVER, SERVICE_DEMAND_START,
                             SERVICE_ERROR_IGNORE, DriverPath, NULL, NULL, NULL, NULL, NULL);
    ok(Service != NULL, "CreateService(%ls) failed: %lu\n", Name, GetLastError());
    if (!Service)
        return;

    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, KeyName, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &Key);
    ok_eq_ulong(Error, (ULONG)ERROR_SUCCESS);
    if (Error != ERROR_SUCCESS)
        goto Cleanup;
    Value = Pnp;
    Error = RegSetValueExW(Key, L"Pnp", 0, REG_DWORD, (const BYTE *)&Value, sizeof(Value));
    ok_eq_ulong(Error, (ULONG)ERROR_SUCCESS);

    Success = StartServiceW(Service, 0, NULL);
    ok(Success, "StartService(%ls) failed: %lu\n", Name, GetLastError());
    if (Success)
    {
        SetLastError(ERROR_SUCCESS);
        Success = ControlService(Service, SERVICE_CONTROL_STOP, &Status);
        Error = GetLastError();
        ok(Success == !Pnp, "ControlService(%ls) returned %d\n", Name, Success);
        if (Pnp)
            ok_eq_ulong(Error, (ULONG)ERROR_INVALID_SERVICE_CONTROL);

        Size = sizeof(Value);
        Error = RegQueryValueExW(Key, L"Unloaded", NULL, NULL, (BYTE *)&Value, &Size);
        ok_eq_ulong(Error, (ULONG)(Pnp ? ERROR_FILE_NOT_FOUND : ERROR_SUCCESS));

        ok(QueryServiceStatus(Service, &Status), "QueryServiceStatus(%ls) failed: %lu\n", Name, GetLastError());
        ok_eq_ulong(Status.dwCurrentState, (ULONG)(Pnp ? SERVICE_RUNNING : SERVICE_STOPPED));
    }
    RegCloseKey(Key);

Cleanup:
    ok(DeleteService(Service), "DeleteService(%ls) failed: %lu\n", Name, GetLastError());
    CloseServiceHandle(Service);
}

START_TEST(IoStopPnpDriver)
{
    WCHAR Source[MAX_PATH], Copy[MAX_PATH], Directory[MAX_PATH];
    ULARGE_INTEGER Run;
    FILETIME Time;
    SC_HANDLE Manager;
    PWSTR Filename;
    DWORD Length;
    BOOL Success;

    Length = GetModuleFileNameW(NULL, Directory, RTL_NUMBER_OF(Directory));
    Filename = (Length && Length < RTL_NUMBER_OF(Directory)) ? wcsrchr(Directory, L'\\') : NULL;
    ok(Filename != NULL, "Cannot locate kmtest.exe: %lu\n", GetLastError());
    if (!Filename)
        return;
    *Filename = UNICODE_NULL;

    /* A driver that cannot be stopped stays loaded, so every run has a file and services of its own */
    GetSystemTimeAsFileTime(&Time);
    Run.LowPart = Time.dwLowDateTime;
    Run.HighPart = Time.dwHighDateTime;
    Success = SUCCEEDED(StringCbPrintfW(Source, sizeof(Source), L"%ls\\iostoppnpdriver_drv.sys", Directory)) &&
              SUCCEEDED(StringCbPrintfW(Copy, sizeof(Copy), L"%ls\\iostop%I64x.sys", Directory, Run.QuadPart));
    ok(Success, "The path of the driver is too long\n");
    if (!Success)
        return;
    Success = CopyFileW(Source, Copy, TRUE);
    ok(Success, "Copying the driver failed: %lu\n", GetLastError());
    if (!Success)
        return;

    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT | SC_MANAGER_CREATE_SERVICE);
    ok(Manager != NULL, "OpenSCManager failed: %lu\n", GetLastError());
    if (Manager)
    {
        TestStop(Manager, Copy, Run.QuadPart, FALSE);
        TestStop(Manager, Copy, Run.QuadPart, TRUE);
        CloseServiceHandle(Manager);
    }
    if (!DeleteFileW(Copy))
        ok(MoveFileExW(Copy, NULL, MOVEFILE_DELAY_UNTIL_REBOOT), "Marking the copy for deletion failed: %lu\n",
           GetLastError());
}
