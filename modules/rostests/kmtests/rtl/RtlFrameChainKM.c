/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for stack walks and back traces in kernel mode
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

#define RECURSION 20

static PVOID Frames[64], Skipped[64];
static volatile LONG Depth;

static DECLSPEC_NOINLINE VOID TestWalk(VOID)
{
    ULONG Total, Captured, Hash, Sum = 0, i;

    Total = RtlWalkFrameChain(Frames, RTL_NUMBER_OF(Frames), 0);
    ok(Total > RECURSION && Total < RTL_NUMBER_OF(Frames), "%lu frames\n", Total);
    if (Total <= RECURSION)
        return;

    RtlFillMemory(Skipped, sizeof(Skipped), 0xCC);
    ok_eq_ulong(RtlWalkFrameChain(Skipped, 10, 4 << 8), 10UL);
    ok_eq_bool(RtlEqualMemory(&Skipped[1], &Frames[5], 5 * sizeof(PVOID)), TRUE);
    ok(Skipped[6] == (PVOID)(LONG_PTR)-0x3333333333333334LL, "Wrote %p past the end\n", Skipped[6]);
    ok_eq_ulong(RtlWalkFrameChain(Skipped, RTL_NUMBER_OF(Skipped), 4 << 8), Total);
    ok_eq_ulong(RtlWalkFrameChain(Skipped, 0, 0), 0UL);

    Captured = RtlCaptureStackBackTrace(0, RTL_NUMBER_OF(Frames), Frames, &Hash);
    ok_eq_ulong(Captured, Total);
    for (i = 0; i < Captured; i++)
        Sum += PtrToUlong(Frames[i]);
    ok_eq_hex(Hash, Sum);
    ok_eq_ulong(RtlCaptureStackBackTrace(3, 5, Skipped, NULL), 5UL);
    ok_eq_bool(RtlEqualMemory(Skipped, &Frames[3], 5 * sizeof(PVOID)), TRUE);
    ok_eq_ulong(RtlCaptureStackBackTrace(0xFE, 5, Skipped, NULL), 0UL);
    ok_eq_ulong(RtlCaptureStackBackTrace(MAXULONG, 5, Skipped, NULL), 0UL);
}

static DECLSPEC_NOINLINE VOID Recurse(ULONG Levels)
{
    if (Levels == 0)
        TestWalk();
    else
        Recurse(Levels - 1);
    InterlockedIncrement(&Depth);
}

START_TEST(RtlFrameChainKM)
{
    Recurse(RECURSION);
}
