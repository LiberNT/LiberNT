/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Transaction translators of high speed hubs and root ports
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"

#define NDEBUG
#include <debug.h>

/*
 * Returns the translator between a device at port *Port of the hub and the high speed bus, or NULL. *Port becomes the
 * port of the hub *TtHubDeviceHandle that the way to the device goes through.
 */
PUSB2_TT_EXTENSION
NTAPI
USBPORT_GetTt(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_DEVICE_HANDLE HubDeviceHandle,
    _Inout_ PUSHORT Port,
    _Out_ PUSBPORT_DEVICE_HANDLE *TtHubDeviceHandle)
{
    PUSB2_TT_EXTENSION TtExtension;
    PLIST_ENTRY Entry;

    UNREFERENCED_PARAMETER(FdoDevice);

    *TtHubDeviceHandle = NULL;

    while (HubDeviceHandle->DeviceSpeed != UsbHighSpeed && !(HubDeviceHandle->Flags & DEVICE_HANDLE_FLAG_ROOTHUB))
    {
        *Port = HubDeviceHandle->PortNumber;

        /* The hub in between can be gone before the devices behind it */
        HubDeviceHandle = HubDeviceHandle->HubDeviceHandle;
        if (!HubDeviceHandle)
            return NULL;
    }

    for (Entry = HubDeviceHandle->TtList.Flink; Entry != &HubDeviceHandle->TtList; Entry = Entry->Flink)
    {
        TtExtension = CONTAINING_RECORD(Entry, USB2_TT_EXTENSION, Link);

        /* The only translator of a hub serves all of its ports */
        if (HubDeviceHandle->TtCount == 1 || TtExtension->TtNumber == *Port)
        {
            *TtHubDeviceHandle = HubDeviceHandle;
            return TtExtension;
        }
    }

    return NULL;
}

/* The caller holds DeviceSemaphore, or is the only one who knows the bus */
static
NTSTATUS
USBPORT_AddTt(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _In_ PUSBPORT_DEVICE_HANDLE HubDeviceHandle,
    _In_ USHORT TtNumber,
    _In_ USHORT DeviceAddress)
{
    PUSB2_TT_EXTENSION TtExtension;
    ULONG Frame;

    TtExtension = ExAllocatePoolWithTag(NonPagedPool, sizeof(*TtExtension), USB_PORT_TAG);
    if (!TtExtension)
        return STATUS_INSUFFICIENT_RESOURCES;

    RtlZeroMemory(TtExtension, sizeof(*TtExtension));
    TtExtension->RootHubPdo = FdoExtension->RootHubPdo;
    TtExtension->DeviceAddress = DeviceAddress;
    TtExtension->TtNumber = TtNumber;
    TtExtension->BusBandwidth = TOTAL_USB11_BUS_BANDWIDTH;
    InitializeListHead(&TtExtension->EndpointList);

    /* USB 2.0, 5.7.4: periodic transfers get 90% of a full speed frame */
    for (Frame = 0; Frame < USB2_FRAMES; Frame++)
        TtExtension->Bandwidth[Frame] = TtExtension->BusBandwidth - TtExtension->BusBandwidth / 10;

    USBPORT_UpdateAllocatedBwTt(TtExtension);
    for (Frame = 0; Frame < USB2_FRAMES; Frame++)
        FdoExtension->Bandwidth[Frame] -= TtExtension->MaxBandwidth;

    USB2_InitTT(FdoExtension->Usb2Extension, &TtExtension->Tt);

    InsertTailList(&HubDeviceHandle->TtList, &TtExtension->Link);

    return STATUS_SUCCESS;
}

/* The caller holds TtSpinLock */
static
VOID
USBPORT_FreeTt(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _In_ PUSB2_TT_EXTENSION TtExtension)
{
    ULONG Frame;

    USBPORT_UpdateAllocatedBwTt(TtExtension);
    for (Frame = 0; Frame < USB2_FRAMES; Frame++)
        FdoExtension->Bandwidth[Frame] += TtExtension->MaxBandwidth;

    ExFreePoolWithTag(TtExtension, USB_PORT_TAG);
}

/* A translator with endpoints of other devices is freed with the last one of them. The caller holds DeviceSemaphore. */
VOID
USBPORT_RemoveTts(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _Inout_ PUSBPORT_DEVICE_HANDLE HubDeviceHandle)
{
    PUSB2_TT_EXTENSION TtExtension;
    KIRQL OldIrql;

    KeAcquireSpinLock(&FdoExtension->TtSpinLock, &OldIrql);

    while (!IsListEmpty(&HubDeviceHandle->TtList))
    {
        TtExtension = CONTAINING_RECORD(RemoveHeadList(&HubDeviceHandle->TtList), USB2_TT_EXTENSION, Link);
        TtExtension->Flags |= USB2_TT_EXTENSION_FLAG_DELETED;

        if (IsListEmpty(&TtExtension->EndpointList))
            USBPORT_FreeTt(FdoExtension, TtExtension);
    }

    KeReleaseSpinLock(&FdoExtension->TtSpinLock, OldIrql);
}

/* The hub is the same one, only its address has changed */
VOID
USBPORT_MoveTts(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _Inout_ PUSBPORT_DEVICE_HANDLE OldDeviceHandle,
    _Inout_ PUSBPORT_DEVICE_HANDLE NewDeviceHandle)
{
    PUSB2_TT_EXTENSION TtExtension;
    KIRQL OldIrql;

    KeAcquireSpinLock(&FdoExtension->TtSpinLock, &OldIrql);

    while (!IsListEmpty(&OldDeviceHandle->TtList))
    {
        TtExtension = CONTAINING_RECORD(RemoveHeadList(&OldDeviceHandle->TtList), USB2_TT_EXTENSION, Link);
        TtExtension->DeviceAddress = NewDeviceHandle->DeviceAddress;
        InsertTailList(&NewDeviceHandle->TtList, &TtExtension->Link);
    }

    NewDeviceHandle->TtCount = OldDeviceHandle->TtCount;

    KeReleaseSpinLock(&FdoExtension->TtSpinLock, OldIrql);
}

VOID
USBPORT_ReleaseTt(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    PUSB2_TT_EXTENSION TtExtension;
    KIRQL OldIrql;

    KeAcquireSpinLock(&FdoExtension->TtSpinLock, &OldIrql);

    TtExtension = Endpoint->TtExtension;
    if (TtExtension)
    {
        RemoveEntryList(&Endpoint->TtLink);
        Endpoint->TtLink.Flink = NULL;
        Endpoint->TtLink.Blink = NULL;

        if ((TtExtension->Flags & USB2_TT_EXTENSION_FLAG_DELETED) && IsListEmpty(&TtExtension->EndpointList))
            USBPORT_FreeTt(FdoExtension, TtExtension);
    }

    KeReleaseSpinLock(&FdoExtension->TtSpinLock, OldIrql);
}

NTSTATUS
NTAPI
USBPORT_InitializeRootHubTts(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_DEVICE_HANDLE RootHubDeviceHandle,
    _In_ ULONG NumberOfPorts)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    NTSTATUS Status = STATUS_SUCCESS;
    USHORT Port;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(RootHubDeviceHandle->Flags & DEVICE_HANDLE_FLAG_ROOTHUB);
    ASSERT(RootHubDeviceHandle->TtCount == 0 && IsListEmpty(&RootHubDeviceHandle->TtList));

    for (Port = 1; Port <= NumberOfPorts; Port++)
    {
        Status = USBPORT_AddTt(FdoExtension, RootHubDeviceHandle, Port, USBPORT_INTEGRATED_TT_HUB_ADDRESS);
        if (!NT_SUCCESS(Status))
            break;

        RootHubDeviceHandle->TtCount = Port;
    }

    return Status;
}

/* The hub driver calls this at every start of a high speed hub, TtCount is 1 or the number of its ports */
NTSTATUS
NTAPI
USBPORT_Initialize20Hub(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_DEVICE_HANDLE HubDeviceHandle,
    _In_ ULONG TtCount)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Number;

    if (!HubDeviceHandle)
        return STATUS_INVALID_PARAMETER;

    KeWaitForSingleObject(&FdoExtension->DeviceSemaphore, Executive, KernelMode, FALSE, NULL);

    if (!USBPORT_ValidateDeviceHandle(FdoDevice, HubDeviceHandle))
    {
        Status = STATUS_DEVICE_NOT_CONNECTED;
    }
    else if (!(HubDeviceHandle->Flags & DEVICE_HANDLE_FLAG_ROOTHUB))
    {
        USBPORT_RemoveTts(FdoExtension, HubDeviceHandle);

        for (Number = 1; Number <= TtCount && NT_SUCCESS(Status); Number++)
            Status = USBPORT_AddTt(FdoExtension, HubDeviceHandle, (USHORT)Number, HubDeviceHandle->DeviceAddress);

        /* With fewer translators than this the ports of the missing ones have none */
        HubDeviceHandle->TtCount = TtCount;
    }

    KeReleaseSemaphore(&FdoExtension->DeviceSemaphore, LOW_REALTIME_PRIORITY, 1, FALSE);

    return Status;
}
