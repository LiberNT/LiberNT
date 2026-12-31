/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The devices of a bus: their list, who holds them, their addresses and their end
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"

#define NDEBUG
#include <debug.h>

#define USBPORT_REMOVAL_POLL 100 /* ms */
#define USBPORT_ABORT_RETRY  50  /* polls */

#define USBPORT_LAST_USB_ADDRESS 127

VOID
NTAPI
USBPORT_AddDeviceHandle(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;

    ExInterlockedInsertTailList(&FdoExtension->DeviceHandleList,
                                &DeviceHandle->DeviceHandleLink,
                                &FdoExtension->DeviceHandleSpinLock);
}

/* The caller frees the device or has it to itself */
VOID
NTAPI
USBPORT_RemoveDeviceHandle(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    KIRQL OldIrql;

    KeAcquireSpinLock(&FdoExtension->DeviceHandleSpinLock, &OldIrql);
    RemoveEntryList(&DeviceHandle->DeviceHandleLink);
    KeReleaseSpinLock(&FdoExtension->DeviceHandleSpinLock, OldIrql);
}

/*
 * A device that is about to end stays on the list for USBPORT_MoveChildDevices, but nobody finds it any more.
 * The caller holds DeviceHandleSpinLock.
 */
static
BOOLEAN
USBPORT_IsDeviceListed(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _In_opt_ PUSBPORT_DEVICE_HANDLE DeviceHandle)
{
    PLIST_ENTRY Entry;

    for (Entry = FdoExtension->DeviceHandleList.Flink; Entry != &FdoExtension->DeviceHandleList; Entry = Entry->Flink)
    {
        if (CONTAINING_RECORD(Entry, USBPORT_DEVICE_HANDLE, DeviceHandleLink) == DeviceHandle)
            return !(DeviceHandle->Flags & DEVICE_HANDLE_FLAG_REMOVED);
    }

    return FALSE;
}

/* Only one caller gets TRUE for a device, that one ends it */
static
BOOLEAN
USBPORT_HideDevice(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle)
{
    BOOLEAN IsListed;
    KIRQL OldIrql;

    KeAcquireSpinLock(&FdoExtension->DeviceHandleSpinLock, &OldIrql);

    IsListed = USBPORT_IsDeviceListed(FdoExtension, DeviceHandle);
    if (IsListed)
        DeviceHandle->Flags |= DEVICE_HANDLE_FLAG_REMOVED;

    KeReleaseSpinLock(&FdoExtension->DeviceHandleSpinLock, OldIrql);

    return IsListed;
}

/* A listed device is freed by nobody while the caller holds DeviceSemaphore */
BOOLEAN
NTAPI
USBPORT_ValidateDeviceHandle(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    BOOLEAN IsListed;
    KIRQL OldIrql;

    KeAcquireSpinLock(&FdoExtension->DeviceHandleSpinLock, &OldIrql);
    IsListed = USBPORT_IsDeviceListed(FdoExtension, DeviceHandle);
    KeReleaseSpinLock(&FdoExtension->DeviceHandleSpinLock, OldIrql);

    return IsListed;
}

/* The holder decrements DeviceHandleLock when it is done, the end of the device waits for that */
BOOLEAN
NTAPI
USBPORT_HoldDeviceHandle(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    BOOLEAN IsListed;
    KIRQL OldIrql;

    KeAcquireSpinLock(&FdoExtension->DeviceHandleSpinLock, &OldIrql);

    IsListed = USBPORT_IsDeviceListed(FdoExtension, DeviceHandle);
    if (IsListed)
        InterlockedIncrement(&DeviceHandle->DeviceHandleLock);

    KeReleaseSpinLock(&FdoExtension->DeviceHandleSpinLock, OldIrql);

    return IsListed;
}

/* Returns 0 when all addresses are taken. The caller holds DeviceSemaphore. */
USHORT
USBPORT_AllocateUsbAddress(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    USHORT Address;

    for (Address = 1; Address <= USBPORT_LAST_USB_ADDRESS; Address++)
    {
        if (!(FdoExtension->UsbAddressBitMap[Address / 32] & (1UL << (Address % 32))))
        {
            FdoExtension->UsbAddressBitMap[Address / 32] |= 1UL << (Address % 32);
            return Address;
        }
    }

    return 0;
}

VOID
USBPORT_FreeUsbAddress(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ USHORT DeviceAddress)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;

    if (DeviceAddress != 0 && DeviceAddress <= USBPORT_LAST_USB_ADDRESS)
        FdoExtension->UsbAddressBitMap[DeviceAddress / 32] &= ~(1UL << (DeviceAddress % 32));
}

/* An endpoint keeps the way to its hub through these pointers, and the devices behind a hub can end after it */
static
VOID
USBPORT_MoveChildDevices(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _In_ PUSBPORT_DEVICE_HANDLE HubDeviceHandle,
    _In_opt_ PUSBPORT_DEVICE_HANDLE NewHubDeviceHandle)
{
    PUSBPORT_DEVICE_HANDLE DeviceHandle;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    KeAcquireSpinLock(&FdoExtension->DeviceHandleSpinLock, &OldIrql);

    for (Entry = FdoExtension->DeviceHandleList.Flink; Entry != &FdoExtension->DeviceHandleList; Entry = Entry->Flink)
    {
        DeviceHandle = CONTAINING_RECORD(Entry, USBPORT_DEVICE_HANDLE, DeviceHandleLink);

        if (DeviceHandle->HubDeviceHandle == HubDeviceHandle)
            DeviceHandle->HubDeviceHandle = NewHubDeviceHandle;
    }

    KeReleaseSpinLock(&FdoExtension->DeviceHandleSpinLock, OldIrql);
}

/*
 * A miniport with state for every device releases it here. A closed endpoint does not say that the device is gone, the
 * default pipe is also closed to open it again. The caller holds DeviceSemaphore, so the way to the root hub stays.
 */
VOID
NTAPI
USBPORT_NotifyMiniportRemoveDevice(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_REGISTRATION_PACKET Packet = &FdoExtension->MiniPortInterface->Packet;
    USBPORT_ENDPOINT_PROPERTIES Topology;

    if (!Packet->RemoveUsbDevice || DeviceHandle->IsRootHub)
        return;

    RtlZeroMemory(&Topology, sizeof(Topology));
    USBPORT_ComputeTopologyProperties(DeviceHandle, &Topology);

    Packet->RemoveUsbDevice(FdoExtension->MiniPortExt,
                            DeviceHandle->DeviceAddress,
                            Topology.RootPortNumber,
                            Topology.RouteString);
}

static
VOID
USBPORT_AbortPipes(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle,
    _In_ BOOLEAN IsGivenUp)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_ENDPOINT Endpoint;
    ULONG Number;
    KIRQL OldIrql;

    for (Number = 0; (Endpoint = USBPORT_PinEndpoint(DeviceHandle, Number)) != NULL; Number++)
    {
        InterlockedOr((PLONG)&Endpoint->Flags, ENDPOINT_FLAG_ABORTING);

        if (IsGivenUp)
        {
            KeAcquireSpinLock(&Endpoint->EndpointSpinLock, &OldIrql);
            if (!USBPORT_EndpointHasAsyncState(Endpoint, &FdoExtension->MiniPortInterface->Packet))
                InterlockedOr((PLONG)&Endpoint->Flags, ENDPOINT_FLAG_NUKE);
            KeReleaseSpinLock(&Endpoint->EndpointSpinLock, OldIrql);
        }

        USBPORT_AbortEndpoint(FdoDevice, Endpoint, NULL);
        USBPORT_ReleaseEndpointPin(Endpoint);
    }
}

static
BOOLEAN
USBPORT_DeviceHasTransfers(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle)
{
    PUSBPORT_ENDPOINT Endpoint;
    BOOLEAN HasTransfers = FALSE;
    ULONG Number;

    for (Number = 0; !HasTransfers && (Endpoint = USBPORT_PinEndpoint(DeviceHandle, Number)) != NULL; Number++)
    {
        HasTransfers = USBPORT_EndpointHasQueuedTransfers(FdoDevice, Endpoint, NULL);
        USBPORT_ReleaseEndpointPin(Endpoint);
    }

    return HasTransfers;
}

/*
 * Returns when the device has no transfer any more. A miniport that does not take a transfer back for five seconds is
 * not asked again, unless it says itself when the controller is through with an endpoint.
 */
static
VOID
USBPORT_AbortTransfers(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    ULONG Polls;

    /* The miniport's memory is not valid. FIXME: USBPORT_ClosePipe waits for ever when a transfer is left by then */
    if (!(FdoExtension->Flags & USBPORT_FLAG_HC_STARTED))
        return;

    for (Polls = 1;; Polls++)
    {
        USBPORT_AbortPipes(FdoDevice, DeviceHandle, Polls % USBPORT_ABORT_RETRY == 0);

        if (!USBPORT_DeviceHasTransfers(FdoDevice, DeviceHandle))
            break;

        USBPORT_Wait(FdoDevice, USBPORT_REMOVAL_POLL);
    }
}

/*
 * Returns FALSE when somebody else ends the device. After TRUE nobody uses it any more. Whoever holds the device can be
 * waiting for DeviceSemaphore, so the caller must not have that.
 */
BOOLEAN
USBPORT_RetireDevice(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (!USBPORT_HideDevice(FdoDevice->DeviceExtension, DeviceHandle))
        return FALSE;

    /* A holder can be waiting for a transfer of its own */
    while (InterlockedDecrement(&DeviceHandle->DeviceHandleLock) >= 0)
    {
        InterlockedIncrement(&DeviceHandle->DeviceHandleLock);
        USBPORT_AbortTransfers(FdoDevice, DeviceHandle);
        USBPORT_Wait(FdoDevice, USBPORT_REMOVAL_POLL);
    }

    /* The last holder can have queued one before it was done */
    USBPORT_AbortTransfers(FdoDevice, DeviceHandle);

    return TRUE;
}

/* USBPORT_RetireDevice has returned TRUE for the device, and the caller holds DeviceSemaphore */
VOID
USBPORT_DeleteDevice(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle,
    _In_opt_ PUSBPORT_DEVICE_HANDLE NewDeviceHandle)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    KIRQL OldIrql;

    USBPORT_CloseConfiguration(DeviceHandle, FdoDevice);
    USBPORT_NotifyMiniportRemoveDevice(FdoDevice, DeviceHandle);
    USBPORT_ClosePipe(DeviceHandle, FdoDevice, &DeviceHandle->PipeHandle);

    KeAcquireSpinLock(&FdoExtension->EndpointListSpinLock, &OldIrql);
    USBPORT_RetargetDumpContext(FdoExtension->Aux.DumpContext, DeviceHandle, NewDeviceHandle);
    USBPORT_RetargetDumpContext(FdoExtension->Aux.KeyboardContext, DeviceHandle, NewDeviceHandle);
    KeReleaseSpinLock(&FdoExtension->EndpointListSpinLock, OldIrql);

    USBPORT_FreeUsbAddress(FdoDevice, DeviceHandle->DeviceAddress);
    USBPORT_MoveChildDevices(FdoExtension, DeviceHandle, NewDeviceHandle);
    USBPORT_RemoveTts(FdoExtension, DeviceHandle);
    USBPORT_RemoveDeviceHandle(FdoDevice, DeviceHandle);

    /* The handle of the root hub is a part of its device extension */
    if (!(DeviceHandle->Flags & DEVICE_HANDLE_FLAG_ROOTHUB))
        ExFreePoolWithTag(DeviceHandle, USB_PORT_TAG);
}

NTSTATUS
NTAPI
USBPORT_RemoveDevice(
    _In_ PDEVICE_OBJECT FdoDevice,
    _Inout_ PUSBPORT_DEVICE_HANDLE DeviceHandle,
    _In_ ULONG Flags)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;

    /* The device stays for USBPORT_RestoreDevice */
    if (Flags & (USBD_KEEP_DEVICE_DATA | USBD_MARK_DEVICE_BUSY))
        return STATUS_SUCCESS;

    if (!USBPORT_RetireDevice(FdoDevice, DeviceHandle))
        return STATUS_DEVICE_NOT_CONNECTED;

    KeWaitForSingleObject(&FdoExtension->DeviceSemaphore, Executive, KernelMode, FALSE, NULL);
    USBPORT_DeleteDevice(FdoDevice, DeviceHandle, NULL);
    KeReleaseSemaphore(&FdoExtension->DeviceSemaphore, LOW_REALTIME_PRIORITY, 1, FALSE);

    return STATUS_SUCCESS;
}
