/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test WaitServiceState and service change subscriptions
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

typedef DWORD (WINAPI *PWAITSERVICESTATE)(SC_HANDLE, DWORD, DWORD, HANDLE);
typedef DWORD (WINAPI *PSUBSCRIBE)(SC_HANDLE, SC_EVENT_TYPE, PSC_NOTIFICATION_CALLBACK, PVOID, PSC_NOTIFICATION_REGISTRATION *);
typedef void (WINAPI *PUNSUBSCRIBE)(PSC_NOTIFICATION_REGISTRATION);

#define TEST_SERVICE L"LiberNTSubscribeTest"

static LONG Callbacks;
static DWORD LastNotify;
static HANDLE CallbackEvent;

static SERVICE_NOTIFYW DatabaseNotify;
static LONG DatabaseCalls;

static void CALLBACK
DatabaseNotifyCallback(PVOID Parameter)
{
    ok(Parameter == &DatabaseNotify, "notify buffer %p\n", Parameter);
    InterlockedIncrement(&DatabaseCalls);
}

static BOOL
WaitDatabaseNotify(SC_HANDLE Manager, DWORD Mask, SC_HANDLE *Created, BOOL Delete)
{
    DWORD Status, Index;

    ZeroMemory(&DatabaseNotify, sizeof(DatabaseNotify));
    DatabaseNotify.dwVersion = SERVICE_NOTIFY_STATUS_CHANGE;
    DatabaseNotify.pfnNotifyCallback = DatabaseNotifyCallback;
    DatabaseCalls = 0;
    Status = NotifyServiceStatusChangeW(Manager, Mask, &DatabaseNotify);
    ok(Status == ERROR_SUCCESS, "NotifyServiceStatusChangeW(SCM, 0x%lx): %lu\n", Mask, Status);
    if (Status != ERROR_SUCCESS)
        return FALSE;
    if (Delete)
    {
        ok(DeleteService(*Created), "DeleteService failed: %lu\n", GetLastError());
        CloseServiceHandle(*Created);
        *Created = NULL;
    }
    else
    {
        *Created = CreateServiceW(Manager, TEST_SERVICE, TEST_SERVICE, DELETE, SERVICE_WIN32_OWN_PROCESS,
                                  SERVICE_DEMAND_START, SERVICE_ERROR_IGNORE, L"C:\\Windows\\System32\\svchost.exe",
                                  NULL, NULL, NULL, NULL, NULL);
        ok(*Created != NULL, "CreateServiceW failed: %lu\n", GetLastError());
    }
    for (Index = 0; Index < 100 && !DatabaseCalls; Index++)
        SleepEx(100, TRUE);
    ok(DatabaseCalls == 1, "%ld notifications for mask 0x%lx\n", DatabaseCalls, Mask);
    return DatabaseCalls == 1;
}

static void
TestDatabaseNotify(void)
{
    SC_HANDLE Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CREATE_SERVICE | SC_MANAGER_ENUMERATE_SERVICE);
    SC_HANDLE Created = NULL;

    if (!Manager)
    {
        skip("opening the SCM for service creation failed: %lu\n", GetLastError());
        return;
    }
    if (WaitDatabaseNotify(Manager, SERVICE_NOTIFY_CREATED, &Created, FALSE))
    {
        ok(DatabaseNotify.dwNotificationStatus == ERROR_SUCCESS, "status %lu\n", DatabaseNotify.dwNotificationStatus);
        ok(DatabaseNotify.dwNotificationTriggered == SERVICE_NOTIFY_CREATED, "triggered 0x%lx\n", DatabaseNotify.dwNotificationTriggered);
        ok(DatabaseNotify.pszServiceNames && !lstrcmpiW(DatabaseNotify.pszServiceNames, L"/" TEST_SERVICE),
           "created names %ls\n", DatabaseNotify.pszServiceNames ? DatabaseNotify.pszServiceNames : L"(null)");
        if (DatabaseNotify.pszServiceNames)
        {
            ok(DatabaseNotify.pszServiceNames[lstrlenW(DatabaseNotify.pszServiceNames) + 1] == 0, "names are not a multi-string\n");
            LocalFree(DatabaseNotify.pszServiceNames);
        }
    }
    if (Created && WaitDatabaseNotify(Manager, SERVICE_NOTIFY_DELETED, &Created, TRUE))
    {
        ok(DatabaseNotify.dwNotificationTriggered == SERVICE_NOTIFY_DELETED, "triggered 0x%lx\n", DatabaseNotify.dwNotificationTriggered);
        ok(DatabaseNotify.pszServiceNames && !lstrcmpiW(DatabaseNotify.pszServiceNames, TEST_SERVICE),
           "deleted names %ls\n", DatabaseNotify.pszServiceNames ? DatabaseNotify.pszServiceNames : L"(null)");
        if (DatabaseNotify.pszServiceNames)
            LocalFree(DatabaseNotify.pszServiceNames);
    }
    if (Created)
    {
        DeleteService(Created);
        CloseServiceHandle(Created);
    }
    CloseServiceHandle(Manager);
}

static void CALLBACK
NotificationCallback(DWORD Notify, PVOID Context)
{
    LastNotify = Notify;
    InterlockedIncrement(&Callbacks);
    if (Context == (PVOID)1) SetEvent(CallbackEvent);
}

START_TEST(ServiceWait)
{
    HMODULE Sechost = LoadLibraryW(L"sechost.dll");
    PWAITSERVICESTATE Wait = (PWAITSERVICESTATE)GetProcAddress(Sechost, "WaitServiceState");
    PSUBSCRIBE Subscribe = (PSUBSCRIBE)GetProcAddress(Sechost, "SubscribeServiceChangeNotifications");
    PUNSUBSCRIBE Unsubscribe = (PUNSUBSCRIBE)GetProcAddress(Sechost, "UnsubscribeServiceChangeNotifications");
    PSC_NOTIFICATION_REGISTRATION Sub = NULL;
    SC_HANDLE Scm, Service, Created;
    HANDLE Cancel;
    DWORD Status;

    ok(Wait && Subscribe && Unsubscribe, "the exports are missing: %p %p %p\n", Wait, Subscribe, Unsubscribe);
    if (!Wait || !Subscribe || !Unsubscribe) return;

    Scm = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT | SC_MANAGER_ENUMERATE_SERVICE);
    ok(Scm != NULL, "OpenSCManagerW failed: %lu\n", GetLastError());
    if (!Scm) return;
    Service = OpenServiceW(Scm, L"RpcSs", SERVICE_QUERY_STATUS | SERVICE_QUERY_CONFIG);
    ok(Service != NULL, "OpenServiceW(RpcSs) failed: %lu\n", GetLastError());
    if (!Service) goto done;

    Status = Wait(Service, SERVICE_NOTIFY_RUNNING, 0, NULL);
    ok(Status == SERVICE_RUNNING, "waiting for the running state of a running service: %lu\n", Status);
    Status = Wait(Service, SERVICE_NOTIFY_RUNNING | SERVICE_NOTIFY_STOPPED, INFINITE, NULL);
    ok(Status == SERVICE_RUNNING, "a mask that includes the current state: %lu\n", Status);
    SetLastError(0xdeadbeef);
    Status = Wait(Service, SERVICE_NOTIFY_STOPPED, 0, NULL);
    ok(Status == 0, "a zero timeout for another state: %lu\n", Status);
    trace("zero timeout: error %lu\n", GetLastError());
    Cancel = CreateEventW(NULL, TRUE, TRUE, NULL);
    SetLastError(0xdeadbeef);
    Status = Wait(Service, SERVICE_NOTIFY_STOPPED, INFINITE, Cancel);
    ok(Status == 0, "a signaled cancel event: %lu\n", Status);
    trace("signaled cancel event: error %lu\n", GetLastError());
    CloseHandle(Cancel);
    SetLastError(0xdeadbeef);
    Status = Wait(Service, 0, 0, NULL);
    ok(Status == 0, "an empty mask: %lu\n", Status);
    trace("empty mask: error %lu\n", GetLastError());
    SetLastError(0xdeadbeef);
    Status = Wait(NULL, SERVICE_NOTIFY_RUNNING, 0, NULL);
    ok(Status == 0, "a NULL handle: %lu\n", Status);
    trace("NULL handle: error %lu\n", GetLastError());

    Callbacks = 0;
    Status = Subscribe(Service, SC_EVENT_STATUS_CHANGE, NotificationCallback, NULL, &Sub);
    ok(Status == ERROR_SUCCESS && Sub != NULL, "subscribing to status changes: %lu\n", Status);
    if (Sub) Unsubscribe(Sub);
    ok(Callbacks == 0, "an unchanged service raised %ld callbacks\n", Callbacks);
    Sub = NULL;
    Status = Subscribe(Service, SC_EVENT_STATUS_CHANGE, NULL, NULL, &Sub);
    ok(Status == ERROR_SUCCESS && Sub != NULL, "a NULL callback: %lu\n", Status);
    if (Status == ERROR_SUCCESS && Sub)
        Unsubscribe(Sub);
    Sub = NULL;
    Status = Subscribe(Service, (SC_EVENT_TYPE)7, NotificationCallback, NULL, &Sub);
    ok(Status == ERROR_INVALID_PARAMETER, "an unknown event type: %lu\n", Status);

    Sub = NULL;
    CallbackEvent = CreateEventW(NULL, FALSE, FALSE, NULL);
    Status = Subscribe(Scm, SC_EVENT_DATABASE_CHANGE, NotificationCallback, (PVOID)1, &Sub);
    trace("subscribing to database changes: %lu\n", Status);
    if (Status == ERROR_SUCCESS && Sub)
    {
        SC_HANDLE Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CREATE_SERVICE);

        Created = Manager ? CreateServiceW(Manager, TEST_SERVICE, TEST_SERVICE, DELETE, SERVICE_WIN32_OWN_PROCESS,
                                           SERVICE_DEMAND_START, SERVICE_ERROR_IGNORE, L"C:\\Windows\\System32\\svchost.exe",
                                           NULL, NULL, NULL, NULL, NULL) : NULL;
        if (Created)
        {
            ok(WaitForSingleObject(CallbackEvent, 10000) == WAIT_OBJECT_0, "no callback for a created service\n");
            ok(LastNotify == 0, "notification %#lx\n", LastNotify);
            DeleteService(Created);
            CloseServiceHandle(Created);
        }
        else
            skip("creating a service needs administrator rights (%lu)\n", GetLastError());
        if (Manager) CloseServiceHandle(Manager);
        Unsubscribe(Sub);
    }
    CloseHandle(CallbackEvent);
    CloseServiceHandle(Service);
    TestDatabaseNotify();
done:
    CloseServiceHandle(Scm);
}
