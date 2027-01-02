/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Task Manager refresh intervals and interface rates
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "app.h"
#include "network_sampling.h"
#include <apitest.h>

static int refreshes;

static void CountRefresh(const MIB_IF_ROW2*, NetSnapshot*)
{
    ++refreshes;
}

static void TestAdapters()
{
    NetworkSample sample = {};
    MIB_IF_ROW2 rows[11] = {};
    for (DWORD i = 0; i < _countof(rows); ++i)
    {
        rows[i].InterfaceIndex = i + 1;
        rows[i].InterfaceLuid.Value = i + 1;
        rows[i].OperStatus = IfOperStatusUp;
        rows[i].Type = MIB_IF_TYPE_ETHERNET;
    }
    rows[9].Type = MIB_IF_TYPE_LOOPBACK;
    rows[10].Type = IF_TYPE_TUNNEL;
    TmSampleAdapters(sample, rows, _countof(rows), 1, CountRefresh);
    ok(sample.available && sample.adapters.n == 9, "Include ninth NIC and skip loopback and tunnel\n");
    if (sample.adapters.n != 9)
        return;
    rows[8].InOctets = 4600000000ULL;
    rows[8].OutOctets = 9500000000ULL;
    TmSampleAdapters(sample, rows, _countof(rows), 4, CountRefresh);
    ok(sample.recvBps == 1150000000.0 && sample.sendBps == 2375000000.0,
       "Include full-width traffic from the ninth interface in both totals\n");

    ULONGLONG selected = sample.adapters[8].luid;
    MIB_IF_ROW2 first = rows[0];
    rows[0] = rows[8];
    rows[8] = first;
    rows[0].InOctets += 100;
    TmSampleAdapters(sample, rows, _countof(rows), 1, CountRefresh);
    ok(sample.Find(selected) == 0 && sample.adapters[0].recvBps == 100, "Selection and baseline follow LUID\n");

    int history = sample.adapters[0].hRecv.count;
    TmSampleAdapters(sample, NULL, 0, 1, CountRefresh);
    ok(!sample.available && sample.adapters.n == 9 && sample.adapters[0].hRecv.count == history,
       "A failed poll must preserve history\n");
    rows[0].InOctets += 1000000;
    TmSampleAdapters(sample, rows, _countof(rows), 1, CountRefresh);
    ok(sample.available && sample.recvBps == 0, "Prime counters after a missed poll\n");

    refreshes = 0;
    rows[0].OperStatus = IfOperStatusDown;
    TmSampleAdapters(sample, rows, _countof(rows), 1, CountRefresh);
    ok(refreshes == 1, "Refresh metadata on disconnect\n");
    rows[0].OperStatus = IfOperStatusUp;
    rows[0].InOctets += 200;
    TmSampleAdapters(sample, rows, _countof(rows), 1, CountRefresh);
    ok(refreshes == 2 && sample.recvBps == 0, "Refresh metadata and prime on reconnect\n");
    rows[0].InterfaceLuid.Value = 42;
    TmSampleAdapters(sample, rows, _countof(rows), 1, CountRefresh);
    ok(sample.Find(selected) == -1 && sample.adapters[0].hRecv.count == 1, "Reused interface index\n");
    TmSampleAdapters(sample, rows, 0, 1, CountRefresh);
    ok(sample.available && !sample.adapters.n, "Empty successful poll removes interfaces\n");
}

static void TestGraphTime()
{
    HistRing ring = {};
    DWORD tick = 0xfffff000;
    ring.PushAt(1, tick);
    for (int i = 0; i < 30; ++i)
        ring.PushAt(2, tick += TmTimerMs(SPD_HIGH));
    ok(ring.AgeFraction(0) == 0.5, "Half window across tick wrap\n");
    for (int i = 0; i < 7; ++i)
        ring.PushAt(3, tick += TmTimerMs(SPD_LOW));
    ring.PushAt(4, tick += 2000);
    ok(ring.AgeFraction(0) == 1.0 && ring.AgeFraction(30) == 0.5,
       "Mixed intervals must preserve elapsed time\n");
    for (int i = 0; i < 16; ++i)
        ring.PushAt(5, tick += TmTimerMs(SPD_LOW));
    ok(ring.count == 16 && ring.AgeFraction(0) == 1.0 && ring.Max() == 5, "Low speed window\n");
    ring.PushAt(2, tick + 60001);
    ok(ring.count == 1 && ring.Last() == 2 && ring.Max() == 2, "Expired history after suspension\n");
}

START_TEST(sampling)
{
    const ULONGLONG Boundary = 1ULL << 32;
    const ULONGLONG Deltas[] = { 0, Boundary - 1, Boundary, Boundary + 1, 4600000000ULL, 9500000000ULL };
    NetSnapshot Net = {};

    ok(TmTimerMs(SPD_HIGH) == 1000 && TmTimerMs(SPD_NORMAL) == 1000, "High refresh speed\n");
    ok(TmTimerMs(SPD_NORMAL) < TmTimerMs(SPD_LOW), "Low refresh speed\n");
    ok(TmTimerMs(SPD_PAUSED) == 0, "Paused refresh speed\n");

    Net.prevIn = Boundary + 9;
    Net.prevOut = Boundary * 2 + 7;
    for (ULONGLONG Delta : Deltas)
    {
        ok(TmOctetRate(Boundary + 9 + Delta, Net.prevIn, 4) == Delta / 4.0, "Receive delta %I64u\n", Delta);
        ok(TmOctetRate(Boundary * 2 + 7 + Delta, Net.prevOut, 1) == Delta, "Send delta %I64u\n", Delta);
    }
    ok(TmOctetRate(2, Net.prevIn, 1) == 0, "Counter reset\n");
    ok(TmOctetRate(10, 1, 0) == 0, "Empty interval\n");
    TestAdapters();
    TestGraphTime();
}
