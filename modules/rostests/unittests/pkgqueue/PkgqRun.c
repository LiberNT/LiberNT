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
    HANDLE CancelDone;
    HANDLE HoldEntered;
    HANDLE HoldReleased;
    ULONG HoldDownloaded;
    ULONG WaitForHold;
    ULONG ReleaseOnInstalling;
    BOOL OverlapSeen;
    BOOL PeerSeen;
    DWORD FailDownload;
    ULONG CancelAtDownload;
    ULONG WaitForPeer;
    ULONG InstallLast;
    BOOL InstallLastEarly;
    ULONG Downloads[ITEMS];
    LONG DownloadsRunning;
    LONG MaxDownloadsRunning;
    LONG DownloadsReturned;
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
    LONG Running = InterlockedIncrement(&Fixture->DownloadsRunning);

    ok(Running <= 2, "%ld downloads run at once\n", Running);
    EnterCriticalSection(&Fixture->Lock);
    Fixture->DownloadOrder[Fixture->DownloadCount++] = Index;
    Fixture->Downloads[Index]++;
    if (Running > Fixture->MaxDownloadsRunning)
        Fixture->MaxDownloadsRunning = Running;
    LeaveCriticalSection(&Fixture->Lock);
    SetEvent(Fixture->DownloadStarted[Index]);
    PkgqReportProgress(Queue, Index, 50);
    if (Index == Fixture->WaitForHold)
        ok(WaitForSingleObject(Fixture->HoldEntered, EVENT_WAIT) == WAIT_OBJECT_0, "item %lu was not reported\n",
           Fixture->HoldDownloaded);
    if (Index == Fixture->WaitForPeer &&
        WaitForSingleObject(Fixture->DownloadStarted[Index + 1], EVENT_WAIT) == WAIT_OBJECT_0)
    {
        Fixture->PeerSeen = TRUE;
    }
    if (Index == Fixture->CancelAtDownload)
    {
        PkgqCancel(Queue);
        SetEvent(Fixture->CancelDone);
    }
    else if (Fixture->CancelAtDownload != (ULONG)-1)
    {
        WaitForSingleObject(Fixture->CancelDone, EVENT_WAIT);
    }
    InterlockedDecrement(&Fixture->DownloadsRunning);
    InterlockedIncrement(&Fixture->DownloadsReturned);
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
    if (Index == Fixture->InstallLast && Fixture->DownloadsReturned != ITEMS)
        Fixture->InstallLastEarly = TRUE;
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
    if (State == PkgqDownloaded && Index == Fixture->HoldDownloaded)
    {
        SetEvent(Fixture->HoldEntered);
        ok(WaitForSingleObject(Fixture->HoldReleased, EVENT_WAIT) == WAIT_OBJECT_0,
           "item %lu did not install while item %lu was being reported\n", Fixture->ReleaseOnInstalling, Index);
    }
    EnterCriticalSection(&Fixture->Lock);
    if (StateRank(State) < StateRank(Fixture->LastState[Index]))
        Fixture->StateWentBack = TRUE;
    Fixture->LastState[Index] = State;
    LeaveCriticalSection(&Fixture->Lock);
    if (State == PkgqInstalling && Index == Fixture->ReleaseOnInstalling)
        SetEvent(Fixture->HoldReleased);
}

static PPKGQ_QUEUE
FixtureStart(RUN_FIXTURE *Fixture, const ULONG *Flags)
{
    PKGQ_CALLBACKS Callbacks = { Fixture, RecordDownload, RecordInstall, RecordChange };
    ULONG Index;

    InitializeCriticalSection(&Fixture->Lock);
    for (Index = 0; Index < ITEMS; Index++)
        Fixture->DownloadStarted[Index] = CreateEventW(NULL, TRUE, FALSE, NULL);
    Fixture->CancelDone = CreateEventW(NULL, TRUE, FALSE, NULL);
    Fixture->HoldEntered = CreateEventW(NULL, TRUE, FALSE, NULL);
    Fixture->HoldReleased = CreateEventW(NULL, TRUE, FALSE, NULL);
    return PkgqCreate(ITEMS, Flags, &Callbacks);
}

static VOID
FixtureEnd(RUN_FIXTURE *Fixture, PPKGQ_QUEUE Queue)
{
    ULONG Index;

    PkgqDestroy(Queue);
    for (Index = 0; Index < ITEMS; Index++)
        CloseHandle(Fixture->DownloadStarted[Index]);
    CloseHandle(Fixture->CancelDone);
    CloseHandle(Fixture->HoldEntered);
    CloseHandle(Fixture->HoldReleased);
    DeleteCriticalSection(&Fixture->Lock);
}

static VOID
TestPipeline(VOID)
{
    static const ULONG Flags[ITEMS] = { 0, PKGQ_ITEM_INSTALL_LAST, 0, 0 };
    static const ULONG ExpectedInstalls[ITEMS] = { 1, 1, 0, 1 };
    RUN_FIXTURE Fixture = { 0 };
    ULONG Installs[ITEMS] = { 0 };
    PPKGQ_QUEUE Queue;
    ULONG Index;

    Fixture.FailDownload = 2;
    Fixture.CancelAtDownload = (ULONG)-1;
    Fixture.WaitForPeer = 0;
    Fixture.InstallLast = 1;
    Fixture.HoldDownloaded = Fixture.WaitForHold = Fixture.ReleaseOnInstalling = (ULONG)-1;
    Queue = FixtureStart(&Fixture, Flags);
    ok(Queue != NULL, "PkgqCreate failed\n");
    if (!Queue)
        return;
    ok(PkgqRun(Queue) == ERROR_SUCCESS, "PkgqRun failed\n");

    ok(Fixture.DownloadCount == ITEMS, "%lu downloads\n", Fixture.DownloadCount);
    for (Index = 0; Index < ITEMS; Index++)
        ok(Fixture.Downloads[Index] == 1, "item %lu downloaded %lu times\n", Index, Fixture.Downloads[Index]);
    ok(Fixture.PeerSeen, "item 1 did not download beside item 0\n");
    ok(Fixture.MaxDownloadsRunning == 2, "%ld downloads ran at once\n", Fixture.MaxDownloadsRunning);
    ok(Fixture.InstallCount == 3, "%lu installs\n", Fixture.InstallCount);
    for (Index = 0; Index < Fixture.InstallCount; Index++)
        Installs[Fixture.InstallOrder[Index]]++;
    for (Index = 0; Index < ITEMS; Index++)
        ok(Installs[Index] == ExpectedInstalls[Index], "item %lu installed %lu times\n", Index, Installs[Index]);
    ok(!Fixture.InstallLastEarly, "the install-last item installed before every download ended\n");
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
    Fixture.WaitForPeer = (ULONG)-1;
    Fixture.InstallLast = (ULONG)-1;
    Fixture.HoldDownloaded = Fixture.WaitForHold = Fixture.ReleaseOnInstalling = (ULONG)-1;
    Queue = FixtureStart(&Fixture, NULL);
    ok(Queue != NULL, "PkgqCreate failed\n");
    if (!Queue)
        return;
    ok(PkgqRun(Queue) == ERROR_SUCCESS, "PkgqRun failed\n");
    ok(PkgqIsCancelled(Queue), "the queue is not cancelled\n");
    ok(Fixture.DownloadCount == 2, "%lu downloads after a cancel in the second\n", Fixture.DownloadCount);
    ok(Fixture.MaxDownloadsRunning == 2, "%ld downloads ran at once\n", Fixture.MaxDownloadsRunning);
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

/* Item 0's "downloaded" report is held until item 1 installs: item 0 must not install before its report. */
static VOID
TestDownloadedReportedBeforeInstall(VOID)
{
    RUN_FIXTURE Fixture = { 0 };
    PPKGQ_QUEUE Queue;
    ULONG Index;

    Fixture.FailDownload = Fixture.CancelAtDownload = Fixture.WaitForPeer = Fixture.InstallLast = (ULONG)-1;
    Fixture.HoldDownloaded = 0;
    Fixture.WaitForHold = 1;
    Fixture.ReleaseOnInstalling = 1;
    Queue = FixtureStart(&Fixture, NULL);
    ok(Queue != NULL, "PkgqCreate failed\n");
    if (!Queue)
        return;
    ok(PkgqRun(Queue) == ERROR_SUCCESS, "PkgqRun failed\n");
    ok(!Fixture.StateWentBack, "an item was reported downloaded after it was reported installing\n");
    ok(Fixture.InstallCount == ITEMS, "%lu installs\n", Fixture.InstallCount);
    ok(Fixture.InstallCount > 0 && Fixture.InstallOrder[0] == 1, "item %lu installed before item 1\n",
       Fixture.InstallOrder[0]);
    for (Index = 0; Index < ITEMS; Index++)
        ok(Fixture.LastState[Index] == PkgqInstalled, "item %lu last reported state %d\n", Index,
           Fixture.LastState[Index]);
    FixtureEnd(&Fixture, Queue);
}

static VOID
TestRequirement(VOID)
{
    RUN_FIXTURE Fixture = { 0 };
    PPKGQ_QUEUE Queue;
    ULONG Index, Position[ITEMS];

    Fixture.FailDownload = Fixture.CancelAtDownload = Fixture.WaitForPeer = Fixture.InstallLast = (ULONG)-1;
    Fixture.HoldDownloaded = Fixture.WaitForHold = Fixture.ReleaseOnInstalling = (ULONG)-1;
    Queue = FixtureStart(&Fixture, NULL);
    ok(Queue != NULL, "PkgqCreate failed\n");
    if (!Queue)
        return;
    ok(PkgqRequire(Queue, 0, ITEMS - 1), "item 0 could not require the last item\n");
    ok(!PkgqRequire(Queue, ITEMS - 1, 0), "a cycle was allowed\n");
    ok(PkgqRun(Queue) == ERROR_SUCCESS, "PkgqRun failed\n");
    ok(Fixture.InstallCount == ITEMS, "%lu installs\n", Fixture.InstallCount);
    for (Index = 0; Index < ITEMS; Index++)
        Position[Index] = ITEMS;
    for (Index = 0; Index < Fixture.InstallCount && Index < ITEMS; Index++)
        Position[Fixture.InstallOrder[Index]] = Index;
    ok(Position[ITEMS - 1] < Position[0], "item 0 installed at %lu, before the item it requires at %lu\n",
       Position[0], Position[ITEMS - 1]);
    for (Index = 0; Index < ITEMS; Index++)
        ok(PkgqGetState(Queue, Index) == PkgqInstalled, "item %lu state %d\n", Index, PkgqGetState(Queue, Index));
    FixtureEnd(&Fixture, Queue);
}

START_TEST(PkgqRun)
{
    TestPipeline();
    TestCancelDuringDownload();
    TestDownloadedReportedBeforeInstall();
    TestRequirement();
}
