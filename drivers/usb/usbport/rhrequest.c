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
    _In_ PUSBPORT_RH_DESCRIPTORS Descriptors,
    _In_ PUSB_DEFAULT_PIPE_SETUP_PACKET SetupPacket,
    _Out_writes_bytes_(*Length) PVOID Buffer,
    _Inout_ PULONG Length)
{
    BOOLEAN IsClass = SetupPacket->bmRequestType.Type == BMREQUEST_CLASS;
    UCHAR Type = SetupPacket->wValue.HiByte;

    if (SetupPacket->wValue.LowByte || SetupPacket->bmRequestType.Dir != BMREQUEST_DEVICE_TO_HOST)
        return FALSE;

    if (IsClass && (!Type || Type == USB_20_HUB_DESCRIPTOR_TYPE || Type == USB_30_HUB_DESCRIPTOR_TYPE))
        return USBPORT_CopyReply(Buffer, Length, &Descriptors->Descriptor, Descriptors->Descriptor.bDescriptorLength);

    if (!IsClass && Type == USB_DEVICE_DESCRIPTOR_TYPE)
        return USBPORT_CopyReply(Buffer, Length, &Descriptors->DeviceDescriptor, Descriptors->DeviceDescriptor.bLength);

    if (!IsClass && Type == USB_CONFIGURATION_DESCRIPTOR_TYPE)
    {
        return USBPORT_CopyReply(Buffer, Length, &Descriptors->ConfigDescriptor,
                                 Descriptors->ConfigDescriptor.wTotalLength);
    }

    return FALSE;
}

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
        case FEATURE_PORT_ENABLE:
            return IsSet ? Packet->RH_SetFeaturePortEnable : Packet->RH_ClearFeaturePortEnable;

        case FEATURE_PORT_SUSPEND:
            return IsSet ? Packet->RH_SetFeaturePortSuspend : Packet->RH_ClearFeaturePortSuspend;

        case FEATURE_PORT_RESET:
            return IsSet ? Packet->RH_SetFeaturePortReset : NULL;

        case FEATURE_PORT_POWER:
            return IsSet ? Packet->RH_SetFeaturePortPower : Packet->RH_ClearFeaturePortPower;

        case FEATURE_C_PORT_CONNECTION:
            return IsSet ? NULL : Packet->RH_ClearFeaturePortConnectChange;

        case FEATURE_C_PORT_ENABLE:
            return IsSet ? NULL : Packet->RH_ClearFeaturePortEnableChange;

        case FEATURE_C_PORT_SUSPEND:
            return IsSet ? NULL : Packet->RH_ClearFeaturePortSuspendChange;

        case FEATURE_C_PORT_OVER_CURRENT:
            return IsSet ? NULL : Packet->RH_ClearFeaturePortOvercurrentChange;

        case FEATURE_C_PORT_RESET:
            return IsSet ? NULL : Packet->RH_ClearFeaturePortResetChange;

        default:
            return NULL;
    }
}

static
BOOLEAN
USBPORT_IsPortNumberValid(
    _In_ PUSBPORT_RH_DESCRIPTORS Descriptors,
    _In_ USHORT Port)
{
    return Port != 0 && Port <= Descriptors->Descriptor.bNumberOfPorts;
}

static
BOOLEAN
USBPORT_ChangePortFeature(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_RH_DESCRIPTORS Descriptors,
    _In_ PUSB_DEFAULT_PIPE_SETUP_PACKET SetupPacket)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_REGISTRATION_PACKET Packet = &FdoExtension->MiniPortInterface->Packet;
    BOOLEAN IsSet = SetupPacket->bRequest == USB_REQUEST_SET_FEATURE;
    USHORT Feature = SetupPacket->wValue.W;
    PHCI_RH_SET_FEATURE_PORT_ENABLE Function = USBPORT_FindPortFunction(Packet, IsSet, Feature);
    MPSTATUS Status;
    KIRQL OldIrql;

    if (!Function || !USBPORT_IsPortNumberValid(Descriptors, SetupPacket->wIndex.W))
        return FALSE;

    /* A device that is not fast enough for this controller comes up at one of its companions */
    if (IsSet && Feature == FEATURE_PORT_POWER && (Packet->MiniPortFlags & USB_MINIPORT_FLAGS_USB2))
        USBPORT_PowerCompanionPorts(FdoDevice);

    OldIrql = USBPORT_LockRootHub(FdoExtension);
    Status = Function(FdoExtension->MiniPortExt, SetupPacket->wIndex.W);
    USBPORT_UnlockRootHub(FdoExtension, OldIrql);

    return Status == MP_STATUS_SUCCESS;
}

static
BOOLEAN
USBPORT_ClearHubFeature(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _In_ USHORT Feature)
{
    MPSTATUS Status;
    KIRQL OldIrql;

    if (Feature == FEATURE_C_HUB_LOCAL_POWER)
        return TRUE;

    if (Feature != FEATURE_C_HUB_OVER_CURRENT)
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
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _In_ PUSBPORT_RH_DESCRIPTORS Descriptors,
    _In_ PUSB_DEFAULT_PIPE_SETUP_PACKET SetupPacket,
    _Out_writes_bytes_(*Length) PVOID Buffer,
    _Inout_ PULONG Length)
{
    PUSBPORT_REGISTRATION_PACKET Packet = &FdoExtension->MiniPortInterface->Packet;
    BOOLEAN IsPort = SetupPacket->bmRequestType.Recipient == USBPORT_RECIPIENT_PORT;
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
    _In_ PUSBPORT_RH_DESCRIPTORS Descriptors,
    _In_ PUSB_DEFAULT_PIPE_SETUP_PACKET SetupPacket,
    _Inout_updates_bytes_(*Length) PVOID Buffer,
    _Inout_ PULONG Length)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    BOOLEAN IsPort = SetupPacket->bmRequestType.Recipient == USBPORT_RECIPIENT_PORT;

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
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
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
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _Inout_ PUSBPORT_RHDEVICE_EXTENSION PdoExtension,
    _In_ PUSB_DEFAULT_PIPE_SETUP_PACKET SetupPacket,
    _Inout_updates_bytes_(*Length) PVOID Buffer,
    _Inout_ PULONG Length)
{
    PUSBPORT_RH_DESCRIPTORS Descriptors = PdoExtension->RootHubDescriptors;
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
            if (IsRead || SetupPacket->wLength || (Value && Value != Descriptors->ConfigDescriptor.bConfigurationValue))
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
    PUSBPORT_DEVICE_EXTENSION FdoExtension = Transfer->FdoDevice->DeviceExtension;
    PUSBPORT_RHDEVICE_EXTENSION PdoExtension = USBPORT_GetRootHubExtension(FdoExtension);
    PUSBPORT_RH_DESCRIPTORS Descriptors = PdoExtension->RootHubDescriptors;
    ULONG Length = Transfer->TransferParameters.TransferBufferLength;
    PVOID Buffer = USBPORT_GetRootHubBuffer(Transfer);
    BOOLEAN IsDone = FALSE;

    if (SetupPacket->bmRequestType.Type == BMREQUEST_STANDARD)
        IsDone = USBPORT_DoStandardRequest(FdoExtension, PdoExtension, SetupPacket, Buffer, &Length);
    else if (SetupPacket->bmRequestType.Type == BMREQUEST_CLASS)
        IsDone = USBPORT_DoClassRequest(Transfer->FdoDevice, Descriptors, SetupPacket, Buffer, &Length);

    if (!IsDone)
        return USBD_STATUS_STALL_PID;

    Transfer->CompletedTransferLen = Length;

    return USBD_STATUS_SUCCESS;
}
