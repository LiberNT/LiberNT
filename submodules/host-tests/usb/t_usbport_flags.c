/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The flags of a USB host controller change only by atomic updates
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbport/usbport.h"
#include <hostatomic.h>
#include "drivers/usb/usbport/async.c"
#include "drivers/usb/usbport/miniport.c"
#include "drivers/usb/usbport/services.c"
#include "drivers/usb/usbport/buffer.c"
#include "drivers/usb/usbport/bounce.c"
#include "drivers/usb/usbport/transfer.c"
#include "drivers/usb/usbport/map.c"
#include "drivers/usb/usbport/timer.c"
#include "drivers/usb/usbport/ttclear.c"
#include "drivers/usb/usbport/idle.c"
#include "drivers/usb/usbport/companion.c"
#include "drivers/usb/usbport/interrupt.c"
#include "drivers/usb/usbport/worker.c"
#include <hostrt.h>

static USBPORT_DEVICE_EXTENSION Extension;

static VOID NTAPI MiniportInterrupts(PVOID MiniPortExtension)
{
}

static VOID Check(const char *Change, ULONG Bit, BOOLEAN Set)
{
    HOST_CHECK_MSG(!!(Extension.Flags & Bit) == Set, "%s left the flags at 0x%X", Change, (unsigned)Extension.Flags);
    HOST_CHECK_MSG(HostAtomicOnly(), "%s wrote the whole flags word, over the change of another context", Change);
    HostAtomicWatch(&Extension.Flags);
}

int main(void)
{
    static USBPORT_MINIPORT_INTERFACE Interface;
    static DEVICE_OBJECT Fdo;

    Fdo.DeviceExtension = &Extension;
    Extension.MiniPortInterface = &Interface;
    Interface.Packet.EnableInterrupts = MiniportInterrupts;
    Interface.Packet.DisableInterrupts = MiniportInterrupts;
    KeInitializeSpinLock(&Extension.MiniportSpinLock);
    KeInitializeSpinLock(&Extension.MiniportInterruptsSpinLock);
    HostAtomicWatch(&Extension.Flags);

    USBPORT_MiniportInterrupts(&Fdo, TRUE);
    Check("turning the interrupts on", USBPORT_FLAG_INTERRUPT_ENABLED, TRUE);
    USBPORT_MiniportInterrupts(&Fdo, FALSE);
    Check("turning the interrupts off", USBPORT_FLAG_INTERRUPT_ENABLED, FALSE);
    return HOST_CHECK_DONE();
}
