/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test when NET START gives up on a service that makes no progress
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winsvc.h>

/* The wait runs on a clock and a service of the test, so no real time passes */
#define GIVE_UP 200000

typedef VOID (*PSERVICE_SCRIPT)(ULONGLONG Elapsed, ULONG Poll, LPSERVICE_STATUS Status);

static PSERVICE_SCRIPT Script;
static ULONGLONG Clock, Begin, Limit;
static ULONG Polls;

static ULONGLONG
FakeTickCount64(VOID)
{
    return Clock;
}

static VOID
FakeSleep(DWORD Milliseconds)
{
    Clock += Milliseconds;
}

static BOOL
FakeQueryServiceStatus(SC_HANDLE Service, LPSERVICE_STATUS Status)
{
    if (Clock - Begin > Limit)
    {
        SetLastError(ERROR_CANCELLED);
        return FALSE;
    }
    ZeroMemory(Status, sizeof(*Status));
    Status->dwCurrentState = SERVICE_START_PENDING;
    Status->dwCheckPoint = 1;
    Script(Clock - Begin, Polls++, Status);
    return TRUE;
}

#define GetTickCount64 FakeTickCount64
#define GetTickCount() ((DWORD)FakeTickCount64())
#define Sleep FakeSleep
#define QueryServiceStatus FakeQueryServiceStatus
#define ConPuts(Stream, Text) ((void)0)
#include <startwait.h>
#undef GetTickCount64
#undef GetTickCount
#undef Sleep
#undef QueryServiceStatus
#undef ConPuts

static VOID
NoHint(ULONGLONG Elapsed, ULONG Poll, LPSERVICE_STATUS Status)
{
}

static VOID
LongHint(ULONGLONG Elapsed, ULONG Poll, LPSERVICE_STATUS Status)
{
    Status->dwWaitHint = 60000;
}

static VOID
LongestHint(ULONGLONG Elapsed, ULONG Poll, LPSERVICE_STATUS Status)
{
    Status->dwWaitHint = MAXDWORD;
}

static VOID
ChangingHint(ULONGLONG Elapsed, ULONG Poll, LPSERVICE_STATUS Status)
{
    Status->dwWaitHint = Poll % 2 ? 2000 : 1000;
}

static VOID
FallingCheckPoint(ULONGLONG Elapsed, ULONG Poll, LPSERVICE_STATUS Status)
{
    Status->dwCheckPoint = Poll % 2 ? 1 : 2;
}

static VOID
AdvanceThenRun(ULONGLONG Elapsed, ULONG Poll, LPSERVICE_STATUS Status)
{
    Status->dwCheckPoint = 1 + (DWORD)(Elapsed / 20000);
    if (Elapsed >= 120000)
        Status->dwCurrentState = SERVICE_RUNNING;
}

static VOID
AdvanceThenHang(ULONGLONG Elapsed, ULONG Poll, LPSERVICE_STATUS Status)
{
    Status->dwCheckPoint = 1 + (DWORD)(min(Elapsed, 100000) / 20000);
}

static VOID
FailToStart(ULONGLONG Elapsed, ULONG Poll, LPSERVICE_STATUS Status)
{
    if (Elapsed >= 5000)
        Status->dwCurrentState = SERVICE_STOPPED;
}

START_TEST(NetStartWait)
{
    static const struct
    {
        PCSTR Name;
        PSERVICE_SCRIPT Script;
        ULONGLONG Begin;
        DWORD Error;
        DWORD State;
        ULONGLONG Elapsed;
    } Tests[] =
    {
        { "no hint", NoHint, 0, ERROR_SERVICE_REQUEST_TIMEOUT, SERVICE_START_PENDING, 31000 },
        { "long hint", LongHint, 0, ERROR_SERVICE_REQUEST_TIMEOUT, SERVICE_START_PENDING, 61000 },
        { "changing hint", ChangingHint, 0, ERROR_SERVICE_REQUEST_TIMEOUT, SERVICE_START_PENDING, 31000 },
        { "falling checkpoint", FallingCheckPoint, 0, ERROR_SERVICE_REQUEST_TIMEOUT, SERVICE_START_PENDING, 31000 },
        { "advance, then run", AdvanceThenRun, 0, ERROR_SUCCESS, SERVICE_RUNNING, 120000 },
        { "advance, then hang", AdvanceThenHang, 0, ERROR_SERVICE_REQUEST_TIMEOUT, SERVICE_START_PENDING, 131000 },
        { "failed start", FailToStart, 0, ERROR_SUCCESS, SERVICE_STOPPED, 5000 },
        { "wrap without progress", NoHint, MAXDWORD - 10000, ERROR_SERVICE_REQUEST_TIMEOUT, SERVICE_START_PENDING, 31000 },
        { "wrap with progress", AdvanceThenRun, MAXDWORD - 10000, ERROR_SUCCESS, SERVICE_RUNNING, 120000 },
        { "longest hint", LongestHint, 0, ERROR_SERVICE_REQUEST_TIMEOUT, SERVICE_START_PENDING, 4294968000ULL },
    };
    SERVICE_STATUS Status;
    DWORD Error;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        winetest_push_context("%s", Tests[i].Name);
        Script = Tests[i].Script;
        Clock = Begin = Tests[i].Begin;
        Limit = Tests[i].Elapsed + GIVE_UP;
        Polls = 0;
        Error = WaitForServiceStart(NULL, &Status);
        ok(Error == Tests[i].Error, "the wait returned %lu, expected %lu\n", Error, Tests[i].Error);
        ok(Status.dwCurrentState == Tests[i].State, "the service is in state %lu\n", Status.dwCurrentState);
        ok(Clock - Begin == Tests[i].Elapsed, "the wait took %I64u ms, expected %I64u\n", Clock - Begin, Tests[i].Elapsed);
        winetest_pop_context();
    }
}
