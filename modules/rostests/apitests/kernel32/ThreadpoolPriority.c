/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests the callback priority of a thread pool environment: validation and execution order
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define WAIT_MILLISECONDS 10000

static HANDLE BlockEvent;
static HANDLE StartedEvent;
static LONG Sequence;
static LONG Order[3];

static
VOID
CALLBACK
BlockingCallback(
    _Inout_ PTP_CALLBACK_INSTANCE Instance,
    _Inout_opt_ PVOID Context,
    _Inout_ PTP_WORK Work)
{
    UNREFERENCED_PARAMETER(Instance);
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(Work);

    SetEvent(StartedEvent);
    WaitForSingleObject(BlockEvent, WAIT_MILLISECONDS);
}

static
VOID
CALLBACK
OrderCallback(
    _Inout_ PTP_CALLBACK_INSTANCE Instance,
    _Inout_opt_ PVOID Context,
    _Inout_ PTP_WORK Work)
{
    UNREFERENCED_PARAMETER(Instance);
    UNREFERENCED_PARAMETER(Work);

    Order[(ULONG_PTR)Context] = InterlockedIncrement(&Sequence);
}

static
VOID
CALLBACK
SimpleCallback(
    _Inout_ PTP_CALLBACK_INSTANCE Instance,
    _Inout_opt_ PVOID Context)
{
    UNREFERENCED_PARAMETER(Instance);
    UNREFERENCED_PARAMETER(Context);
}

static
VOID
TestValidation(VOID)
{
    static const struct
    {
        DWORD Version;
        INT Priority;
        BOOL Valid;
    } Tests[] =
    {
        { 3, TP_CALLBACK_PRIORITY_HIGH, TRUE },
        { 3, TP_CALLBACK_PRIORITY_NORMAL, TRUE },
        { 3, TP_CALLBACK_PRIORITY_LOW, TRUE },
        { 3, TP_CALLBACK_PRIORITY_INVALID, FALSE },
        { 3, TP_CALLBACK_PRIORITY_INVALID + 1, FALSE },
        { 3, 0x7fffffff, FALSE },
        { 3, -1, FALSE },
        { 1, TP_CALLBACK_PRIORITY_INVALID, TRUE },
        { 1, -1, TRUE },
    };
    TP_CALLBACK_ENVIRON_V3 Environment;
    PTP_WORK Work;
    DWORD Error;
    BOOL Queued;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
    {
        ZeroMemory(&Environment, sizeof(Environment));
        Environment.Version = Tests[i].Version;
        Environment.Size = sizeof(Environment);
        Environment.CallbackPriority = (TP_CALLBACK_PRIORITY)Tests[i].Priority;

        SetLastError(0xdeadbeef);
        Work = CreateThreadpoolWork(OrderCallback, NULL, (PTP_CALLBACK_ENVIRON)&Environment);
        Error = GetLastError();
        ok((Work != NULL) == Tests[i].Valid, "Version %lu, priority %d: CreateThreadpoolWork returned %p\n",
           Tests[i].Version, Tests[i].Priority, Work);
        ok(Error == (Tests[i].Valid ? 0xdeadbeef : ERROR_INVALID_PARAMETER), "Version %lu, priority %d: the last error is %lu\n",
           Tests[i].Version, Tests[i].Priority, Error);
        if (Work != NULL)
            CloseThreadpoolWork(Work);

        SetLastError(0xdeadbeef);
        Queued = TrySubmitThreadpoolCallback(SimpleCallback, NULL, (PTP_CALLBACK_ENVIRON)&Environment);
        Error = GetLastError();
        ok(Queued == Tests[i].Valid, "Version %lu, priority %d: TrySubmitThreadpoolCallback returned %d\n",
           Tests[i].Version, Tests[i].Priority, Queued);
        ok(Error == (Tests[i].Valid ? 0xdeadbeef : ERROR_INVALID_PARAMETER), "Version %lu, priority %d: the last error is %lu\n",
           Tests[i].Version, Tests[i].Priority, Error);
    }
}

static
VOID
TestOrder(VOID)
{
    static const TP_CALLBACK_PRIORITY Priorities[] = { TP_CALLBACK_PRIORITY_LOW, TP_CALLBACK_PRIORITY_NORMAL, TP_CALLBACK_PRIORITY_HIGH };
    TP_CALLBACK_ENVIRON_V3 Environment;
    PTP_WORK Blocker, Works[RTL_NUMBER_OF(Priorities)];
    PTP_POOL Pool;
    ULONG i;

    Pool = CreateThreadpool(NULL);
    ok(Pool != NULL, "No thread pool: %lu\n", GetLastError());
    if (Pool == NULL)
        return;
    SetThreadpoolThreadMaximum(Pool, 1);
    ok(SetThreadpoolThreadMinimum(Pool, 1), "The minimum was not set: %lu\n", GetLastError());

    BlockEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    StartedEvent = CreateEventW(NULL, TRUE, FALSE, NULL);

    ZeroMemory(&Environment, sizeof(Environment));
    Environment.Version = 3;
    Environment.Size = sizeof(Environment);
    Environment.Pool = Pool;
    Environment.CallbackPriority = TP_CALLBACK_PRIORITY_NORMAL;
    Blocker = CreateThreadpoolWork(BlockingCallback, NULL, (PTP_CALLBACK_ENVIRON)&Environment);
    ok(Blocker != NULL, "No blocking work: %lu\n", GetLastError());
    SubmitThreadpoolWork(Blocker);
    ok(WaitForSingleObject(StartedEvent, WAIT_MILLISECONDS) == WAIT_OBJECT_0, "The blocking work did not start\n");

    for (i = 0; i < RTL_NUMBER_OF(Priorities); i++)
    {
        Environment.CallbackPriority = Priorities[i];
        Works[i] = CreateThreadpoolWork(OrderCallback, (PVOID)(ULONG_PTR)i, (PTP_CALLBACK_ENVIRON)&Environment);
        ok(Works[i] != NULL, "No work for priority %d: %lu\n", Priorities[i], GetLastError());
        SubmitThreadpoolWork(Works[i]);
    }

    SetEvent(BlockEvent);
    WaitForThreadpoolWorkCallbacks(Blocker, FALSE);
    for (i = 0; i < RTL_NUMBER_OF(Priorities); i++)
        WaitForThreadpoolWorkCallbacks(Works[i], FALSE);

    ok(Order[2] == 1, "The high priority work ran in position %ld\n", Order[2]);
    ok(Order[1] == 2, "The normal priority work ran in position %ld\n", Order[1]);
    ok(Order[0] == 3, "The low priority work ran in position %ld\n", Order[0]);

    for (i = 0; i < RTL_NUMBER_OF(Priorities); i++)
        CloseThreadpoolWork(Works[i]);
    CloseThreadpoolWork(Blocker);
    CloseThreadpool(Pool);
    CloseHandle(StartedEvent);
    CloseHandle(BlockEvent);
}

START_TEST(ThreadpoolPriority)
{
    TestValidation();
    TestOrder();
}
