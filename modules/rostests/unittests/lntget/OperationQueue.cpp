/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests the download and install queue of the lntget catalog window
 * COPYRIGHT:   Copyright 2026 Ahmed Arif
 */

#include <apitest.h>

#include "opqueue.hpp"

using namespace lntget;

static void TestTwoDownloadsThenOneInstall()
{
    OperationQueue queue;
    const uint32_t a = queue.Add("a", true), b = queue.Add("b", true), c = queue.Add("c", true);
    uint32_t id = 0;

    ok(a && b && c && a != b && b != c, "ids %u %u %u\n", a, b, c);
    ok(queue.NextDownload(id) && id == a, "first download %u\n", id);
    ok(queue.NextDownload(id) && id == b, "second download %u\n", id);
    ok(!queue.NextDownload(id), "a third download started while two run\n");
    ok(queue.Downloading() == 2, "%u downloads\n", queue.Downloading());
    ok(queue.State(c) == QueueState::Waiting, "c state %d\n", (int)queue.State(c));
    ok(!queue.NextInstall(id), "an install started before any download ended\n");

    queue.DownloadDone(b, true);
    ok(queue.State(b) == QueueState::Downloaded, "b state %d\n", (int)queue.State(b));
    ok(queue.NextInstall(id) && id == b, "the first finished download did not install first (%u)\n", id);
    ok(queue.NextDownload(id) && id == c, "c did not take the free slot (%u)\n", id);
    queue.DownloadDone(a, true);
    ok(!queue.NextInstall(id), "a second install started while one runs\n");
    queue.InstallDone(b, true);
    ok(queue.State(b) == QueueState::Done, "b state %d\n", (int)queue.State(b));
    ok(queue.NextInstall(id) && id == a, "a did not install next (%u)\n", id);
    queue.DownloadDone(c, true);
    queue.InstallDone(a, true);
    ok(queue.NextInstall(id) && id == c, "c did not install last (%u)\n", id);
    ok(!queue.Idle(), "the queue is idle while c installs\n");
    queue.InstallDone(c, true);
    ok(queue.Idle(), "the queue is not idle after every install\n");
}

static void TestDownloadOnlyEndsAfterDownload()
{
    OperationQueue queue;
    const uint32_t a = queue.Add("a", false);
    uint32_t id = 0;

    ok(queue.NextDownload(id) && id == a, "download %u\n", id);
    queue.DownloadDone(a, true);
    ok(queue.State(a) == QueueState::Done, "a download-only item is %d after its download\n", (int)queue.State(a));
    ok(!queue.NextInstall(id), "a download-only item was installed\n");
    ok(queue.Idle(), "the queue is not idle\n");
}

static void TestFailuresAndAgreements()
{
    OperationQueue queue;
    const uint32_t a = queue.Add("a", true), b = queue.Add("b", true), c = queue.Add("c", true);
    uint32_t id = 0;

    ok(queue.NextDownload(id) && id == a, "download a\n");
    ok(queue.NextDownload(id) && id == b, "download b\n");
    queue.DownloadDone(a, false);
    ok(queue.State(a) == QueueState::Failed, "a state %d\n", (int)queue.State(a));
    ok(!queue.NextInstall(id), "a failed download was installed\n");
    queue.DownloadNeedsAgreement(b);
    ok(queue.State(b) == QueueState::NeedsAgreement, "b state %d\n", (int)queue.State(b));
    ok(queue.Downloading() == 0, "%u downloads after both ended\n", queue.Downloading());
    ok(queue.NextDownload(id) && id == c, "c did not start after the slots freed (%u)\n", id);
    queue.DownloadDone(c, true);
    ok(queue.NextInstall(id) && id == c, "install c\n");
    queue.InstallDone(c, false);
    ok(queue.State(c) == QueueState::Failed, "c state %d\n", (int)queue.State(c));
    ok(queue.Idle(), "the queue is not idle\n");
}

static void TestOnePackageOnce()
{
    OperationQueue queue;
    const uint32_t a = queue.Add("a", true);
    uint32_t id = 0;

    ok(a != 0, "add a\n");
    ok(queue.Add("a", false) == 0, "the same package was queued twice\n");
    ok(queue.Busy("a") && !queue.Busy("b"), "busy a %d b %d\n", queue.Busy("a"), queue.Busy("b"));
    ok(queue.NextDownload(id) && id == a, "download a\n");
    queue.DownloadNeedsAgreement(a);
    ok(!queue.Busy("a"), "a package waiting for its agreements stays busy\n");
    const uint32_t again = queue.Add("a", true);
    ok(again != 0 && again != a, "the package was not queued again after its agreements (%u)\n", again);
    ok(queue.Entries().size() == 2, "%u entries\n", (unsigned)queue.Entries().size());
}

static void TestCancel()
{
    OperationQueue queue;
    const uint32_t a = queue.Add("a", true), b = queue.Add("b", true), c = queue.Add("c", true);
    uint32_t id = 0;

    ok(queue.NextDownload(id) && id == a, "download a\n");
    queue.DownloadDone(a, true);
    ok(queue.NextDownload(id) && id == b, "download b\n");
    queue.Cancel();
    ok(queue.State(a) == QueueState::Cancelled, "a downloaded item was not cancelled (%d)\n", (int)queue.State(a));
    ok(queue.State(c) == QueueState::Cancelled, "a waiting item was not cancelled (%d)\n", (int)queue.State(c));
    ok(queue.State(b) == QueueState::Downloading, "the running download changed (%d)\n", (int)queue.State(b));
    ok(!queue.NextInstall(id), "an install started after the cancel\n");
    ok(!queue.NextDownload(id), "a download started after the cancel\n");
    queue.DownloadDone(b, true);
    ok(queue.State(b) == QueueState::Cancelled, "a download ending after the cancel was kept (%d)\n", (int)queue.State(b));
    ok(!queue.NextInstall(id), "an install started after the cancel\n");
    ok(queue.Add("d", true) == 0, "a package was added after the cancel\n");
    ok(queue.Idle(), "the queue is not idle\n");
}

START_TEST(OperationQueue)
{
    TestTwoDownloadsThenOneInstall();
    TestDownloadOnlyEndsAfterDownload();
    TestFailuresAndAgreements();
    TestOnePackageOnce();
    TestCancel();
}
