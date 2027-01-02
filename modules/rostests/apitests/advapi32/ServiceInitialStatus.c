/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the status of a service that was created and never started
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winsvc.h>

static void
TestZeroAccess(SC_HANDLE Manager)
{
    static const WCHAR Name[] = L"LntZeroAccess";
    SC_HANDLE Service;
    SERVICE_STATUS Status;
    BOOL Result;

    Service = CreateServiceW(Manager, Name, NULL, 0, SERVICE_WIN32_OWN_PROCESS, SERVICE_DISABLED,
                             SERVICE_ERROR_NORMAL, L"C:\\LntInitialStatus.exe", NULL, NULL, NULL, NULL, NULL);
    ok(Service != NULL, "CreateServiceW with zero access failed, error %lu\n", GetLastError());
    if (!Service)
        return;

    SetLastError(0xdeadbeef);
    Result = QueryServiceStatus(Service, &Status);
    ok(!Result, "A handle with no rights could query status\n");
    ok(GetLastError() == ERROR_ACCESS_DENIED, "QueryServiceStatus error %lu\n", GetLastError());

    SetLastError(0xdeadbeef);
    Result = DeleteService(Service);
    ok(!Result, "A handle with no rights could delete the service\n");
    ok(GetLastError() == ERROR_ACCESS_DENIED, "DeleteService error %lu\n", GetLastError());
    ok(CloseServiceHandle(Service), "CloseServiceHandle failed, error %lu\n", GetLastError());

    SetLastError(0xdeadbeef);
    Service = OpenServiceW(Manager, Name, 0);
    ok(!Service, "OpenServiceW with zero access succeeded\n");
    ok(GetLastError() == ERROR_ACCESS_DENIED, "OpenServiceW error %lu\n", GetLastError());
    if (Service)
        CloseServiceHandle(Service);

    Service = OpenServiceW(Manager, Name, DELETE);
    ok(Service != NULL, "OpenServiceW for deletion failed, error %lu\n", GetLastError());
    if (Service)
    {
        ok(DeleteService(Service), "DeleteService failed, error %lu\n", GetLastError());
        CloseServiceHandle(Service);
    }
}

START_TEST(ServiceInitialStatus)
{
    static const struct
    {
        DWORD Type;
        DWORD Start;
    } Tests[] =
    {
        { SERVICE_WIN32_OWN_PROCESS, SERVICE_AUTO_START },
        { SERVICE_WIN32_OWN_PROCESS, SERVICE_DEMAND_START },
        { SERVICE_WIN32_OWN_PROCESS, SERVICE_DISABLED },
        { SERVICE_WIN32_SHARE_PROCESS, SERVICE_DISABLED },
        { SERVICE_KERNEL_DRIVER, SERVICE_DEMAND_START },
        { SERVICE_KERNEL_DRIVER, SERVICE_DISABLED }
    };
    SERVICE_STATUS_PROCESS Status;
    SC_HANDLE Manager, Service;
    WCHAR Name[32];
    DWORD Needed;
    ULONG i;

    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_ALL_ACCESS);
    ok(Manager != NULL, "OpenSCManagerW failed, error %lu\n", GetLastError());
    if (!Manager)
        return;
    TestZeroAccess(Manager);
    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        swprintf(Name, ARRAYSIZE(Name), L"LntInitialStatus%lu", i);
        Service = CreateServiceW(Manager, Name, Name, SERVICE_ALL_ACCESS, Tests[i].Type, Tests[i].Start,
                                 SERVICE_ERROR_NORMAL, L"C:\\LntInitialStatus.exe", NULL, NULL, NULL, NULL, NULL);
        ok(Service != NULL, "%lu: CreateServiceW failed, error %lu\n", i, GetLastError());
        if (!Service)
            continue;
        memset(&Status, 0xcc, sizeof(Status));
        ok(QueryServiceStatusEx(Service, SC_STATUS_PROCESS_INFO, (BYTE *)&Status, sizeof(Status), &Needed),
           "%lu: QueryServiceStatusEx failed, error %lu\n", i, GetLastError());
        ok(Status.dwServiceType == Tests[i].Type, "%lu: type 0x%lx\n", i, Status.dwServiceType);
        ok(Status.dwCurrentState == SERVICE_STOPPED, "%lu: state %lu\n", i, Status.dwCurrentState);
        ok(Status.dwControlsAccepted == 0, "%lu: controls 0x%lx\n", i, Status.dwControlsAccepted);
        ok(Status.dwWin32ExitCode == ERROR_SERVICE_NEVER_STARTED, "%lu: exit code %lu\n", i, Status.dwWin32ExitCode);
        ok(Status.dwServiceSpecificExitCode == 0, "%lu: specific exit code %lu\n", i,
           Status.dwServiceSpecificExitCode);
        ok(Status.dwCheckPoint == 0, "%lu: check point %lu\n", i, Status.dwCheckPoint);
        ok(Status.dwWaitHint == 0, "%lu: wait hint %lu\n", i, Status.dwWaitHint);
        ok(Status.dwProcessId == 0, "%lu: process %lu\n", i, Status.dwProcessId);
        ok(Status.dwServiceFlags == 0, "%lu: flags 0x%lx\n", i, Status.dwServiceFlags);
        ok(DeleteService(Service), "%lu: DeleteService failed, error %lu\n", i, GetLastError());
        CloseServiceHandle(Service);
    }
    CloseServiceHandle(Manager);
}
