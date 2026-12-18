/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the GPUs and engines the Performance page shows
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <d3dkmthk.h>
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

static void CheckGraphs(const char *name, const ULONG *engineTypes, int engineCount,
                        const int *expected, int expectedCount)
{
    int graph[4] = { -1, -1, -1, -1 };
    const double idle[32] = { 0 };
    int graphCount;
    int i;

    graphCount = TmGpuGraphEngines(engineTypes, idle, engineCount, graph, 4);
    ok(graphCount == expectedCount, "%s: %d graphs, expected %d\n", name, graphCount, expectedCount);
    for (i = 0; i < expectedCount && i < graphCount; i++)
        ok(graph[i] == expected[i], "%s: graph %d shows engine %d, expected %d\n", name, i, graph[i], expected[i]);
    for (i = graphCount; i < 4; i++)
        ok(graph[i] == -1, "%s: graph %d past the list was written\n", name, i);
}

static void TestGraphEngines(void)
{
    static const ULONG encodeAndDecode[] =
    {
        DXGK_ENGINE_TYPE_3D, DXGK_ENGINE_TYPE_OTHER, DXGK_ENGINE_TYPE_COPY, DXGK_ENGINE_TYPE_COPY,
        DXGK_ENGINE_TYPE_VIDEO_DECODE, DXGK_ENGINE_TYPE_VIDEO_ENCODE, DXGK_ENGINE_TYPE_VIDEO_PROCESSING
    };
    static const int encodeAndDecodeGraphs[] = { 0, 2, 5, 4 };
    static const ULONG noEncode[] =
    {
        DXGK_ENGINE_TYPE_3D, DXGK_ENGINE_TYPE_OTHER, DXGK_ENGINE_TYPE_VIDEO_DECODE, DXGK_ENGINE_TYPE_CRYPTO,
        DXGK_ENGINE_TYPE_VIDEO_DECODE, DXGK_ENGINE_TYPE_VIDEO_PROCESSING, DXGK_ENGINE_TYPE_COPY
    };
    static const int noEncodeGraphs[] = { 0, 6, 2, 5 };
    static const ULONG noVideo[] = { DXGK_ENGINE_TYPE_OTHER, DXGK_ENGINE_TYPE_COPY, DXGK_ENGINE_TYPE_3D };
    static const int noVideoGraphs[] = { 2, 1, 0 };
    static const ULONG renderOnly[] = { DXGK_ENGINE_TYPE_3D };
    static const int renderOnlyGraphs[] = { 0 };
    static const ULONG bothVisible[] = { DXGK_ENGINE_TYPE_COPY, DXGK_ENGINE_TYPE_COPY, DXGK_ENGINE_TYPE_3D };
    static const double utilization[] = { 0, 60, 10 };
    int graph[4] = { -1, -1, -1, -1 };

    CheckGraphs("encode and decode engines", encodeAndDecode, 7, encodeAndDecodeGraphs, 4);
    CheckGraphs("no encode engine", noEncode, 7, noEncodeGraphs, 4);
    CheckGraphs("no video engine", noVideo, 3, noVideoGraphs, 3);
    CheckGraphs("one engine", renderOnly, 1, renderOnlyGraphs, 1);
    CheckGraphs("no engine", NULL, 0, NULL, 0);
    ok_int(TmGpuGraphEngines(bothVisible, utilization, 3, graph, 4), 3);
    ok_int(graph[0], 2);
    ok_int(graph[1], 0);
    ok_int(graph[2], 1);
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

    TestGraphEngines();
}
