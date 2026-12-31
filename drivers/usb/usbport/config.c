/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The configuration of a device and the settings of its interfaces
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"

#define NDEBUG
#include <debug.h>

/* USB 2.0, 5.5.3 to 5.8.3 */
#define USBPORT_LOW_SPEED_MAX_PACKET      8
#define USBPORT_FULL_SPEED_MAX_PACKET     64
#define USBPORT_FULL_SPEED_MAX_ISO_PACKET 1023

/* A high speed pipe is polled every 2^(bInterval - 1) microframes, 32 at most */
#define USBPORT_HIGH_SPEED_MAX_INTERVAL 6

/* usbdi.h has a USBD_PF_VALID_MASK without the newer flags */
#define USBPORT_VALID_PIPE_FLAGS \
    (USBD_PF_CHANGE_MAX_PACKET | USBD_PF_SHORT_PACKET_OPT | USBD_PF_ENABLE_RT_THREAD_ACCESS | \
     USBD_PF_MAP_ADD_TRANSFERS | USBD_PF_VIDEO_PRIORITY | USBD_PF_VOICE_PRIORITY | \
     USBD_PF_HANDLES_SSP_HIGH_BANDWIDTH_ISOCH)

/* Answer gets the byte that the device sends, NULL for a request without data */
static
USBD_STATUS
USBPORT_SendSelectRequest(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle,
    _In_ UCHAR Recipient,
    _In_ UCHAR Request,
    _In_ UCHAR Value,
    _In_ UCHAR InterfaceNumber,
    _Inout_opt_ PUCHAR Answer)
{
    USBD_STATUS Status = USBD_STATUS_INSUFFICIENT_RESOURCES;
    USB_DEFAULT_PIPE_SETUP_PACKET SetupPacket;
    USHORT Length = Answer ? sizeof(*Answer) : 0;

    RtlZeroMemory(&SetupPacket, sizeof(SetupPacket));
    SetupPacket.bmRequestType.Recipient = Recipient;
    SetupPacket.bmRequestType.Type = BMREQUEST_STANDARD;
    SetupPacket.bmRequestType.Dir = Answer ? BMREQUEST_DEVICE_TO_HOST : BMREQUEST_HOST_TO_DEVICE;
    SetupPacket.bRequest = Request;
    SetupPacket.wValue.W = Value;
    SetupPacket.wIndex.W = InterfaceNumber;
    SetupPacket.wLength = Length;

    USBPORT_SendSetupPacket(DeviceHandle, FdoDevice, &SetupPacket, Answer, Length, NULL, &Status);

    return Status;
}

/*
 * Selects a configuration, or a setting of an interface. A device can refuse what is in effect already. It goes on with
 * it then, and so do its pipes: IsUnchanged tells the caller to reset them.
 */
static
USBD_STATUS
USBPORT_SelectInDevice(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle,
    _In_ UCHAR Recipient,
    _In_ UCHAR Value,
    _In_ UCHAR InterfaceNumber,
    _Out_ PBOOLEAN IsUnchanged)
{
    BOOLEAN IsInterface = Recipient == BMREQUEST_TO_INTERFACE;
    USBD_STATUS Status, QueryStatus;
    PUCHAR Active;

    *IsUnchanged = FALSE;

    Status = USBPORT_SendSelectRequest(FdoDevice,
                                       DeviceHandle,
                                       Recipient,
                                       IsInterface ? USB_REQUEST_SET_INTERFACE : USB_REQUEST_SET_CONFIGURATION,
                                       Value,
                                       InterfaceNumber,
                                       NULL);
    if (Status != USBD_STATUS_STALL_PID)
        return Status;

    Active = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Active), USB_PORT_TAG);
    if (!Active)
        return Status;

    /* An answer without data is no match */
    *Active = (UCHAR)~Value;

    QueryStatus = USBPORT_SendSelectRequest(FdoDevice,
                                            DeviceHandle,
                                            Recipient,
                                            IsInterface ? USB_REQUEST_GET_INTERFACE : USB_REQUEST_GET_CONFIGURATION,
                                            0,
                                            InterfaceNumber,
                                            Active);
    if (USBD_SUCCESS(QueryStatus) && *Active == Value)
    {
        *IsUnchanged = TRUE;
        Status = USBD_STATUS_SUCCESS;
    }

    ExFreePoolWithTag(Active, USB_PORT_TAG);

    return Status;
}

/*
 * The port of the device was reset. A device that does not take its configuration again answers the next requests with
 * an error.
 */
VOID
USBPORT_SelectConfigurationAgain(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle)
{
    PUSBPORT_CONFIGURATION_HANDLE ConfigHandle = DeviceHandle->ConfigHandle;
    PUSB_INTERFACE_DESCRIPTOR Descriptor;
    PUSBPORT_INTERFACE_HANDLE InterfaceHandle;
    PLIST_ENTRY Entry;
    USBD_STATUS Status;

    if (!ConfigHandle)
        return;

    Status = USBPORT_SendSelectRequest(FdoDevice,
                                       DeviceHandle,
                                       BMREQUEST_TO_DEVICE,
                                       USB_REQUEST_SET_CONFIGURATION,
                                       ConfigHandle->ConfigurationDescriptor->bConfigurationValue,
                                       0,
                                       NULL);
    if (!USBD_SUCCESS(Status))
        return;

    for (Entry = ConfigHandle->InterfaceHandleList.Flink;
         Entry != &ConfigHandle->InterfaceHandleList;
         Entry = Entry->Flink)
    {
        InterfaceHandle = CONTAINING_RECORD(Entry, USBPORT_INTERFACE_HANDLE, InterfaceLink);
        Descriptor = &InterfaceHandle->InterfaceDescriptor;

        if (InterfaceHandle->HasAlternates)
        {
            USBPORT_SendSelectRequest(FdoDevice,
                                      DeviceHandle,
                                      BMREQUEST_TO_INTERFACE,
                                      USB_REQUEST_SET_INTERFACE,
                                      Descriptor->bAlternateSetting,
                                      Descriptor->bInterfaceNumber,
                                      NULL);
        }
    }
}

/* Returns NULL at the end, and when the next descriptor is not complete */
static
PUSB_COMMON_DESCRIPTOR
USBPORT_NextDescriptor(
    _In_ PUSB_CONFIGURATION_DESCRIPTOR Configuration,
    _In_ PVOID Descriptor)
{
    PUCHAR End = (PUCHAR)Configuration + Configuration->wTotalLength;
    PUSB_COMMON_DESCRIPTOR Next;

    Next = (PUSB_COMMON_DESCRIPTOR)((PUCHAR)Descriptor + ((PUSB_COMMON_DESCRIPTOR)Descriptor)->bLength);

    if ((PUCHAR)(Next + 1) > End || Next->bLength < sizeof(*Next) || (PUCHAR)Next + Next->bLength > End)
        return NULL;

    return Next;
}

/* The settings of an interface follow each other. One that has not got all of its endpoints does not count. */
static
PUSB_INTERFACE_DESCRIPTOR
USBPORT_FindSetting(
    _In_ PUSB_CONFIGURATION_DESCRIPTOR Configuration,
    _In_ UCHAR InterfaceNumber,
    _In_ UCHAR AlternateSetting,
    _Out_ PBOOLEAN HasAlternates)
{
    PUSB_INTERFACE_DESCRIPTOR Interface, Found = NULL;
    ULONG Endpoints = 0, Settings = 0;
    PUSB_COMMON_DESCRIPTOR Descriptor;

    *HasAlternates = FALSE;

    if (Configuration->bLength < sizeof(*Configuration) ||
        Configuration->bDescriptorType != USB_CONFIGURATION_DESCRIPTOR_TYPE)
    {
        return NULL;
    }

    for (Descriptor = USBPORT_NextDescriptor(Configuration, Configuration);
         Descriptor;
         Descriptor = USBPORT_NextDescriptor(Configuration, Descriptor))
    {
        if (Descriptor->bDescriptorType == USB_INTERFACE_DESCRIPTOR_TYPE && Descriptor->bLength >= sizeof(*Interface))
        {
            Interface = (PUSB_INTERFACE_DESCRIPTOR)Descriptor;

            if (Interface->bInterfaceNumber != InterfaceNumber)
            {
                if (Settings)
                    break;
                continue;
            }

            Settings++;
            if (Found)
                break;

            if (Interface->bAlternateSetting == AlternateSetting)
                Found = Interface;
        }
        else if (Descriptor->bDescriptorType == USB_ENDPOINT_DESCRIPTOR_TYPE && Found)
        {
            if (Descriptor->bLength < sizeof(USB_ENDPOINT_DESCRIPTOR))
                return NULL;

            Endpoints++;
        }
    }

    *HasAlternates = Settings > 1;

    return Found && Found->bNumEndpoints <= Endpoints ? Found : NULL;
}

/* Finds the setting that the client wants. Length becomes the length that is needed for it. */
static
USBD_STATUS
USBPORT_CheckInterfaceInformation(
    _In_ PUSBPORT_CONFIGURATION_HANDLE ConfigHandle,
    _Inout_ PUSBD_INTERFACE_INFORMATION InterfaceInfo,
    _Out_ PUSB_INTERFACE_DESCRIPTOR *Descriptor,
    _Out_ PBOOLEAN HasAlternates)
{
    USHORT Length = InterfaceInfo->Length;
    ULONG Index;

    InterfaceInfo->Length = FIELD_OFFSET(USBD_INTERFACE_INFORMATION, Pipes);

    *Descriptor = USBPORT_FindSetting(ConfigHandle->ConfigurationDescriptor,
                                      InterfaceInfo->InterfaceNumber,
                                      InterfaceInfo->AlternateSetting,
                                      HasAlternates);
    if (!*Descriptor)
        return USBD_STATUS_INTERFACE_NOT_FOUND;

    InterfaceInfo->Length += (*Descriptor)->bNumEndpoints * sizeof(USBD_PIPE_INFORMATION);
    if (Length < InterfaceInfo->Length)
        return USBD_STATUS_BUFFER_TOO_SMALL;

    for (Index = 0; Index < (*Descriptor)->bNumEndpoints; Index++)
    {
        if (InterfaceInfo->Pipes[Index].PipeFlags & ~USBPORT_VALID_PIPE_FLAGS)
            return USBD_STATUS_INVALID_PIPE_FLAGS;
    }

    return USBD_STATUS_SUCCESS;
}

static
BOOLEAN
USBPORT_IsPacketSizeValid(
    _In_ ULONG DeviceSpeed,
    _In_ PUSB_ENDPOINT_DESCRIPTOR Descriptor)
{
    UCHAR Type = Descriptor->bmAttributes & USB_ENDPOINT_TYPE_MASK;
    USHORT Size = Descriptor->wMaxPacketSize;

    if (DeviceSpeed == UsbLowSpeed)
    {
        return (Type == USB_ENDPOINT_TYPE_CONTROL || Type == USB_ENDPOINT_TYPE_INTERRUPT) &&
               Size && Size <= USBPORT_LOW_SPEED_MAX_PACKET;
    }

    if (DeviceSpeed != UsbFullSpeed)
        return TRUE;

    if (Type == USB_ENDPOINT_TYPE_ISOCHRONOUS)
        return Size <= USBPORT_FULL_SPEED_MAX_ISO_PACKET;

    return (Size || Type == USB_ENDPOINT_TYPE_INTERRUPT) && Size <= USBPORT_FULL_SPEED_MAX_PACKET;
}

/* Next is the descriptor behind that of the endpoint */
static
VOID
USBPORT_InitializePipe(
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle,
    _Inout_ PUSB_ENDPOINT_DESCRIPTOR Descriptor,
    _In_opt_ PUSB_COMMON_DESCRIPTOR Next,
    _Inout_ PUSBPORT_PIPE_HANDLE PipeHandle,
    _Inout_ PUSBD_PIPE_INFORMATION PipeInfo)
{
    PUSB_SUPERSPEED_ENDPOINT_COMPANION_DESCRIPTOR Companion = (PUSB_SUPERSPEED_ENDPOINT_COMPANION_DESCRIPTOR)Next;

    /* The size stays when the setting is selected again */
    if (PipeInfo->PipeFlags & USBD_PF_CHANGE_MAX_PACKET)
        Descriptor->wMaxPacketSize = PipeInfo->MaximumPacketSize;

    PipeHandle->PipeFlags = PipeInfo->PipeFlags;
    PipeHandle->EndpointDescriptor = *Descriptor;

    if (DeviceHandle->DeviceSpeed == UsbSuperSpeed &&
        Next &&
        Next->bDescriptorType == USB_SUPERSPEED_ENDPOINT_COMPANION_DESCRIPTOR_TYPE &&
        Next->bLength >= sizeof(*Companion))
    {
        PipeHandle->SsCompanionValid = TRUE;
        PipeHandle->SsCompanionMaxBurst = Companion->bMaxBurst;
        PipeHandle->SsCompanionAttributes = Companion->bmAttributes.AsUchar;
        PipeHandle->SsCompanionBytesPerInterval = Companion->wBytesPerInterval;
    }

    PipeInfo->EndpointAddress = Descriptor->bEndpointAddress;
    PipeInfo->PipeType = Descriptor->bmAttributes & USB_ENDPOINT_TYPE_MASK;
    PipeInfo->MaximumPacketSize = (Descriptor->wMaxPacketSize & 0x7FF) * (((Descriptor->wMaxPacketSize >> 11) & 3) + 1);
    PipeInfo->PipeHandle = (USBD_PIPE_HANDLE)-1;
    /* TODO: MaximumTransferSize is not returned, usbccgp would take that for a wish of the client */
}

static
USBD_STATUS
USBPORT_InitializePipes(
    _In_ PUSB_CONFIGURATION_DESCRIPTOR Configuration,
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle,
    _In_ PUSB_INTERFACE_DESCRIPTOR InterfaceDescriptor,
    _Inout_ PUSBPORT_INTERFACE_HANDLE InterfaceHandle,
    _Inout_ PUSBD_INTERFACE_INFORMATION InterfaceInfo)
{
    PUSB_COMMON_DESCRIPTOR Descriptor = (PUSB_COMMON_DESCRIPTOR)InterfaceDescriptor;
    USBD_STATUS Status = USBD_STATUS_SUCCESS;
    ULONG Index;

    for (Index = 0; Index < InterfaceDescriptor->bNumEndpoints; Index++)
    {
        /* USBPORT_FindSetting has seen all of them */
        do
            Descriptor = USBPORT_NextDescriptor(Configuration, Descriptor);
        while (Descriptor->bDescriptorType != USB_ENDPOINT_DESCRIPTOR_TYPE);

        USBPORT_InitializePipe(DeviceHandle,
                               (PUSB_ENDPOINT_DESCRIPTOR)Descriptor,
                               USBPORT_NextDescriptor(Configuration, Descriptor),
                               &InterfaceHandle->PipeHandle[Index],
                               &InterfaceInfo->Pipes[Index]);

        if (!USBPORT_IsPacketSizeValid(DeviceHandle->DeviceSpeed, (PUSB_ENDPOINT_DESCRIPTOR)Descriptor))
            Status = USBD_STATUS_INVALID_PARAMETER;
    }

    return Status;
}

static
USBD_STATUS
USBPORT_ResetPipeOfDevice(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle,
    _In_ PUSBPORT_PIPE_HANDLE PipeHandle)
{
    struct _URB_PIPE_REQUEST Urb;

    RtlZeroMemory(&Urb, sizeof(Urb));
    Urb.Hdr.Length = sizeof(Urb);
    Urb.Hdr.Function = URB_FUNCTION_SYNC_RESET_PIPE_AND_CLEAR_STALL;
    Urb.Hdr.UsbdDeviceHandle = DeviceHandle;
    Urb.PipeHandle = PipeHandle;

    USBPORT_SyncResetPipeAndClearStall(FdoDevice, NULL, (PURB)&Urb);

    return Urb.Hdr.Status;
}

/* What the pipe really gets */
static
UCHAR
USBPORT_GetPipeInterval(
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle,
    _In_ PUSBPORT_PIPE_HANDLE PipeHandle)
{
    PUSB_ENDPOINT_DESCRIPTOR Descriptor = &PipeHandle->EndpointDescriptor;

    if ((Descriptor->bmAttributes & USB_ENDPOINT_TYPE_MASK) != USB_ENDPOINT_TYPE_INTERRUPT ||
        (PipeHandle->Flags & PIPE_HANDLE_FLAG_NULL_PACKET_SIZE))
    {
        return Descriptor->bInterval;
    }

    switch (DeviceHandle->DeviceSpeed)
    {
        case UsbLowSpeed:
        case UsbFullSpeed:
            return PipeHandle->Endpoint->EndpointProperties.Period;

        case UsbHighSpeed:
            return min(Descriptor->bInterval, USBPORT_HIGH_SPEED_MAX_INTERVAL);

        default:
            return Descriptor->bInterval;
    }
}

static
USBD_STATUS
USBPORT_OpenPipes(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle,
    _Inout_ PUSBPORT_INTERFACE_HANDLE InterfaceHandle,
    _Inout_ PUSBD_INTERFACE_INFORMATION InterfaceInfo,
    _In_ BOOLEAN ResetPipes)
{
    PUSBPORT_PIPE_HANDLE PipeHandle;
    USBD_STATUS Status;
    ULONG Index;

    for (Index = 0; Index < InterfaceHandle->InterfaceDescriptor.bNumEndpoints; Index++)
    {
        PipeHandle = &InterfaceHandle->PipeHandle[Index];

        USBPORT_OpenPipe(FdoDevice, DeviceHandle, PipeHandle, &Status);

        if (USBD_SUCCESS(Status) && ResetPipes)
            Status = USBPORT_ResetPipeOfDevice(FdoDevice, DeviceHandle, PipeHandle);

        if (!USBD_SUCCESS(Status))
            return Status;

        InterfaceInfo->Pipes[Index].PipeHandle = PipeHandle;
        InterfaceInfo->Pipes[Index].Interval = USBPORT_GetPipeInterval(DeviceHandle, PipeHandle);
    }

    return USBD_STATUS_SUCCESS;
}

static
VOID
USBPORT_ClosePipes(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle,
    _Inout_ PUSBPORT_INTERFACE_HANDLE InterfaceHandle)
{
    ULONG Index;

    for (Index = 0; Index < InterfaceHandle->InterfaceDescriptor.bNumEndpoints; Index++)
        USBPORT_ClosePipe(DeviceHandle, FdoDevice, &InterfaceHandle->PipeHandle[Index]);
}

/* USBPORT_CheckInterfaceInformation has accepted InterfaceInfo and found Descriptor */
static
USBD_STATUS
USBPORT_OpenInterface(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle,
    _In_ PUSBPORT_CONFIGURATION_HANDLE ConfigHandle,
    _In_ PUSB_INTERFACE_DESCRIPTOR Descriptor,
    _In_ BOOLEAN HasAlternates,
    _In_ BOOLEAN ResetPipes,
    _Inout_ PUSBD_INTERFACE_INFORMATION InterfaceInfo)
{
    PUSBPORT_INTERFACE_HANDLE InterfaceHandle;
    USBD_STATUS Status;
    SIZE_T Size;
    ULONG Index;

    if (HasAlternates)
    {
        Status = USBPORT_SelectInDevice(FdoDevice,
                                        DeviceHandle,
                                        BMREQUEST_TO_INTERFACE,
                                        Descriptor->bAlternateSetting,
                                        Descriptor->bInterfaceNumber,
                                        &ResetPipes);
        if (!USBD_SUCCESS(Status))
            return Status;
    }

    Size = FIELD_OFFSET(USBPORT_INTERFACE_HANDLE, PipeHandle) + Descriptor->bNumEndpoints * sizeof(USBPORT_PIPE_HANDLE);
    InterfaceHandle = ExAllocatePoolWithTag(NonPagedPool, Size, USB_PORT_TAG);
    if (!InterfaceHandle)
        return USBD_STATUS_INSUFFICIENT_RESOURCES;

    RtlZeroMemory(InterfaceHandle, Size);
    InterfaceHandle->HasAlternates = HasAlternates;
    InterfaceHandle->InterfaceDescriptor = *Descriptor;
    for (Index = 0; Index < Descriptor->bNumEndpoints; Index++)
        InterfaceHandle->PipeHandle[Index].Flags = PIPE_HANDLE_FLAG_CLOSED;

    InterfaceInfo->Class = Descriptor->bInterfaceClass;
    InterfaceInfo->SubClass = Descriptor->bInterfaceSubClass;
    InterfaceInfo->Protocol = Descriptor->bInterfaceProtocol;
    InterfaceInfo->Reserved = 0;
    InterfaceInfo->NumberOfPipes = Descriptor->bNumEndpoints;

    Status = USBPORT_InitializePipes(ConfigHandle->ConfigurationDescriptor,
                                     DeviceHandle,
                                     Descriptor,
                                     InterfaceHandle,
                                     InterfaceInfo);
    if (USBD_SUCCESS(Status))
        Status = USBPORT_OpenPipes(FdoDevice, DeviceHandle, InterfaceHandle, InterfaceInfo, ResetPipes);

    if (!USBD_SUCCESS(Status))
    {
        USBPORT_ClosePipes(FdoDevice, DeviceHandle, InterfaceHandle);
        ExFreePoolWithTag(InterfaceHandle, USB_PORT_TAG);
        return Status;
    }

    InsertTailList(&ConfigHandle->InterfaceHandleList, &InterfaceHandle->InterfaceLink);
    InterfaceInfo->InterfaceHandle = InterfaceHandle;

    return USBD_STATUS_SUCCESS;
}

/* The caller holds DeviceSemaphore */
VOID
NTAPI
USBPORT_CloseConfiguration(
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle,
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_CONFIGURATION_HANDLE ConfigHandle = DeviceHandle->ConfigHandle;
    PUSBPORT_INTERFACE_HANDLE InterfaceHandle;

    if (!ConfigHandle)
        return;

    while (!IsListEmpty(&ConfigHandle->InterfaceHandleList))
    {
        InterfaceHandle = CONTAINING_RECORD(RemoveHeadList(&ConfigHandle->InterfaceHandleList),
                                            USBPORT_INTERFACE_HANDLE,
                                            InterfaceLink);
        USBPORT_ClosePipes(FdoDevice, DeviceHandle, InterfaceHandle);
        ExFreePoolWithTag(InterfaceHandle, USB_PORT_TAG);
    }

    DeviceHandle->ConfigHandle = NULL;
    ExFreePoolWithTag(ConfigHandle, USB_PORT_TAG);
}

/* The request has to have the information of every interface, what follows them does not matter */
static
BOOLEAN
USBPORT_IsConfigurationRequestValid(
    _In_ struct _URB_SELECT_CONFIGURATION *Request)
{
    PUSB_CONFIGURATION_DESCRIPTOR Descriptor = Request->ConfigurationDescriptor;
    PUCHAR End = (PUCHAR)Request + Request->Hdr.Length;
    PUCHAR Info = (PUCHAR)&Request->Interface;
    USHORT Length;
    ULONG Index;

    if (Descriptor->wTotalLength < sizeof(*Descriptor) || !Descriptor->bNumInterfaces)
        return FALSE;

    for (Index = 0; Index < Descriptor->bNumInterfaces; Index++)
    {
        if (Info + sizeof(Length) > End)
            return FALSE;

        Length = ((PUSBD_INTERFACE_INFORMATION)Info)->Length;
        if (Length < FIELD_OFFSET(USBD_INTERFACE_INFORMATION, Pipes) || Info + Length > End)
            return FALSE;

        Info += Length;
    }

    return TRUE;
}

static
PUSBPORT_CONFIGURATION_HANDLE
USBPORT_AllocateConfiguration(
    _In_ PUSB_CONFIGURATION_DESCRIPTOR Descriptor)
{
    PUSBPORT_CONFIGURATION_HANDLE ConfigHandle;

    ConfigHandle = ExAllocatePoolWithTag(NonPagedPool, sizeof(*ConfigHandle) + Descriptor->wTotalLength, USB_PORT_TAG);
    if (!ConfigHandle)
        return NULL;

    InitializeListHead(&ConfigHandle->InterfaceHandleList);
    ConfigHandle->ConfigurationDescriptor = (PUSB_CONFIGURATION_DESCRIPTOR)(ConfigHandle + 1);
    RtlCopyMemory(ConfigHandle->ConfigurationDescriptor, Descriptor, Descriptor->wTotalLength);

    return ConfigHandle;
}

static
USBD_STATUS
USBPORT_OpenInterfaces(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle,
    _In_ BOOLEAN ResetPipes,
    _Inout_ PUSBD_INTERFACE_INFORMATION InterfaceInfo)
{
    PUSBPORT_CONFIGURATION_HANDLE ConfigHandle = DeviceHandle->ConfigHandle;
    PUSB_INTERFACE_DESCRIPTOR Descriptor;
    BOOLEAN HasAlternates;
    USBD_STATUS Status;
    ULONG Index;

    for (Index = 0; Index < ConfigHandle->ConfigurationDescriptor->bNumInterfaces; Index++)
    {
        Status = USBPORT_CheckInterfaceInformation(ConfigHandle, InterfaceInfo, &Descriptor, &HasAlternates);
        if (USBD_SUCCESS(Status))
        {
            Status = USBPORT_OpenInterface(FdoDevice,
                                           DeviceHandle,
                                           ConfigHandle,
                                           Descriptor,
                                           HasAlternates,
                                           ResetPipes,
                                           InterfaceInfo);
        }

        if (!USBD_SUCCESS(Status))
            return Status;

        InterfaceInfo = (PUSBD_INTERFACE_INFORMATION)((PUCHAR)InterfaceInfo + InterfaceInfo->Length);
    }

    return USBD_STATUS_SUCCESS;
}

/* A device that refuses this is not used any more either */
static
VOID
USBPORT_Unconfigure(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle)
{
    USBPORT_SendSelectRequest(FdoDevice, DeviceHandle, BMREQUEST_TO_DEVICE, USB_REQUEST_SET_CONFIGURATION, 0, 0, NULL);
}

/* Whatever comes of the request, the last configuration ends */
static
USBD_STATUS
USBPORT_SelectConfiguration(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle,
    _Inout_ struct _URB_SELECT_CONFIGURATION *Request)
{
    PUSB_CONFIGURATION_DESCRIPTOR Descriptor = Request->ConfigurationDescriptor;
    BOOLEAN IsUnchanged;
    USBD_STATUS Status;

    USBPORT_CloseConfiguration(DeviceHandle, FdoDevice);

    if (!Descriptor)
    {
        USBPORT_Unconfigure(FdoDevice, DeviceHandle);
        Request->ConfigurationHandle = NULL;
        return USBD_STATUS_SUCCESS;
    }

    if (!USBPORT_IsConfigurationRequestValid(Request))
        return USBD_STATUS_INVALID_CONFIGURATION_DESCRIPTOR;

    DeviceHandle->ConfigHandle = USBPORT_AllocateConfiguration(Descriptor);
    if (!DeviceHandle->ConfigHandle)
        return USBD_STATUS_INSUFFICIENT_RESOURCES;

    Status = USBPORT_SelectInDevice(FdoDevice,
                                    DeviceHandle,
                                    BMREQUEST_TO_DEVICE,
                                    Descriptor->bConfigurationValue,
                                    0,
                                    &IsUnchanged);
    if (!USBD_SUCCESS(Status))
    {
        USBPORT_CloseConfiguration(DeviceHandle, FdoDevice);
        return USBD_STATUS_SET_CONFIG_FAILED;
    }

    Status = USBPORT_OpenInterfaces(FdoDevice, DeviceHandle, IsUnchanged, &Request->Interface);
    if (!USBD_SUCCESS(Status))
    {
        USBPORT_CloseConfiguration(DeviceHandle, FdoDevice);
        USBPORT_Unconfigure(FdoDevice, DeviceHandle);
        return Status;
    }

    Request->ConfigurationHandle = DeviceHandle->ConfigHandle;

    return USBD_STATUS_SUCCESS;
}

static
PUSBPORT_INTERFACE_HANDLE
USBPORT_GetInterfaceHandle(
    _In_ PUSBPORT_CONFIGURATION_HANDLE ConfigHandle,
    _In_ UCHAR InterfaceNumber)
{
    PUSBPORT_INTERFACE_HANDLE InterfaceHandle;
    PLIST_ENTRY Entry;

    for (Entry = ConfigHandle->InterfaceHandleList.Flink;
         Entry != &ConfigHandle->InterfaceHandleList;
         Entry = Entry->Flink)
    {
        InterfaceHandle = CONTAINING_RECORD(Entry, USBPORT_INTERFACE_HANDLE, InterfaceLink);

        if (InterfaceHandle->InterfaceDescriptor.bInterfaceNumber == InterfaceNumber)
            return InterfaceHandle;
    }

    return NULL;
}

/* A request with mistakes changes nothing. After any other failure the interface has no setting and no pipes. */
static
USBD_STATUS
USBPORT_SelectInterface(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle,
    _Inout_ struct _URB_SELECT_INTERFACE *Request)
{
    PUSBPORT_CONFIGURATION_HANDLE ConfigHandle = DeviceHandle->ConfigHandle;
    PUSBD_INTERFACE_INFORMATION InterfaceInfo = &Request->Interface;
    PUSBPORT_INTERFACE_HANDLE OldInterfaceHandle;
    PUSB_INTERFACE_DESCRIPTOR Descriptor;
    BOOLEAN HasAlternates;
    USBD_STATUS Status;

    if (!ConfigHandle)
        return USBD_STATUS_INVALID_PARAMETER;

    Request->ConfigurationHandle = ConfigHandle;

    Status = USBPORT_CheckInterfaceInformation(ConfigHandle, InterfaceInfo, &Descriptor, &HasAlternates);
    Request->Hdr.Length = FIELD_OFFSET(struct _URB_SELECT_INTERFACE, Interface) + InterfaceInfo->Length;
    if (!USBD_SUCCESS(Status))
        return Status;

    OldInterfaceHandle = USBPORT_GetInterfaceHandle(ConfigHandle, InterfaceInfo->InterfaceNumber);
    if (OldInterfaceHandle)
    {
        RemoveEntryList(&OldInterfaceHandle->InterfaceLink);
        USBPORT_ClosePipes(FdoDevice, DeviceHandle, OldInterfaceHandle);
    }

    Status = USBPORT_OpenInterface(FdoDevice,
                                   DeviceHandle,
                                   ConfigHandle,
                                   Descriptor,
                                   HasAlternates,
                                   FALSE,
                                   InterfaceInfo);

    /* Not before the new one is allocated, or an old pipe handle could become valid again */
    if (OldInterfaceHandle)
        ExFreePoolWithTag(OldInterfaceHandle, USB_PORT_TAG);

    return Status;
}

NTSTATUS
NTAPI
USBPORT_HandleSelectConfiguration(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PIRP Irp,
    _In_ PURB Urb)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    USBD_STATUS Status;

    UNREFERENCED_PARAMETER(Irp);

    KeWaitForSingleObject(&FdoExtension->DeviceSemaphore, Executive, KernelMode, FALSE, NULL);
    Status = USBPORT_SelectConfiguration(FdoDevice, Urb->UrbHeader.UsbdDeviceHandle, &Urb->UrbSelectConfiguration);
    KeReleaseSemaphore(&FdoExtension->DeviceSemaphore, LOW_REALTIME_PRIORITY, 1, FALSE);

    return USBPORT_USBDStatusToNtStatus(Urb, Status);
}

NTSTATUS
NTAPI
USBPORT_HandleSelectInterface(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PIRP Irp,
    _In_ PURB Urb)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    USBD_STATUS Status;

    UNREFERENCED_PARAMETER(Irp);

    KeWaitForSingleObject(&FdoExtension->DeviceSemaphore, Executive, KernelMode, FALSE, NULL);
    Status = USBPORT_SelectInterface(FdoDevice, Urb->UrbHeader.UsbdDeviceHandle, &Urb->UrbSelectInterface);
    KeReleaseSemaphore(&FdoExtension->DeviceSemaphore, LOW_REALTIME_PRIORITY, 1, FALSE);

    if (!USBD_SUCCESS(Status))
        Urb->UrbSelectInterface.Interface.InterfaceHandle = (USBD_INTERFACE_HANDLE)-1;

    return USBPORT_USBDStatusToNtStatus(Urb, Status);
}
