/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the ordering rules of the package queue scheduler
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <libernt/pkgqueue.h>

#define MAX_ITEMS 8

typedef struct _CORE_FIXTURE
{
    PKGQ_CORE Core;
    PKGQ_STATE States[MAX_ITEMS];
    ULONG Ready[MAX_ITEMS];
    ULONG Flags[MAX_ITEMS];
    ULONG Requires[MAX_ITEMS];
} CORE_FIXTURE;

static VOID
FixtureInit(CORE_FIXTURE *Fixture, ULONG Count)
{
    PkgqCoreInit(&Fixture->Core, Count, Fixture->Flags, Fixture->States, Fixture->Ready, Fixture->Requires);
}

static VOID
TestDownloadsInListOrder(VOID)
{
    CORE_FIXTURE Fixture = { 0 };
    ULONG Index, Expected;

    FixtureInit(&Fixture, 3);
    for (Expected = 0; Expected < 3; Expected++)
    {
        ok(PkgqCoreNextDownload(&Fixture.Core, &Index), "download %lu did not start\n", Expected);
        ok(Index == Expected, "download %lu started item %lu\n", Expected, Index);
        ok(Fixture.States[Index] == PkgqDownloading, "item %lu state %d\n", Index, Fixture.States[Index]);
        PkgqCoreDownloadDone(&Fixture.Core, Expected, TRUE);
        ok(Fixture.States[Expected] == PkgqDownloaded, "item %lu state %d\n", Expected, Fixture.States[Expected]);
    }
    ok(!PkgqCoreNextDownload(&Fixture.Core, &Index), "a download started past the end\n");
    ok(PkgqCoreDownloadsEnded(&Fixture.Core), "downloads did not end\n");
}

static VOID
TestTwoDownloadsAtOnce(VOID)
{
    CORE_FIXTURE Fixture = { 0 };
    ULONG First, Second, Index;

    FixtureInit(&Fixture, 4);
    ok(PkgqCoreNextDownload(&Fixture.Core, &First) && First == 0, "first download\n");
    ok(PkgqCoreNextDownload(&Fixture.Core, &Second) && Second == 1, "a second download did not start beside the first\n");
    ok(Fixture.States[0] == PkgqDownloading && Fixture.States[1] == PkgqDownloading, "states %d %d\n",
       Fixture.States[0], Fixture.States[1]);
    ok(!PkgqCoreNextDownload(&Fixture.Core, &Index), "a third download started while two run\n");

    PkgqCoreDownloadDone(&Fixture.Core, 1, TRUE);
    ok(!PkgqCoreDownloadsEnded(&Fixture.Core), "downloads ended while item 0 downloads\n");
    ok(PkgqCoreNextInstall(&Fixture.Core, &Index) && Index == 1, "the first finished download did not install\n");
    ok(PkgqCoreNextDownload(&Fixture.Core, &Index) && Index == 2, "item 2 did not take the free slot\n");
    ok(!PkgqCoreNextDownload(&Fixture.Core, &Index), "a third download started while two run\n");
    PkgqCoreDownloadDone(&Fixture.Core, 0, TRUE);
    ok(!PkgqCoreNextInstall(&Fixture.Core, &Index), "a second install started while one runs\n");
    PkgqCoreInstallDone(&Fixture.Core, 1, TRUE);
    ok(PkgqCoreNextInstall(&Fixture.Core, &Index) && Index == 0, "item 0 did not install next\n");
    ok(PkgqCoreNextDownload(&Fixture.Core, &Index) && Index == 3, "download 3\n");
    PkgqCoreDownloadDone(&Fixture.Core, 3, TRUE);
    PkgqCoreDownloadDone(&Fixture.Core, 2, TRUE);
    ok(PkgqCoreDownloadsEnded(&Fixture.Core), "downloads did not end\n");
    PkgqCoreInstallDone(&Fixture.Core, 0, TRUE);
    ok(PkgqCoreNextInstall(&Fixture.Core, &Index) && Index == 3, "item 3 did not install in finish order\n");
    PkgqCoreInstallDone(&Fixture.Core, 3, TRUE);
    ok(PkgqCoreNextInstall(&Fixture.Core, &Index) && Index == 2, "item 2 did not install last\n");
    ok(!PkgqCoreFinished(&Fixture.Core), "the queue finished with an install running\n");
    PkgqCoreInstallDone(&Fixture.Core, 2, TRUE);
    ok(PkgqCoreFinished(&Fixture.Core), "the queue did not finish\n");
}

static VOID
TestCancelWithTwoDownloads(VOID)
{
    CORE_FIXTURE Fixture = { 0 };
    ULONG Index;

    FixtureInit(&Fixture, 3);
    ok(PkgqCoreNextDownload(&Fixture.Core, &Index) && Index == 0, "download 0\n");
    ok(PkgqCoreNextDownload(&Fixture.Core, &Index) && Index == 1, "download 1\n");
    PkgqCoreCancel(&Fixture.Core);
    ok(Fixture.States[2] == PkgqCancelled, "item 2 state %d\n", Fixture.States[2]);
    ok(!PkgqCoreNextDownload(&Fixture.Core, &Index), "a download started after the cancel\n");
    PkgqCoreDownloadDone(&Fixture.Core, 0, TRUE);
    ok(!PkgqCoreDownloadsEnded(&Fixture.Core), "downloads ended while item 1 downloads\n");
    ok(!PkgqCoreFinished(&Fixture.Core), "the queue finished while item 1 downloads\n");
    PkgqCoreDownloadDone(&Fixture.Core, 1, FALSE);
    ok(Fixture.States[0] == PkgqCancelled, "item 0 state %d\n", Fixture.States[0]);
    ok(Fixture.States[1] == PkgqFailed, "item 1 state %d\n", Fixture.States[1]);
    ok(PkgqCoreFinished(&Fixture.Core), "the cancelled queue did not finish\n");
}

static VOID
TestInstallStartsWhileNextDownloads(VOID)
{
    CORE_FIXTURE Fixture = { 0 };
    ULONG Download, Install;

    FixtureInit(&Fixture, 2);
    ok(!PkgqCoreNextInstall(&Fixture.Core, &Install), "an install started before any download ended\n");
    ok(PkgqCoreNextDownload(&Fixture.Core, &Download) && Download == 0, "first download\n");
    PkgqCoreDownloadDone(&Fixture.Core, 0, TRUE);
    ok(PkgqCoreNextInstall(&Fixture.Core, &Install) && Install == 0, "item 0 did not install once downloaded\n");
    ok(PkgqCoreNextDownload(&Fixture.Core, &Download) && Download == 1,
       "item 1 did not download while item 0 installs\n");
    ok(!PkgqCoreNextInstall(&Fixture.Core, &Install), "a second install started while one runs\n");
    PkgqCoreDownloadDone(&Fixture.Core, 1, TRUE);
    ok(!PkgqCoreNextInstall(&Fixture.Core, &Install), "item 1 installed while item 0 installs\n");
    PkgqCoreInstallDone(&Fixture.Core, 0, TRUE);
    ok(Fixture.States[0] == PkgqInstalled, "item 0 state %d\n", Fixture.States[0]);
    ok(PkgqCoreNextInstall(&Fixture.Core, &Install) && Install == 1, "item 1 did not install next\n");
    PkgqCoreInstallDone(&Fixture.Core, 1, TRUE);
    ok(PkgqCoreFinished(&Fixture.Core), "the queue did not finish\n");
}

static VOID
TestInstallsInDownloadOrder(VOID)
{
    CORE_FIXTURE Fixture = { 0 };
    ULONG Index, Expected;

    FixtureInit(&Fixture, 4);
    for (Expected = 0; Expected < 4; Expected++)
    {
        ok(PkgqCoreNextDownload(&Fixture.Core, &Index), "download %lu\n", Expected);
        PkgqCoreDownloadDone(&Fixture.Core, Index, TRUE);
    }
    for (Expected = 0; Expected < 4; Expected++)
    {
        ok(PkgqCoreNextInstall(&Fixture.Core, &Index), "install %lu did not start\n", Expected);
        ok(Index == Expected, "install %lu took item %lu\n", Expected, Index);
        PkgqCoreInstallDone(&Fixture.Core, Index, TRUE);
    }
    ok(PkgqCoreFinished(&Fixture.Core), "the queue did not finish\n");
}

static VOID
TestFailedDownloadIsNotInstalled(VOID)
{
    CORE_FIXTURE Fixture = { 0 };
    ULONG Index;

    FixtureInit(&Fixture, 3);
    ok(PkgqCoreNextDownload(&Fixture.Core, &Index) && Index == 0, "download 0\n");
    PkgqCoreDownloadDone(&Fixture.Core, 0, FALSE);
    ok(Fixture.States[0] == PkgqFailed, "item 0 state %d\n", Fixture.States[0]);
    ok(!PkgqCoreNextInstall(&Fixture.Core, &Index), "a failed download was installed\n");
    ok(PkgqCoreNextDownload(&Fixture.Core, &Index) && Index == 1, "the queue stopped after a failed download\n");
    PkgqCoreDownloadDone(&Fixture.Core, 1, TRUE);
    ok(PkgqCoreNextInstall(&Fixture.Core, &Index) && Index == 1, "item 1 did not install\n");
    PkgqCoreInstallDone(&Fixture.Core, 1, FALSE);
    ok(Fixture.States[1] == PkgqFailed, "item 1 state %d\n", Fixture.States[1]);
    ok(PkgqCoreNextDownload(&Fixture.Core, &Index) && Index == 2, "the queue stopped after a failed install\n");
    PkgqCoreDownloadDone(&Fixture.Core, 2, TRUE);
    ok(PkgqCoreNextInstall(&Fixture.Core, &Index) && Index == 2, "item 2 did not install\n");
    PkgqCoreInstallDone(&Fixture.Core, 2, TRUE);
    ok(PkgqCoreFinished(&Fixture.Core), "the queue did not finish\n");
}

static VOID
TestInstallLastWaitsForEveryDownload(VOID)
{
    CORE_FIXTURE Fixture = { 0 };
    ULONG Index;

    Fixture.Flags[0] = PKGQ_ITEM_INSTALL_LAST;
    FixtureInit(&Fixture, 3);
    ok(PkgqCoreNextDownload(&Fixture.Core, &Index) && Index == 0, "download 0\n");
    PkgqCoreDownloadDone(&Fixture.Core, 0, TRUE);
    ok(!PkgqCoreNextInstall(&Fixture.Core, &Index), "an install-last item installed while downloads remain\n");
    ok(PkgqCoreNextDownload(&Fixture.Core, &Index) && Index == 1, "download 1\n");
    PkgqCoreDownloadDone(&Fixture.Core, 1, TRUE);
    ok(PkgqCoreNextInstall(&Fixture.Core, &Index) && Index == 1, "item 1 did not pass the held item\n");
    ok(PkgqCoreNextDownload(&Fixture.Core, &Index) && Index == 2, "download 2\n");
    PkgqCoreInstallDone(&Fixture.Core, 1, TRUE);
    ok(!PkgqCoreNextInstall(&Fixture.Core, &Index), "an install-last item installed during the last download\n");
    PkgqCoreDownloadDone(&Fixture.Core, 2, TRUE);
    ok(PkgqCoreNextInstall(&Fixture.Core, &Index) && Index == 0,
       "the held item did not install first once downloads ended (item %lu)\n", Index);
    PkgqCoreInstallDone(&Fixture.Core, 0, TRUE);
    ok(PkgqCoreNextInstall(&Fixture.Core, &Index) && Index == 2, "item 2 did not install after it\n");
    PkgqCoreInstallDone(&Fixture.Core, 2, TRUE);
    ok(PkgqCoreFinished(&Fixture.Core), "the queue did not finish\n");
}

static VOID
TestRequirementRules(VOID)
{
    CORE_FIXTURE Fixture = { 0 };
    ULONG Index;

    FixtureInit(&Fixture, 4);
    for (Index = 0; Index < 4; Index++)
        ok(Fixture.Requires[Index] == PKGQ_NO_REQUIREMENT, "item %lu starts with requirement %lu\n", Index,
           Fixture.Requires[Index]);
    ok(!PkgqCoreRequire(&Fixture.Core, 2, 2), "an item was allowed to require itself\n");
    ok(PkgqCoreRequire(&Fixture.Core, 0, 1), "item 0 could not require item 1\n");
    ok(PkgqCoreRequire(&Fixture.Core, 1, 2), "item 1 could not require item 2\n");
    ok(!PkgqCoreRequire(&Fixture.Core, 2, 0), "a cycle through three items was allowed\n");
    ok(!PkgqCoreRequire(&Fixture.Core, 2, 1), "a cycle through two items was allowed\n");
    ok(PkgqCoreRequire(&Fixture.Core, 3, 1), "two items could not require the same item\n");
    ok(Fixture.Requires[2] == PKGQ_NO_REQUIREMENT, "a refused requirement was kept (%lu)\n", Fixture.Requires[2]);
    ok(Fixture.Requires[0] == 1 && Fixture.Requires[1] == 2 && Fixture.Requires[3] == 1,
       "requirements %lu %lu %lu\n", Fixture.Requires[0], Fixture.Requires[1], Fixture.Requires[3]);
}

static VOID
TestRequirementInstallsFirst(VOID)
{
    CORE_FIXTURE Fixture = { 0 };
    ULONG Index;

    FixtureInit(&Fixture, 3);
    ok(PkgqCoreRequire(&Fixture.Core, 0, 1), "item 0 could not require item 1\n");
    ok(PkgqCoreNextDownload(&Fixture.Core, &Index) && Index == 0, "download 0\n");
    PkgqCoreDownloadDone(&Fixture.Core, 0, TRUE);
    ok(!PkgqCoreNextInstall(&Fixture.Core, &Index), "item 0 installed before the item it requires (%lu)\n", Index);
    ok(!PkgqCoreFinished(&Fixture.Core), "the queue finished with an item waiting\n");
    ok(PkgqCoreNextDownload(&Fixture.Core, &Index) && Index == 1, "download 1\n");
    ok(PkgqCoreNextDownload(&Fixture.Core, &Index) && Index == 2, "download 2\n");
    PkgqCoreDownloadDone(&Fixture.Core, 2, TRUE);
    ok(PkgqCoreNextInstall(&Fixture.Core, &Index) && Index == 2, "item 2 did not pass the waiting item (%lu)\n", Index);
    PkgqCoreInstallDone(&Fixture.Core, 2, TRUE);
    ok(!PkgqCoreNextInstall(&Fixture.Core, &Index), "item 0 installed while item 1 downloads (%lu)\n", Index);
    PkgqCoreDownloadDone(&Fixture.Core, 1, TRUE);
    ok(PkgqCoreNextInstall(&Fixture.Core, &Index) && Index == 1, "the required item did not install first (%lu)\n",
       Index);
    ok(Fixture.States[0] == PkgqDownloaded, "item 0 state %d while its requirement installs\n", Fixture.States[0]);
    PkgqCoreInstallDone(&Fixture.Core, 1, TRUE);
    ok(PkgqCoreNextInstall(&Fixture.Core, &Index) && Index == 0, "item 0 did not install after item 1\n");
    PkgqCoreInstallDone(&Fixture.Core, 0, TRUE);
    ok(PkgqCoreFinished(&Fixture.Core), "the queue did not finish\n");
}

static VOID
TestFailedRequirementReleasesItem(VOID)
{
    CORE_FIXTURE Fixture = { 0 };
    ULONG Index;

    FixtureInit(&Fixture, 2);
    ok(PkgqCoreRequire(&Fixture.Core, 0, 1), "item 0 could not require item 1\n");
    ok(PkgqCoreNextDownload(&Fixture.Core, &Index) && Index == 0, "download 0\n");
    ok(PkgqCoreNextDownload(&Fixture.Core, &Index) && Index == 1, "download 1\n");
    PkgqCoreDownloadDone(&Fixture.Core, 0, TRUE);
    ok(!PkgqCoreNextInstall(&Fixture.Core, &Index), "item 0 installed while item 1 downloads (%lu)\n", Index);
    PkgqCoreDownloadDone(&Fixture.Core, 1, FALSE);
    ok(PkgqCoreNextInstall(&Fixture.Core, &Index) && Index == 0, "item 0 stayed held after item 1 failed\n");
    PkgqCoreInstallDone(&Fixture.Core, 0, FALSE);
    ok(PkgqCoreFinished(&Fixture.Core), "the queue did not finish\n");

    FixtureInit(&Fixture, 2);
    ok(PkgqCoreRequire(&Fixture.Core, 1, 0), "item 1 could not require item 0\n");
    ok(PkgqCoreNextDownload(&Fixture.Core, &Index) && Index == 0, "download 0\n");
    ok(PkgqCoreNextDownload(&Fixture.Core, &Index) && Index == 1, "download 1\n");
    PkgqCoreDownloadDone(&Fixture.Core, 1, TRUE);
    PkgqCoreDownloadDone(&Fixture.Core, 0, TRUE);
    ok(PkgqCoreNextInstall(&Fixture.Core, &Index) && Index == 0, "item 0 did not install first (%lu)\n", Index);
    PkgqCoreInstallDone(&Fixture.Core, 0, FALSE);
    ok(PkgqCoreNextInstall(&Fixture.Core, &Index) && Index == 1, "item 1 stayed held after item 0 failed\n");
    PkgqCoreInstallDone(&Fixture.Core, 1, TRUE);
    ok(PkgqCoreFinished(&Fixture.Core), "the queue did not finish\n");
}

static VOID
TestRequirementChainAndInstallLast(VOID)
{
    CORE_FIXTURE Fixture = { 0 };
    ULONG Index, Expected;

    Fixture.Flags[2] = PKGQ_ITEM_INSTALL_LAST;
    FixtureInit(&Fixture, 4);
    ok(PkgqCoreRequire(&Fixture.Core, 0, 1), "item 0 could not require item 1\n");
    ok(PkgqCoreRequire(&Fixture.Core, 1, 2), "item 1 could not require item 2\n");
    for (Index = 0; Index < 4; Index++)
    {
        ULONG Started;

        ok(PkgqCoreNextDownload(&Fixture.Core, &Started) && Started == Index, "download %lu\n", Index);
        PkgqCoreDownloadDone(&Fixture.Core, Started, TRUE);
        if (Index == 1)
            ok(!PkgqCoreNextInstall(&Fixture.Core, &Started), "a held item installed (%lu)\n", Started);
    }
    for (Expected = 0; Expected < 4; Expected++)
    {
        static const ULONG Order[] = { 2, 1, 0, 3 };

        ok(PkgqCoreNextInstall(&Fixture.Core, &Index), "install %lu did not start\n", Expected);
        ok(Index == Order[Expected], "install %lu took item %lu, expected item %lu\n", Expected, Index, Order[Expected]);
        PkgqCoreInstallDone(&Fixture.Core, Index, TRUE);
    }
    ok(PkgqCoreFinished(&Fixture.Core), "the queue did not finish\n");
}

static VOID
TestCancelWithItemWaiting(VOID)
{
    CORE_FIXTURE Fixture = { 0 };
    ULONG Index;

    FixtureInit(&Fixture, 2);
    ok(PkgqCoreRequire(&Fixture.Core, 0, 1), "item 0 could not require item 1\n");
    ok(PkgqCoreNextDownload(&Fixture.Core, &Index) && Index == 0, "download 0\n");
    ok(PkgqCoreNextDownload(&Fixture.Core, &Index) && Index == 1, "download 1\n");
    PkgqCoreDownloadDone(&Fixture.Core, 0, TRUE);
    PkgqCoreCancel(&Fixture.Core);
    ok(Fixture.States[0] == PkgqCancelled, "the waiting item was not cancelled (%d)\n", Fixture.States[0]);
    ok(!PkgqCoreFinished(&Fixture.Core), "the queue finished while item 1 downloads\n");
    PkgqCoreDownloadDone(&Fixture.Core, 1, TRUE);
    ok(!PkgqCoreNextInstall(&Fixture.Core, &Index), "an install started after the cancel\n");
    ok(PkgqCoreFinished(&Fixture.Core), "the cancelled queue did not finish\n");
}

static VOID
TestCancel(VOID)
{
    CORE_FIXTURE Fixture = { 0 };
    ULONG Index, Download, Install;

    FixtureInit(&Fixture, 5);
    ok(PkgqCoreNextDownload(&Fixture.Core, &Download) && Download == 0, "download 0\n");
    PkgqCoreDownloadDone(&Fixture.Core, 0, TRUE);
    ok(PkgqCoreNextInstall(&Fixture.Core, &Install) && Install == 0, "install 0\n");
    ok(PkgqCoreNextDownload(&Fixture.Core, &Download) && Download == 1, "download 1\n");
    PkgqCoreDownloadDone(&Fixture.Core, 1, TRUE);
    ok(PkgqCoreNextDownload(&Fixture.Core, &Download) && Download == 2, "download 2\n");

    PkgqCoreCancel(&Fixture.Core);
    ok(Fixture.States[1] == PkgqCancelled, "a downloaded item was not cancelled (%d)\n", Fixture.States[1]);
    ok(Fixture.States[3] == PkgqCancelled && Fixture.States[4] == PkgqCancelled, "queued items were not cancelled\n");
    ok(Fixture.States[0] == PkgqInstalling, "the running install changed state (%d)\n", Fixture.States[0]);
    ok(Fixture.States[2] == PkgqDownloading, "the running download changed state (%d)\n", Fixture.States[2]);
    ok(!PkgqCoreNextDownload(&Fixture.Core, &Index), "a download started after the cancel\n");
    ok(!PkgqCoreFinished(&Fixture.Core), "the queue finished with work running\n");

    PkgqCoreDownloadDone(&Fixture.Core, 2, TRUE);
    ok(Fixture.States[2] == PkgqCancelled, "a download ending after the cancel was kept (%d)\n", Fixture.States[2]);
    PkgqCoreInstallDone(&Fixture.Core, 0, TRUE);
    ok(Fixture.States[0] == PkgqInstalled, "the running install did not complete (%d)\n", Fixture.States[0]);
    ok(!PkgqCoreNextInstall(&Fixture.Core, &Index), "an install started after the cancel\n");
    ok(PkgqCoreFinished(&Fixture.Core), "the cancelled queue did not finish\n");
}

static VOID
TestEmptyQueue(VOID)
{
    CORE_FIXTURE Fixture = { 0 };
    ULONG Index;

    FixtureInit(&Fixture, 0);
    ok(!PkgqCoreNextDownload(&Fixture.Core, &Index), "an empty queue started a download\n");
    ok(!PkgqCoreNextInstall(&Fixture.Core, &Index), "an empty queue started an install\n");
    ok(PkgqCoreFinished(&Fixture.Core), "an empty queue did not finish\n");
}

START_TEST(PkgqCore)
{
    TestDownloadsInListOrder();
    TestTwoDownloadsAtOnce();
    TestCancelWithTwoDownloads();
    TestInstallStartsWhileNextDownloads();
    TestInstallsInDownloadOrder();
    TestFailedDownloadIsNotInstalled();
    TestInstallLastWaitsForEveryDownload();
    TestRequirementRules();
    TestRequirementInstallsFirst();
    TestFailedRequirementReleasesItem();
    TestRequirementChainAndInstallLast();
    TestCancelWithItemWaiting();
    TestCancel();
    TestEmptyQueue();
}
