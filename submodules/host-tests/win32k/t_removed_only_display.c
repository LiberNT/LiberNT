/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A desktop on one display moves to another display when the device of that one is removed
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <ntifs.h>
#include "subsystems/win/win32k/user/ntuser/display.c"
#include <hostrt.h>
#include "win32k_displays.h"

PPDEVOBJ gppdevDetached;
BOOLEAN gbConsoleSession = TRUE;

/* No display has settings in the registry */
NTSTATUS NTAPI RegOpenKey(LPCWSTR Name, PHKEY Key) { return STATUS_OBJECT_NAME_NOT_FOUND; }
BOOL EngpGraphicsDeviceRemoved(PGRAPHICS_DEVICE pGraphicsDevice) { return Removed[IndexOfDevice(pGraphicsDevice)]; }

/* The desktop is on one display; the sources of the others are on, so their devices list modes */
static VOID StartOnOnly(ULONG Only)
{
    ULONG i;

    StartDesktop(1);
    EngpSetPrimaryGraphicsDevice(&Devices[Only]);
    for (i = 0; i < DISPLAY_COUNT; i++)
    {
        SourceOn[i] = TRUE;
        Devices[i].StateFlags &= ~DISPLAY_DEVICE_ATTACHED_TO_DESKTOP;
    }
    Devices[Only].StateFlags |= DISPLAY_DEVICE_ATTACHED_TO_DESKTOP;
    GlobalPdev.pGraphicsDevice = &Devices[Only];
}

static VOID Run(const char *Case, ULONG Only, ULONG RemovedMask, ULONG NoMonitorMask, ULONG Expected)
{
    ULONG i;

    StartOnOnly(Only);
    for (i = 0; i < DISPLAY_COUNT; i++)
    {
        Removed[i] = (RemovedMask >> i) & 1;
        Lost[i] = (NoMonitorMask >> i) & 1;
    }
    gUserDisplayDetachPending = 1;
    co_UserProcessDisplayConfigurationUpdate();

    HOST_CHECK_MSG(gUserDisplayDetachPending == 0, "%s: the removal is still pending", Case);
    HOST_CHECK_MSG(gpmdev->cDev == 1, "%s: %u displays on the desktop", Case, gpmdev->cDev);
    for (i = 0; i < DISPLAY_COUNT; i++)
    {
        HOST_CHECK_MSG((DesktopDisplay(i) != NULL) == (i == Expected), "%s: display %u", Case, i);
        HOST_CHECK_MSG(!!(Devices[i].StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) == (i == Expected), "%s: flags of display %u", Case, i);
    }
    HOST_CHECK_MSG(Devices[Expected].StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE, "%s: the desktop has no primary display", Case);
    HOST_CHECK_MSG(gpmdev->ppdevGlobal->pdmwDev->dmPosition.x == 0 && gpmdev->ppdevGlobal->pdmwDev->dmPosition.y == 0,
                   "%s: the only display is not at the origin", Case);
    CheckNothingHeld();
}

int main(void)
{
    ULONG i;

    for (i = 0; i < DISPLAY_COUNT; i++)
    {
        AddMode(i, 1360, 765);
        AddMode(i, 1024, 765);
    }
    Run("the second device goes", 1, 2, 0, 0);
    Run("the first device goes", 0, 1, 0, 1);
    Run("the third device goes", 2, 4, 0, 0);
    Run("the first two devices go", 0, 3, 0, 2);
    Run("the first device goes, the second has no monitor", 0, 1, 2, 2);
    Run("the first device goes, no other has a monitor", 0, 1, 6, 0);
    Run("every device goes", 0, 7, 0, 0);
    Run("no device goes", 0, 0, 0, 0);
    return HOST_CHECK_DONE();
}
