/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Transfers without interrupts for the crash dump and the keyboard of the kernel debugger
 * COPYRIGHT:   Copyright 2026 LiberNT
 *              Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "usbport.h"

#define NDEBUG
#include <debug.h>

/*
 * bmRequestType values for the Bulk-Only reset sequence the dump provider
 * issues before its first transfer. USB 2.0 9.3.1: Dir[7], Type[6:5],
 * Recipient[4:0].
 */
#define USBPORT_DUMP_RT_CLASS_INTERFACE_OUT ((BMREQUEST_HOST_TO_DEVICE << 7) | (BMREQUEST_CLASS << 5) | BMREQUEST_TO_INTERFACE)
#define USBPORT_DUMP_RT_STANDARD_ENDPOINT_OUT ((BMREQUEST_HOST_TO_DEVICE << 7) | (BMREQUEST_STANDARD << 5) | BMREQUEST_TO_ENDPOINT)

/* Bulk-Only Mass Storage Reset (USB MSC Bulk-Only Transport 3.1). */
#define USBPORT_DUMP_BULK_RESET_DEVICE 0xFF

#define USBPORT_HID_SET_PROTOCOL 0x0B
#define USBPORT_HID_BOOT_PROTOCOL 0

static VOID USBPORT_DumpClearHalt(_In_ PUSBPORT_DUMP_CONTEXT DumpContext, _In_ PUSBPORT_ENDPOINT Endpoint);

static NTSTATUS USBPORT_DumpStart(_In_ PUSBPORT_DUMP_CONTEXT DumpContext, _In_ PUSBPORT_ENDPOINT Endpoint, _In_opt_ PUSB_DEFAULT_PIPE_SETUP_PACKET SetupPacket, _In_ BOOLEAN DirectionIn, _Inout_updates_bytes_opt_(Length) PVOID Buffer, _In_ PHYSICAL_ADDRESS PhysicalAddress, _In_ BOOLEAN UsePhysicalAddress, _In_ ULONG Length)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension;
    PUSBPORT_REGISTRATION_PACKET Packet;
    PUSBPORT_TRANSFER Transfer;
    MPSTATUS MpStatus;
    ULONG Retry;

    ASSERT(DumpContext->BounceLength >= PAGE_SIZE);
    if ((Endpoint == NULL) || (Length > DumpContext->BounceLength) || ((Length != 0) && !UsePhysicalAddress && (Buffer == NULL)) || (UsePhysicalAddress && DirectionIn))
    {
        return STATUS_INVALID_PARAMETER;
    }

    if (DumpContext->TransferHeld)
    {
        if (InterlockedCompareExchange(&DumpContext->Completed, 0, 0) == 0)
            return STATUS_DEVICE_NOT_READY;

        DumpContext->TransferHeld = FALSE;
    }

    FdoExtension = DumpContext->FdoExtension;
    Packet = &FdoExtension->MiniPortInterface->Packet;
    Transfer = DumpContext->Transfer;
    RtlZeroMemory(Transfer, DumpContext->TransferAllocationSize);

    if ((Length != 0) && UsePhysicalAddress)
    {
        PHYSICAL_ADDRESS Page;
        PVOID Virtual;
        ULONG Copied;
        ULONG Chunk;

        for (Copied = 0; Copied < Length; Copied += Chunk)
        {
            Page.QuadPart = PhysicalAddress.QuadPart + Copied;
            Chunk = min(Length - Copied, PAGE_SIZE - BYTE_OFFSET(Page.QuadPart));
            Virtual = MmGetVirtualForPhysical(Page);
            if (Virtual == NULL)
                return STATUS_INVALID_ADDRESS;
            RtlCopyMemory((PUCHAR)DumpContext->BounceBuffer + Copied, Virtual, Chunk);
        }
    }
    else if (Length != 0)
    {
        if (DirectionIn)
            RtlZeroMemory(DumpContext->BounceBuffer, Length);
        else
            RtlCopyMemory(DumpContext->BounceBuffer, Buffer, Length);
    }

    Transfer->Flags = TRANSFER_FLAG_DUMP;
    Transfer->Endpoint = Endpoint;
    Transfer->FdoDevice = Endpoint->FdoDevice;
    Transfer->PortTransferLength = sizeof(*Transfer);
    Transfer->FullTransferLength = DumpContext->TransferAllocationSize;
    Transfer->DumpContext = DumpContext;
    Transfer->TransferParameters.TransferBufferLength = Length;
    Transfer->TransferParameters.TransferFlags = USBPORT_TRANSFER_FLAG_DUMP | USBD_SHORT_TRANSFER_OK | (DirectionIn ? USBD_TRANSFER_DIRECTION_IN : 0);
    Transfer->TransferParameters.Reserved2 = DumpContext->ActiveStreamId;
    if (SetupPacket != NULL)
    {
        ASSERT(DumpContext->ActiveStreamId == 0);
        Transfer->TransferParameters.SetupPacket = *SetupPacket;
    }

    Transfer->SgList.CurrentVa = (ULONG_PTR)DumpContext->BounceBuffer;
    Transfer->SgList.MappedSystemVa = DumpContext->BounceBuffer;
    if (Length != 0)
    {
        Transfer->SgList.SgElementCount = 1;
        Transfer->SgList.SgElement[0].SgPhysicalAddress = DumpContext->BouncePhysicalAddress;
        Transfer->SgList.SgElement[0].SgTransferLength = Length;
        Transfer->SgList.SgElement[0].SgOffset = 0;
    }

    USBPORT_InitializeMiniportTransfer(Transfer);
    DumpContext->TransferStatus = USBD_STATUS_PENDING;
    DumpContext->CompletedLength = 0;
    InterlockedExchange(&DumpContext->Completed, 0);
    KeMemoryBarrier();

    for (Retry = 0; Retry < ROS_DUMP_POLL_ITERATIONS; Retry++)
    {
        MpStatus = Packet->SubmitTransfer(FdoExtension->MiniPortExt, Endpoint + 1, &Transfer->TransferParameters, Transfer->MiniportTransfer, &Transfer->SgList);
        if (MpStatus != MP_STATUS_BUSY)
            break;

        KeStallExecutionProcessor(1);
    }

    if (MpStatus == MP_STATUS_BUSY)
        return STATUS_IO_TIMEOUT;
    if (MpStatus != MP_STATUS_SUCCESS)
        return STATUS_IO_DEVICE_ERROR;

    return STATUS_SUCCESS;
}

static VOID USBPORT_DumpReportFailure(_In_ PUSBPORT_DUMP_CONTEXT DumpContext, _In_opt_ PUSBPORT_ENDPOINT Endpoint, _In_opt_ PUSB_DEFAULT_PIPE_SETUP_PACKET SetupPacket, _In_ BOOLEAN DirectionIn, _In_ ULONG Length, _In_ NTSTATUS Status)
{
    UCHAR Address = 0;

    ASSERT(!NT_SUCCESS(Status));

    if (SetupPacket != NULL)
    {
        DPRINT1("USBPORT: dump control request type 0x%02x request 0x%02x value 0x%04x index 0x%04x failed 0x%08lx, USBD status 0x%08lx\n", SetupPacket->bmRequestType.B, SetupPacket->bRequest, SetupPacket->wValue.W, SetupPacket->wIndex.W, Status, (ULONG)DumpContext->TransferStatus);
        return;
    }

    if (Endpoint == DumpContext->BulkInEndpoint)
        Address = DumpContext->BulkInEndpointAddress;
    else if (Endpoint == DumpContext->BulkOutEndpoint)
        Address = DumpContext->BulkOutEndpointAddress;
    else if (Endpoint == DumpContext->DataOutEndpoint)
        Address = DumpContext->DataOutEndpointAddress;

    DPRINT1("USBPORT: dump transfer on endpoint 0x%02x (%s, %lu bytes) failed 0x%08lx, USBD status 0x%08lx, %lu bytes done\n", Address, DirectionIn ? "in" : "out", Length, Status, (ULONG)DumpContext->TransferStatus, DumpContext->CompletedLength);
}

static NTSTATUS USBPORT_DumpFinish(_In_ PUSBPORT_DUMP_CONTEXT DumpContext, _In_ PUSBPORT_ENDPOINT Endpoint, _In_opt_ PUSB_DEFAULT_PIPE_SETUP_PACKET SetupPacket, _In_ BOOLEAN DirectionIn, _Inout_updates_bytes_opt_(Length) PVOID Buffer, _In_ ULONG Length, _In_ BOOLEAN ShortOk, _In_opt_ PUSBPORT_DUMP_CONTEXT StatusContext)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension;
    PUSBPORT_REGISTRATION_PACKET Packet;
    BOOLEAN StatusFirst = FALSE;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Timeout;

    FdoExtension = DumpContext->FdoExtension;
    Packet = &FdoExtension->MiniPortInterface->Packet;
    for (Timeout = 0; Timeout < ROS_DUMP_POLL_ITERATIONS; Timeout++)
    {
        Packet->PollEndpoint(FdoExtension->MiniPortExt, Endpoint + 1);
        if (InterlockedCompareExchange(&DumpContext->Completed, 0, 0) != 0)
        {
            break;
        }

        /* Completions arrive in order: one more poll after the status arrived picks up data the device did take */
        if (StatusFirst)
            break;
        StatusFirst = (StatusContext != NULL) && (InterlockedCompareExchange(&StatusContext->Completed, 0, 0) != 0);

        KeStallExecutionProcessor(1);
    }

    if (InterlockedCompareExchange(&DumpContext->Completed, 0, 0) == 0)
    {
        Status = StatusFirst ? STATUS_CANCELLED : STATUS_IO_TIMEOUT;

        /* The miniport still owns the transfer; restarting the pipe makes it drop and complete it before the memory is used again */
        if (Packet->SetEndpointStatus != NULL)
            Packet->SetEndpointStatus(FdoExtension->MiniPortExt, Endpoint + 1, USBPORT_ENDPOINT_RUN);
        DumpContext->TransferHeld = (InterlockedCompareExchange(&DumpContext->Completed, 0, 0) == 0);
    }
    else if (!USBD_SUCCESS(DumpContext->TransferStatus))
    {
        Status = USBPORT_USBDStatusToNtStatus(NULL, DumpContext->TransferStatus);
        if (Status == STATUS_UNSUCCESSFUL)
            Status = STATUS_IO_DEVICE_ERROR;
    }
    else if ((DumpContext->CompletedLength > Length) || (!ShortOk && (DumpContext->CompletedLength != Length)))
    {
        Status = STATUS_DEVICE_DATA_ERROR;
    }

    if (Status == STATUS_CANCELLED)
        return Status;
    if (!NT_SUCCESS(Status))
    {
        USBPORT_DumpReportFailure(DumpContext, Endpoint, SetupPacket, DirectionIn, Length, Status);
        if ((SetupPacket == NULL) && (DumpContext->TransferStatus == USBD_STATUS_STALL_PID))
            USBPORT_DumpClearHalt(DumpContext, Endpoint);
        return Status;
    }

    if (DirectionIn && (Length != 0))
    {
        ASSERT(Buffer != NULL);
        RtlCopyMemory(Buffer, DumpContext->BounceBuffer, Length);
    }

    return STATUS_SUCCESS;
}

static NTSTATUS USBPORT_DumpSubmit(_In_ PUSBPORT_DUMP_CONTEXT DumpContext, _In_ PUSBPORT_ENDPOINT Endpoint, _In_opt_ PUSB_DEFAULT_PIPE_SETUP_PACKET SetupPacket, _In_ BOOLEAN DirectionIn, _Inout_updates_bytes_opt_(Length) PVOID Buffer, _In_ PHYSICAL_ADDRESS PhysicalAddress, _In_ BOOLEAN UsePhysicalAddress, _In_ ULONG Length)
{
    NTSTATUS Status;

    Status = USBPORT_DumpStart(DumpContext, Endpoint, SetupPacket, DirectionIn, Buffer, PhysicalAddress, UsePhysicalAddress, Length);
    if (!NT_SUCCESS(Status))
    {
        USBPORT_DumpReportFailure(DumpContext, Endpoint, SetupPacket, DirectionIn, Length, Status);
        return Status;
    }

    return USBPORT_DumpFinish(DumpContext, Endpoint, SetupPacket, DirectionIn, Buffer, Length, FALSE, NULL);
}

static NTSTATUS NTAPI USBPORT_DumpTransfer(_In_ PVOID Context, _In_ BOOLEAN DirectionIn, _In_reads_bytes_(Length) PVOID Buffer, _In_ ULONG Length)
{
    PUSBPORT_DUMP_CONTEXT DumpContext = Context;
    PUSBPORT_ENDPOINT Endpoint;
    PHYSICAL_ADDRESS PhysicalAddress;

    PhysicalAddress.QuadPart = 0;
    Endpoint = DirectionIn ? DumpContext->BulkInEndpoint : DumpContext->BulkOutEndpoint;
    return USBPORT_DumpSubmit(DumpContext, Endpoint, NULL, DirectionIn, Buffer, PhysicalAddress, FALSE, Length);
}

static NTSTATUS NTAPI USBPORT_DumpTransferPhysical(_In_ PVOID Context, _In_ PHYSICAL_ADDRESS Buffer, _In_ ULONG Length)
{
    PUSBPORT_DUMP_CONTEXT DumpContext = Context;
    NTSTATUS Status;

    if (DumpContext->StatusContext == NULL)
        return USBPORT_DumpSubmit(DumpContext, DumpContext->BulkOutEndpoint, NULL, FALSE, NULL, Buffer, TRUE, Length);

    DumpContext->ActiveStreamId = DumpContext->DataOutStreamId;
    Status = USBPORT_DumpStart(DumpContext, DumpContext->DataOutEndpoint, NULL, FALSE, NULL, Buffer, TRUE, Length);
    DumpContext->ActiveStreamId = 0;
    if (!NT_SUCCESS(Status))
    {
        USBPORT_DumpReportFailure(DumpContext, DumpContext->DataOutEndpoint, NULL, FALSE, Length, Status);
        return Status;
    }
    return USBPORT_DumpFinish(DumpContext, DumpContext->DataOutEndpoint, NULL, FALSE, NULL, Length, FALSE, DumpContext->StatusContext);
}

static NTSTATUS NTAPI USBPORT_DumpStartStatusRead(_In_ PVOID Context, _In_ ULONG Length)
{
    PUSBPORT_DUMP_CONTEXT DumpContext = Context;
    PUSBPORT_DUMP_CONTEXT StatusContext = DumpContext->StatusContext;
    PHYSICAL_ADDRESS PhysicalAddress;
    NTSTATUS Status;

    ASSERT(StatusContext != NULL);

    PhysicalAddress.QuadPart = 0;
    StatusContext->ActiveStreamId = DumpContext->StatusStreamId;
    Status = USBPORT_DumpStart(StatusContext, DumpContext->BulkInEndpoint, NULL, TRUE, StatusContext->BounceBuffer, PhysicalAddress, FALSE, Length);
    if (NT_SUCCESS(Status))
        StatusContext->TransferHeld = TRUE;
    else
        USBPORT_DumpReportFailure(DumpContext, DumpContext->BulkInEndpoint, NULL, TRUE, Length, Status);
    return Status;
}

static NTSTATUS NTAPI USBPORT_DumpFinishStatusRead(_In_ PVOID Context, _Out_writes_bytes_(Length) PVOID Buffer, _In_ ULONG Length, _Out_ PULONG ReturnedLength)
{
    PUSBPORT_DUMP_CONTEXT DumpContext = Context;
    PUSBPORT_DUMP_CONTEXT StatusContext = DumpContext->StatusContext;
    NTSTATUS Status;

    ASSERT(StatusContext != NULL);

    *ReturnedLength = 0;
    if ((DumpContext->BulkInEndpoint == NULL) || !StatusContext->TransferHeld || (Length > PAGE_SIZE))
        return STATUS_DEVICE_NOT_READY;
    Status = USBPORT_DumpFinish(StatusContext, DumpContext->BulkInEndpoint, NULL, TRUE, Buffer, Length, TRUE, NULL);
    if (NT_SUCCESS(Status))
        *ReturnedLength = StatusContext->CompletedLength;
    return Status;
}

static NTSTATUS USBPORT_DumpControl(_In_ PUSBPORT_DUMP_CONTEXT DumpContext, _In_ UCHAR RequestType, _In_ UCHAR Request, _In_ USHORT Value, _In_ USHORT Index)
{
    USB_DEFAULT_PIPE_SETUP_PACKET SetupPacket;
    PHYSICAL_ADDRESS PhysicalAddress;

    RtlZeroMemory(&SetupPacket, sizeof(SetupPacket));
    PhysicalAddress.QuadPart = 0;
    SetupPacket.bmRequestType.B = RequestType;
    SetupPacket.bRequest = Request;
    SetupPacket.wValue.W = Value;
    SetupPacket.wIndex.W = Index;
    return USBPORT_DumpSubmit(DumpContext, DumpContext->ControlEndpoint, &SetupPacket, FALSE, NULL, PhysicalAddress, FALSE, 0);
}

static VOID USBPORT_DumpResetPipe(_In_ PUSBPORT_DUMP_CONTEXT DumpContext, _In_opt_ PUSBPORT_ENDPOINT Endpoint)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = DumpContext->FdoExtension;
    PUSBPORT_REGISTRATION_PACKET Packet = &FdoExtension->MiniPortInterface->Packet;

    if ((Endpoint == NULL) || (Packet->SetEndpointStatus == NULL))
        return;

    if ((Endpoint != DumpContext->ControlEndpoint) && (Packet->SetEndpointDataToggle != NULL))
        Packet->SetEndpointDataToggle(FdoExtension->MiniPortExt, Endpoint + 1, 0);
    Packet->SetEndpointStatus(FdoExtension->MiniPortExt, Endpoint + 1, USBPORT_ENDPOINT_RUN);
}

static VOID USBPORT_DumpClearHalt(_In_ PUSBPORT_DUMP_CONTEXT DumpContext, _In_ PUSBPORT_ENDPOINT Endpoint)
{
    UCHAR Address;

    /* A stalled status read has no control pipe of its own: the prepare routine clears that halt */
    if (DumpContext->ControlEndpoint == NULL)
        return;

    ASSERT((Endpoint == DumpContext->BulkInEndpoint) || (Endpoint == DumpContext->BulkOutEndpoint) || (Endpoint == DumpContext->DataOutEndpoint));

    if (Endpoint == DumpContext->DataOutEndpoint)
        Address = DumpContext->DataOutEndpointAddress;
    else
        Address = (Endpoint == DumpContext->BulkInEndpoint) ? DumpContext->BulkInEndpointAddress : DumpContext->BulkOutEndpointAddress;
    USBPORT_DumpResetPipe(DumpContext, Endpoint);
    (VOID)USBPORT_DumpControl(DumpContext, USBPORT_DUMP_RT_STANDARD_ENDPOINT_OUT, USB_REQUEST_CLEAR_FEATURE, USB_FEATURE_ENDPOINT_STALL, Address);
}

static NTSTATUS USBPORT_DumpClearStreamHalts(_In_ PUSBPORT_DUMP_CONTEXT DumpContext)
{
    UCHAR Addresses[] = {DumpContext->DataOutEndpointAddress, DumpContext->BulkInEndpointAddress, DumpContext->BulkOutEndpointAddress};
    NTSTATUS Status;
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Addresses); Index++)
    {
        Status = USBPORT_DumpControl(DumpContext, USBPORT_DUMP_RT_STANDARD_ENDPOINT_OUT, USB_REQUEST_CLEAR_FEATURE, USB_FEATURE_ENDPOINT_STALL, Addresses[Index]);
        if (NT_SUCCESS(Status))
            continue;
        if (DumpContext->TransferStatus != USBD_STATUS_STALL_PID)
            return Status;

        /* A device that refuses the request has nothing to clear: the unit reset that follows proves whether its pipes work */
        USBPORT_DumpResetPipe(DumpContext, DumpContext->ControlEndpoint);
    }
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI USBPORT_DumpPrepare(_In_ PVOID Context)
{
    PUSBPORT_DUMP_CONTEXT DumpContext = Context;
    PUSBPORT_DEVICE_EXTENSION FdoExtension;
    PUSBPORT_REGISTRATION_PACKET Packet;
    NTSTATUS Status;

    if ((DumpContext->ControlEndpoint == NULL) || (DumpContext->BulkInEndpoint == NULL) || (DumpContext->BulkOutEndpoint == NULL))
        return STATUS_DEVICE_NOT_CONNECTED;
    if ((DumpContext->StatusContext != NULL) && (DumpContext->DataOutEndpoint == NULL))
        return STATUS_DEVICE_NOT_CONNECTED;

    FdoExtension = DumpContext->FdoExtension;
    Packet = &FdoExtension->MiniPortInterface->Packet;
    DumpContext->DumpMode = TRUE;
    KeMemoryBarrier();
    Packet->DisableInterrupts(FdoExtension->MiniPortExt);

    /* The crashed system can leave transfers queued on these pipes; drop them so the dump's own transfers run. */
    USBPORT_DumpResetPipe(DumpContext, DumpContext->ControlEndpoint);
    USBPORT_DumpResetPipe(DumpContext, DumpContext->BulkInEndpoint);
    USBPORT_DumpResetPipe(DumpContext, DumpContext->BulkOutEndpoint);
    USBPORT_DumpResetPipe(DumpContext, DumpContext->DataOutEndpoint);

    if (DumpContext->StatusContext != NULL)
        return USBPORT_DumpClearStreamHalts(DumpContext);

    /* Bulk-Only Mass Storage Reset. */
    Status = USBPORT_DumpControl(DumpContext, USBPORT_DUMP_RT_CLASS_INTERFACE_OUT, USBPORT_DUMP_BULK_RESET_DEVICE, 0, DumpContext->InterfaceNumber);
    if (!NT_SUCCESS(Status))
        return Status;

    /* Clear ENDPOINT_HALT on both bulk endpoints. */
    Status = USBPORT_DumpControl(DumpContext, USBPORT_DUMP_RT_STANDARD_ENDPOINT_OUT, USB_REQUEST_CLEAR_FEATURE, USB_FEATURE_ENDPOINT_STALL, DumpContext->BulkInEndpointAddress);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = USBPORT_DumpControl(DumpContext, USBPORT_DUMP_RT_STANDARD_ENDPOINT_OUT, USB_REQUEST_CLEAR_FEATURE, USB_FEATURE_ENDPOINT_STALL, DumpContext->BulkOutEndpointAddress);
    if (!NT_SUCCESS(Status))
        return Status;

    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI USBPORT_KeyboardPrepare(_In_ PVOID Context)
{
    PUSBPORT_DUMP_CONTEXT KeyboardContext = Context;
    PUSBPORT_DEVICE_EXTENSION FdoExtension;
    PUSBPORT_REGISTRATION_PACKET Packet;

    if ((KeyboardContext->ControlEndpoint == NULL) || (KeyboardContext->BulkInEndpoint == NULL))
        return STATUS_DEVICE_NOT_CONNECTED;

    FdoExtension = KeyboardContext->FdoExtension;
    Packet = &FdoExtension->MiniPortInterface->Packet;
    KeyboardContext->DumpMode = TRUE;
    KeMemoryBarrier();
    Packet->DisableInterrupts(FdoExtension->MiniPortExt);

    return USBPORT_DumpControl(KeyboardContext, USBPORT_DUMP_RT_CLASS_INTERFACE_OUT, USBPORT_HID_SET_PROTOCOL, USBPORT_HID_BOOT_PROTOCOL, KeyboardContext->InterfaceNumber);
}

static NTSTATUS NTAPI USBPORT_KeyboardPoll(_In_ PVOID Context, _Out_writes_bytes_(Length) PUCHAR Report, _In_ ULONG Length, _Out_ PULONG ReturnedLength)
{
    PUSBPORT_DUMP_CONTEXT KeyboardContext = Context;
    PUSBPORT_DEVICE_EXTENSION FdoExtension;
    PUSBPORT_REGISTRATION_PACKET Packet;
    PHYSICAL_ADDRESS PhysicalAddress;
    NTSTATUS Status;

    *ReturnedLength = 0;
    if (!KeyboardContext->DumpMode || (Length < ROS_USB_KEYBOARD_BOOT_REPORT_SIZE))
        return STATUS_DEVICE_NOT_READY;
    if (KeyboardContext->BulkInEndpoint == NULL)
    {
        KeyboardContext->TransferPending = FALSE;
        return STATUS_DEVICE_NOT_CONNECTED;
    }

    FdoExtension = KeyboardContext->FdoExtension;
    Packet = &FdoExtension->MiniPortInterface->Packet;
    if (!KeyboardContext->TransferPending)
    {
        PhysicalAddress.QuadPart = 0;
        Status = USBPORT_DumpStart(KeyboardContext, KeyboardContext->BulkInEndpoint, NULL, TRUE, Report, PhysicalAddress, FALSE, ROS_USB_KEYBOARD_BOOT_REPORT_SIZE);
        if (!NT_SUCCESS(Status))
            return Status;
        KeyboardContext->TransferPending = TRUE;
    }

    Packet->PollEndpoint(FdoExtension->MiniPortExt, KeyboardContext->BulkInEndpoint + 1);

    if (KeyboardContext->StashLength != 0)
    {
        *ReturnedLength = KeyboardContext->StashLength;
        RtlCopyMemory(Report, KeyboardContext->Stash, *ReturnedLength);
        KeyboardContext->StashLength = 0;
        return STATUS_SUCCESS;
    }

    if (InterlockedCompareExchange(&KeyboardContext->Completed, 0, 0) == 0)
        return STATUS_PENDING;

    KeyboardContext->TransferPending = FALSE;
    if (!USBD_SUCCESS(KeyboardContext->TransferStatus))
        return USBPORT_USBDStatusToNtStatus(NULL, KeyboardContext->TransferStatus);

    *ReturnedLength = min(KeyboardContext->CompletedLength, ROS_USB_KEYBOARD_BOOT_REPORT_SIZE);
    RtlCopyMemory(Report, KeyboardContext->BounceBuffer, *ReturnedLength);
    return STATUS_SUCCESS;
}

static VOID NTAPI USBPORT_KeyboardRelease(_In_ PVOID Context)
{
    PUSBPORT_DUMP_CONTEXT KeyboardContext = Context;

    if (InterlockedCompareExchangePointer(&KeyboardContext->FdoExtension->Aux.KeyboardContext, NULL, KeyboardContext) == KeyboardContext)
        USBPORT_FreeDumpContext(KeyboardContext);
}

/* Called with EndpointListSpinLock held: an endpoint leaving its device stops being usable at crash time. */
VOID USBPORT_DetachDumpEndpoint(_Inout_opt_ PUSBPORT_DUMP_CONTEXT DumpContext, _In_ PUSBPORT_ENDPOINT Endpoint)
{
    ASSERT(Endpoint != NULL);
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    if (DumpContext == NULL)
        return;

    if (DumpContext->ControlEndpoint == Endpoint)
        DumpContext->ControlEndpoint = NULL;
    if (DumpContext->BulkInEndpoint == Endpoint)
        DumpContext->BulkInEndpoint = NULL;
    if (DumpContext->BulkOutEndpoint == Endpoint)
        DumpContext->BulkOutEndpoint = NULL;
    if (DumpContext->DataOutEndpoint == Endpoint)
        DumpContext->DataOutEndpoint = NULL;
}

/* Called with EndpointListSpinLock held: a reset device keeps its interface endpoints under a new handle and default pipe. */
VOID USBPORT_RetargetDumpContext(_Inout_opt_ PUSBPORT_DUMP_CONTEXT DumpContext, _In_ PUSBPORT_DEVICE_HANDLE OldDeviceHandle, _In_opt_ PUSBPORT_DEVICE_HANDLE NewDeviceHandle)
{
    PUSBPORT_ENDPOINT ControlEndpoint = NULL;

    ASSERT(OldDeviceHandle != NULL);
    ASSERT(OldDeviceHandle != NewDeviceHandle);
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    if ((DumpContext == NULL) || (DumpContext->DeviceHandle != OldDeviceHandle))
        return;

    if (NewDeviceHandle != NULL)
    {
        ControlEndpoint = NewDeviceHandle->PipeHandle.Endpoint;
        if (ControlEndpoint == (PUSBPORT_ENDPOINT)-1)
            ControlEndpoint = NULL;
    }

    DumpContext->DeviceHandle = NewDeviceHandle;
    DumpContext->ControlEndpoint = ControlEndpoint;
    if (NewDeviceHandle == NULL)
    {
        DumpContext->BulkInEndpoint = NULL;
        DumpContext->BulkOutEndpoint = NULL;
        DumpContext->DataOutEndpoint = NULL;
    }
}

VOID USBPORT_FreeDumpContext(_In_opt_ PUSBPORT_DUMP_CONTEXT DumpContext)
{
    if (DumpContext == NULL)
        return;

    ASSERT((DumpContext->StatusContext == NULL) || (DumpContext->StatusContext->StatusContext == NULL));
    USBPORT_FreeDumpContext(DumpContext->StatusContext);
    if (DumpContext->BounceBuffer != NULL)
    {
        MmFreeContiguousMemorySpecifyCache(DumpContext->BounceBuffer, DumpContext->BounceLength, MmNonCached);
    }
    if (DumpContext->Transfer != NULL)
    {
        ExFreePoolWithTag(DumpContext->Transfer, USBPORT_DUMP_CONTEXT_TAG);
    }
    ExFreePoolWithTag(DumpContext, USBPORT_DUMP_CONTEXT_TAG);
}

static PUSBPORT_DUMP_CONTEXT USBPORT_AllocateDumpContext(_In_ PUSBPORT_DEVICE_EXTENSION FdoExtension, _In_ ULONG BounceLength)
{
    PUSBPORT_DUMP_CONTEXT DumpContext;
    PHYSICAL_ADDRESS LowestAddress;
    PHYSICAL_ADDRESS HighestAddress;
    PHYSICAL_ADDRESS BoundaryAddress;
    SIZE_T TransferSize;

    DumpContext = ExAllocatePoolWithTag(NonPagedPool, sizeof(*DumpContext), USBPORT_DUMP_CONTEXT_TAG);
    if (DumpContext == NULL)
        return NULL;
    RtlZeroMemory(DumpContext, sizeof(*DumpContext));

    TransferSize = sizeof(USBPORT_TRANSFER) + sizeof(USBPORT_MINIPORT_TRANSFER_HEADER) + FdoExtension->MiniPortInterface->Packet.MiniPortTransferSize;
    DumpContext->Transfer = ExAllocatePoolWithTag(NonPagedPool, TransferSize, USBPORT_DUMP_CONTEXT_TAG);
    if (DumpContext->Transfer == NULL)
        goto Failure;

    LowestAddress.QuadPart = 0;
    HighestAddress.QuadPart = MAXULONG;
    BoundaryAddress.QuadPart = BounceLength;
    ASSERT(BounceLength >= PAGE_SIZE);
    ASSERT(BounceLength <= USBPORT_DUMP_MAX_TRANSFER);
    ASSERT((BounceLength & (BounceLength - 1)) == 0);
    DumpContext->BounceBuffer = MmAllocateContiguousMemorySpecifyCache(BounceLength, LowestAddress, HighestAddress, BoundaryAddress, MmNonCached);
    if (DumpContext->BounceBuffer == NULL)
        goto Failure;
    DumpContext->BounceLength = BounceLength;

    DumpContext->FdoExtension = FdoExtension;
    DumpContext->TransferAllocationSize = TransferSize;
    DumpContext->BouncePhysicalAddress = MmGetPhysicalAddress(DumpContext->BounceBuffer);
    return DumpContext;

Failure:
    USBPORT_FreeDumpContext(DumpContext);
    return NULL;
}

static ULONG USBPORT_DumpMaximumTransfer(_In_ PUSBPORT_DUMP_CONTEXT DumpContext, _In_ PUSBPORT_ENDPOINT DataEndpoint)
{
    ULONG Length = DumpContext->BounceLength;

    ASSERT(Length >= PAGE_SIZE);
    if (DataEndpoint->EndpointProperties.MaxTransferSize != 0)
        Length = min(Length, DataEndpoint->EndpointProperties.MaxTransferSize);
    ASSERT(Length <= DumpContext->BounceLength);
    return Length;
}

NTSTATUS USBPORT_GetDumpInterface(_Inout_ PROS_USB_DUMP_INTERFACE Interface)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension;
    PUSBPORT_DUMP_CONTEXT DumpContext;
    PUSBPORT_DEVICE_HANDLE DeviceHandle;
    PUSBPORT_PIPE_HANDLE BulkInPipe;
    PUSBPORT_PIPE_HANDLE BulkOutPipe;
    PUSBPORT_PIPE_HANDLE DataOutPipe;
    PUSBPORT_ENDPOINT ControlEndpoint;
    PUSBPORT_ENDPOINT BulkInEndpoint;
    PUSBPORT_ENDPOINT BulkOutEndpoint;
    PUSBPORT_ENDPOINT DataOutEndpoint = NULL;
    PUSBPORT_DUMP_CONTEXT StatusContext = NULL;
    PUSBPORT_DUMP_CONTEXT OldStatusContext;
    KIRQL OldIrql;

    if ((Interface == NULL) || (Interface->Version != ROS_USB_DUMP_INTERFACE_VERSION) || (Interface->Size < sizeof(*Interface)) || (Interface->DeviceHandle == NULL) || (Interface->BulkInPipe == NULL) || (Interface->BulkOutPipe == NULL))
    {
        DPRINT1("USBPORT: dump interface validation failed: interface %p version %lu size %lu device %p in %p out %p\n", Interface, Interface != NULL ? Interface->Version : 0, Interface != NULL ? Interface->Size : 0, Interface != NULL ? Interface->DeviceHandle : NULL, Interface != NULL ? Interface->BulkInPipe : NULL, Interface != NULL ? Interface->BulkOutPipe : NULL);
        return STATUS_INVALID_PARAMETER;
    }

    DeviceHandle = Interface->DeviceHandle;
    BulkInPipe = Interface->BulkInPipe;
    BulkOutPipe = Interface->BulkOutPipe;
    DataOutPipe = Interface->DataOutPipe;
    if (!USBPORT_ValidatePipeHandle(DeviceHandle, BulkInPipe) || !USBPORT_ValidatePipeHandle(DeviceHandle, BulkOutPipe) || ((DataOutPipe != NULL) && !USBPORT_ValidatePipeHandle(DeviceHandle, DataOutPipe)))
    {
        DPRINT1("USBPORT: dump interface pipe validation failed: device %p in %p out %p\n", DeviceHandle, BulkInPipe, BulkOutPipe);
        return STATUS_INVALID_PARAMETER;
    }

    ControlEndpoint = DeviceHandle->PipeHandle.Endpoint;
    BulkInEndpoint = BulkInPipe->Endpoint;
    BulkOutEndpoint = BulkOutPipe->Endpoint;
    if ((ControlEndpoint == NULL) || (BulkInEndpoint == NULL) || (BulkOutEndpoint == NULL) || (BulkInEndpoint->FdoDevice == NULL) || (BulkInEndpoint->FdoDevice != BulkOutEndpoint->FdoDevice) || (BulkInEndpoint->FdoDevice != ControlEndpoint->FdoDevice) || (BulkInEndpoint->EndpointProperties.TransferType != USBPORT_TRANSFER_TYPE_BULK) || (BulkOutEndpoint->EndpointProperties.TransferType != USBPORT_TRANSFER_TYPE_BULK) || (BulkInEndpoint->EndpointProperties.Direction == USBPORT_TRANSFER_DIRECTION_OUT) || (BulkOutEndpoint->EndpointProperties.Direction != USBPORT_TRANSFER_DIRECTION_OUT))
    {
        return STATUS_INVALID_DEVICE_STATE;
    }

    if (DataOutPipe != NULL)
    {
        DataOutEndpoint = DataOutPipe->Endpoint;
        if ((DataOutEndpoint == NULL) || (DataOutEndpoint == BulkOutEndpoint) || (DataOutEndpoint->FdoDevice != BulkInEndpoint->FdoDevice) || (DataOutEndpoint->EndpointProperties.TransferType != USBPORT_TRANSFER_TYPE_BULK) || (DataOutEndpoint->EndpointProperties.Direction != USBPORT_TRANSFER_DIRECTION_OUT))
            return STATUS_INVALID_DEVICE_STATE;
    }

    FdoExtension = BulkInEndpoint->FdoDevice->DeviceExtension;
    if (!(FdoExtension->MiniPortInterface->Packet.MiniPortFlags & USB_MINIPORT_FLAGS_DUMP_POLLING))
    {
        return STATUS_NOT_SUPPORTED;
    }

    DumpContext = FdoExtension->Aux.DumpContext;
    if (DumpContext == NULL)
    {
        DumpContext = USBPORT_AllocateDumpContext(FdoExtension, USBPORT_DUMP_MAX_TRANSFER);
        if (DumpContext == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
        FdoExtension->Aux.DumpContext = DumpContext;
    }
    if (DataOutPipe != NULL)
    {
        StatusContext = USBPORT_AllocateDumpContext(FdoExtension, PAGE_SIZE);
        if (StatusContext == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
    }

    KeAcquireSpinLock(&FdoExtension->EndpointListSpinLock, &OldIrql);
    if ((DumpContext->DeviceHandle != NULL) && (DumpContext->BulkInEndpoint != NULL) && (DumpContext->BulkOutEndpoint != NULL) &&
        ((DumpContext->DeviceHandle != DeviceHandle) || (DumpContext->BulkInEndpoint != BulkInEndpoint) || (DumpContext->BulkOutEndpoint != BulkOutEndpoint)))
    {
        KeReleaseSpinLock(&FdoExtension->EndpointListSpinLock, OldIrql);
        USBPORT_FreeDumpContext(StatusContext);
        return STATUS_DEVICE_BUSY;
    }
    OldStatusContext = DumpContext->StatusContext;
    if ((OldStatusContext == NULL) || (StatusContext == NULL))
    {
        DumpContext->StatusContext = StatusContext;
        StatusContext = NULL;
    }
    else
    {
        OldStatusContext = NULL;
    }
    DumpContext->DataOutEndpoint = DataOutEndpoint;
    DumpContext->DataOutEndpointAddress = Interface->DataOutEndpointAddress;
    DumpContext->DataOutStreamId = (DataOutPipe != NULL) ? DataOutPipe->StreamId : 0;
    DumpContext->StatusStreamId = BulkInPipe->StreamId;
    DumpContext->DeviceHandle = DeviceHandle;
    DumpContext->ControlEndpoint = ControlEndpoint;
    DumpContext->BulkInEndpoint = BulkInEndpoint;
    DumpContext->BulkOutEndpoint = BulkOutEndpoint;
    DumpContext->InterfaceNumber = Interface->InterfaceNumber;
    DumpContext->BulkInEndpointAddress = Interface->BulkInEndpointAddress;
    DumpContext->BulkOutEndpointAddress = Interface->BulkOutEndpointAddress;
    KeReleaseSpinLock(&FdoExtension->EndpointListSpinLock, OldIrql);
    USBPORT_FreeDumpContext(StatusContext);
    USBPORT_FreeDumpContext(OldStatusContext);

    Interface->Version = ROS_USB_DUMP_INTERFACE_VERSION;
    Interface->Size = sizeof(*Interface);
    Interface->Context = DumpContext;
    Interface->Prepare = USBPORT_DumpPrepare;
    Interface->Transfer = USBPORT_DumpTransfer;
    Interface->TransferPhysical = USBPORT_DumpTransferPhysical;
    Interface->StartStatusRead = (DataOutPipe != NULL) ? USBPORT_DumpStartStatusRead : NULL;
    Interface->FinishStatusRead = (DataOutPipe != NULL) ? USBPORT_DumpFinishStatusRead : NULL;
    Interface->MaximumTransferLength = USBPORT_DumpMaximumTransfer(DumpContext, (DataOutEndpoint != NULL) ? DataOutEndpoint : BulkOutEndpoint);
    return STATUS_SUCCESS;
}

NTSTATUS USBPORT_GetKeyboardInterface(_Inout_ PROS_USB_KEYBOARD_INTERFACE Interface)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension;
    PUSBPORT_DUMP_CONTEXT KeyboardContext;
    PUSBPORT_DEVICE_HANDLE DeviceHandle;
    PUSBPORT_PIPE_HANDLE InterruptPipe;
    PUSBPORT_ENDPOINT ControlEndpoint;
    PUSBPORT_ENDPOINT InterruptEndpoint;

    if ((Interface == NULL) || (Interface->Version != ROS_USB_KEYBOARD_INTERFACE_VERSION) || (Interface->Size < sizeof(*Interface)) || (Interface->DeviceHandle == NULL) || (Interface->InterruptInPipe == NULL))
        return STATUS_INVALID_PARAMETER;

    DeviceHandle = Interface->DeviceHandle;
    InterruptPipe = Interface->InterruptInPipe;
    if (!USBPORT_ValidatePipeHandle(DeviceHandle, InterruptPipe))
        return STATUS_INVALID_PARAMETER;

    ControlEndpoint = DeviceHandle->PipeHandle.Endpoint;
    InterruptEndpoint = InterruptPipe->Endpoint;
    if ((ControlEndpoint == NULL) || (InterruptEndpoint == NULL) || (InterruptEndpoint->FdoDevice == NULL) || (InterruptEndpoint->FdoDevice != ControlEndpoint->FdoDevice) || (InterruptEndpoint->EndpointProperties.TransferType != USBPORT_TRANSFER_TYPE_INTERRUPT) || (InterruptEndpoint->EndpointProperties.Direction == USBPORT_TRANSFER_DIRECTION_OUT))
        return STATUS_INVALID_DEVICE_STATE;

    FdoExtension = InterruptEndpoint->FdoDevice->DeviceExtension;
    if (!(FdoExtension->MiniPortInterface->Packet.MiniPortFlags & USB_MINIPORT_FLAGS_DUMP_POLLING))
        return STATUS_NOT_SUPPORTED;

    KeyboardContext = USBPORT_AllocateDumpContext(FdoExtension, PAGE_SIZE);
    if (KeyboardContext == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    KeyboardContext->DeviceHandle = DeviceHandle;
    KeyboardContext->ControlEndpoint = ControlEndpoint;
    KeyboardContext->BulkInEndpoint = InterruptEndpoint;
    KeyboardContext->InterfaceNumber = Interface->InterfaceNumber;
    /* TODO: re-arm a keyboard context whose device went away instead of refusing the new keyboard */
    if (InterlockedCompareExchangePointer(&FdoExtension->Aux.KeyboardContext, KeyboardContext, NULL) != NULL)
    {
        USBPORT_FreeDumpContext(KeyboardContext);
        return STATUS_DEVICE_BUSY;
    }

    Interface->Version = ROS_USB_KEYBOARD_INTERFACE_VERSION;
    Interface->Size = sizeof(*Interface);
    Interface->Context = KeyboardContext;
    Interface->Prepare = USBPORT_KeyboardPrepare;
    Interface->Poll = USBPORT_KeyboardPoll;
    Interface->Release = USBPORT_KeyboardRelease;
    return STATUS_SUCCESS;
}
