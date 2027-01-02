/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the interval and the error count of periodic xHCI endpoints
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "drivers/usb/usbxhci/usbxhci.c"
#include <hostrt.h>

int main(void)
{
    static const struct { USB_DEVICE_SPEED Speed; ULONG Type, bInterval, Interval, Errors; } Cases[] = {
        { UsbFullSpeed, XHCI_ENDPOINT_TYPE_ISOCH_OUT, 1, 3, 0 },
        { UsbFullSpeed, XHCI_ENDPOINT_TYPE_ISOCH_IN, 2, 4, 0 },
        { UsbFullSpeed, XHCI_ENDPOINT_TYPE_ISOCH_OUT, 4, 6, 0 },
        { UsbFullSpeed, XHCI_ENDPOINT_TYPE_ISOCH_IN, 16, 18, 0 },
        { UsbHighSpeed, XHCI_ENDPOINT_TYPE_ISOCH_OUT, 4, 3, 0 },
        { UsbSuperSpeed, XHCI_ENDPOINT_TYPE_ISOCH_IN, 1, 0, 0 },
        { UsbFullSpeed, XHCI_ENDPOINT_TYPE_INTERRUPT_IN, 1, 3, 3 },
        { UsbFullSpeed, XHCI_ENDPOINT_TYPE_INTERRUPT_IN, 8, 6, 3 },
        { UsbLowSpeed, XHCI_ENDPOINT_TYPE_INTERRUPT_IN, 32, 8, 3 },
        { UsbLowSpeed, XHCI_ENDPOINT_TYPE_INTERRUPT_IN, 10, 6, 3 },
        { UsbLowSpeed, XHCI_ENDPOINT_TYPE_INTERRUPT_IN, 255, 10, 3 },
        { UsbFullSpeed, XHCI_ENDPOINT_TYPE_INTERRUPT_IN, 0, 3, 3 },
        { UsbFullSpeed, XHCI_ENDPOINT_TYPE_INTERRUPT_IN, 3, 4, 3 },
        { UsbFullSpeed, XHCI_ENDPOINT_TYPE_INTERRUPT_OUT, 127, 9, 3 },
        { UsbFullSpeed, XHCI_ENDPOINT_TYPE_INTERRUPT_OUT, 128, 10, 3 },
        { UsbFullSpeed, XHCI_ENDPOINT_TYPE_INTERRUPT_IN, 255, 10, 3 },
        { UsbHighSpeed, XHCI_ENDPOINT_TYPE_INTERRUPT_OUT, 7, 6, 3 },
    };
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Cases); Index++)
    {
        USBPORT_ENDPOINT_PROPERTIES Properties;
        XHCI_ENDPOINT_CONTEXT Context;
        ULONG Interval, Errors;

        RtlZeroMemory(&Properties, sizeof(Properties));
        RtlZeroMemory(&Context, sizeof(Context));
        Properties.DeviceSpeed = Cases[Index].Speed;
        Properties.Period = 1;
        Properties.Reserved4 = Cases[Index].bInterval;
        Interval = XHCI_CalculateEndpointInterval(&Properties, Cases[Index].Type);
        XhciEndpointContextInit(&Context, Cases[Index].Type, 192, 0, Interval, 0, 192, 192, 0x1000);
        Errors = (Context.EpInfo2 >> XHCI_EPCTX_ERROR_COUNT_SHIFT) & 3;
        HOST_CHECK_MSG(((Context.EpInfo >> XHCI_EPCTX_INTERVAL_SHIFT) & 0xFF) == Cases[Index].Interval && Errors == Cases[Index].Errors,
                       "speed %d type %u bInterval %u: interval %u, error count %u", Cases[Index].Speed, Cases[Index].Type,
                       Cases[Index].bInterval, Interval, Errors);
    }
    return HOST_CHECK_DONE();
}
