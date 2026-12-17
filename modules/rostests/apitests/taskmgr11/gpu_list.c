/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the adapters the Performance page lists as GPUs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include "gpu_list.h"

#define HARDWARE FALSE
#define SOFTWARE TRUE

static void CheckSelection(const char *name, const BOOL *software, int count,
                           const int *expected, int expectedCount)
{
    int listed[8];
    int listedCount;
    int i;

    for (i = 0; i < 8; i++)
        listed[i] = -1;
    listedCount = TmGpuSelect(software, count, listed);
    ok(listedCount == expectedCount, "%s: listed %d adapters, expected %d\n",
       name, listedCount, expectedCount);
    for (i = 0; i < expectedCount && i < listedCount; i++)
    {
        ok(listed[i] == expected[i], "%s: entry %d is adapter %d, expected %d\n",
           name, i, listed[i], expected[i]);
    }
    for (i = listedCount; i < 8; i++)
        ok(listed[i] == -1, "%s: entry %d past the list was written\n", name, i);
}

START_TEST(gpu_list)
{
    static const BOOL hardwareThenBasicRender[] = { HARDWARE, SOFTWARE };
    static const int hardwareThenBasicRenderListed[] = { 0 };
    static const BOOL basicRenderThenHardware[] = { SOFTWARE, HARDWARE };
    static const int basicRenderThenHardwareListed[] = { 1 };
    static const BOOL twoHardwareAndBasicRender[] = { HARDWARE, SOFTWARE, HARDWARE };
    static const int twoHardwareAndBasicRenderListed[] = { 0, 2 };
    static const BOOL basicFallbackPair[] = { SOFTWARE, HARDWARE, SOFTWARE };
    static const int basicFallbackPairListed[] = { 1 };
    static const BOOL basicRenderAlone[] = { SOFTWARE };
    static const BOOL basicDisplayAndBasicRender[] = { SOFTWARE, SOFTWARE };
    static const BOOL hardwareAlone[] = { HARDWARE };
    static const int hardwareAloneListed[] = { 0 };

    CheckSelection("hardware then Basic Render", hardwareThenBasicRender, 2,
                   hardwareThenBasicRenderListed, 1);
    CheckSelection("Basic Render then hardware", basicRenderThenHardware, 2,
                   basicRenderThenHardwareListed, 1);
    CheckSelection("two hardware GPUs and Basic Render", twoHardwareAndBasicRender, 3,
                   twoHardwareAndBasicRenderListed, 2);
    CheckSelection("Basic Display and Basic Render beside hardware", basicFallbackPair, 3,
                   basicFallbackPairListed, 1);
    CheckSelection("Basic Render alone", basicRenderAlone, 1, NULL, 0);
    CheckSelection("Basic Display and Basic Render alone", basicDisplayAndBasicRender, 2, NULL, 0);
    CheckSelection("hardware alone", hardwareAlone, 1, hardwareAloneListed, 1);
    CheckSelection("no adapter", NULL, 0, NULL, 0);
}
