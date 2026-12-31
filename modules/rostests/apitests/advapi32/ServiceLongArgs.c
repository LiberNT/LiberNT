/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test services started with long arguments
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define ARGUMENT_ERROR 1
#define HANG_TIMEOUT 30000

static const WCHAR ReadyEventName[] = L"Global\\LiberNTLongArgsReady";
static const WCHAR StoppedEventName[] = L"Global\\LiberNTLongArgsStopped";
static const WCHAR TotalMapName[] = L"Global\\LiberNTLongArgsTotal";

static HANDLE ReadyEvent, StoppedEvent, StopEvent;
static PDWORD SharedTotal;
static LPCSTR ServiceName;

static
VOID
WINAPI
Handler(DWORD Control)
{
    if (Control == SERVICE_CONTROL_STOP)
        SetEvent(StopEvent);
}

static
VOID
RunService(DWORD Total)
{
    SERVICE_STATUS Status = { SERVICE_WIN32_OWN_PROCESS, SERVICE_RUNNING, SERVICE_ACCEPT_STOP };
    SERVICE_STATUS_HANDLE Handle;

    *SharedTotal = Total;
    Handle = RegisterServiceCtrlHandlerA(ServiceName, Handler);
    SetServiceStatus(Handle, &Status);
    SetEvent(ReadyEvent);
    WaitForSingleObject(StopEvent, INFINITE);
    SetEvent(StoppedEvent);
    Status.dwCurrentState = SERVICE_STOPPED;
    Status.dwControlsAccepted = 0;
    SetServiceStatus(Handle, &Status);
}

static
VOID
WINAPI
MainA(DWORD Count, LPSTR *Arguments)
{
    DWORD Total = 0, i, j;

    for (i = 1; i < Count; i++)
    {
        for (j = 0; Arguments[i][j] == (CHAR)('a' + i % 26); j++)
            ;
        Total += Arguments[i][j] ? ARGUMENT_ERROR : (j << 8);
    }
    RunService(Total + (Count << 24));
}

static
VOID
WINAPI
MainW(DWORD Count, LPWSTR *Arguments)
{
    DWORD Total = 0, i, j;

    for (i = 1; i < Count; i++)
    {
        for (j = 0; Arguments[i][j] == (WCHAR)(L'a' + i % 26); j++)
            ;
        Total += Arguments[i][j] ? ARGUMENT_ERROR : (j << 8);
    }
    RunService(Total + (Count << 24));
}

static
VOID
CheckStart(SC_HANDLE Service, LPCSTR Kind, DWORD Count, DWORD Length)
{
    LPCWSTR Arguments[40];
    LPWSTR Text = HeapAlloc(GetProcessHeap(), 0, Count * (Length + 1) * sizeof(WCHAR)), Next = Text;
    DWORD Expected = ((Count + 1) << 24) + ((Count * Length) << 8), i, j;
    SERVICE_STATUS Status;
    BOOL Result;

    if (!Text)
    {
        skip("No memory\n");
        return;
    }
    for (i = 0; i < Count; i++)
    {
        Arguments[i] = Next;
        for (j = 0; j < Length; j++)
            *Next++ = (WCHAR)(L'a' + (i + 1) % 26);
        *Next++ = UNICODE_NULL;
    }
    *SharedTotal = 0;
    Result = StartServiceW(Service, Count, Arguments);
    ok(Result, "%s, %lu x %lu: got error %lu\n", Kind, Count, Length, GetLastError());
    HeapFree(GetProcessHeap(), 0, Text);
    if (!Result)
        return;

    ok(WaitForSingleObject(ReadyEvent, HANG_TIMEOUT) == WAIT_OBJECT_0, "%s, %lu x %lu: not ready\n", Kind, Count,
       Length);
    ok(*SharedTotal == Expected, "%s, %lu x %lu: got %#lx, expected %#lx\n", Kind, Count, Length, *SharedTotal,
       Expected);
    Result = ControlService(Service, SERVICE_CONTROL_STOP, &Status);
    ok(Result, "%s, %lu x %lu: stop got error %lu\n", Kind, Count, Length, GetLastError());
    if (Result)
        ok(WaitForSingleObject(StoppedEvent, HANG_TIMEOUT) == WAIT_OBJECT_0, "%s, %lu x %lu: not stopped\n", Kind,
           Count, Length);
}

static
VOID
CheckService(SC_HANDLE Manager, LPCSTR Kind, DWORD Index, DWORD Count, DWORD Length)
{
    CHAR Name[16], Path[MAX_PATH], Command[MAX_PATH + 40];
    SC_HANDLE Service;

    StringCbPrintfA(Name, sizeof(Name), "LiberNTLongAr%s%lu", Kind, Index);
    GetModuleFileNameA(NULL, Path, ARRAYSIZE(Path));
    StringCbPrintfA(Command, sizeof(Command), "\"%s\" ServiceLongArgs %s %s", Path, Kind, Name);
    Service = CreateServiceA(Manager, Name, NULL, SERVICE_ALL_ACCESS, SERVICE_WIN32_OWN_PROCESS,
                             SERVICE_DEMAND_START, SERVICE_ERROR_IGNORE, Command, NULL, NULL, NULL, NULL, NULL);
    ok(Service != NULL, "Got error %lu\n", GetLastError());
    if (!Service)
        return;
    CheckStart(Service, Kind, Count, Length);
    ok(DeleteService(Service), "%s, %lu x %lu: got error %lu\n", Kind, Count, Length, GetLastError());
    CloseServiceHandle(Service);
}

START_TEST(ServiceLongArgs)
{
    static const struct
    {
        DWORD Count;
        DWORD Length;
    } Cases[] = { { 1, 10 }, { 1, 238 }, { 1, 239 }, { 1, 1023 }, { 40, 30 }, { 40, 1023 }, { 2, 5 } };
    SERVICE_TABLE_ENTRYA TableA[] = { { NULL, MainA }, { NULL } };
    SERVICE_TABLE_ENTRYW TableW[] = { { NULL, MainW }, { NULL } };
    WCHAR NameW[16];
    SC_HANDLE Manager;
    char **Arguments;
    HANDLE Map;
    DWORD i;
    int Count;

    Count = winetest_get_mainargs(&Arguments);
    ReadyEvent = CreateEventW(NULL, FALSE, FALSE, ReadyEventName);
    StoppedEvent = CreateEventW(NULL, FALSE, FALSE, StoppedEventName);
    StopEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    Map = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(*SharedTotal), TotalMapName);
    SharedTotal = Map ? MapViewOfFile(Map, FILE_MAP_WRITE, 0, 0, sizeof(*SharedTotal)) : NULL;
    if (!ReadyEvent || !StoppedEvent || !StopEvent || !SharedTotal)
    {
        skip("Cannot create the shared objects, error %lu\n", GetLastError());
        return;
    }

    if (Count >= 4)
    {
        ServiceName = Arguments[3];
        StringCbPrintfW(NameW, sizeof(NameW), L"%hs", ServiceName);
        TableA[0].lpServiceName = Arguments[3];
        TableW[0].lpServiceName = NameW;
        if (Arguments[2][0] == 'A')
            StartServiceCtrlDispatcherA(TableA);
        else
            StartServiceCtrlDispatcherW(TableW);
        return;
    }
    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CREATE_SERVICE);
    if (!Manager)
    {
        skip("No access to the service manager, error %lu\n", GetLastError());
        return;
    }
    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        CheckService(Manager, "A", i, Cases[i].Count, Cases[i].Length);
        CheckService(Manager, "W", i, Cases[i].Count, Cases[i].Length);
    }
    CloseServiceHandle(Manager);
    UnmapViewOfFile(SharedTotal);
    CloseHandle(Map);
    CloseHandle(StopEvent);
    CloseHandle(StoppedEvent);
    CloseHandle(ReadyEvent);
}
