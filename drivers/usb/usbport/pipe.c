/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pipes of a device and the endpoints that are opened for them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"
#include "endpoint.h"

#define NDEBUG
#include <debug.h>

#define USBPORT_STATE_CHANGE_TIMEOUT 1000

/* USB 3.2, 8.9: a route string has 4 bits for the port of each of up to 5 hubs */
#define USBPORT_ROUTE_TIERS    5
#define USBPORT_ROUTE_MAX_PORT 15

/* Guards the PipeHandleList of all devices */
static KSPIN_LOCK USBPORT_PipeListSpinLock;

VOID
NTAPI
USBPORT_AddPipeHandle(
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle,
    _In_ PUSBPORT_PIPE_HANDLE PipeHandle)
{
    ExInterlockedInsertTailList(&DeviceHandle->PipeHandleList, &PipeHandle->PipeLink, &USBPORT_PipeListSpinLock);
}

VOID
NTAPI
USBPORT_RemovePipeHandle(
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle,
    _In_ PUSBPORT_PIPE_HANDLE PipeHandle)
{
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(DeviceHandle);

    KeAcquireSpinLock(&USBPORT_PipeListSpinLock, &OldIrql);
    RemoveEntryList(&PipeHandle->PipeLink);
    PipeHandle->PipeLink.Flink = NULL;
    PipeHandle->PipeLink.Blink = NULL;
    KeReleaseSpinLock(&USBPORT_PipeListSpinLock, OldIrql);
}

/* The pipe is not held: a client sends no request to a pipe that it closes at the same time */
BOOLEAN
NTAPI
USBPORT_ValidatePipeHandle(
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle,
    _In_opt_ PUSBPORT_PIPE_HANDLE PipeHandle)
{
    BOOLEAN IsFound = FALSE;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    KeAcquireSpinLock(&USBPORT_PipeListSpinLock, &OldIrql);

    for (Entry = DeviceHandle->PipeHandleList.Flink; Entry != &DeviceHandle->PipeHandleList && !IsFound; Entry = Entry->Flink)
        IsFound = CONTAINING_RECORD(Entry, USBPORT_PIPE_HANDLE, PipeLink) == PipeHandle;

    KeReleaseSpinLock(&USBPORT_PipeListSpinLock, OldIrql);

    return IsFound;
}

/*
 * Returns the endpoint of pipe Number of the device, or NULL behind the last one. The caller ends its use with
 * USBPORT_ReleaseEndpointPin, the pipe can be closed meanwhile. Streams have no endpoint of their own.
 */
PUSBPORT_ENDPOINT
USBPORT_PinEndpoint(
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle,
    _In_ ULONG Number)
{
    PUSBPORT_ENDPOINT Endpoint = NULL;
    PUSBPORT_PIPE_HANDLE PipeHandle;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    KeAcquireSpinLock(&USBPORT_PipeListSpinLock, &OldIrql);

    for (Entry = DeviceHandle->PipeHandleList.Flink; Entry != &DeviceHandle->PipeHandleList; Entry = Entry->Flink)
    {
        PipeHandle = CONTAINING_RECORD(Entry, USBPORT_PIPE_HANDLE, PipeLink);

        if (PipeHandle->BasePipe || (PipeHandle->Flags & PIPE_HANDLE_FLAG_NULL_PACKET_SIZE) || Number-- != 0)
            continue;

        Endpoint = PipeHandle->Endpoint;
        InterlockedIncrement(&Endpoint->TimeoutPin);
        break;
    }

    KeReleaseSpinLock(&USBPORT_PipeListSpinLock, OldIrql);

    return Endpoint;
}

VOID
NTAPI
USBPORT_ComputeTopologyProperties(
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle,
    _Inout_ PUSBPORT_ENDPOINT_PROPERTIES EndpointProperties)
{
    PUSBPORT_DEVICE_HANDLE Child = DeviceHandle;
    PUSBPORT_DEVICE_HANDLE Hub = DeviceHandle->HubDeviceHandle;
    BOOLEAN NeedsTt = DeviceHandle->DeviceSpeed == UsbLowSpeed || DeviceHandle->DeviceSpeed == UsbFullSpeed;
    ULONG Tier;

    EndpointProperties->RouteString = 0;
    EndpointProperties->RootPortNumber = 0;
    EndpointProperties->TtHubAddr = MAXUSHORT;
    EndpointProperties->TtPortNumber = 0;

    if (DeviceHandle->IsRootHub)
        return;

    for (Tier = 0; Hub && !Hub->IsRootHub; Tier++)
    {
        if (Tier < USBPORT_ROUTE_TIERS)
        {
            EndpointProperties->RouteString <<= 4;
            EndpointProperties->RouteString |= min(Child->PortNumber, USBPORT_ROUTE_MAX_PORT);
        }

        if (NeedsTt && Hub->DeviceSpeed == UsbHighSpeed)
        {
            EndpointProperties->TtHubAddr = Hub->DeviceAddress;
            EndpointProperties->TtPortNumber = Child->PortNumber;
            NeedsTt = FALSE;
        }

        Child = Hub;
        Hub = Hub->HubDeviceHandle;
    }

    EndpointProperties->RootPortNumber = Child->PortNumber;

    if (NeedsTt && Hub && Hub->TtCount)
    {
        EndpointProperties->TtHubAddr = USBPORT_INTEGRATED_TT_HUB_ADDRESS;
        EndpointProperties->TtPortNumber = Child->PortNumber;
    }
}

static
ULONG
USBPORT_GetLpmPolicy(
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle)
{
    ULONG Policy;

    if (DeviceHandle->DeviceSpeed != UsbSuperSpeed || !DeviceHandle->LpmPolicyComputed)
        return 0;

    Policy = USBPORT_EP_LPM_VALID |
             (DeviceHandle->SsU1ExitLatency << USBPORT_EP_LPM_U1_SHIFT) |
             (DeviceHandle->SsU2ExitLatency << USBPORT_EP_LPM_U2_SHIFT);

    if (DeviceHandle->LpmAllowU1)
        Policy |= USBPORT_EP_LPM_ALLOW_U1;
    if (DeviceHandle->LpmAllowU2)
        Policy |= USBPORT_EP_LPM_ALLOW_U2;

    return Policy;
}

/* USB 2.0, 9.6.6: bInterval counts frames, or is the exponent of a number of microframes at high speed */
static
UCHAR
USBPORT_GetPeriod(
    _In_ ULONG TransferType,
    _In_ ULONG DeviceSpeed,
    _In_ UCHAR Interval)
{
    UCHAR Period = ENDPOINT_INTERRUPT_32ms;

    if (TransferType != USBPORT_TRANSFER_TYPE_INTERRUPT && TransferType != USBPORT_TRANSFER_TYPE_ISOCHRONOUS)
        return 0;

    if (DeviceSpeed == UsbHighSpeed)
        return 1 << min(max(Interval, 1) - 1, 5);

    if (TransferType == USBPORT_TRANSFER_TYPE_ISOCHRONOUS)
        return ENDPOINT_INTERRUPT_1ms;

    if (Interval == 0)
        return ENDPOINT_INTERRUPT_32ms;

    while (Period > Interval)
        Period >>= 1;

    return DeviceSpeed == UsbLowSpeed ? max(Period, ENDPOINT_INTERRUPT_8ms) : Period;
}

/* What changes when the device gets another address */
static
VOID
USBPORT_SetAddressProperties(
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle,
    _Inout_ PUSBPORT_ENDPOINT Endpoint)
{
    PUSBPORT_ENDPOINT_PROPERTIES Properties = &Endpoint->EndpointProperties;

    Properties->DeviceAddress = DeviceHandle->DeviceAddress;
    Properties->PortNumber = DeviceHandle->PortNumber;
    Properties->HubAddr = Endpoint->TtExtension ? Endpoint->TtExtension->DeviceAddress : MAXUSHORT;
    USBPORT_ComputeTopologyProperties(DeviceHandle, Properties);
}

static
VOID
USBPORT_InitializeProperties(
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle,
    _In_ PUSBPORT_PIPE_HANDLE PipeHandle,
    _Inout_ PUSBPORT_ENDPOINT Endpoint)
{
    PUSB_ENDPOINT_DESCRIPTOR Descriptor = &PipeHandle->EndpointDescriptor;
    PUSBPORT_ENDPOINT_PROPERTIES Properties = &Endpoint->EndpointProperties;

    Properties->DeviceSpeed = DeviceHandle->DeviceSpeed;
    USBPORT_SetAddressProperties(DeviceHandle, Endpoint);

    Properties->EndpointAddress = Descriptor->bEndpointAddress;
    Properties->Direction = USB_ENDPOINT_DIRECTION_OUT(Descriptor->bEndpointAddress);
    Properties->Reserved4 = Descriptor->bInterval;
    Properties->MaxPacketSize = Descriptor->wMaxPacketSize & 0x7FF;
    Properties->TransactionPerMicroframe = ((Descriptor->wMaxPacketSize >> 11) & 3) + 1;

    if (DeviceHandle->DeviceSpeed == UsbSuperSpeed && PipeHandle->SsCompanionValid)
        Properties->TransactionPerMicroframe = PipeHandle->SsCompanionMaxBurst + 1;

    Properties->TotalMaxPacketSize = Properties->MaxPacketSize * Properties->TransactionPerMicroframe;

    if (DeviceHandle->DeviceSpeed == UsbSuperSpeed && PipeHandle->SsCompanionValid && PipeHandle->SsCompanionBytesPerInterval)
        Properties->TotalMaxPacketSize = PipeHandle->SsCompanionBytesPerInterval;

    switch (Descriptor->bmAttributes & USB_ENDPOINT_TYPE_MASK)
    {
        case USB_ENDPOINT_TYPE_CONTROL:
            Properties->TransferType = USBPORT_TRANSFER_TYPE_CONTROL;
            Properties->MaxTransferSize = Descriptor->bEndpointAddress ? 0x10000 : 0x1000;
            break;

        case USB_ENDPOINT_TYPE_ISOCHRONOUS:
            Properties->TransferType = USBPORT_TRANSFER_TYPE_ISOCHRONOUS;
            Properties->MaxTransferSize = 0x1000000;
            break;

        case USB_ENDPOINT_TYPE_BULK:
            Properties->TransferType = USBPORT_TRANSFER_TYPE_BULK;
            Properties->MaxTransferSize = 0x400000;
            break;

        case USB_ENDPOINT_TYPE_INTERRUPT:
            Properties->TransferType = USBPORT_TRANSFER_TYPE_INTERRUPT;
            Properties->MaxTransferSize = 0x400;
            break;
    }

    Properties->Period = USBPORT_GetPeriod(Properties->TransferType, DeviceHandle->DeviceSpeed, Descriptor->bInterval);
}

static
PUSBPORT_ENDPOINT
USBPORT_AllocateEndpoint(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_REGISTRATION_PACKET Packet = &FdoExtension->MiniPortInterface->Packet;
    SIZE_T Size = sizeof(USBPORT_ENDPOINT) + Packet->MiniPortEndpointSize;
    PUSBPORT_ENDPOINT Endpoint;

    if (Packet->MiniPortFlags & USB_MINIPORT_FLAGS_USB2)
        Size += sizeof(USB2_TT_ENDPOINT);

    Endpoint = ExAllocatePoolWithTag(NonPagedPool, Size, USB_PORT_TAG);
    if (!Endpoint)
        return NULL;

    RtlZeroMemory(Endpoint, Size);
    Endpoint->FdoDevice = FdoDevice;
    Endpoint->DeviceHandle = DeviceHandle;
    Endpoint->LockCounter = -1;
    KeInitializeSpinLock(&Endpoint->EndpointSpinLock);
    KeInitializeSpinLock(&Endpoint->StateChangeSpinLock);
    InitializeListHead(&Endpoint->PendingTransferList);
    InitializeListHead(&Endpoint->MappingTransferList);
    InitializeListHead(&Endpoint->TransferList);
    InitializeListHead(&Endpoint->CancelList);
    InitializeListHead(&Endpoint->AbortList);

    if (Packet->MiniPortFlags & USB_MINIPORT_FLAGS_USB2)
        Endpoint->TtEndpoint = (PUSB2_TT_ENDPOINT)((PUCHAR)(Endpoint + 1) + Packet->MiniPortEndpointSize);

    Endpoint->TtExtension = DeviceHandle->TtExtension;
    if (Endpoint->TtExtension)
        ExInterlockedInsertTailList(&Endpoint->TtExtension->EndpointList, &Endpoint->TtLink, &FdoExtension->TtSpinLock);

    return Endpoint;
}

static
USBD_STATUS
USBPORT_MpStatusToOpenStatus(
    _In_ MPSTATUS MpStatus)
{
    switch (MpStatus)
    {
        case MP_STATUS_SUCCESS:
            return USBD_STATUS_SUCCESS;

        case MP_STATUS_FAILURE:
            return USBD_STATUS_BAD_DESCRIPTOR;

        case MP_STATUS_NO_BANDWIDTH:
            return USBD_STATUS_NO_BANDWIDTH;

        case MP_STATUS_NOT_SUPPORTED:
            return USBD_STATUS_NOT_SUPPORTED;

        default:
            return USBD_STATUS_INSUFFICIENT_RESOURCES;
    }
}

static
MPSTATUS
USBPORT_OpenInMiniport(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_REGISTRATION_PACKET Packet = &FdoExtension->MiniPortInterface->Packet;
    PUSBPORT_ENDPOINT_PROPERTIES Properties = &Endpoint->EndpointProperties;
    USBPORT_ENDPOINT_REQUIREMENTS Requirements = {0};
    PUSBPORT_COMMON_BUFFER_HEADER Buffer;
    KIRQL OldIrql;

    KeAcquireSpinLock(&FdoExtension->MiniportSpinLock, &OldIrql);
    Packet->QueryEndpointRequirements(FdoExtension->MiniPortExt, Properties, &Requirements);
    KeReleaseSpinLock(&FdoExtension->MiniportSpinLock, OldIrql);

    if (Properties->TransferType == USBPORT_TRANSFER_TYPE_BULK || Properties->TransferType == USBPORT_TRANSFER_TYPE_INTERRUPT)
        Properties->MaxTransferSize = Requirements.MaxTransferSize;

    if (Requirements.HeaderBufferSize)
    {
        Buffer = USBPORT_AllocateCommonBuffer(FdoDevice, Requirements.HeaderBufferSize);
        if (!Buffer)
            return MP_STATUS_NO_RESOURCES;

        Endpoint->HeaderBuffer = Buffer;
        Properties->BufferVA = Buffer->VirtualAddress;
        Properties->BufferPA = Buffer->PhysicalAddress;
        Properties->BufferLength = Buffer->BufferLength;
    }

    Properties->Reserved3 = USBPORT_GetLpmPolicy(Endpoint->DeviceHandle);

    return MiniportOpenEndpoint(FdoDevice, Endpoint);
}

static
BOOLEAN
USBPORT_WaitForActiveState(
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    ULONG Waits = 0;
    ULONG State;
    KIRQL OldIrql;

    for (;;)
    {
        KeAcquireSpinLock(&Endpoint->EndpointSpinLock, &OldIrql);
        State = USBPORT_GetEndpointState(Endpoint);
        KeReleaseSpinLock(&Endpoint->EndpointSpinLock, OldIrql);

        if (State == USBPORT_ENDPOINT_ACTIVE)
            return TRUE;
        if (Waits++ == USBPORT_STATE_CHANGE_TIMEOUT)
            return FALSE;

        USBPORT_Wait(Endpoint->FdoDevice, 1);
    }
}

static
USBD_STATUS
USBPORT_StartEndpoint(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    MPSTATUS MpStatus;
    KIRQL OldIrql;

    /* MiniportOpenEndpoint puts the endpoint on EndpointList, where others can find it */
    Endpoint->EndpointWorker = 1;
    Endpoint->StateLast = USBPORT_ENDPOINT_PAUSED;
    Endpoint->StateNext = USBPORT_ENDPOINT_PAUSED;
    InterlockedOr((PLONG)&Endpoint->Flags, ENDPOINT_FLAG_DMA_TYPE | ENDPOINT_FLAG_QUEUENE_EMPTY);

    MpStatus = USBPORT_OpenInMiniport(FdoDevice, Endpoint);
    if (MpStatus != MP_STATUS_SUCCESS)
        return USBPORT_MpStatusToOpenStatus(MpStatus);

    KeAcquireSpinLock(&Endpoint->EndpointSpinLock, &OldIrql);
    USBPORT_SetEndpointState(Endpoint, USBPORT_ENDPOINT_ACTIVE);
    KeReleaseSpinLock(&Endpoint->EndpointSpinLock, OldIrql);

    return USBPORT_WaitForActiveState(Endpoint) ? USBD_STATUS_SUCCESS : USBD_STATUS_TIMEOUT;
}

static
VOID
USBPORT_StartRootHubEndpoint(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    Endpoint->StateLast = USBPORT_ENDPOINT_ACTIVE;
    Endpoint->StateNext = USBPORT_ENDPOINT_ACTIVE;

    if (Endpoint->EndpointProperties.TransferType == USBPORT_TRANSFER_TYPE_INTERRUPT)
        USBPORT_GetRootHubExtension(FdoExtension)->Endpoint = Endpoint;

    ExInterlockedInsertTailList(&FdoExtension->EndpointList, &Endpoint->EndpointLink, &FdoExtension->EndpointListSpinLock);
}

/* The controller can use the endpoint until a frame has passed, so the worker thread closes it like that of a closed pipe */
static
VOID
USBPORT_AbandonEndpoint(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    KIRQL OldIrql;

    OldIrql = USBPORT_BlockStateChanges(FdoDevice);

    USBPORT_PurgeEndpointStateChange(Endpoint);

    KeAcquireSpinLockAtDpcLevel(&Endpoint->EndpointSpinLock);
    Endpoint->DeviceHandle = NULL;
    USBPORT_SetEndpointState(Endpoint, USBPORT_ENDPOINT_REMOVE);
    KeReleaseSpinLockFromDpcLevel(&Endpoint->EndpointSpinLock);

    if (USBPORT_UnblockStateChanges(FdoDevice, OldIrql))
        USBPORT_SignalWorkerThread(FdoDevice);
}

static
VOID
USBPORT_DiscardEndpoint(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    KIRQL OldIrql;

    if (Endpoint->TtExtension)
    {
        KeAcquireSpinLock(&FdoExtension->TtSpinLock, &OldIrql);
        RemoveEntryList(&Endpoint->TtLink);
        Endpoint->TtExtension = NULL;
        KeReleaseSpinLock(&FdoExtension->TtSpinLock, OldIrql);
    }

    if (Endpoint->Flags & ENDPOINT_FLAG_OPENED)
    {
        USBPORT_AbandonEndpoint(FdoDevice, Endpoint);
        return;
    }

    if (Endpoint->HeaderBuffer)
        USBPORT_FreeCommonBuffer(FdoDevice, Endpoint->HeaderBuffer);

    ExFreePoolWithTag(Endpoint, USB_PORT_TAG);
}

static
USBD_STATUS
USBPORT_OpenEndpoint(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle,
    _In_ PUSBPORT_PIPE_HANDLE PipeHandle)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_REGISTRATION_PACKET Packet = &FdoExtension->MiniPortInterface->Packet;
    BOOLEAN IsUsb2 = (Packet->MiniPortFlags & USB_MINIPORT_FLAGS_USB2) != 0;
    PUSBPORT_ENDPOINT Endpoint;
    USBD_STATUS Status = USBD_STATUS_SUCCESS;

    Endpoint = USBPORT_AllocateEndpoint(FdoDevice, DeviceHandle);
    if (!Endpoint)
        return USBD_STATUS_INSUFFICIENT_RESOURCES;

    USBPORT_InitializeProperties(DeviceHandle, PipeHandle, Endpoint);

    if (DeviceHandle->IsRootHub || (DeviceHandle->Flags & DEVICE_HANDLE_FLAG_ROOTHUB))
        InterlockedOr((PLONG)&Endpoint->Flags, ENDPOINT_FLAG_ROOTHUB_EP0);

    if (Endpoint->EndpointProperties.TransferType == USBPORT_TRANSFER_TYPE_ISOCHRONOUS && !Packet->SubmitIsoTransfer)
    {
        Status = USBD_STATUS_NOT_SUPPORTED;
    }
    else if (IsUsb2 ? !USBPORT_AllocateBandwidthUSB2(FdoDevice, Endpoint) : !USBPORT_AllocateBandwidth(FdoDevice, Endpoint))
    {
        Status = USBD_STATUS_NO_BANDWIDTH;
    }
    else if (DeviceHandle->IsRootHub)
    {
        USBPORT_StartRootHubEndpoint(FdoExtension, Endpoint);
    }
    else
    {
        Status = USBPORT_StartEndpoint(FdoDevice, Endpoint);

        if (Status != USBD_STATUS_SUCCESS)
        {
            if (IsUsb2)
                USBPORT_FreeBandwidthUSB2(FdoDevice, Endpoint);
            else
                USBPORT_FreeBandwidth(FdoDevice, Endpoint);
        }
    }

    if (Status != USBD_STATUS_SUCCESS)
    {
        USBPORT_DiscardEndpoint(FdoDevice, Endpoint);
        return Status;
    }

    PipeHandle->Endpoint = Endpoint;

    return USBD_STATUS_SUCCESS;
}

/* The caller holds DeviceSemaphore, or is the only one who knows the device */
NTSTATUS
NTAPI
USBPORT_OpenPipe(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle,
    _In_ PUSBPORT_PIPE_HANDLE PipeHandle,
    _Out_opt_ PUSBD_STATUS UsbdStatus)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    USBD_STATUS Status = USBD_STATUS_SUCCESS;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (!(FdoExtension->Flags & USBPORT_FLAG_HC_STARTED))
    {
        Status = USBD_STATUS_DEVICE_GONE;
    }
    else if (PipeHandle->EndpointDescriptor.wMaxPacketSize == 0)
    {
        PipeHandle->Endpoint = (PUSBPORT_ENDPOINT)-1;
        PipeHandle->Flags |= PIPE_HANDLE_FLAG_NULL_PACKET_SIZE;
    }
    else
    {
        PipeHandle->StreamId = 0;
        PipeHandle->StreamCount = 0;
        PipeHandle->BasePipe = NULL;
        InitializeListHead(&PipeHandle->StreamList);
        PipeHandle->StreamLink.Flink = NULL;
        PipeHandle->StreamLink.Blink = NULL;

        Status = USBPORT_OpenEndpoint(FdoDevice, DeviceHandle, PipeHandle);
    }

    if (Status == USBD_STATUS_SUCCESS)
    {
        PipeHandle->Flags &= ~PIPE_HANDLE_FLAG_CLOSED;
        USBPORT_AddPipeHandle(DeviceHandle, PipeHandle);
    }

    if (UsbdStatus)
        *UsbdStatus = Status;

    return USBPORT_USBDStatusToNtStatus(NULL, Status);
}

/* Returns FALSE when the miniport does not take the endpoint out of the schedule */
static
BOOLEAN
USBPORT_RemoveFromSchedule(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_REGISTRATION_PACKET Packet = &FdoExtension->MiniPortInterface->Packet;
    PUSBPORT_ENDPOINT_PROPERTIES Properties = &Endpoint->EndpointProperties;
    ULONG State;
    ULONG Waits;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Endpoint->EndpointSpinLock, &OldIrql);
    KeAcquireSpinLockAtDpcLevel(&FdoExtension->MiniportSpinLock);
    if (!USBPORT_IsEndpointLost(Endpoint))
        Packet->SetEndpointState(FdoExtension->MiniPortExt, Endpoint + 1, USBPORT_ENDPOINT_REMOVE);
    KeReleaseSpinLockFromDpcLevel(&FdoExtension->MiniportSpinLock);
    KeReleaseSpinLock(&Endpoint->EndpointSpinLock, OldIrql);

    if (USBPORT_EndpointHasAsyncState(Endpoint, Packet))
    {
        for (Waits = 0; Waits < USBPORT_STATE_CHANGE_TIMEOUT; Waits++)
        {
            KeAcquireSpinLock(&FdoExtension->MiniportSpinLock, &OldIrql);
            State = USBPORT_ENDPOINT_REMOVE;
            if (!USBPORT_IsEndpointLost(Endpoint))
                State = Packet->GetEndpointState(FdoExtension->MiniPortExt, Endpoint + 1);
            KeReleaseSpinLock(&FdoExtension->MiniportSpinLock, OldIrql);

            if (State == USBPORT_ENDPOINT_REMOVE)
                return TRUE;

            USBPORT_Wait(FdoDevice, 1);
        }

        return FALSE;
    }

    /* The default pipe of a USB 3 device keeps its place in the device slot while it is changed */
    if (!(Packet->MiniPortFlags & USB_MINIPORT_FLAGS_USB3) ||
        Properties->TransferType != USBPORT_TRANSFER_TYPE_CONTROL ||
        Properties->EndpointAddress != 0)
    {
        USBPORT_Wait(FdoDevice, 2);
    }

    return TRUE;
}

static
MPSTATUS
USBPORT_ReplaceInMiniport(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_REGISTRATION_PACKET Packet = &FdoExtension->MiniPortInterface->Packet;
    PUSBPORT_ENDPOINT_PROPERTIES Properties = &Endpoint->EndpointProperties;
    MPSTATUS MpStatus;
    KIRQL OldIrql;

    MiniportCloseEndpoint(FdoDevice, Endpoint);

    /* The frames of a controller that was started anew are counted from the beginning */
    if (InterlockedAnd((PLONG)&Endpoint->Flags, ~ENDPOINT_FLAG_NUKE) & ENDPOINT_FLAG_NUKE)
        InterlockedOr((PLONG)&Endpoint->Flags, ENDPOINT_FLAG_QUEUENE_EMPTY);

    RtlZeroMemory(Endpoint + 1, Packet->MiniPortEndpointSize);

    if (Endpoint->HeaderBuffer)
        USBPORT_FreeCommonBuffer(FdoDevice, Endpoint->HeaderBuffer);

    Endpoint->HeaderBuffer = NULL;
    Properties->BufferVA = 0;
    Properties->BufferPA = 0;
    Properties->BufferLength = 0;

    MpStatus = USBPORT_OpenInMiniport(FdoDevice, Endpoint);
    if (MpStatus != MP_STATUS_SUCCESS)
        return MpStatus;

    KeAcquireSpinLock(&Endpoint->EndpointSpinLock, &OldIrql);

    if (Endpoint->StateLast == USBPORT_ENDPOINT_ACTIVE)
    {
        KeAcquireSpinLockAtDpcLevel(&FdoExtension->MiniportSpinLock);
        if (!USBPORT_IsEndpointLost(Endpoint))
            Packet->SetEndpointState(FdoExtension->MiniPortExt, Endpoint + 1, USBPORT_ENDPOINT_ACTIVE);
        KeReleaseSpinLockFromDpcLevel(&FdoExtension->MiniportSpinLock);
    }

    KeReleaseSpinLock(&Endpoint->EndpointSpinLock, OldIrql);

    return MP_STATUS_SUCCESS;
}

/* No worker visits the endpoint until USBPORT_ReleaseEndpointLock */
static
VOID
USBPORT_LockEndpoint(
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    while (InterlockedIncrement(&Endpoint->LockCounter) != 0)
    {
        USBPORT_ReleaseEndpointLock(Endpoint);
        USBPORT_Wait(Endpoint->FdoDevice, 1);
    }
}

/* The endpoint gets a new miniport side for the packet size and the address that its properties now have */
NTSTATUS
NTAPI
USBPORT_ReopenPipe(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    MPSTATUS MpStatus;
    NTSTATUS Status = STATUS_IO_TIMEOUT;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    USBPORT_LockEndpoint(Endpoint);

    if (USBPORT_IsEndpointLost(Endpoint))
    {
        Status = USBPORT_USBDStatusToNtStatus(NULL, USBD_STATUS_DEVICE_GONE);
    }
    else if (USBPORT_RemoveFromSchedule(FdoDevice, Endpoint))
    {
        MpStatus = USBPORT_ReplaceInMiniport(FdoDevice, Endpoint);
        if (MpStatus != MP_STATUS_SUCCESS)
            InterlockedOr((PLONG)&Endpoint->Flags, ENDPOINT_FLAG_NUKE);

        Status = USBPORT_USBDStatusToNtStatus(NULL, USBPORT_MpStatusToOpenStatus(MpStatus));
    }

    USBPORT_ReleaseEndpointLock(Endpoint);

    return Status;
}

/* Returns FALSE when the miniport cannot give the endpoint another address in place */
static
BOOLEAN
USBPORT_ChangeAddressInMiniport(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    PUSBPORT_REGISTRATION_PACKET Packet = &FdoExtension->MiniPortInterface->Packet;
    BOOLEAN IsChanged = FALSE;
    KIRQL OldIrql;

    KeAcquireSpinLock(&FdoExtension->MiniportSpinLock, &OldIrql);

    if (!USBPORT_IsEndpointLost(Endpoint) && Packet->ReopenEndpoint)
    {
        IsChanged = Packet->ReopenEndpoint(FdoExtension->MiniPortExt,
                                           &Endpoint->EndpointProperties,
                                           Endpoint + 1) == MP_STATUS_SUCCESS;
    }

    /* The reset has put the device to DATA0 and has ended a halt */
    if (IsChanged)
    {
        Packet->SetEndpointDataToggle(FdoExtension->MiniPortExt, Endpoint + 1, 0);
        Packet->SetEndpointStatus(FdoExtension->MiniPortExt, Endpoint + 1, USBPORT_ENDPOINT_RUN);
    }

    KeReleaseSpinLock(&FdoExtension->MiniportSpinLock, OldIrql);

    return IsChanged;
}

/*
 * An endpoint that the miniport does not open again stays closed, its transfers wait until they are aborted.
 * FIXME: an endpoint that the miniport does not take out of the schedule keeps the old address
 */
static
VOID
USBPORT_MoveEndpoint(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_DEVICE_HANDLE NewDeviceHandle,
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    USBPORT_LockEndpoint(Endpoint);

    Endpoint->DeviceHandle = NewDeviceHandle;
    USBPORT_SetAddressProperties(NewDeviceHandle, Endpoint);

    if (!USBPORT_ChangeAddressInMiniport(FdoDevice->DeviceExtension, Endpoint) &&
        (USBPORT_IsEndpointLost(Endpoint) || USBPORT_RemoveFromSchedule(FdoDevice, Endpoint)))
    {
        USBPORT_ReplaceInMiniport(FdoDevice, Endpoint);
    }

    InterlockedAnd((PLONG)&Endpoint->Flags, ~ENDPOINT_FLAG_ABORTING);

    USBPORT_ReleaseEndpointLock(Endpoint);
}

/* All pipes but the default one. Nobody uses the old handle any more, and the caller holds DeviceSemaphore. */
VOID
USBPORT_MovePipes(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_DEVICE_HANDLE OldDeviceHandle,
    _In_ PUSBPORT_DEVICE_HANDLE NewDeviceHandle)
{
    PUSBPORT_PIPE_HANDLE PipeHandle;
    PLIST_ENTRY Entry, Next;

    for (Entry = OldDeviceHandle->PipeHandleList.Flink; Entry != &OldDeviceHandle->PipeHandleList; Entry = Next)
    {
        Next = Entry->Flink;
        PipeHandle = CONTAINING_RECORD(Entry, USBPORT_PIPE_HANDLE, PipeLink);

        if (PipeHandle == &OldDeviceHandle->PipeHandle)
            continue;

        USBPORT_RemovePipeHandle(OldDeviceHandle, PipeHandle);

        if (!PipeHandle->BasePipe && !(PipeHandle->Flags & PIPE_HANDLE_FLAG_NULL_PACKET_SIZE))
            USBPORT_MoveEndpoint(FdoDevice, NewDeviceHandle, PipeHandle->Endpoint);

        USBPORT_AddPipeHandle(NewDeviceHandle, PipeHandle);
    }
}
