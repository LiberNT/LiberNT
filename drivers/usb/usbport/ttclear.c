/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Clearing of the buffers that a failed split transaction leaves in the transaction translator of a hub
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"
#include "endpoint.h"

/* USB 2.0, 11.24.2.3: wValue of the request */
#define TT_BUFFER_ADDRESS_SHIFT 4
#define TT_BUFFER_TYPE_SHIFT    11
#define TT_BUFFER_DIRECTION_IN  0x8000

/* A Bluetooth adapter whose translator is left alone */
#define ALPS_VENDOR             0x044E
#define ALPS_BLUETOOTH          0x3010

NTSTATUS
USBPORT_StartTtClear(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_TT_CLEAR_QUEUE Queue = &FdoExtension->TtClear;

    ASSERT(!Queue->WorkItem);

    Queue->WorkItem = IoAllocateWorkItem(FdoDevice);
    if (!Queue->WorkItem)
        return STATUS_INSUFFICIENT_RESOURCES;

    KeInitializeSpinLock(&Queue->Lock);
    InitializeListHead(&Queue->Endpoints);
    ExInitializeRundownProtection(&Queue->Rundown);

    return STATUS_SUCCESS;
}

/* What is queued is still cleared, everything after that is refused */
VOID
USBPORT_StopTtClear(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension)
{
    PUSBPORT_TT_CLEAR_QUEUE Queue = &FdoExtension->TtClear;

    if (!Queue->WorkItem)
        return;

    ExWaitForRundownProtectionRelease(&Queue->Rundown);

    IoFreeWorkItem(Queue->WorkItem);
    Queue->WorkItem = NULL;
}

static
NTSTATUS
USBPORT_SendClearTtBuffer(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_DEVICE_HANDLE HubDeviceHandle,
    _In_ USHORT Buffer,
    _In_ USHORT TtPort)
{
    USB_DEFAULT_PIPE_SETUP_PACKET SetupPacket;

    RtlZeroMemory(&SetupPacket, sizeof(SetupPacket));
    SetupPacket.bmRequestType.Recipient = BMREQUEST_TO_OTHER;
    SetupPacket.bmRequestType.Type = BMREQUEST_CLASS;
    SetupPacket.bmRequestType.Dir = BMREQUEST_HOST_TO_DEVICE;
    SetupPacket.bRequest = USB_REQUEST_CLEAR_TT_BUFFER;
    SetupPacket.wValue.W = Buffer;
    SetupPacket.wIndex.W = TtPort;

    return USBPORT_SendSetupPacket(HubDeviceHandle, FdoDevice, &SetupPacket, NULL, 0, NULL, NULL);
}

static
VOID
USBPORT_ClearTtBuffers(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_DEVICE_HANDLE HubDeviceHandle,
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    PUSBPORT_ENDPOINT_PROPERTIES Properties = &Endpoint->EndpointProperties;
    PUSB2_TT_EXTENSION TtExtension = Endpoint->TtExtension;
    USHORT Buffer;

    if (!TtExtension || !TtExtension->TtNumber || (TtExtension->Flags & USB2_TT_EXTENSION_FLAG_DELETED) ||
        (HubDeviceHandle->Flags & DEVICE_HANDLE_FLAG_REMOVED))
    {
        return;
    }

    Buffer = (Properties->EndpointAddress & USB_ENDPOINT_ADDRESS_MASK) |
             ((Properties->DeviceAddress & 0x7F) << TT_BUFFER_ADDRESS_SHIFT);
    if (USB_ENDPOINT_DIRECTION_IN(Properties->EndpointAddress))
        Buffer |= TT_BUFFER_DIRECTION_IN;

    if (Properties->TransferType != USBPORT_TRANSFER_TYPE_CONTROL)
    {
        Buffer |= USB_ENDPOINT_TYPE_BULK << TT_BUFFER_TYPE_SHIFT;
    }
    else if (!NT_SUCCESS(USBPORT_SendClearTtBuffer(FdoDevice,
                                                   HubDeviceHandle,
                                                   Buffer ^ TT_BUFFER_DIRECTION_IN,
                                                   TtExtension->TtNumber)))
    {
        /* The stages of a control transfer use the buffers of both directions */
        return;
    }

    USBPORT_SendClearTtBuffer(FdoDevice, HubDeviceHandle, Buffer, TtExtension->TtNumber);
}

/* The endpoint goes on, whether the hub has cleared the buffers or not */
static
VOID
USBPORT_ResumeEndpoint(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    PUSBPORT_REGISTRATION_PACKET Packet = &FdoExtension->MiniPortInterface->Packet;
    KIRQL OldIrql;

    KeAcquireSpinLock(&FdoExtension->MiniportSpinLock, &OldIrql);

    if (!USBPORT_IsEndpointLost(Endpoint) && Packet->GetEndpointStatus && Packet->SetEndpointStatus &&
        (Packet->GetEndpointStatus(FdoExtension->MiniPortExt, Endpoint + 1) & USBPORT_ENDPOINT_TT_BUFFER_DIRTY))
    {
        Packet->SetEndpointStatus(FdoExtension->MiniPortExt, Endpoint + 1, USBPORT_ENDPOINT_RUN);
    }

    KeReleaseSpinLock(&FdoExtension->MiniportSpinLock, OldIrql);
}

static
VOID
NTAPI
USBPORT_TtClearWorker(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_opt_ PVOID Context)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_TT_CLEAR_QUEUE Queue = &FdoExtension->TtClear;
    PUSBPORT_DEVICE_HANDLE HubDeviceHandle;
    PUSBPORT_ENDPOINT Endpoint;
    BOOLEAN IsLast;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(Context);

    do
    {
        /* Whoever adds to a queue that is not empty does not start another worker, so the endpoint stays on it */
        Endpoint = CONTAINING_RECORD(Queue->Endpoints.Flink, USBPORT_ENDPOINT, TtClearLink);
        HubDeviceHandle = Endpoint->TtClearHub;

        USBPORT_ClearTtBuffers(FdoDevice, HubDeviceHandle, Endpoint);
        USBPORT_ResumeEndpoint(FdoExtension, Endpoint);
        InterlockedDecrement(&HubDeviceHandle->DeviceHandleLock);

        KeAcquireSpinLock(&Queue->Lock, &OldIrql);
        RemoveEntryList(&Endpoint->TtClearLink);
        IsLast = IsListEmpty(&Queue->Endpoints);
        KeReleaseSpinLock(&Queue->Lock, OldIrql);

        USBPORT_InvalidateEndpointHandler(FdoDevice, Endpoint, INVALIDATE_ENDPOINT_WORKER_THREAD);
        USBPORT_ReleaseEndpointLock(Endpoint);

        /* Nothing of the queue is used after the last one, a stop and a new start can follow at once */
        ExReleaseRundownProtection(&Queue->Rundown);
    }
    while (!IsLast);
}

/* The removal of a device waits for whoever holds it, DeviceHandleSpinLock keeps it on the way from its child */
static
PUSBPORT_DEVICE_HANDLE
USBPORT_HoldTtHub(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    PUSBPORT_DEVICE_HANDLE HubDeviceHandle;

    if (!Endpoint->DeviceHandle || !Endpoint->TtExtension)
        return NULL;

    KeAcquireSpinLockAtDpcLevel(&FdoExtension->DeviceHandleSpinLock);

    HubDeviceHandle = Endpoint->DeviceHandle->HubDeviceHandle;
    while (HubDeviceHandle && HubDeviceHandle->DeviceAddress != Endpoint->TtExtension->DeviceAddress)
        HubDeviceHandle = HubDeviceHandle->HubDeviceHandle;

    if (HubDeviceHandle && (HubDeviceHandle->IsRootHub || (HubDeviceHandle->Flags & DEVICE_HANDLE_FLAG_REMOVED)))
        HubDeviceHandle = NULL;

    if (HubDeviceHandle && InterlockedIncrement(&HubDeviceHandle->DeviceHandleLock) <= 0)
    {
        InterlockedDecrement(&HubDeviceHandle->DeviceHandleLock);
        HubDeviceHandle = NULL;
    }

    KeReleaseSpinLockFromDpcLevel(&FdoExtension->DeviceHandleSpinLock);

    return HubDeviceHandle;
}

/* The caller holds the endpoint. When this returns TRUE, it is released after its buffers have been cleared. */
BOOLEAN
NTAPI
USBPORT_QueueTtClear(
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    PDEVICE_OBJECT FdoDevice = Endpoint->FdoDevice;
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_TT_CLEAR_QUEUE Queue = &FdoExtension->TtClear;
    BOOLEAN IsFirst;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    if (!ExAcquireRundownProtection(&Queue->Rundown))
        return FALSE;

    Endpoint->TtClearHub = USBPORT_HoldTtHub(FdoExtension, Endpoint);
    if (!Endpoint->TtClearHub)
    {
        ExReleaseRundownProtection(&Queue->Rundown);
        return FALSE;
    }

    KeAcquireSpinLockAtDpcLevel(&Queue->Lock);
    IsFirst = IsListEmpty(&Queue->Endpoints);
    InsertTailList(&Queue->Endpoints, &Endpoint->TtClearLink);
    KeReleaseSpinLockFromDpcLevel(&Queue->Lock);

    if (IsFirst)
        IoQueueWorkItem(Queue->WorkItem, USBPORT_TtClearWorker, DelayedWorkQueue, NULL);

    return TRUE;
}

/* USB 2.0, 11.17: a bulk or control transaction stays in the translator until the host fetches its result */
BOOLEAN
USBPORT_HasTtBuffer(
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    ULONG TransferType = Endpoint->EndpointProperties.TransferType;
    PUSB_DEVICE_DESCRIPTOR Descriptor;

    if (!Endpoint->DeviceHandle || !Endpoint->TtExtension)
        return FALSE;

    Descriptor = &Endpoint->DeviceHandle->DeviceDescriptor;
    if (Descriptor->idVendor == ALPS_VENDOR && Descriptor->idProduct == ALPS_BLUETOOTH)
        return FALSE;

    return TransferType == USBPORT_TRANSFER_TYPE_BULK || TransferType == USBPORT_TRANSFER_TYPE_CONTROL;
}

/* For an endpoint that is about to be closed and has no transfer any more */
VOID
USBPORT_ClearTtOfEndpoint(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    PUSBPORT_DEVICE_HANDLE HubDeviceHandle;
    KIRQL OldIrql;

    if (!USBPORT_HasTtBuffer(Endpoint))
        return;

    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    HubDeviceHandle = USBPORT_HoldTtHub(FdoDevice->DeviceExtension, Endpoint);
    KeLowerIrql(OldIrql);

    if (!HubDeviceHandle)
        return;

    USBPORT_ClearTtBuffers(FdoDevice, HubDeviceHandle, Endpoint);
    InterlockedDecrement(&HubDeviceHandle->DeviceHandleLock);
}
