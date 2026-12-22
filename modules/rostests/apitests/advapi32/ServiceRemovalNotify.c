/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test when the service manager reports a deleted service
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef struct _REMOVAL_NOTIFY
{
    SERVICE_NOTIFYW Notify;
    BOOL Called;
} REMOVAL_NOTIFY, *PREMOVAL_NOTIFY;

static WCHAR HeldName[64], SentinelName[64];

static
VOID
CALLBACK
RemovalCallback(
    PVOID Parameter)
{
    PSERVICE_NOTIFYW Notify = Parameter;

    *(PBOOL)Notify->pContext = TRUE;
}

static
SC_HANDLE
CreateTestService(
    SC_HANDLE Manager,
    PCWSTR Name)
{
    SC_HANDLE Service;

    Service = CreateServiceW(Manager, Name, Name, DELETE | SERVICE_QUERY_STATUS, SERVICE_WIN32_OWN_PROCESS,
                             SERVICE_DEMAND_START, SERVICE_ERROR_IGNORE, L"C:\\Windows\\System32\\svchost.exe",
                             NULL, NULL, NULL, NULL, NULL);
    ok(Service != NULL, "CreateServiceW(%S) failed %lu\n", Name, GetLastError());
    return Service;
}

static
BOOL
Register(
    SC_HANDLE Manager,
    PREMOVAL_NOTIFY Removal)
{
    DWORD Error;

    ZeroMemory(Removal, sizeof(*Removal));
    Removal->Notify.dwVersion = SERVICE_NOTIFY_STATUS_CHANGE;
    Removal->Notify.pfnNotifyCallback = RemovalCallback;
    Removal->Notify.pContext = &Removal->Called;
    Error = NotifyServiceStatusChangeW(Manager, SERVICE_NOTIFY_DELETED, &Removal->Notify);
    ok(Error == ERROR_SUCCESS, "NotifyServiceStatusChangeW returned %lu\n", Error);
    return Error == ERROR_SUCCESS;
}

/* The sentinel goes last, so that a notification comes in any case and its name tells what caused it */
static
VOID
RemoveSentinel(
    SC_HANDLE Manager)
{
    SC_HANDLE Sentinel = CreateTestService(Manager, SentinelName);

    if (!Sentinel)
        return;
    ok(DeleteService(Sentinel), "DeleteService(sentinel) failed %lu\n", GetLastError());
    CloseServiceHandle(Sentinel);
}

static
VOID
ExpectFirstRemoval(
    PREMOVAL_NOTIFY Removal,
    PCWSTR Name)
{
    PCWSTR Names;

    while (!Removal->Called)
        SleepEx(INFINITE, TRUE);
    Names = Removal->Notify.pszServiceNames;
    ok(Removal->Notify.dwNotificationStatus == ERROR_SUCCESS, "status %lu\n", Removal->Notify.dwNotificationStatus);
    ok(Removal->Notify.dwNotificationTriggered == SERVICE_NOTIFY_DELETED, "triggered 0x%lx\n",
       Removal->Notify.dwNotificationTriggered);
    ok(Names && !lstrcmpiW(Names, Name), "the first removal reported is %S, expected %S\n", Names ? Names : L"(null)", Name);
    if (Removal->Notify.pszServiceNames)
        LocalFree(Removal->Notify.pszServiceNames);
}

START_TEST(ServiceRemovalNotify)
{
    static REMOVAL_NOTIFY Removal;
    SC_HANDLE Manager, Held;

    StringCchPrintfW(HeldName, _countof(HeldName), L"LntRemovalHeld%lu", GetCurrentProcessId());
    StringCchPrintfW(SentinelName, _countof(SentinelName), L"LntRemovalLast%lu", GetCurrentProcessId());

    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CREATE_SERVICE | SC_MANAGER_ENUMERATE_SERVICE);
    if (!Manager)
    {
        skip("opening the service manager failed %lu\n", GetLastError());
        return;
    }

    /* A service that is only marked for deletion is not reported */
    Held = CreateTestService(Manager, HeldName);
    if (!Held)
    {
        CloseServiceHandle(Manager);
        return;
    }
    if (Register(Manager, &Removal))
    {
        ok(DeleteService(Held), "DeleteService failed %lu\n", GetLastError());
        RemoveSentinel(Manager);
        ExpectFirstRemoval(&Removal, SentinelName);
    }
    else
    {
        DeleteService(Held);
    }

    /* It is reported when its last handle closes, also to a client that registered after the mark */
    if (Register(Manager, &Removal))
    {
        CloseServiceHandle(Held);
        RemoveSentinel(Manager);
        ExpectFirstRemoval(&Removal, HeldName);
    }
    else
    {
        CloseServiceHandle(Held);
    }
    CloseServiceHandle(Manager);
}
