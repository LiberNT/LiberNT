/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     xHCI default-pipe topology lookup never takes the slot of a device that still has a USB address
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "drivers/usb/usbxhci/usbxhci.c"
#include <hostrt.h>
#include "xhci_superspeedplus.h"

static XHCI_EXTENSION Extension;

static VOID Place(ULONG Slot, UCHAR Address, UCHAR RootPort, ULONG Route)
{
    Extension.DeviceSlots[Slot].InUse = TRUE;
    Extension.DeviceSlots[Slot].UsbDeviceAddress = Address;
    Extension.DeviceSlots[Slot].RootPortNumber = RootPort;
    Extension.DeviceSlots[Slot].RouteString = Route;
}

/* The default pipe of a device behind root port 1, hub port 4 */
static VOID Expect(PCSTR Case, ULONG Expected)
{
    USBPORT_ENDPOINT_PROPERTIES Properties;
    PXHCI_DEVICE_SLOT Slot;
    ULONG Found;

    RtlZeroMemory(&Properties, sizeof(Properties));
    Properties.RouteString = 0x4;
    Properties.RootPortNumber = 1;
    Properties.PortNumber = 4;
    Slot = XHCI_FindSlotByTopology(&Extension, &Properties);
    Found = Slot ? (ULONG)(Slot - Extension.DeviceSlots) : 0;
    HOST_CHECK_MSG(Found == Expected, "%s: slot %u, expected %u", Case, Found, Expected);
}

int main(void)
{
    Extension.MaxSlots = 32;

    Place(16, 7, 1, 0x4);
    Expect("addressed device still owning hub port 4", 0);

    Place(17, 0, 1, 0x4);
    Expect("replacement device enumerating behind it", 17);

    RtlZeroMemory(&Extension.DeviceSlots, sizeof(Extension.DeviceSlots));
    Place(5, 0, 1, 0x4);
    Expect("slot reset to the default address", 5);

    RtlZeroMemory(&Extension.DeviceSlots, sizeof(Extension.DeviceSlots));
    Place(3, 0, 1, 0);
    Place(4, 0, 2, 0x4);
    Expect("other bus positions", 0);

    TestSuperSpeedPlus();
    return HOST_CHECK_DONE();
}
