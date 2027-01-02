/*
 * PROJECT:     LiberNT USB Hub Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Holds a device that leaves its port in a reset until it attaches again
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbhub.h"

#define NDEBUG
#include <debug.h>

#define USBH_REATTACH_POLL_MS          100
#define USBH_REATTACH_DEBOUNCE_MS      100
#define USBH_REATTACH_WINDOW_MS        3000
#define USBH_REATTACH_SYSTEM_WINDOW_MS 60000

VOID
USBH_NoteDeviceUsage(
    _Inout_ PUSBHUB_PORT_PDO_EXTENSION PortExtension,
    _In_ DEVICE_USAGE_NOTIFICATION_TYPE Type,
    _In_ BOOLEAN InPath)
{
    LONG Count;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (Type != DeviceUsageTypeBoot && Type != DeviceUsageTypePaging)
        return;

    Count = InPath ? InterlockedIncrement(&PortExtension->SystemPathCount)
                   : InterlockedDecrement(&PortExtension->SystemPathCount);
    ASSERT(Count >= 0);
    ASSERT(!InPath || Count > 0);
}

/*
 * A device may drop off the port right after a reset and attach again once its
 * firmware restarts. The system cannot run without the device it boots or
 * pages from, so that one is given as long as a person needs to put it back.
 */
BOOLEAN
USBH_WaitForPortReattach(
    _In_ PUSBHUB_FDO_EXTENSION HubExtension,
    _In_ PUSBHUB_PORT_PDO_EXTENSION PortExtension)
{
    USB_PORT_STATUS_AND_CHANGE PortStatus;
    ULONGLONG Deadline;
    ULONG Window;
    BOOLEAN IsSystemDevice;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(PortExtension->HubExtension == HubExtension);
    ASSERT(PortExtension->PortNumber > 0);

    IsSystemDevice = InterlockedCompareExchange(&PortExtension->SystemPathCount, 0, 0) > 0;
    Window = IsSystemDevice ? USBH_REATTACH_SYSTEM_WINDOW_MS : USBH_REATTACH_WINDOW_MS;

    Deadline = KeQueryInterruptTime() + (ULONGLONG)Window * 10000;

    if (IsSystemDevice)
        DPRINT1("usbhub: the system device left port %u, waiting up to %lu s for it\n",
                PortExtension->PortNumber, Window / 1000);

    do
    {
        if (NT_SUCCESS(USBH_SyncGetPortStatus(HubExtension,
                                              PortExtension->PortNumber,
                                              &PortStatus,
                                              sizeof(PortStatus))) &&
            USBH_PortStatusIsConnected(&PortStatus))
        {
            USBH_Wait(USBH_REATTACH_DEBOUNCE_MS);
            return TRUE;
        }

        USBH_Wait(USBH_REATTACH_POLL_MS);
    } while (KeQueryInterruptTime() < Deadline && !USBH_IsHubLeaving(HubExtension));

    /* TODO: the machine turns off when its system device stays away; the device is removed instead */
    return FALSE;
}
