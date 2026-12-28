/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the Local Session Manager service cannot be stopped while the system runs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winsvc.h>

START_TEST(LsmService)
{
    SERVICE_STATUS Status;
    SC_HANDLE Manager;
    SC_HANDLE Service;
    BOOL Result;

    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    ok(Manager != NULL, "OpenSCManagerW failed: %lu\n", GetLastError());
    if (!Manager)
        return;

    Service = OpenServiceW(Manager, L"LSM", SERVICE_QUERY_STATUS);
    ok(Service != NULL, "OpenServiceW failed: %lu\n", GetLastError());
    if (!Service)
    {
        CloseServiceHandle(Manager);
        return;
    }

    Result = QueryServiceStatus(Service, &Status);
    ok(Result, "QueryServiceStatus failed: %lu\n", GetLastError());
    ok_eq_ulong(Status.dwCurrentState, SERVICE_RUNNING);
    ok_eq_ulong(Status.dwControlsAccepted &
                    (SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_PAUSE_CONTINUE | SERVICE_ACCEPT_SHUTDOWN), 0UL);
    trace("controls accepted 0x%lx\n", Status.dwControlsAccepted);
    CloseServiceHandle(Service);

    Service = OpenServiceW(Manager, L"LSM", SERVICE_QUERY_STATUS | SERVICE_STOP);
    if (!Service)
    {
        ok_eq_ulong(GetLastError(), ERROR_ACCESS_DENIED);
        skip("No SERVICE_STOP access to LSM\n");
    }
    else if (!(Status.dwControlsAccepted & SERVICE_ACCEPT_STOP))
    {
        SetLastError(0xdeadbeef);
        Result = ControlService(Service, SERVICE_CONTROL_STOP, &Status);
        ok(!Result, "ControlService stopped LSM\n");
        ok_eq_ulong(GetLastError(), ERROR_INVALID_SERVICE_CONTROL);
        ok_eq_ulong(Status.dwCurrentState, SERVICE_RUNNING);
    }
    if (Service)
        CloseServiceHandle(Service);
    CloseServiceHandle(Manager);
}
