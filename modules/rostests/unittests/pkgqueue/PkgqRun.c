/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the download thread and install loop of the package queue
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <libernt/pkgqueue.h>

#define ITEMS 4
#define EVENT_WAIT 10000

typedef struct _RUN_FIXTURE
{
    CRITICAL_SECTION Lock;
    ULONG DownloadOrder[ITEMS];
    ULONG DownloadCount;
    ULONG InstallOrder[ITEMS];
    ULONG InstallCount;
    LONG InstallsRunning;
    LONG MaxInstallsRunning;
    HANDLE DownloadStarted[ITEMS];
    BOOL OverlapSeen;
    DWORD FailDownload;
    ULONG CancelAtDownload;
    PKGQ_STATE LastState[ITEMS];
    BOOL StateWentBack;
} RUN_FIXTURE;

static ULONG
StateRank(PKGQ_STATE State)
{
    switch (State)
    {
        case PkgqQueued: return 0;
        case PkgqDownloading: return 1;
        case PkgqDownloaded: return 2;
        case PkgqInstalling: return 3;
        default: return 4;
    }
}

static DWORD CALLBACK
RecordDownload(PVOID Context, PPKGQ_QUEUE Queue, ULONG Index)
{
    RUN_FIXTURE *Fixture = Context;

    EnterCriticalSection(&Fixture->Lock);
    Fixture->DownloadOrder[Fixture->DownloadCount++] = Index;
    LeaveCriticalSection(&Fixture->Lock);
    SetEvent(Fixture->DownloadStarted[Index]);
    PkgqReportProgress(Queue, Index, 50);
    if (Index == Fixture->CancelAtDownload)
        PkgqCancel(Queue);
    return Index == Fixture->FailDownload ? ERROR_NETWORK_UNREACHABLE : ERROR_SUCCESS;
}

static DWORD CALLBACK
RecordInstall(PVOID Context, PPKGQ_QUEUE Queue, ULONG Index)
{
    RUN_FIXTURE *Fixture = Context;
    LONG Running = InterlockedIncrement(&Fixture->InstallsRunning);

    UNREFERENCED_PARAMETER(Queue);
    ok(Running == 1, "%ld installs run at once\n", Running);
    EnterCriticalSection(&Fixture->Lock);
    Fixture->InstallOrder[Fixture->InstallCount++] = Index;
    if (Running > Fixture->MaxInstallsRunning)
        Fixture->MaxInstallsRunning = Running;
    LeaveCriticalSection(&Fixture->Lock);
    /* The next item downloads while this one installs. */
    if (Index + 1 < ITEMS && Index == 0 &&
        WaitForSingleObject(Fixture->DownloadStarted[Index + 1], EVENT_WAIT) == WAIT_OBJECT_0)
    {
        Fixture->OverlapSeen = TRUE;
    }
    Running = InterlockedDecrement(&Fixture->InstallsRunning);
    ok(Running == 0, "install count %ld after an install\n", Running);
    return ERROR_SUCCESS;
}

static VOID CALLBACK
RecordChange(PVOID Context, ULONG Index, PKGQ_STATE State, ULONG Percent, DWORD Result)
{
    RUN_FIXTURE *Fixture = Context;

    UNREFERENCED_PARAMETER(Percent);
    UNREFERENCED_PARAMETER(Result);
    EnterCriticalSection(&Fixture->Lock);
    if (StateRank(State) < StateRank(Fixture->LastState[Index]))
        Fixture->StateWentBack = TRUE;
    Fixture->LastState[Index] = State;
    LeaveCriticalSection(&Fixture->Lock);
}

static PPKGQ_QUEUE
FixtureStart(RUN_FIXTURE *Fixture, const ULONG *Flags)
{
    PKGQ_CALLBACKS Callbacks = { Fixture, RecordDownload, RecordInstall, RecordChange };
    ULONG Index;

    InitializeCriticalSection(&Fixture->Lock);
    for (Index = 0; Index < ITEMS; Index++)
        Fixture->DownloadStarted[Index] = CreateEventW(NULL, TRUE, FALSE, NULL);
    return PkgqCreate(ITEMS, Flags, &Callbacks);
}

static VOID
FixtureEnd(RUN_FIXTURE *Fixture, PPKGQ_QUEUE Queue)
{
    ULONG Index;

    PkgqDestroy(Queue);
    for (Index = 0; Index < ITEMS; Index++)
        CloseHandle(Fixture->DownloadStarted[Index]);
    DeleteCriticalSection(&Fixture->Lock);
}

static VOID
TestPipeline(VOID)
{
    static const ULONG Flags[ITEMS] = { 0, PKGQ_ITEM_INSTALL_LAST, 0, 0 };
    static const ULONG ExpectedInstalls[] = { 0, 1, 3 };
    RUN_FIXTURE Fixture = { 0 };
    PPKGQ_QUEUE Queue;
    ULONG Index;

    Fixture.FailDownload = 2;
    Fixture.CancelAtDownload = (ULONG)-1;
    Queue = FixtureStart(&Fixture, Flags);
    ok(Queue != NULL, "PkgqCreate failed\n");
    if (!Queue)
        return;
    ok(PkgqRun(Queue) == ERROR_SUCCESS, "PkgqRun failed\n");

    ok(Fixture.DownloadCount == ITEMS, "%lu downloads\n", Fixture.DownloadCount);
    for (Index = 0; Index < Fixture.DownloadCount; Index++)
        ok(Fixture.DownloadOrder[Index] == Index, "download %lu was item %lu\n", Index, Fixture.DownloadOrder[Index]);
    ok(Fixture.InstallCount == ARRAYSIZE(ExpectedInstalls), "%lu installs\n", Fixture.InstallCount);
    for (Index = 0; Index < Fixture.InstallCount && Index < ARRAYSIZE(ExpectedInstalls); Index++)
        ok(Fixture.InstallOrder[Index] == ExpectedInstalls[Index], "install %lu was item %lu\n", Index,
           Fixture.InstallOrder[Index]);
    ok(Fixture.OverlapSeen, "item 1 did not download while item 0 installed\n");
    ok(Fixture.MaxInstallsRunning == 1, "%ld installs ran at once\n", Fixture.MaxInstallsRunning);
    ok(!Fixture.StateWentBack, "an item's reported state went back\n");
    ok(PkgqGetState(Queue, 0) == PkgqInstalled, "item 0 state %d\n", PkgqGetState(Queue, 0));
    ok(PkgqGetState(Queue, 1) == PkgqInstalled, "item 1 state %d\n", PkgqGetState(Queue, 1));
    ok(PkgqGetState(Queue, 2) == PkgqFailed, "item 2 state %d\n", PkgqGetState(Queue, 2));
    ok(PkgqGetResult(Queue, 2) == ERROR_NETWORK_UNREACHABLE, "item 2 result %lu\n", PkgqGetResult(Queue, 2));
    ok(Fixture.LastState[2] == PkgqFailed, "item 2 last reported state %d\n", Fixture.LastState[2]);
    ok(Fixture.LastState[3] == PkgqInstalled, "item 3 last reported state %d\n", Fixture.LastState[3]);
    FixtureEnd(&Fixture, Queue);
}

static VOID
TestCancelDuringDownload(VOID)
{
    RUN_FIXTURE Fixture = { 0 };
    PPKGQ_QUEUE Queue;
    ULONG Index;

    Fixture.FailDownload = (ULONG)-1;
    Fixture.CancelAtDownload = 1;
    Queue = FixtureStart(&Fixture, NULL);
    ok(Queue != NULL, "PkgqCreate failed\n");
    if (!Queue)
        return;
    ok(PkgqRun(Queue) == ERROR_SUCCESS, "PkgqRun failed\n");
    ok(PkgqIsCancelled(Queue), "the queue is not cancelled\n");
    ok(Fixture.DownloadCount == 2, "%lu downloads after a cancel in the second\n", Fixture.DownloadCount);
    for (Index = 1; Index < ITEMS; Index++)
    {
        ok(PkgqGetState(Queue, Index) == PkgqCancelled, "item %lu state %d\n", Index, PkgqGetState(Queue, Index));
        ok(Fixture.LastState[Index] == PkgqCancelled, "item %lu last reported state %d\n", Index,
           Fixture.LastState[Index]);
    }
    ok(PkgqGetState(Queue, 0) == PkgqInstalled || PkgqGetState(Queue, 0) == PkgqCancelled,
       "item 0 state %d\n", PkgqGetState(Queue, 0));
    FixtureEnd(&Fixture, Queue);
}

START_TEST(PkgqRun)
{
    TestPipeline();
    TestCancelDuringDownload();
}
