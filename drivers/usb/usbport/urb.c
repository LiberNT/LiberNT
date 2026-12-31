/*
 * PROJECT:     ReactOS USB Port Driver
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     USBPort URB functions
 * COPYRIGHT:   Copyright 2017 Vadim Galyant <vgal@rambler.ru>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"

#define USBPORT_MAX_CONTROL_LENGTH   0x10000
#define USBPORT_MAX_TRANSFER_LENGTH  0x400000
#define USBPORT_MAX_XHCI_BULK_LENGTH 0x2000000

/* USBPORT_URB_FUNCTION.Flags */
#define URB_NO_VALUE         0x01
#define URB_NO_INDEX         0x02
#define URB_NO_DATA          0x04
#define URB_TWO_BYTES        0x08
#define URB_CLIENT_REQUEST   0x10 /* the client chooses bRequest */
#define URB_CLIENT_DIRECTION 0x20 /* and the direction, by TransferFlags */

typedef struct _USBPORT_URB_FUNCTION
{
    PUSBPORT_URB_HANDLER Handler; /* NULL for a request that goes to the default pipe */
    USHORT Length;                /* 0 when it depends on the contents */
    UCHAR RequestType;
    UCHAR ClientBits;             /* what the client chooses of bmRequestType */
    UCHAR Request;
    UCHAR Flags;
} USBPORT_URB_FUNCTION;

#define REQUEST_TYPE(Direction, Type, Recipient) (((Direction) << 7) | ((Type) << 5) | (Recipient))

#define READ_REQUEST(Recipient, Request, Flags)                                                                   \
    {NULL, sizeof(struct _URB_CONTROL_TRANSFER),                                                                  \
     REQUEST_TYPE(BMREQUEST_DEVICE_TO_HOST, BMREQUEST_STANDARD, Recipient), 0, Request, Flags}

#define WRITE_REQUEST(Recipient, Request, Flags)                                                                  \
    {NULL, sizeof(struct _URB_CONTROL_TRANSFER),                                                                  \
     REQUEST_TYPE(BMREQUEST_HOST_TO_DEVICE, BMREQUEST_STANDARD, Recipient), 0, Request, Flags}

#define FEATURE_REQUEST(Recipient, Request) WRITE_REQUEST(Recipient, Request, URB_NO_DATA)

/* Bits 2 to 4 are reserved in the specification, but not for classes and vendors */
#define CLIENT_REQUEST(Type, Recipient)                                                                           \
    {NULL, sizeof(struct _URB_CONTROL_TRANSFER), REQUEST_TYPE(BMREQUEST_HOST_TO_DEVICE, Type, Recipient), 0x1C,   \
     0, URB_CLIENT_REQUEST | URB_CLIENT_DIRECTION}

static USBPORT_URB_HANDLER USBPORT_SendTransfer;
static USBPORT_URB_HANDLER USBPORT_RefuseFunction;

/* A function that is not in this table has no handler and no length */
static const USBPORT_URB_FUNCTION USBPORT_UrbFunctions[] =
{
    [URB_FUNCTION_SELECT_CONFIGURATION] = {USBPORT_HandleSelectConfiguration, 0},
    [URB_FUNCTION_SELECT_INTERFACE] = {USBPORT_HandleSelectInterface, 0},

    [URB_FUNCTION_ABORT_PIPE] = {USBPORT_HandleAbortPipe, sizeof(struct _URB_PIPE_REQUEST)},
    [URB_FUNCTION_SYNC_RESET_PIPE] = {USBPORT_HandleResetPipe, sizeof(struct _URB_PIPE_REQUEST)},
    [URB_FUNCTION_SYNC_CLEAR_STALL] = {USBPORT_HandleClearStall, sizeof(struct _URB_PIPE_REQUEST)},
    [URB_FUNCTION_SYNC_RESET_PIPE_AND_CLEAR_STALL] = {USBPORT_HandleResetPipeAndClearStall,
                                                      sizeof(struct _URB_PIPE_REQUEST)},

    [URB_FUNCTION_GET_CURRENT_FRAME_NUMBER] = {USBPORT_HandleGetCurrentFrame,
                                               sizeof(struct _URB_GET_CURRENT_FRAME_NUMBER)},
    /* TODO: requests for the length of a frame */
    [URB_FUNCTION_TAKE_FRAME_LENGTH_CONTROL] = {USBPORT_RefuseFunction, sizeof(struct _URB_FRAME_LENGTH_CONTROL)},
    [URB_FUNCTION_RELEASE_FRAME_LENGTH_CONTROL] = {USBPORT_RefuseFunction, sizeof(struct _URB_FRAME_LENGTH_CONTROL)},
    [URB_FUNCTION_GET_FRAME_LENGTH] = {USBPORT_RefuseFunction, sizeof(struct _URB_GET_FRAME_LENGTH)},
    [URB_FUNCTION_SET_FRAME_LENGTH] = {USBPORT_RefuseFunction, sizeof(struct _URB_SET_FRAME_LENGTH)},

    [URB_FUNCTION_CONTROL_TRANSFER] = {USBPORT_SendTransfer, sizeof(struct _URB_CONTROL_TRANSFER)},
    [URB_FUNCTION_CONTROL_TRANSFER_EX] = {USBPORT_SendTransfer, sizeof(struct _URB_CONTROL_TRANSFER_EX)},
    [URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER] = {USBPORT_SendTransfer,
                                                 sizeof(struct _URB_BULK_OR_INTERRUPT_TRANSFER)},
    [URB_FUNCTION_ISOCH_TRANSFER] = {USBPORT_SendTransfer, 0},

    [URB_FUNCTION_OPEN_STATIC_STREAMS] = {USBPORT_HandleOpenStreams, sizeof(struct _URB_OPEN_STATIC_STREAMS)},
    [URB_FUNCTION_CLOSE_STATIC_STREAMS] = {USBPORT_HandleCloseStreams, sizeof(struct _URB_PIPE_REQUEST)},
    /* TODO: transfers with a chain of MDLs */
    [URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER_USING_CHAINED_MDL] = {USBPORT_RefuseFunction, 0},
    [URB_FUNCTION_ISOCH_TRANSFER_USING_CHAINED_MDL] = {USBPORT_RefuseFunction, 0},
    /* TODO: the delays of an isochronous pipe, they need a miniport function */
    [URB_FUNCTION_GET_ISOCH_PIPE_TRANSFER_PATH_DELAYS] = {USBPORT_RefuseFunction, 0},

    [URB_FUNCTION_GET_DESCRIPTOR_FROM_DEVICE] = READ_REQUEST(BMREQUEST_TO_DEVICE, USB_REQUEST_GET_DESCRIPTOR, 0),
    [URB_FUNCTION_GET_DESCRIPTOR_FROM_INTERFACE] = READ_REQUEST(BMREQUEST_TO_INTERFACE, USB_REQUEST_GET_DESCRIPTOR, 0),
    [URB_FUNCTION_GET_DESCRIPTOR_FROM_ENDPOINT] = READ_REQUEST(BMREQUEST_TO_ENDPOINT, USB_REQUEST_GET_DESCRIPTOR, 0),
    [URB_FUNCTION_SET_DESCRIPTOR_TO_DEVICE] = WRITE_REQUEST(BMREQUEST_TO_DEVICE, USB_REQUEST_SET_DESCRIPTOR, 0),
    [URB_FUNCTION_SET_DESCRIPTOR_TO_INTERFACE] = WRITE_REQUEST(BMREQUEST_TO_INTERFACE, USB_REQUEST_SET_DESCRIPTOR, 0),
    [URB_FUNCTION_SET_DESCRIPTOR_TO_ENDPOINT] = WRITE_REQUEST(BMREQUEST_TO_ENDPOINT, USB_REQUEST_SET_DESCRIPTOR, 0),

    [URB_FUNCTION_SET_FEATURE_TO_DEVICE] = FEATURE_REQUEST(BMREQUEST_TO_DEVICE, USB_REQUEST_SET_FEATURE),
    [URB_FUNCTION_SET_FEATURE_TO_INTERFACE] = FEATURE_REQUEST(BMREQUEST_TO_INTERFACE, USB_REQUEST_SET_FEATURE),
    [URB_FUNCTION_SET_FEATURE_TO_ENDPOINT] = FEATURE_REQUEST(BMREQUEST_TO_ENDPOINT, USB_REQUEST_SET_FEATURE),
    [URB_FUNCTION_SET_FEATURE_TO_OTHER] = FEATURE_REQUEST(BMREQUEST_TO_OTHER, USB_REQUEST_SET_FEATURE),
    [URB_FUNCTION_CLEAR_FEATURE_TO_DEVICE] = FEATURE_REQUEST(BMREQUEST_TO_DEVICE, USB_REQUEST_CLEAR_FEATURE),
    [URB_FUNCTION_CLEAR_FEATURE_TO_INTERFACE] = FEATURE_REQUEST(BMREQUEST_TO_INTERFACE, USB_REQUEST_CLEAR_FEATURE),
    [URB_FUNCTION_CLEAR_FEATURE_TO_ENDPOINT] = FEATURE_REQUEST(BMREQUEST_TO_ENDPOINT, USB_REQUEST_CLEAR_FEATURE),
    [URB_FUNCTION_CLEAR_FEATURE_TO_OTHER] = FEATURE_REQUEST(BMREQUEST_TO_OTHER, USB_REQUEST_CLEAR_FEATURE),

    [URB_FUNCTION_GET_STATUS_FROM_DEVICE] =
        READ_REQUEST(BMREQUEST_TO_DEVICE, USB_REQUEST_GET_STATUS, URB_NO_VALUE | URB_TWO_BYTES),
    [URB_FUNCTION_GET_STATUS_FROM_INTERFACE] =
        READ_REQUEST(BMREQUEST_TO_INTERFACE, USB_REQUEST_GET_STATUS, URB_NO_VALUE | URB_TWO_BYTES),
    [URB_FUNCTION_GET_STATUS_FROM_ENDPOINT] =
        READ_REQUEST(BMREQUEST_TO_ENDPOINT, USB_REQUEST_GET_STATUS, URB_NO_VALUE | URB_TWO_BYTES),
    [URB_FUNCTION_GET_STATUS_FROM_OTHER] =
        READ_REQUEST(BMREQUEST_TO_OTHER, USB_REQUEST_GET_STATUS, URB_NO_VALUE | URB_TWO_BYTES),

    [URB_FUNCTION_GET_CONFIGURATION] =
        READ_REQUEST(BMREQUEST_TO_DEVICE, USB_REQUEST_GET_CONFIGURATION, URB_NO_VALUE | URB_NO_INDEX),
    [URB_FUNCTION_GET_INTERFACE] = READ_REQUEST(BMREQUEST_TO_INTERFACE, USB_REQUEST_GET_INTERFACE, URB_NO_VALUE),

    [URB_FUNCTION_VENDOR_DEVICE] = CLIENT_REQUEST(BMREQUEST_VENDOR, BMREQUEST_TO_DEVICE),
    [URB_FUNCTION_VENDOR_INTERFACE] = CLIENT_REQUEST(BMREQUEST_VENDOR, BMREQUEST_TO_INTERFACE),
    [URB_FUNCTION_VENDOR_ENDPOINT] = CLIENT_REQUEST(BMREQUEST_VENDOR, BMREQUEST_TO_ENDPOINT),
    [URB_FUNCTION_VENDOR_OTHER] = CLIENT_REQUEST(BMREQUEST_VENDOR, BMREQUEST_TO_OTHER),
    [URB_FUNCTION_CLASS_DEVICE] = CLIENT_REQUEST(BMREQUEST_CLASS, BMREQUEST_TO_DEVICE),
    [URB_FUNCTION_CLASS_INTERFACE] = CLIENT_REQUEST(BMREQUEST_CLASS, BMREQUEST_TO_INTERFACE),
    [URB_FUNCTION_CLASS_ENDPOINT] = CLIENT_REQUEST(BMREQUEST_CLASS, BMREQUEST_TO_ENDPOINT),
    [URB_FUNCTION_CLASS_OTHER] = CLIENT_REQUEST(BMREQUEST_CLASS, BMREQUEST_TO_OTHER),

    /* The hub driver has put the recipient and the vendor's code into the setup packet */
    [URB_FUNCTION_GET_MS_FEATURE_DESCRIPTOR] =
        {NULL, sizeof(struct _URB_CONTROL_TRANSFER),
         REQUEST_TYPE(BMREQUEST_DEVICE_TO_HOST, BMREQUEST_VENDOR, BMREQUEST_TO_DEVICE), 0x1F, 0, URB_CLIENT_REQUEST},
};

static
NTSTATUS
NTAPI
USBPORT_RefuseFunction(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PIRP Irp,
    _Inout_ PURB Urb)
{
    UNREFERENCED_PARAMETER(FdoDevice);
    UNREFERENCED_PARAMETER(Irp);

    return USBPORT_USBDStatusToNtStatus(Urb, USBD_STATUS_NOT_SUPPORTED);
}

/* All transfer requests start with the members of a control transfer, which has its setup packet at the end */
static
USBD_STATUS
USBPORT_MakeControlTransfer(
    _In_ const USBPORT_URB_FUNCTION *Function,
    _Inout_ struct _URB_CONTROL_TRANSFER *Request)
{
    PUSB_DEFAULT_PIPE_SETUP_PACKET SetupPacket = (PUSB_DEFAULT_PIPE_SETUP_PACKET)Request->SetupPacket;

    if (Function->Flags & URB_NO_DATA)
    {
        Request->TransferBuffer = NULL;
        Request->TransferBufferMDL = NULL;
        Request->TransferBufferLength = 0;
    }

    if ((Function->Flags & URB_TWO_BYTES) && Request->TransferBufferLength != 2)
        return USBD_STATUS_INVALID_PARAMETER;

    SetupPacket->bmRequestType.B = (SetupPacket->bmRequestType.B & Function->ClientBits) | Function->RequestType;
    if ((Function->Flags & URB_CLIENT_DIRECTION) && (Request->TransferFlags & USBD_TRANSFER_DIRECTION_IN))
        SetupPacket->bmRequestType.Dir = BMREQUEST_DEVICE_TO_HOST;

    if (!(Function->Flags & URB_CLIENT_REQUEST))
        SetupPacket->bRequest = Function->Request;
    if (Function->Flags & URB_NO_VALUE)
        SetupPacket->wValue.W = 0;
    if (Function->Flags & URB_NO_INDEX)
        SetupPacket->wIndex.W = 0;
    SetupPacket->wLength = (USHORT)Request->TransferBufferLength;

    Request->TransferFlags |= USBD_DEFAULT_PIPE_TRANSFER | USBD_SHORT_TRANSFER_OK;
    if (SetupPacket->bmRequestType.Dir == BMREQUEST_DEVICE_TO_HOST)
        Request->TransferFlags |= USBD_TRANSFER_DIRECTION_IN;
    else
        Request->TransferFlags &= ~USBD_TRANSFER_DIRECTION_IN;

    return USBD_STATUS_SUCCESS;
}

static
USBD_STATUS
USBPORT_CheckLength(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _In_ PUSBPORT_ENDPOINT_PROPERTIES Properties,
    _In_ const struct _URB_CONTROL_TRANSFER *Request)
{
    ULONG MaxLength = MAXULONG;

    switch (Properties->TransferType)
    {
        case USBPORT_TRANSFER_TYPE_CONTROL:
            MaxLength = min(USBPORT_MAX_CONTROL_LENGTH, Properties->MaxTransferSize);
            break;

        case USBPORT_TRANSFER_TYPE_BULK:
            MaxLength = FdoExtension->MiniPortInterface->Packet.MiniPortFlags & USB_MINIPORT_FLAGS_USB3
                            ? USBPORT_MAX_XHCI_BULK_LENGTH : USBPORT_MAX_TRANSFER_LENGTH;
            break;

        case USBPORT_TRANSFER_TYPE_INTERRUPT:
            MaxLength = USBPORT_MAX_TRANSFER_LENGTH;
            break;
    }

    if (Request->TransferBufferLength > MaxLength)
        return USBD_STATUS_INVALID_PARAMETER;

    if (Request->TransferBufferLength ? !Request->TransferBuffer && !Request->TransferBufferMDL
                                      : Request->TransferBufferMDL != NULL)
    {
        return USBD_STATUS_INVALID_PARAMETER;
    }

    return USBD_STATUS_SUCCESS;
}

static
BOOLEAN
USBPORT_FitsEndpoint(
    _In_ USHORT Function,
    _In_ ULONG TransferType)
{
    switch (Function)
    {
        case URB_FUNCTION_ISOCH_TRANSFER:
            return TransferType == USBPORT_TRANSFER_TYPE_ISOCHRONOUS;

        case URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER:
            return TransferType == USBPORT_TRANSFER_TYPE_BULK || TransferType == USBPORT_TRANSFER_TYPE_INTERRUPT;

        default:
            return TransferType == USBPORT_TRANSFER_TYPE_CONTROL;
    }
}

/* Finds the pipe of the request and the direction of its data */
static
USBD_STATUS
USBPORT_CheckTransfer(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _Inout_ struct _URB_CONTROL_TRANSFER *Request)
{
    PUSBPORT_DEVICE_HANDLE DeviceHandle = Request->Hdr.UsbdDeviceHandle;
    PUSBPORT_ENDPOINT_PROPERTIES Properties;
    PUSBPORT_PIPE_HANDLE PipeHandle;

    /* The other structure has its time limit at this place */
    if (Request->Hdr.Function != URB_FUNCTION_CONTROL_TRANSFER_EX && Request->UrbLink)
        return USBD_STATUS_INVALID_PARAMETER;

    if (Request->Hdr.Function == URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER ||
        Request->Hdr.Function == URB_FUNCTION_ISOCH_TRANSFER)
    {
        Request->TransferFlags &= ~USBD_DEFAULT_PIPE_TRANSFER;
    }
    else if (Request->TransferFlags & USBD_DEFAULT_PIPE_TRANSFER)
    {
        Request->PipeHandle = &DeviceHandle->PipeHandle;
    }

    PipeHandle = Request->PipeHandle;
    if (!USBPORT_ValidatePipeHandle(DeviceHandle, PipeHandle))
        return USBD_STATUS_INVALID_PIPE_HANDLE;

    /* A pipe without bandwidth has no endpoint */
    if (PipeHandle->Flags & PIPE_HANDLE_FLAG_NULL_PACKET_SIZE)
        return USBD_STATUS_INVALID_PARAMETER;

    Properties = &PipeHandle->Endpoint->EndpointProperties;
    if (!USBPORT_FitsEndpoint(Request->Hdr.Function, Properties->TransferType))
        return USBD_STATUS_INVALID_PIPE_HANDLE;

    if (Properties->TransferType != USBPORT_TRANSFER_TYPE_CONTROL)
    {
        if (Properties->Direction == USBPORT_TRANSFER_DIRECTION_OUT)
            Request->TransferFlags &= ~USBD_TRANSFER_DIRECTION_IN;
        else
            Request->TransferFlags |= USBD_TRANSFER_DIRECTION_IN;
    }

    if (Request->Hdr.Function == URB_FUNCTION_ISOCH_TRANSFER)
        return USBPORT_CheckIsoTransfer(PipeHandle->Endpoint, (struct _URB_ISOCH_TRANSFER *)Request);

    return USBPORT_CheckLength(FdoExtension, Properties, Request);
}

/* The buffer can be pageable, but at DISPATCH_LEVEL the client must not use such a one */
static
USBD_STATUS
USBPORT_DescribeClientBuffer(
    _Inout_ struct _URB_CONTROL_TRANSFER *Request)
{
    LOCK_OPERATION Operation = Request->TransferFlags & USBD_TRANSFER_DIRECTION_IN ? IoWriteAccess : IoReadAccess;
    PMDL Mdl;

    if (!Request->TransferBufferLength || Request->TransferBufferMDL)
        return USBD_STATUS_SUCCESS;

    Mdl = IoAllocateMdl(Request->TransferBuffer, Request->TransferBufferLength, FALSE, FALSE, NULL);
    if (!Mdl)
        return USBD_STATUS_INSUFFICIENT_RESOURCES;

    if (KeGetCurrentIrql() < DISPATCH_LEVEL)
    {
        _SEH2_TRY
        {
            MmProbeAndLockPages(Mdl, KernelMode, Operation);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            IoFreeMdl(Mdl);
            _SEH2_YIELD(return USBD_STATUS_INSUFFICIENT_RESOURCES);
        }
        _SEH2_END;

        Request->Hdr.UsbdFlags |= USBD_FLAG_LOCKED_MDL;
    }
    else
    {
        MmBuildMdlForNonPagedPool(Mdl);
    }

    Request->TransferBufferMDL = Mdl;
    Request->Hdr.UsbdFlags |= USBD_FLAG_ALLOCATED_MDL;

    return USBD_STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
USBPORT_SendTransfer(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PIRP Irp,
    _Inout_ PURB Urb)
{
    USBD_STATUS Status;

    Status = USBPORT_CheckTransfer(FdoDevice->DeviceExtension, &Urb->UrbControlTransfer);
    if (USBD_SUCCESS(Status))
        Status = USBPORT_DescribeClientBuffer(&Urb->UrbControlTransfer);

    if (USBD_SUCCESS(Status) && Urb->UrbHeader.Function == URB_FUNCTION_ISOCH_TRANSFER)
    {
        Status = USBPORT_ScheduleIsoTransfer(FdoDevice, &Urb->UrbIsochronousTransfer);
        if (!USBD_SUCCESS(Status))
            USBPORT_ReleaseUrb(Urb);
    }

    if (USBD_SUCCESS(Status))
        Status = USBPORT_AllocateTransfer(FdoDevice, Urb, Urb->UrbHeader.UsbdDeviceHandle, Irp, NULL);
    if (!USBD_SUCCESS(Status))
        return USBPORT_USBDStatusToNtStatus(Urb, Status);

    USBPORT_QueueTransferUrb(Urb);

    return STATUS_PENDING;
}

static
NTSTATUS
USBPORT_SendControlRequest(
    _In_ const USBPORT_URB_FUNCTION *Function,
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PIRP Irp,
    _Inout_ PURB Urb)
{
    USBD_STATUS Status = USBPORT_MakeControlTransfer(Function, &Urb->UrbControlTransfer);

    if (!USBD_SUCCESS(Status))
        return USBPORT_USBDStatusToNtStatus(Urb, Status);

    return USBPORT_SendTransfer(FdoDevice, Irp, Urb);
}

/* A request that has been queued releases the device itself, and belongs to its client again as soon as it has ended */
static
NTSTATUS
USBPORT_RunUrb(
    _In_ PUSBPORT_RHDEVICE_EXTENSION PdoExtension,
    _In_ PIRP Irp,
    _Inout_ PURB Urb)
{
    PDEVICE_OBJECT FdoDevice = PdoExtension->FdoDevice;
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_DEVICE_HANDLE DeviceHandle;
    const USBPORT_URB_FUNCTION *Function;
    NTSTATUS Status;

    if (Urb->UrbHeader.Function >= RTL_NUMBER_OF(USBPORT_UrbFunctions))
        return USBPORT_USBDStatusToNtStatus(Urb, USBD_STATUS_INVALID_URB_FUNCTION);

    Function = &USBPORT_UrbFunctions[Urb->UrbHeader.Function];
    if (!Function->Handler && !Function->Length)
        return USBPORT_USBDStatusToNtStatus(Urb, USBD_STATUS_INVALID_URB_FUNCTION);

    if (Function->Length && Urb->UrbHeader.Length != Function->Length)
        return USBPORT_USBDStatusToNtStatus(Urb, USBD_STATUS_INVALID_PARAMETER);

    /* The hub driver sends its requests without a device */
    if (!Urb->UrbHeader.UsbdDeviceHandle)
        Urb->UrbHeader.UsbdDeviceHandle = &PdoExtension->DeviceHandle;

    DeviceHandle = Urb->UrbHeader.UsbdDeviceHandle;
    if ((FdoExtension->TimerFlags & USBPORT_TMFLAG_RH_SUSPENDED) || !USBPORT_HoldDeviceHandle(FdoDevice, DeviceHandle))
    {
        Urb->UrbHeader.Status = USBD_STATUS_DEVICE_GONE;
        return STATUS_NO_SUCH_DEVICE;
    }

    if (Function->Handler)
        Status = Function->Handler(FdoDevice, Irp, Urb);
    else
        Status = USBPORT_SendControlRequest(Function, FdoDevice, Irp, Urb);

    if (Status != STATUS_PENDING)
        InterlockedDecrement(&DeviceHandle->DeviceHandleLock);

    return Status;
}

NTSTATUS
NTAPI
USBPORT_HandleSubmitURB(
    _In_ PDEVICE_OBJECT PdoDevice,
    _In_ PIRP Irp,
    _Inout_ PURB Urb)
{
    NTSTATUS Status;

    Urb->UrbHeader.UsbdFlags = 0;

    Status = USBPORT_RunUrb(PdoDevice->DeviceExtension, Irp, Urb);
    if (Status != STATUS_PENDING)
    {
        Irp->IoStatus.Status = Status;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
    }

    return Status;
}
