/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Filter engine service state test, user-mode part
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>
#include <winsvc.h>

#include "wfp_state.h"

typedef DWORD (WINAPI *PNOTIFY_SERVICE_STATUS_CHANGE)(SC_HANDLE, DWORD, PSERVICE_NOTIFYW);

static PNOTIFY_SERVICE_STATUS_CHANGE pNotifyServiceStatusChangeW;
static WFPSTATE_REPORT Report;

static
VOID
CALLBACK
ServiceNotified(
    _In_ PVOID Parameter)
{
    PSERVICE_NOTIFYW Notify = Parameter;

    *(PBOOL)Notify->pContext = TRUE;
}

static
BOOL
WaitForService(
    _In_ SC_HANDLE Service,
    _In_ DWORD Mask)
{
    static SERVICE_NOTIFYW Notify;
    static BOOL Notified;
    DWORD Error;

    Notified = FALSE;
    ZeroMemory(&Notify, sizeof(Notify));
    Notify.dwVersion = SERVICE_NOTIFY_STATUS_CHANGE;
    Notify.pfnNotifyCallback = ServiceNotified;
    Notify.pContext = &Notified;
    Error = pNotifyServiceStatusChangeW(Service, Mask, &Notify);
    ok_eq_int(Error, ERROR_SUCCESS);
    if (Error != ERROR_SUCCESS)
        return FALSE;
    while (!Notified && SleepEx(10000, TRUE) == WAIT_IO_COMPLETION)
        continue;
    ok(Notified, "Service state 0x%lx was not reached\n", Mask);
    if (!Notified)
        return FALSE;
    ok_eq_int(Notify.dwNotificationStatus, ERROR_SUCCESS);
    return Notify.dwNotificationStatus == ERROR_SUCCESS;
}

static
BOOL
StopAndWait(
    _In_ SC_HANDLE Service)
{
    SERVICE_STATUS Status;

    if (!ControlService(Service, SERVICE_CONTROL_STOP, &Status) && GetLastError() != ERROR_SERVICE_NOT_ACTIVE)
        return FALSE;
    return WaitForService(Service, SERVICE_NOTIFY_STOPPED);
}

static
BOOL
StartAndWait(
    _In_ SC_HANDLE Service)
{
    if (!StartServiceW(Service, 0, NULL) && GetLastError() != ERROR_SERVICE_ALREADY_RUNNING)
        return FALSE;
    return WaitForService(Service, SERVICE_NOTIFY_RUNNING);
}

static
VOID
Send(
    _In_ DWORD ControlCode)
{
    DWORD Length = sizeof(Report);
    DWORD Error;

    Error = KmtSendBufferToDriver(ControlCode, &Report, sizeof(Report), &Length);
    ok_eq_int(Error, ERROR_SUCCESS);
    ok_eq_int(Length, sizeof(Report));
}

static
VOID
CheckChanges(
    _In_ const ULONG *Expected,
    _In_ ULONG Count)
{
    ULONG Index;

    ok_eq_ulong(Report.Count, Count);
    for (Index = 0; Index < min(Report.Count, WFPSTATE_MAX_CHANGES); Index++)
    {
        trace("Change %lu: state %lu\n", Index, Report.Changes[Index]);
        if (Index < Count)
            ok_eq_ulong(Report.Changes[Index], Expected[Index]);
    }
    ok_eq_ulong(Report.WrongContext, 0UL);
    ok_eq_ulong(Report.WrongIrql, 0UL);
    ok_eq_ulong(Report.Mismatched, 0UL);
}

static
VOID
TestTransitions(
    _In_ SC_HANDLE Service)
{
    static const ULONG Changes[] = { 2, 0, 1, 3 };

    ok(StopAndWait(Service), "Stop failed, error %lu\n", GetLastError());
    Send(IOCTL_WFPSTATE_QUERY);
    ok_eq_ulong(Report.Current, 0UL);
    CheckChanges(Changes, 2);

    ok(StartAndWait(Service), "Start failed, error %lu\n", GetLastError());
    Send(IOCTL_WFPSTATE_QUERY);
    ok_eq_ulong(Report.Current, 3UL);
    CheckChanges(Changes, 4);

    Send(IOCTL_WFPSTATE_UNSUBSCRIBE);
    ok(StopAndWait(Service), "Stop failed, error %lu\n", GetLastError());
    ok(StartAndWait(Service), "Start failed, error %lu\n", GetLastError());
    Send(IOCTL_WFPSTATE_QUERY);
    ok_eq_ulong(Report.Current, 3UL);
    CheckChanges(Changes, 4);
}

START_TEST(WfpState)
{
    static BYTE Buffer[16384];
    LPENUM_SERVICE_STATUSW Dependents = (LPENUM_SERVICE_STATUSW)Buffer;
    SC_HANDLE Manager, Service, Control, Dependent;
    DWORD Needed, Count = 0, Index, Error;
    BOOL Stopped;

    pNotifyServiceStatusChangeW = (PNOTIFY_SERVICE_STATUS_CHANGE)GetProcAddress(GetModuleHandleW(L"sechost.dll"),
                                                                                "NotifyServiceStatusChangeW");
    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    Service = Manager ? OpenServiceW(Manager, L"BFE", SERVICE_START | SERVICE_QUERY_STATUS |
                                                      SERVICE_ENUMERATE_DEPENDENTS) : NULL;
    ok(Service != NULL, "The BFE service cannot be opened, error %lu\n", GetLastError());
    if (skip(pNotifyServiceStatusChangeW != NULL && Service != NULL && StartAndWait(Service),
             "The BFE service is not running, error %lu\n", GetLastError()))
    {
        if (Service)
            CloseServiceHandle(Service);
        if (Manager)
            CloseServiceHandle(Manager);
        return;
    }

    Error = KmtLoadAndOpenDriver(L"WfpState", FALSE);
    ok_eq_int(Error, ERROR_SUCCESS);
    if (Error == ERROR_SUCCESS)
    {
        Send(IOCTL_WFPSTATE_SUBSCRIBE);
        ok_eq_ulong(Report.Current, 3UL);
        CheckChanges(NULL, 0);

        ok(EnumDependentServicesW(Service, SERVICE_ACTIVE, Dependents, sizeof(Buffer), &Needed, &Count),
           "EnumDependentServices failed, error %lu\n", GetLastError());
        Control = OpenServiceW(Manager, L"BFE", SERVICE_START | SERVICE_STOP | SERVICE_QUERY_STATUS);
        Stopped = Control != NULL;
        for (Index = 0; Index < Count && Stopped; Index++)
        {
            Dependent = OpenServiceW(Manager, Dependents[Index].lpServiceName, SERVICE_STOP | SERVICE_QUERY_STATUS);
            Stopped = Dependent != NULL && StopAndWait(Dependent);
            if (Dependent != NULL)
                CloseServiceHandle(Dependent);
        }
        if (!skip(Stopped, "The BFE service cannot be stopped, error %lu\n", GetLastError()))
            TestTransitions(Control);
        if (Control != NULL)
            CloseServiceHandle(Control);

        while (Index-- > 0)
        {
            Dependent = OpenServiceW(Manager, Dependents[Index].lpServiceName, SERVICE_START);
            if (Dependent != NULL)
            {
                StartServiceW(Dependent, 0, NULL);
                CloseServiceHandle(Dependent);
            }
        }

        Send(IOCTL_WFPSTATE_UNSUBSCRIBE);
        KmtCloseDriver();
        KmtUnloadDriver();
    }
    CloseServiceHandle(Service);
    CloseServiceHandle(Manager);
}
