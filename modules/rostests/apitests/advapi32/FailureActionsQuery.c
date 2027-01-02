/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pointers in the SERVICE_CONFIG_FAILURE_ACTIONS reply of QueryServiceConfig2
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static void *QueryActions(SC_HANDLE Service, BOOL Wide, DWORD *Size)
{
    DWORD Needed = 0;
    BYTE *Buffer;
    BOOL Ret;

    SetLastError(0xdeadbeef);
    Ret = Wide ? QueryServiceConfig2W(Service, SERVICE_CONFIG_FAILURE_ACTIONS, NULL, 0, &Needed)
               : QueryServiceConfig2A(Service, SERVICE_CONFIG_FAILURE_ACTIONS, NULL, 0, &Needed);
    ok(!Ret && GetLastError() == ERROR_INSUFFICIENT_BUFFER && Needed >= sizeof(SERVICE_FAILURE_ACTIONSW),
       "size query: %d error %lu needed %lu\n", Ret, GetLastError(), Needed);
    if (Needed < sizeof(SERVICE_FAILURE_ACTIONSW))
        return NULL;
    Buffer = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Needed);
    if (!Buffer)
        return NULL;
    *Size = Needed;
    Ret = Wide ? QueryServiceConfig2W(Service, SERVICE_CONFIG_FAILURE_ACTIONS, Buffer, Needed, &Needed)
               : QueryServiceConfig2A(Service, SERVICE_CONFIG_FAILURE_ACTIONS, Buffer, Needed, &Needed);
    ok(Ret, "query failed: %lu\n", GetLastError());
    if (!Ret)
    {
        HeapFree(GetProcessHeap(), 0, Buffer);
        return NULL;
    }
    return Buffer;
}

static BOOL Inside(const void *Buffer, DWORD Size, const void *Pointer, DWORD Bytes)
{
    const BYTE *Start = Buffer, *Item = Pointer;

    return Item >= Start && Bytes <= Size && Item <= Start + Size - Bytes;
}

static void TestQuery(SC_HANDLE Service, BOOL Wide)
{
    SERVICE_FAILURE_ACTIONSW *Info;
    DWORD Size = 0;
    BOOL Valid;

    Info = QueryActions(Service, Wide, &Size);
    if (!Info)
        return;
    ok(Info->dwResetPeriod == 120 && Info->cActions == 2, "reset %lu actions %lu\n", Info->dwResetPeriod, Info->cActions);

    Valid = Inside(Info, Size, Info->lpRebootMsg, Wide ? sizeof(L"reboot text") : sizeof("reboot text"));
    ok(Valid, "lpRebootMsg %p outside %p+%lu\n", Info->lpRebootMsg, Info, Size);
    if (Valid)
    {
        ok(Wide ? !wcscmp(Info->lpRebootMsg, L"reboot text") : !strcmp((char *)Info->lpRebootMsg, "reboot text"),
           "wrong reboot message\n");
    }

    Valid = Inside(Info, Size, Info->lpCommand, Wide ? sizeof(L"run.exe /x") : sizeof("run.exe /x"));
    ok(Valid, "lpCommand %p outside %p+%lu\n", Info->lpCommand, Info, Size);
    if (Valid)
    {
        ok(Wide ? !wcscmp(Info->lpCommand, L"run.exe /x") : !strcmp((char *)Info->lpCommand, "run.exe /x"),
           "wrong command\n");
    }

    Valid = Inside(Info, Size, Info->lpsaActions, 2 * sizeof(SC_ACTION));
    ok(Valid, "lpsaActions %p outside %p+%lu\n", Info->lpsaActions, Info, Size);
    if (Valid)
    {
        ok(Info->lpsaActions[0].Type == SC_ACTION_RESTART && Info->lpsaActions[0].Delay == 1000 &&
           Info->lpsaActions[1].Type == SC_ACTION_NONE && Info->lpsaActions[1].Delay == 2000, "wrong actions\n");
    }
    HeapFree(GetProcessHeap(), 0, Info);
}

START_TEST(FailureActionsQuery)
{
    SC_ACTION Actions[2] = { { SC_ACTION_RESTART, 1000 }, { SC_ACTION_NONE, 2000 } };
    SERVICE_FAILURE_ACTIONSW Set = { 120, (WCHAR *)L"reboot text", (WCHAR *)L"run.exe /x", 2, Actions };
    SC_HANDLE Manager, Service;
    WCHAR Name[64];
    BOOL Ret;

    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT | SC_MANAGER_CREATE_SERVICE);
    if (!Manager)
    {
        skip("OpenSCManagerW failed with error %lu\n", GetLastError());
        return;
    }
    StringCbPrintfW(Name, sizeof(Name), L"LntFailureTest%lu", GetCurrentProcessId());
    Service = CreateServiceW(Manager, Name, NULL, SERVICE_ALL_ACCESS, SERVICE_WIN32_OWN_PROCESS, SERVICE_DEMAND_START,
                             SERVICE_ERROR_IGNORE, L"unused.exe", NULL, NULL, NULL, NULL, NULL);
    ok(Service != NULL, "CreateServiceW failed: %lu\n", GetLastError());
    if (Service)
    {
        Ret = ChangeServiceConfig2W(Service, SERVICE_CONFIG_FAILURE_ACTIONS, &Set);
        ok(Ret, "ChangeServiceConfig2W failed: %lu\n", GetLastError());
        if (Ret)
        {
            TestQuery(Service, TRUE);
            TestQuery(Service, FALSE);
        }
        ok(DeleteService(Service), "DeleteService failed: %lu\n", GetLastError());
        CloseServiceHandle(Service);
    }
    CloseServiceHandle(Manager);
}
