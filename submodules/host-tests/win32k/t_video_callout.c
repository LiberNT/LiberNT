/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A repaint asked for by the graphics kernel has the compositor draw the whole screen, without a mode switch
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/gdi/eng/videocallout.c"
#include <hostrt.h>

static MDEVOBJ Displays;
PMDEVOBJ gpmdev = &Displays;
static PDEVOBJ Primary;
static ULONG Refreshes, Updates, Repaints;

VOID UserRefreshDisplay(PPDEVOBJ ppdev) { HOST_CHECK(ppdev == &Primary); Refreshes++; }
VOID UserQueueDisplayConfigurationUpdate(VOID) { Updates++; }
VOID EngpNoteMonitorEvent(PVOID pvDevice) { ((PGRAPHICS_DEVICE)pvDevice)->lMonitorEvent = 1; }
VOID IntCompositionDamageFromGdi(VOID) { Repaints++; }

static LONG Call(VIDEO_WIN32K_CALLBACKS_PARAMS_TYPE Type, PVOID PhysDisp, ULONG_PTR Param)
{
    VIDEO_WIN32K_CALLBACKS_PARAMS Params = { Type, PhysDisp, Param, STATUS_PENDING };

    Refreshes = Updates = Repaints = 0;
    VideoPortCallout(&Params);
    return Params.Status;
}

int main(void)
{
    static GRAPHICS_DEVICE Device;

    Displays.ppdevGlobal = &Primary;

    HOST_CHECK(Call(VideoRepaintDesktop, NULL, 0) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Repaints == 1 && Refreshes == 0 && Updates == 0, "%u repaints, %u mode switches, %u display updates",
                   Repaints, Refreshes, Updates);

    HOST_CHECK(Call(VideoDxgkMonitorEventCallout, NULL, 0) == STATUS_SUCCESS);
    HOST_CHECK(Updates == 1 && Repaints == 0 && Refreshes == 0);
    HOST_CHECK(Call(VideoDxgkMonitorEventCallout, &Device, 0) == STATUS_SUCCESS);
    HOST_CHECK(Updates == 1 && Device.lMonitorEvent == 1);

    HOST_CHECK(Call(VideoFindAdapterCallout, NULL, TRUE) == STATUS_SUCCESS && Refreshes == 1);
    HOST_CHECK(Call(VideoFindAdapterCallout, NULL, FALSE) == STATUS_SUCCESS && Refreshes == 0);

    HOST_CHECK(Call(VideoWakeupCallout, NULL, 0) == STATUS_NOT_IMPLEMENTED && Repaints == 0 && Refreshes == 0 && Updates == 0);
    VideoPortCallout(NULL);
    return HOST_CHECK_DONE();
}
