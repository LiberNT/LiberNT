/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The sources of the EHCI miniport, compiled into its tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbehci/miniport.c"
#include "drivers/usb/usbehci/start.c"
#include "drivers/usb/usbehci/power.c"
#include "drivers/usb/usbehci/interrupt.c"
#include "drivers/usb/usbehci/schedule.c"
#include "drivers/usb/usbehci/endpoint.c"
#include "drivers/usb/usbehci/queue.c"
#include "drivers/usb/usbehci/companion.c"
#include "drivers/usb/usbehci/roothub.c"

/* As after many aborted transfers: the numbers of the driver's requests to the controller are about to wrap */
static VOID AgeTickets(PVOID MiniportExtension)
{
    PEHCI_EXTENSION Extension = MiniportExtension;

    Extension->ReclaimDone = Extension->ReclaimRung = Extension->ReclaimRequested = 0x90000000;
}
