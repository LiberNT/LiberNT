/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Requests to the control endpoint of the root hub
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"
#include "roothub.h"

/* Returns NULL for a transfer without data, and when there is no memory to map the buffer */
PVOID
USBPORT_GetRootHubBuffer(
    _In_ PUSBPORT_TRANSFER Transfer)
{
    if (!Transfer->TransferBufferMDL)
        return NULL;

    return MmGetSystemAddressForMdlSafe(Transfer->TransferBufferMDL, NormalPagePriority);
}

/* A device answers with less data than it is asked for when it has no more, and never with more */
static
BOOLEAN
USBPORT_CopyReply(
    _Out_writes_bytes_(*Length) PVOID Buffer,
    _Inout_ PULONG Length,
    _In_reads_bytes_(ReplyLength) const VOID *Reply,
    _In_ ULONG ReplyLength)
{
    *Length = min(*Length, ReplyLength);
    if (*Length && !Buffer)
        return FALSE;

    RtlCopyMemory(Buffer, Reply, *Length);

    return TRUE;
}

static
BOOLEAN
USBPORT_GetRootHubDescriptor(
    _In_ PUSBPORT_HUB_DESCRIPTORS Descriptors,
    _In_ PUSB_DEFAULT_PIPE_SETUP_PACKET SetupPacket,
    _Out_writes_bytes_(*Length) PVOID Buffer,
    _Inout_ PULONG Length)
{
    BOOLEAN IsClass = SetupPacket->bmRequestType.Type == BMREQUEST_CLASS;
    UCHAR Type = SetupPacket->wValue.HiByte;

    if (SetupPacket->wValue.LowByte || SetupPacket->bmRequestType.Dir != BMREQUEST_DEVICE_TO_HOST)
        return FALSE;

    if (IsClass && (!Type || Type == USB_20_HUB_DESCRIPTOR_TYPE || Type == USB_30_HUB_DESCRIPTOR_TYPE))
        return USBPORT_CopyReply(Buffer, Length, &Descriptors->Hub, Descriptors->Hub.bDescriptorLength);

    if (!IsClass && Type == USB_DEVICE_DESCRIPTOR_TYPE)
        return USBPORT_CopyReply(Buffer, Length, &Descriptors->Device, Descriptors->Device.bLength);

    if (!IsClass && Type == USB_CONFIGURATION_DESCRIPTOR_TYPE)
    {
        return USBPORT_CopyReply(Buffer, Length, &Descriptors->Configuration,
                                 Descriptors->Configuration.wTotalLength);
    }

    return FALSE;
}

/* USB 2.0, table 11-17 */
typedef enum _USBPORT_HUB_FEATURE
{
    HubLocalPowerChange = 0,
    HubOverCurrentChange = 1
} USBPORT_HUB_FEATURE;

typedef enum _USBPORT_PORT_FEATURE
{
    PortEnable = 1,
    PortSuspend = 2,
    PortReset = 4,
    PortPower = 8,
    PortConnectionChange = 16,
    PortEnableChange = 17,
    PortSuspendChange = 18,
    PortOverCurrentChange = 19,
    PortResetChange = 20
} USBPORT_PORT_FEATURE;

/* Returns NULL for a feature that cannot be set or cleared */
/* TODO: the features of USB 3.0 ports (link state, warm reset) */
static
PHCI_RH_SET_FEATURE_PORT_ENABLE
USBPORT_FindPortFunction(
    _In_ PUSBPORT_REGISTRATION_PACKET Packet,
    _In_ BOOLEAN IsSet,
    _In_ USHORT Feature)
{
    switch (Feature)
    {
        case PortEnable:
            return IsSet ? Packet->RH_SetFeaturePortEnable : Packet->RH_ClearFeaturePortEnable;

        case PortSuspend:
            return IsSet ? Packet->RH_SetFeaturePortSuspend : Packet->RH_ClearFeaturePortSuspend;

        case PortReset:
            return IsSet ? Packet->RH_SetFeaturePortReset : NULL;

        case PortPower:
            return IsSet ? Packet->RH_SetFeaturePortPower : Packet->RH_ClearFeaturePortPower;

        case PortConnectionChange:
            return IsSet ? NULL : Packet->RH_ClearFeaturePortConnectChange;

        case PortEnableChange:
            return IsSet ? NULL : Packet->RH_ClearFeaturePortEnableChange;

        case PortSuspendChange:
            return IsSet ? NULL : Packet->RH_ClearFeaturePortSuspendChange;

        case PortOverCurrentChange:
            return IsSet ? NULL : Packet->RH_ClearFeaturePortOvercurrentChange;

        case PortResetChange:
            return IsSet ? NULL : Packet->RH_ClearFeaturePortResetChange;

        default:
            return NULL;
    }
}

static
BOOLEAN
USBPORT_IsPortNumberValid(
    _In_ PUSBPORT_HUB_DESCRIPTORS Descriptors,
    _In_ USHORT Port)
{
    return Port != 0 && Port <= Descriptors->Hub.bNumberOfPorts;
}

static
BOOLEAN
USBPORT_ChangePortFeature(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_HUB_DESCRIPTORS Descriptors,
    _In_ PUSB_DEFAULT_PIPE_SETUP_PACKET SetupPacket)
{
    PUSBPORT_CONTROLLER FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_REGISTRATION_PACKET Packet = &FdoExtension->MiniPortInterface->Packet;
    BOOLEAN IsSet = SetupPacket->bRequest == USB_REQUEST_SET_FEATURE;
    USHORT Feature = SetupPacket->wValue.W;
    PHCI_RH_SET_FEATURE_PORT_ENABLE Function = USBPORT_FindPortFunction(Packet, IsSet, Feature);
    MPSTATUS Status;
    KIRQL OldIrql;

    if (!Function || !USBPORT_IsPortNumberValid(Descriptors, SetupPacket->wIndex.W))
        return FALSE;

    /* A device that is not fast enough for this controller comes up at one of its companions */
    if (IsSet && Feature == PortPower && (Packet->MiniPortFlags & USB_MINIPORT_FLAGS_USB2))
        USBPORT_PowerCompanionPorts(FdoDevice);

    OldIrql = USBPORT_LockRootHub(FdoExtension);
    Status = Function(FdoExtension->MiniPortExt, SetupPacket->wIndex.W);
    USBPORT_UnlockRootHub(FdoExtension, OldIrql);

    return Status == MP_STATUS_SUCCESS;
}

static
BOOLEAN
USBPORT_ClearHubFeature(
    _In_ PUSBPORT_CONTROLLER FdoExtension,
    _In_ USHORT Feature)
{
    MPSTATUS Status;
    KIRQL OldIrql;

    if (Feature == HubLocalPowerChange)
        return TRUE;

    if (Feature != HubOverCurrentChange)
        return FALSE;

    /* Port 0 is the hub */
    OldIrql = USBPORT_LockRootHub(FdoExtension);
    Status = FdoExtension->MiniPortInterface->Packet.RH_ClearFeaturePortOvercurrentChange(FdoExtension->MiniPortExt, 0);
    USBPORT_UnlockRootHub(FdoExtension, OldIrql);

    return Status == MP_STATUS_SUCCESS;
}

/* The status and the changes of the hub or of one of its ports */
static
BOOLEAN
USBPORT_GetHubOrPortStatus(
    _In_ PUSBPORT_CONTROLLER FdoExtension,
    _In_ PUSBPORT_HUB_DESCRIPTORS Descriptors,
    _In_ PUSB_DEFAULT_PIPE_SETUP_PACKET SetupPacket,
    _Out_writes_bytes_(*Length) PVOID Buffer,
    _Inout_ PULONG Length)
{
    PUSBPORT_REGISTRATION_PACKET Packet = &FdoExtension->MiniPortInterface->Packet;
    BOOLEAN IsPort = SetupPacket->bmRequestType.Recipient == BMREQUEST_TO_OTHER;
    USB_PORT_STATUS_AND_CHANGE PortStatus;
    USB_HUB_STATUS_AND_CHANGE HubStatus;
    MPSTATUS Status;
    KIRQL OldIrql;

    C_ASSERT(sizeof(PortStatus) == sizeof(ULONG) && sizeof(HubStatus) == sizeof(ULONG));

    if (*Length < sizeof(ULONG) || SetupPacket->wLength < sizeof(ULONG))
        return FALSE;

    if (IsPort && !USBPORT_IsPortNumberValid(Descriptors, SetupPacket->wIndex.W))
        return FALSE;

    PortStatus.AsUlong32 = 0;
    HubStatus.AsUlong32 = 0;

    OldIrql = USBPORT_LockRootHub(FdoExtension);
    if (IsPort)
        Status = Packet->RH_GetPortStatus(FdoExtension->MiniPortExt, SetupPacket->wIndex.W, &PortStatus);
    else
        Status = Packet->RH_GetHubStatus(FdoExtension->MiniPortExt, &HubStatus);
    USBPORT_UnlockRootHub(FdoExtension, OldIrql);

    return Status == MP_STATUS_SUCCESS &&
           USBPORT_CopyReply(Buffer, Length, IsPort ? &PortStatus.AsUlong32 : &HubStatus.AsUlong32, sizeof(ULONG));
}

static
BOOLEAN
USBPORT_DoClassRequest(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_HUB_DESCRIPTORS Descriptors,
    _In_ PUSB_DEFAULT_PIPE_SETUP_PACKET SetupPacket,
    _Inout_updates_bytes_(*Length) PVOID Buffer,
    _Inout_ PULONG Length)
{
    PUSBPORT_CONTROLLER FdoExtension = FdoDevice->DeviceExtension;
    BOOLEAN IsPort = SetupPacket->bmRequestType.Recipient == BMREQUEST_TO_OTHER;

    switch (SetupPacket->bRequest)
    {
        case USB_REQUEST_GET_STATUS:
            return USBPORT_GetHubOrPortStatus(FdoExtension, Descriptors, SetupPacket, Buffer, Length);

        case USB_REQUEST_GET_DESCRIPTOR:
            return USBPORT_GetRootHubDescriptor(Descriptors, SetupPacket, Buffer, Length);

        case USB_REQUEST_SET_FEATURE:
            return IsPort && USBPORT_ChangePortFeature(FdoDevice, Descriptors, SetupPacket);

        case USB_REQUEST_CLEAR_FEATURE:
            return IsPort ? USBPORT_ChangePortFeature(FdoDevice, Descriptors, SetupPacket)
                          : USBPORT_ClearHubFeature(FdoExtension, SetupPacket->wValue.W);

        default:
            return FALSE;
    }
}

static
BOOLEAN
USBPORT_GetDeviceStatus(
    _In_ PUSBPORT_CONTROLLER FdoExtension,
    _Out_writes_bytes_(*Length) PVOID Buffer,
    _Inout_ PULONG Length)
{
    USHORT DeviceStatus = 0;
    MPSTATUS Status;
    KIRQL OldIrql;

    if (*Length < sizeof(DeviceStatus))
        return FALSE;

    OldIrql = USBPORT_LockRootHub(FdoExtension);
    Status = FdoExtension->MiniPortInterface->Packet.RH_GetStatus(FdoExtension->MiniPortExt, &DeviceStatus);
    USBPORT_UnlockRootHub(FdoExtension, OldIrql);

    return Status == MP_STATUS_SUCCESS && USBPORT_CopyReply(Buffer, Length, &DeviceStatus, sizeof(DeviceStatus));
}

/* TODO: the remote wake-up feature, no miniport has a function for it */
static
BOOLEAN
USBPORT_DoStandardRequest(
    _In_ PUSBPORT_CONTROLLER FdoExtension,
    _Inout_ PUSBPORT_ROOT_HUB PdoExtension,
    _In_ PUSB_DEFAULT_PIPE_SETUP_PACKET SetupPacket,
    _Inout_updates_bytes_(*Length) PVOID Buffer,
    _Inout_ PULONG Length)
{
    PUSBPORT_HUB_DESCRIPTORS Descriptors = PdoExtension->HubDescriptors;
    BOOLEAN IsRead = SetupPacket->bmRequestType.Dir == BMREQUEST_DEVICE_TO_HOST;
    USHORT Value = SetupPacket->wValue.W;

    if (SetupPacket->bRequest == USB_REQUEST_GET_DESCRIPTOR)
        return USBPORT_GetRootHubDescriptor(Descriptors, SetupPacket, Buffer, Length);

    if (SetupPacket->wIndex.W)
        return FALSE;

    switch (SetupPacket->bRequest)
    {
        case USB_REQUEST_GET_STATUS:
            return IsRead && !Value && SetupPacket->wLength == sizeof(USHORT) &&
                   USBPORT_GetDeviceStatus(FdoExtension, Buffer, Length);

        case USB_REQUEST_GET_CONFIGURATION:
            return IsRead && !Value && SetupPacket->wLength == sizeof(UCHAR) &&
                   USBPORT_CopyReply(Buffer, Length, &PdoExtension->ConfigurationValue, sizeof(UCHAR));

        case USB_REQUEST_SET_CONFIGURATION:
            if (IsRead || SetupPacket->wLength || (Value && Value != Descriptors->Configuration.bConfigurationValue))
                return FALSE;

            PdoExtension->ConfigurationValue = Value;
            return TRUE;

        case USB_REQUEST_SET_ADDRESS:
            if (IsRead || SetupPacket->wLength)
                return FALSE;

            PdoExtension->DeviceHandle.DeviceAddress = SetupPacket->wValue.LowByte;
            return TRUE;

        default:
            return FALSE;
    }
}

/* A request that the root hub does not know, or that the miniport cannot do, is stalled as by any other device */
USBD_STATUS
USBPORT_DoRootHubRequest(
    _Inout_ PUSBPORT_TRANSFER Transfer)
{
    PUSB_DEFAULT_PIPE_SETUP_PACKET SetupPacket = &Transfer->TransferParameters.SetupPacket;
    PUSBPORT_CONTROLLER FdoExtension = Transfer->FdoDevice->DeviceExtension;
    PUSBPORT_ROOT_HUB PdoExtension = USBPORT_GetRootHubExtension(FdoExtension);
    PUSBPORT_HUB_DESCRIPTORS Descriptors = PdoExtension->HubDescriptors;
    ULONG Length = Transfer->TransferParameters.TransferBufferLength;
    PVOID Buffer = USBPORT_GetRootHubBuffer(Transfer);
    BOOLEAN IsDone = FALSE;

    if (SetupPacket->bmRequestType.Type == BMREQUEST_STANDARD)
        IsDone = USBPORT_DoStandardRequest(FdoExtension, PdoExtension, SetupPacket, Buffer, &Length);
    else if (SetupPacket->bmRequestType.Type == BMREQUEST_CLASS)
        IsDone = USBPORT_DoClassRequest(Transfer->FdoDevice, Descriptors, SetupPacket, Buffer, &Length);

    if (!IsDone)
        return USBD_STATUS_STALL_PID;

    Transfer->MovedLength = Length;

    return USBD_STATUS_SUCCESS;
}
