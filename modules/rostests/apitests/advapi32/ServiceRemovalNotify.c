/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test when the service manager reports a deleted service
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define NOTIFY_DEADLINE_MS 30000

typedef struct _REMOVAL_NOTIFY
{
    SERVICE_NOTIFYW Notify;
    SC_HANDLE Manager;
    BOOL Called;
} REMOVAL_NOTIFY, *PREMOVAL_NOTIFY;

static WCHAR HeldName[64], SentinelName[64];
static REMOVAL_NOTIFY MarkedOnly, LastHandle;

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
MarkForDeletion(
    SC_HANDLE Service,
    PCWSTR Name)
{
    BOOL Success = DeleteService(Service);

    ok(Success, "DeleteService(%S) failed %lu\n", Name, GetLastError());
    return Success;
}

static
BOOL
RemoveSentinel(
    SC_HANDLE Manager)
{
    SC_HANDLE Sentinel = CreateTestService(Manager, SentinelName);
    BOOL Success;

    if (!Sentinel)
        return FALSE;
    Success = MarkForDeletion(Sentinel, SentinelName);
    CloseServiceHandle(Sentinel);
    return Success;
}

static
BOOL
Register(
    PREMOVAL_NOTIFY Removal)
{
    DWORD Error;

    Removal->Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_ENUMERATE_SERVICE);
    ok(Removal->Manager != NULL, "OpenSCManagerW failed %lu\n", GetLastError());
    if (!Removal->Manager)
        return FALSE;
    Removal->Notify.dwVersion = SERVICE_NOTIFY_STATUS_CHANGE;
    Removal->Notify.pfnNotifyCallback = RemovalCallback;
    Removal->Notify.pContext = &Removal->Called;
    Error = NotifyServiceStatusChangeW(Removal->Manager, SERVICE_NOTIFY_DELETED, &Removal->Notify);
    ok(Error == ERROR_SUCCESS, "NotifyServiceStatusChangeW returned %lu\n", Error);
    return Error == ERROR_SUCCESS;
}

static
VOID
Unregister(
    PREMOVAL_NOTIFY Removal)
{
    if (Removal->Manager)
        ok(CloseServiceHandle(Removal->Manager), "CloseServiceHandle failed %lu\n", GetLastError());
    SleepEx(0, TRUE);
    if (Removal->Notify.pszServiceNames)
        LocalFree(Removal->Notify.pszServiceNames);
}

static
PCWSTR
FirstOfOurs(
    PCWSTR Names)
{
    for (; Names && *Names; Names += lstrlenW(Names) + 1)
    {
        if (!lstrcmpiW(Names, HeldName) || !lstrcmpiW(Names, SentinelName))
            return Names;
    }
    return NULL;
}

static
VOID
ExpectFirstRemoval(
    PREMOVAL_NOTIFY Removal,
    PCWSTR Name)
{
    ULONGLONG Now, Deadline = GetTickCount64() + NOTIFY_DEADLINE_MS;
    PCWSTR First;

    while (!Removal->Called && (Now = GetTickCount64()) < Deadline)
        SleepEx((DWORD)(Deadline - Now), TRUE);
    ok(Removal->Called, "no removal was reported\n");
    if (!Removal->Called)
        return;
    ok(Removal->Notify.dwNotificationStatus == ERROR_SUCCESS, "status %lu\n", Removal->Notify.dwNotificationStatus);
    ok(Removal->Notify.dwNotificationTriggered == SERVICE_NOTIFY_DELETED, "triggered 0x%lx\n",
       Removal->Notify.dwNotificationTriggered);
    First = FirstOfOurs(Removal->Notify.pszServiceNames);
    if (!First && Removal->Notify.pszServiceNames)
    {
        skip("%S was removed meanwhile\n", Removal->Notify.pszServiceNames);
        return;
    }
    ok(First && !lstrcmpiW(First, Name), "the first removal reported is %S, expected %S\n", First ? First : L"(null)", Name);
}

START_TEST(ServiceRemovalNotify)
{
    SC_HANDLE Manager, Held;
    BOOL Marked = FALSE;

    StringCchPrintfW(HeldName, _countof(HeldName), L"LntRemovalHeld%lu", GetCurrentProcessId());
    StringCchPrintfW(SentinelName, _countof(SentinelName), L"LntRemovalLast%lu", GetCurrentProcessId());

    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CREATE_SERVICE);
    if (!Manager)
    {
        skip("opening the service manager failed %lu\n", GetLastError());
        return;
    }
    Held = CreateTestService(Manager, HeldName);
    if (!Held)
    {
        CloseServiceHandle(Manager);
        return;
    }

    if (Register(&MarkedOnly))
    {
        Marked = MarkForDeletion(Held, HeldName);
        if (Marked && RemoveSentinel(Manager))
            ExpectFirstRemoval(&MarkedOnly, SentinelName);
    }
    Unregister(&MarkedOnly);

    if (Marked && Register(&LastHandle))
    {
        CloseServiceHandle(Held);
        Held = NULL;
        if (RemoveSentinel(Manager))
            ExpectFirstRemoval(&LastHandle, HeldName);
    }
    Unregister(&LastHandle);

    if (Held)
    {
        if (!Marked)
            DeleteService(Held);
        CloseServiceHandle(Held);
    }
    CloseServiceHandle(Manager);
}
