/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     DirectDraw monitor frequency and vertical blank waits reject bad arguments
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <windows.h>
#include <ddraw.h>
#include <wine/test.h>

#define FRAMES 64

/* A preempted thread can miss the state it waited for, so one frame of many has to show it */
static void test_raster(IDirectDraw *ddraw)
{
    UINT i, blank = 0, blank_line = 0, picture = 0, picture_line = 0;
    DWORD line, highest = 0;
    BOOL status;
    HRESULT hr;

    for (i = 0; i < FRAMES; i++)
    {
        hr = IDirectDraw_WaitForVerticalBlank(ddraw, DDWAITVB_BLOCKBEGIN, NULL);
        ok(hr == DD_OK, "frame %u: wait for the blank start: %#lx\n", i, hr);
        status = 0xcccc;
        hr = IDirectDraw_GetVerticalBlankStatus(ddraw, &status);
        ok(hr == DD_OK && (status == FALSE || status == TRUE), "frame %u: blank status: %#lx, %d\n", i, hr, status);
        blank += status == TRUE;
        line = 0xcccccccc;
        hr = IDirectDraw_GetScanLine(ddraw, &line);
        ok(hr == DD_OK || (hr == DDERR_VERTICALBLANKINPROGRESS && line == 0), "frame %u: scan line: %#lx, %lu\n", i, hr, line);
        blank_line += hr == DDERR_VERTICALBLANKINPROGRESS;

        hr = IDirectDraw_WaitForVerticalBlank(ddraw, DDWAITVB_BLOCKEND, NULL);
        ok(hr == DD_OK, "frame %u: wait for the blank end: %#lx\n", i, hr);
        hr = IDirectDraw_GetVerticalBlankStatus(ddraw, &status);
        ok(hr == DD_OK, "frame %u: blank status after the blank: %#lx\n", i, hr);
        picture += status == FALSE;
        line = 0xcccccccc;
        hr = IDirectDraw_GetScanLine(ddraw, &line);
        ok(hr == DD_OK || hr == DDERR_VERTICALBLANKINPROGRESS, "frame %u: scan line after the blank: %#lx\n", i, hr);
        if (hr == DD_OK)
        {
            picture_line++;
            if (line > highest)
                highest = line;
        }
    }
    ok(blank != 0, "no wait for the blank start ended in the blank\n");
    ok(blank_line != 0, "no scan line in the blank reports it\n");
    ok(picture != 0, "no wait for the blank end ended after the blank\n");
    ok(picture_line != 0, "no scan line after the blank\n");
    ok(highest != 0 && highest < 2 * GetSystemMetrics(SM_CYSCREEN), "the highest scan line is %lu\n", highest);
}

START_TEST(VerticalBlank)
{
    IDirectDraw *ddraw = NULL;
    DWORD frequency;
    HRESULT hr;

    hr = DirectDrawCreate(NULL, &ddraw, NULL);
    ok(hr == DD_OK, "DirectDrawCreate: %#lx\n", hr);
    if (!ddraw)
        return;

    hr = IDirectDraw_GetMonitorFrequency(ddraw, NULL);
    ok(hr == DDERR_INVALIDPARAMS, "frequency without an output: %#lx\n", hr);
    frequency = 0xcccccccc;
    hr = IDirectDraw_GetMonitorFrequency(ddraw, &frequency);
    ok(hr == DD_OK, "frequency: %#lx\n", hr);
    ok(frequency != 0xcccccccc, "frequency not written\n");
    hr = IDirectDraw_WaitForVerticalBlank(ddraw, 0x10, NULL);
    ok(hr == DDERR_INVALIDPARAMS, "unknown wait flag: %#lx\n", hr);
    hr = IDirectDraw_WaitForVerticalBlank(ddraw, DDWAITVB_BLOCKBEGINEVENT, NULL);
    ok(hr == DDERR_UNSUPPORTED, "wait with an event: %#lx\n", hr);
    hr = IDirectDraw_WaitForVerticalBlank(ddraw, DDWAITVB_BLOCKBEGIN, NULL);
    ok(hr == DD_OK, "wait for the blank start: %#lx\n", hr);
    hr = IDirectDraw_WaitForVerticalBlank(ddraw, DDWAITVB_BLOCKEND, NULL);
    ok(hr == DD_OK, "wait for the blank end: %#lx\n", hr);
    test_raster(ddraw);

    IDirectDraw_Release(ddraw);
}
