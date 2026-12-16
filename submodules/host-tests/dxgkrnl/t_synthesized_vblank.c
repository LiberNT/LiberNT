/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify synthesized v-blank period, due-time, raster scanline, and cross-adapter queueing (LNT-76)
 * COPYRIGHT:   Copyright 2026 Numan Bashir <kemnem56@gmail.com>
 */

#include "drivers/directx/dxgkrnl/present_queue_core.c"
#include <hostrt.h>

static VOID
TestSynthesizedPeriod(VOID)
{
    ULONGLONG Period;

    Period = DxgkPresentVBlankSynthesizedPeriod(144, 1);
    HOST_CHECK_MSG(Period == 10000000ULL / 144, "144 Hz period: got %llu", (unsigned long long)Period);

    Period = DxgkPresentVBlankSynthesizedPeriod(240, 1);
    HOST_CHECK_MSG(Period == 10000000ULL / 240, "240 Hz period: got %llu", (unsigned long long)Period);

    Period = DxgkPresentVBlankSynthesizedPeriod(60000, 1001);
    HOST_CHECK_MSG(Period == (10000000ULL * 1001ULL) / 60000ULL,
                   "59.94 Hz period: got %llu", (unsigned long long)Period);

    Period = DxgkPresentVBlankSynthesizedPeriod(0, 0);
    HOST_CHECK(Period == 10000000ULL / 60);

    Period = DxgkPresentVBlankSynthesizedPeriod(1, 1);
    HOST_CHECK(Period == DXGK_VBLANK_WAIT_TIMEOUT_100NS);
}

static VOID
TestSynthesizedNextDue(VOID)
{
    const ULONGLONG Period = 10000000ULL / 144;
    LONGLONG Due;

    Due = DxgkPresentVBlankSynthesizedNextDue(0, Period);
    HOST_CHECK(Due == -(LONGLONG)Period);

    Due = DxgkPresentVBlankSynthesizedNextDue(Period * 5, Period);
    HOST_CHECK(Due == -(LONGLONG)Period);

    Due = DxgkPresentVBlankSynthesizedNextDue(Period * 5 + 10000ULL, Period);
    HOST_CHECK(Due == -(LONGLONG)(Period - 10000ULL));
}

static VOID
TestSynthesizedScanLine(VOID)
{
    const ULONGLONG Period = 10000000ULL / 120; /* 83333 * 100ns */
    const ULONG Height = 1080;
    ULONG ScanLine = 9999;
    BOOLEAN InVBlank = TRUE;

    /* Start of frame: line 0, active scanout. */
    DxgkPresentSynthesizedScanLine(0, Period, Height, &ScanLine, &InVBlank);
    HOST_CHECK(!InVBlank && ScanLine == 0);

    /* Mid-frame: active scanout, roughly half of total lines. */
    DxgkPresentSynthesizedScanLine(Period / 2, Period, Height, &ScanLine, &InVBlank);
    HOST_CHECK(!InVBlank && ScanLine > 500 && ScanLine < 600);

    /* End of frame (last 2%): inside vertical blank, ScanLine == 0. */
    DxgkPresentSynthesizedScanLine(Period - Period / 50, Period, Height, &ScanLine, &InVBlank);
    HOST_CHECK(InVBlank && ScanLine == 0);

    /* Zero height always reports vertical blank at line 0. */
    DxgkPresentSynthesizedScanLine(Period / 2, Period, 0, &ScanLine, &InVBlank);
    HOST_CHECK(InVBlank && ScanLine == 0);
}

static VOID
TestCrossAdapterAction(VOID)
{
    HOST_CHECK(DxgkPresentCrossAdapterAction(0, FALSE) == DxgkCrossPresentCopy);
    HOST_CHECK(DxgkPresentCrossAdapterAction(0, TRUE) == DxgkCrossPresentCopy);
    HOST_CHECK(DxgkPresentCrossAdapterAction(1, TRUE) == DxgkCrossPresentQueue);
    HOST_CHECK(DxgkPresentCrossAdapterAction(2, TRUE) == DxgkCrossPresentQueue);
    HOST_CHECK(DxgkPresentCrossAdapterAction(1, FALSE) == DxgkCrossPresentCopyThenWait);
}

int
main(void)
{
    TestSynthesizedPeriod();
    TestSynthesizedNextDue();
    TestSynthesizedScanLine();
    TestCrossAdapterAction();
    return HOST_CHECK_DONE();
}
