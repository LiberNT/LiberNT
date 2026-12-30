/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The compositor gives a displayed client frame back only after the display stopped reading it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "base/system/dwm/dxsurface.c"
#include <hostcheck.h>

enum { Surface = 5, Other = 6 };

static ULONGLONG Released, Idled;
static ULONG Releases, Idles;

ULONG_PTR NTAPI NtUserCallOneParam(DWORD_PTR Param, DWORD Routine)
{
    const DWM_DX_SURFACE_EXCHANGE *Exchange = (const DWM_DX_SURFACE_EXCHANGE *)Param;

    HOST_CHECK(Routine == DWM_ROUTINE_DXSURFACE && Exchange->StructSize == sizeof(*Exchange));
    if (Exchange->Action == DWM_DX_SURFACE_RELEASE)
    {
        Released = Exchange->UpdateId;
        Releases++;
    }
    else
    {
        HOST_CHECK(Exchange->Action == DWM_DX_SURFACE_IDLE);
        Idled = Exchange->UpdateId;
        Idles++;
    }
    return STATUS_SUCCESS;
}

/* The next GETFRAME reports Update as the frame of the surface, or no window at all */
static void Fetch(ULONGLONG Update)
{
    DWM_WIN Window = {0};

    Window.SurfaceId = Surface;
    Window.LayerFlags = DWM_WINDOW_DX_RETAINED | DWM_WINDOW_DX_SCANOUT;
    Window.DxGeneration = 1;
    Window.DxUpdateId = Update;
    DwmDxHoldFrames(&Window, Update != 0);
}

/* A present latched and shows the surface on a plane, or no plane */
static void Presented(BOOL Plane)
{
    static const ULONG Surfaces[] = { Surface };

    DwmDxReleaseRetiredFrames();
    DwmDxSetScanoutSurfaces(Surfaces, Plane);
}

/* What the compositor told win32k since the last check */
#define CHECK_REPORTS(ExpectedRelease, ExpectedIdle) \
    do \
    { \
        HOST_CHECK_MSG(Released == (ExpectedRelease) && Releases == ((ExpectedRelease) != 0) && \
                       Idled == (ExpectedIdle) && Idles == ((ExpectedIdle) != 0), \
                       "released %llu (%lu times), idle %llu (%lu times)", (unsigned long long)Released, \
                       (unsigned long)Releases, (unsigned long long)Idled, (unsigned long)Idles); \
        Released = Idled = 0; \
        Releases = Idles = 0; \
    } while (0)

void DwmDxReadbackCleanup(void) { }

int main(void)
{
    static const ULONG Planes[] = { Other, Surface };

    /* A copied frame goes back with the next one, and is idle in between */
    Fetch(1);
    DwmDxIdleFrames(NULL, 0);
    CHECK_REPORTS(0, 1);
    Presented(FALSE);
    Fetch(2);
    CHECK_REPORTS(1, 0);

    /* About to be displayed, then displayed: neither idle nor released before the next picture is up */
    DwmDxIdleFrames(Planes, 2);
    CHECK_REPORTS(0, 0);
    Presented(TRUE);
    Fetch(3);
    DwmDxIdleFrames(Planes, 2);
    CHECK_REPORTS(0, 0);
    Presented(TRUE);
    CHECK_REPORTS(2, 0);

    /* The next two pictures never get to the display: it still shows the one before */
    Fetch(4);
    CHECK_REPORTS(0, 0);
    Fetch(5);
    CHECK_REPORTS(4, 0);
    Fetch(6);
    CHECK_REPORTS(5, 0);
    Presented(TRUE);
    CHECK_REPORTS(3, 0);

    /* The window is gone, its last frame still displayed until a present replaces it */
    Fetch(0);
    DwmDxIdleFrames(NULL, 0);
    CHECK_REPORTS(0, 0);
    Presented(FALSE);
    CHECK_REPORTS(0, 0);
    DwmDxIdleFrames(NULL, 0);
    CHECK_REPORTS(0, 6);

    /* The output is gone or occluded: nothing is displayed any more */
    Fetch(7);
    CHECK_REPORTS(6, 0);
    Presented(TRUE);
    Fetch(8);
    CHECK_REPORTS(0, 0);
    DwmDxScanoutStopped();
    CHECK_REPORTS(7, 0);
    DwmDxIdleFrames(NULL, 0);
    CHECK_REPORTS(0, 8);
    Presented(TRUE);
    Fetch(0);
    DwmDxScanoutStopped();
    DwmDxIdleFrames(NULL, 0);
    CHECK_REPORTS(0, 8);

    /* The compositor ends */
    Presented(TRUE);
    Fetch(9);
    CHECK_REPORTS(0, 0);
    DwmDxCleanupSurfaces();
    HOST_CHECK_MSG(Releases == 2 && Released == 8, "%lu released, last %llu", (unsigned long)Releases,
                   (unsigned long long)Released);
    return HOST_CHECK_DONE();
}
