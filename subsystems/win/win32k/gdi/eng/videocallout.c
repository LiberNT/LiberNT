/*
 * PROJECT:     LiberNT win32k
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the video port and the graphics kernel tell win32k about the display
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <win32k.h>
#include <ntddvdeo.h>
#include "displayattach.h"

DBG_DEFAULT_CHANNEL(EngDev);

VOID
UserRefreshDisplay(
    _In_ PPDEVOBJ ppdev);

VOID
NTAPI
VideoPortCallout(
    _In_ PVOID Params)
{
    PVIDEO_WIN32K_CALLBACKS_PARAMS Callout = Params;
    PGRAPHICS_DEVICE Device;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (Callout == NULL)
        return;

    switch (Callout->CalloutType)
    {
        case VideoFindAdapterCallout:
            if (Callout->Param == TRUE)
                UserRefreshDisplay(gpmdev->ppdevGlobal);
            Callout->Status = STATUS_SUCCESS;
            break;

        case VideoDxgkMonitorEventCallout:
            Device = Callout->PhysDisp;
            if (Device != NULL)
                InterlockedExchange(&Device->lMonitorEvent, 1);
            UserQueueDisplayConfigurationUpdate();
            Callout->Status = STATUS_SUCCESS;
            break;

        case VideoRepaintDesktop:
            /* Without the compositor the graphics kernel holds the desktop's picture and shows it itself */
            IntCompositionDamageFromGdi();
            Callout->Status = STATUS_SUCCESS;
            break;

        default:
            /* TODO: the other callouts; they are refused */
            ERR("Callout %d is not implemented\n", Callout->CalloutType);
            Callout->Status = STATUS_NOT_IMPLEMENTED;
            break;
    }
}
