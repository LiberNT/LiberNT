/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Static streams of a pipe, and how pipes are closed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"

static
VOID
USBPORT_FreeStream(
    _In_ PUSBPORT_DEVICE DeviceHandle,
    _In_ PUSBPORT_PIPE StreamHandle)
{
    StreamHandle->BasePipe->StreamCount--;
    RemoveEntryList(&StreamHandle->StreamLink);
    USBPORT_RemovePipeHandle(DeviceHandle, StreamHandle);
    ExFreePoolWithTag(StreamHandle, USB_PORT_TAG);
}

static
VOID
USBPORT_FreeStreams(
    _In_ PUSBPORT_DEVICE DeviceHandle,
    _In_ PUSBPORT_PIPE PipeHandle)
{
    while (!IsListEmpty(&PipeHandle->StreamList))
    {
        USBPORT_FreeStream(DeviceHandle,
                           CONTAINING_RECORD(PipeHandle->StreamList.Flink, USBPORT_PIPE, StreamLink));
    }
}

static
BOOLEAN
USBPORT_AllocateStreams(
    _In_ PUSBPORT_DEVICE DeviceHandle,
    _In_ PUSBPORT_PIPE PipeHandle,
    _In_ ULONG Count)
{
    PUSBPORT_PIPE StreamHandle;

    while (PipeHandle->StreamCount < Count)
    {
        StreamHandle = ExAllocatePoolWithTag(NonPagedPool, sizeof(*StreamHandle), USB_PORT_TAG);
        if (!StreamHandle)
        {
            USBPORT_FreeStreams(DeviceHandle, PipeHandle);
            return FALSE;
        }

        RtlCopyMemory(StreamHandle, PipeHandle, sizeof(*StreamHandle));
        StreamHandle->StreamId = ++PipeHandle->StreamCount;
        StreamHandle->StreamCount = 0;
        StreamHandle->BasePipe = PipeHandle;
        InitializeListHead(&StreamHandle->StreamList);

        USBPORT_AddPipeHandle(DeviceHandle, StreamHandle);
        InsertTailList(&PipeHandle->StreamList, &StreamHandle->StreamLink);
    }

    return TRUE;
}

/* The miniport allocates memory for the streams, so it is called without a lock. It has no transfer of the endpoint */
static
BOOLEAN
USBPORT_SetStreamCount(
    _In_ PUSBPORT_CONTROLLER FdoExtension,
    _In_ PUSBPORT_ENDPOINT Endpoint,
    _In_ ULONG Count)
{
    PUSBPORT_REGISTRATION_PACKET Packet = &FdoExtension->MiniPortInterface->Packet;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    Endpoint->EndpointProperties.Reserved6 = Count;

    return Packet->ReopenEndpoint &&
           Packet->ReopenEndpoint(FdoExtension->MiniPortExt,
                                  &Endpoint->EndpointProperties,
                                  Endpoint + 1) == MP_STATUS_SUCCESS;
}

/* USB 3.2, 8.12.1.4: only bulk endpoints of SuperSpeed have streams */
static
USBD_STATUS
USBPORT_CheckStreamPipe(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_DEVICE DeviceHandle,
    _In_ PUSBPORT_PIPE PipeHandle)
{
    PUSBPORT_ENDPOINT Endpoint;

    if (KeGetCurrentIrql() > PASSIVE_LEVEL)
        return USBD_STATUS_INVALID_PARAMETER;

    if (!USBPORT_ValidatePipeHandle(DeviceHandle, PipeHandle) ||
        PipeHandle->BasePipe ||
        (PipeHandle->Flags & USBPORT_PIPE_NO_BANDWIDTH))
    {
        return USBD_STATUS_INVALID_PIPE_HANDLE;
    }

    Endpoint = PipeHandle->Endpoint;
    if (Endpoint->EndpointProperties.TransferType != USBPORT_TRANSFER_TYPE_BULK ||
        Endpoint->EndpointProperties.DeviceSpeed != UsbSuperSpeed)
    {
        return USBD_STATUS_INVALID_PIPE_HANDLE;
    }

    if (USBPORT_EndpointHasQueuedTransfers(FdoDevice, Endpoint, NULL))
        return USBD_STATUS_ERROR_BUSY;

    return USBD_STATUS_SUCCESS;
}

NTSTATUS
NTAPI
USBPORT_HandleOpenStreams(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PIRP Irp,
    _Inout_ PURB Urb)
{
    struct _URB_OPEN_STATIC_STREAMS *Request = &Urb->UrbOpenStaticStreams;
    PUSBPORT_DEVICE DeviceHandle = Request->Hdr.UsbdDeviceHandle;
    PUSBPORT_PIPE PipeHandle = Request->PipeHandle;
    PUSBPORT_PIPE StreamHandle;
    PUSBD_STREAM_INFORMATION Information = Request->Streams;
    PLIST_ENTRY Entry;
    USBD_STATUS Status;

    UNREFERENCED_PARAMETER(Irp);

    if (Request->StreamInfoVersion != URB_OPEN_STATIC_STREAMS_VERSION_100 ||
        Request->StreamInfoSize != sizeof(USBD_STREAM_INFORMATION) ||
        !Information)
    {
        return USBPORT_USBDStatusToNtStatus(Urb, USBD_STATUS_INVALID_PARAMETER);
    }

    Status = USBPORT_CheckStreamPipe(FdoDevice, DeviceHandle, PipeHandle);
    if (!USBD_SUCCESS(Status))
        return USBPORT_USBDStatusToNtStatus(Urb, Status);

    if (PipeHandle->StreamCount)
        return USBPORT_USBDStatusToNtStatus(Urb, USBD_STATUS_ERROR_BUSY);

    if (!Request->NumberOfStreams ||
        Request->NumberOfStreams > MAXUSHORT ||
        (Request->NumberOfStreams & (Request->NumberOfStreams - 1)))
    {
        return USBPORT_USBDStatusToNtStatus(Urb, USBD_STATUS_INVALID_PARAMETER);
    }

    if (!USBPORT_AllocateStreams(DeviceHandle, PipeHandle, Request->NumberOfStreams))
        return USBPORT_USBDStatusToNtStatus(Urb, USBD_STATUS_INSUFFICIENT_RESOURCES);

    if (!USBPORT_SetStreamCount(FdoDevice->DeviceExtension, PipeHandle->Endpoint, Request->NumberOfStreams))
    {
        PipeHandle->Endpoint->EndpointProperties.Reserved6 = 0;
        USBPORT_FreeStreams(DeviceHandle, PipeHandle);
        return USBPORT_USBDStatusToNtStatus(Urb, USBD_STATUS_NOT_SUPPORTED);
    }

    for (Entry = PipeHandle->StreamList.Flink; Entry != &PipeHandle->StreamList; Entry = Entry->Flink)
    {
        StreamHandle = CONTAINING_RECORD(Entry, USBPORT_PIPE, StreamLink);

        Information->PipeHandle = StreamHandle;
        Information->StreamID = StreamHandle->StreamId;
        Information->MaximumTransferSize = StreamHandle->Endpoint->EndpointProperties.MaxTransferSize;
        Information->PipeFlags = StreamHandle->PipeFlags;
        Information++;
    }

    return USBPORT_USBDStatusToNtStatus(Urb, USBD_STATUS_SUCCESS);
}

NTSTATUS
NTAPI
USBPORT_HandleCloseStreams(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PIRP Irp,
    _Inout_ PURB Urb)
{
    PUSBPORT_DEVICE DeviceHandle = Urb->UrbHeader.UsbdDeviceHandle;
    PUSBPORT_PIPE PipeHandle = Urb->UrbPipeRequest.PipeHandle;
    USBD_STATUS Status;

    UNREFERENCED_PARAMETER(Irp);

    Status = USBPORT_CheckStreamPipe(FdoDevice, DeviceHandle, PipeHandle);
    if (!USBD_SUCCESS(Status))
        return USBPORT_USBDStatusToNtStatus(Urb, Status);

    if (!PipeHandle->StreamCount)
    {
        USBPORT_USBDStatusToNtStatus(Urb, USBD_STATUS_INVALID_PARAMETER);
        return STATUS_INVALID_DEVICE_STATE;
    }

    USBPORT_SetStreamCount(FdoDevice->DeviceExtension, PipeHandle->Endpoint, 0);
    USBPORT_FreeStreams(DeviceHandle, PipeHandle);

    return USBPORT_USBDStatusToNtStatus(Urb, USBD_STATUS_SUCCESS);
}

static
BOOLEAN
USBPORT_IsEndpointIdle(
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    BOOLEAN IsIdle;

    KeAcquireSpinLock(&Endpoint->EndpointLock, &Endpoint->LockIrql);

    IsIdle = Endpoint->FlushPendingLock <= 1 &&
             IsListEmpty(&Endpoint->WaitingTransfers) &&
             IsListEmpty(&Endpoint->MappingTransfers) &&
             IsListEmpty(&Endpoint->TransferList) &&
             IsListEmpty(&Endpoint->CancelledTransfers) &&
             IsListEmpty(&Endpoint->AbortIrps);

    KeAcquireSpinLockAtDpcLevel(&Endpoint->StateLock);
    if (Endpoint->StateLast != Endpoint->StateNext)
        IsIdle = FALSE;
    KeReleaseSpinLockFromDpcLevel(&Endpoint->StateLock);

    KeReleaseSpinLock(&Endpoint->EndpointLock, Endpoint->LockIrql);

    if (InterlockedIncrement(&Endpoint->LockCounter))
        IsIdle = FALSE;
    USBPORT_ReleaseEndpointLock(Endpoint);

    return IsIdle;
}

VOID
NTAPI
USBPORT_ClosePipe(
    _In_ PUSBPORT_DEVICE DeviceHandle,
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_PIPE PipeHandle)
{
    PUSBPORT_CONTROLLER FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_ROOT_HUB PdoExtension;
    PUSBPORT_ENDPOINT Endpoint = PipeHandle->Endpoint;
    KIRQL OldIrql;

    if (PipeHandle->Flags & USBPORT_PIPE_CLOSED)
        return;

    if (PipeHandle->BasePipe)
    {
        USBPORT_FreeStream(DeviceHandle, PipeHandle);
        return;
    }

    USBPORT_RemovePipeHandle(DeviceHandle, PipeHandle);
    PipeHandle->Flags |= USBPORT_PIPE_CLOSED;

    if (PipeHandle->Flags & USBPORT_PIPE_NO_BANDWIDTH)
    {
        PipeHandle->Flags &= ~USBPORT_PIPE_NO_BANDWIDTH;
        return;
    }

    if (!Endpoint || Endpoint == (PUSBPORT_ENDPOINT)-1)
        return;

    USBPORT_FreeStreams(DeviceHandle, PipeHandle);

    KeAcquireSpinLock(&FdoExtension->EndpointListLock, &OldIrql);

    if (Endpoint->Flags & USBPORT_ENDPOINT_HUB_CONTROL)
    {
        PdoExtension = USBPORT_GetRootHubExtension(FdoExtension);
        if (PdoExtension && PdoExtension->Endpoint == Endpoint)
            PdoExtension->Endpoint = NULL;
    }

    USBPORT_DetachDumpEndpoint(FdoExtension->Aux.DumpContext, Endpoint);
    USBPORT_DetachDumpEndpoint(FdoExtension->Aux.KeyboardContext, Endpoint);

    KeReleaseSpinLock(&FdoExtension->EndpointListLock, OldIrql);

    while (!USBPORT_IsEndpointIdle(Endpoint))
        USBPORT_Wait(FdoDevice, 1);

    USBPORT_ClearTtOfEndpoint(FdoDevice, Endpoint);

    Endpoint->DeviceHandle = NULL;

    USBPORT_ReturnBandwidth(FdoDevice, Endpoint);
    if (Endpoint->TtExtension)
        USBPORT_ReleaseTt(FdoExtension, Endpoint);

    KeAcquireSpinLock(&Endpoint->EndpointLock, &Endpoint->LockIrql);
    USBPORT_SetEndpointState(Endpoint, USBPORT_ENDPOINT_REMOVE);
    KeReleaseSpinLock(&Endpoint->EndpointLock, Endpoint->LockIrql);

    USBPORT_SignalWorkerThread(FdoDevice);
}
