/*
 * PROJECT:     ReactOS USB Port Driver
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     USBPort I/O control functions
 * COPYRIGHT:   Copyright 2017 Vadim Galyant <vgal@rambler.ru>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"

static
NTSTATUS
USBPORT_CompleteControl(
    _In_ PIRP Irp,
    _In_ NTSTATUS Status,
    _In_ ULONG_PTR Information)
{
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Information;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);

    return Status;
}

/* Leaves out what is in front of the name, \??\ or \\. The caller frees the string when this has succeeded */
NTSTATUS
NTAPI
USBPORT_GetSymbolicName(
    _In_ PDEVICE_OBJECT PdoDevice,
    _Out_ PUNICODE_STRING SymbolicName)
{
    PUSBPORT_RHDEVICE_EXTENSION PdoExtension = PdoDevice->DeviceExtension;
    UNICODE_STRING Name = PdoExtension->CommonExtension.SymbolicLinkName;
    USHORT Length = Name.Length / sizeof(WCHAR);
    USHORT Prefix = 0;

    RtlInitUnicodeString(SymbolicName, NULL);

    if (!Name.Buffer)
        return STATUS_UNSUCCESSFUL;

    if (Length && Name.Buffer[0] == L'\\')
    {
        for (Prefix = 1; Prefix < Length && Name.Buffer[Prefix] != L'\\'; Prefix++)
            ;
        Prefix = min(Prefix + 1, Length);
    }

    Name.Buffer += Prefix;
    Name.Length = (Length - Prefix) * sizeof(WCHAR);
    Name.MaximumLength = Name.Length;

    if (!NT_SUCCESS(RtlDuplicateUnicodeString(RTL_DUPLICATE_UNICODE_STRING_NULL_TERMINATE, &Name, SymbolicName)))
    {
        RtlInitUnicodeString(SymbolicName, NULL);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
USBPORT_FdoDeviceControl(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PIRP Irp)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    ULONG_PTR Information = 0;
    NTSTATUS Status;

    switch (IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.IoControlCode)
    {
        case IOCTL_USB_DIAGNOSTIC_MODE_ON:
            InterlockedOr((PLONG)&FdoExtension->Flags, USBPORT_FLAG_DIAGNOSTIC_MODE);
            /* The root hub does not sleep while the bus is watched */
            if (FdoExtension->RootHubPdo)
                USBPORT_CompletePdoWaitWake(FdoDevice);
            Status = STATUS_SUCCESS;
            break;

        case IOCTL_USB_DIAGNOSTIC_MODE_OFF:
            InterlockedAnd((PLONG)&FdoExtension->Flags, ~USBPORT_FLAG_DIAGNOSTIC_MODE);
            Status = STATUS_SUCCESS;
            break;

        case IOCTL_USB_GET_ROOT_HUB_NAME:
            Status = USBPORT_GetLegacyName(FdoDevice, Irp, USBUSER_GET_ROOTHUB_SYMBOLIC_NAME, &Information);
            break;

        case IOCTL_GET_HCD_DRIVERKEY_NAME:
            Status = USBPORT_GetLegacyName(FdoDevice, Irp, USBUSER_GET_CONTROLLER_DRIVER_KEY, &Information);
            break;

        case IOCTL_USB_USER_REQUEST:
            Status = USBPORT_HandleUserRequest(FdoDevice, Irp, &Information);
            break;

        case IOCTL_USB_GET_TRANSPORT_CHARACTERISTICS:
        case IOCTL_USB_REGISTER_FOR_TRANSPORT_CHARACTERISTICS_CHANGE:
        case IOCTL_USB_NOTIFY_ON_TRANSPORT_CHARACTERISTICS_CHANGE:
        case IOCTL_USB_UNREGISTER_FOR_TRANSPORT_CHARACTERISTICS_CHANGE:
        case IOCTL_USB_GET_DEVICE_CHARACTERISTICS:
        case IOCTL_USB_START_TRACKING_FOR_TIME_SYNC:
        case IOCTL_USB_STOP_TRACKING_FOR_TIME_SYNC:
        case IOCTL_USB_GET_FRAME_NUMBER_AND_QPC_FOR_TIME_SYNC:
            Status = USBPORT_TransportDeviceControl(FdoDevice, Irp, &Information);
            if (Status == STATUS_PENDING)
                return Status;
            break;

        default:
            if (Irp->RequestorMode == KernelMode)
            {
                IoSkipCurrentIrpStackLocation(Irp);
                return IoCallDriver(FdoExtension->CommonExtension.LowerDevice, Irp);
            }

            /* TODO: pass those of programs on as well, once the PCI driver lets no program evaluate ACPI methods */
            Status = STATUS_INVALID_DEVICE_REQUEST;
            break;
    }

    return USBPORT_CompleteControl(Irp, Status, Information);
}

/* Drivers talk to the root hub */
NTSTATUS
NTAPI
USBPORT_FdoInternalDeviceControl(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PIRP Irp)
{
    UNREFERENCED_PARAMETER(FdoDevice);

    return USBPORT_CompleteControl(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
}

/* Programs talk to the hub driver above the root hub */
NTSTATUS
NTAPI
USBPORT_PdoDeviceControl(
    _In_ PDEVICE_OBJECT PdoDevice,
    _In_ PIRP Irp)
{
    UNREFERENCED_PARAMETER(PdoDevice);

    return USBPORT_CompleteControl(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
}

static
NTSTATUS
USBPORT_QueryUsbCapability(
    _In_ PDEVICE_OBJECT PdoDevice,
    _Inout_ PROS_USB_CAPABILITY_QUERY Query)
{
    PUSBPORT_RHDEVICE_EXTENSION PdoExtension = PdoDevice->DeviceExtension;
    PUSBPORT_DEVICE_EXTENSION FdoExtension = PdoExtension->FdoDevice->DeviceExtension;
    PUSBPORT_REGISTRATION_PACKET Packet = &FdoExtension->MiniPortInterface->Packet;
    MPSTATUS MpStatus = MP_STATUS_NOT_SUPPORTED;
    ULONG MaxStreams = 0;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (!Query || Query->Version != ROS_USB_CAPABILITY_QUERY_VERSION || Query->Size < sizeof(*Query))
        return STATUS_INVALID_PARAMETER;

    Query->ResultLength = 0;
    if (IsEqualGUID(&Query->CapabilityType, &GUID_USB_CAPABILITY_SELECTIVE_SUSPEND))
        return STATUS_SUCCESS;

    if (IsEqualGUID(&Query->CapabilityType, &GUID_USB_CAPABILITY_STATIC_STREAMS))
    {
        if (!Query->OutputBuffer || Query->OutputBufferLength < sizeof(USHORT))
            return STATUS_INVALID_PARAMETER;
        if ((Packet->MiniPortFlags & USB_MINIPORT_FLAGS_USB3) && Packet->ReopenEndpoint && Packet->PassThru)
        {
            KeAcquireSpinLock(&FdoExtension->MiniportSpinLock, &OldIrql);
            MpStatus = Packet->PassThru(FdoExtension->MiniPortExt, (PVOID)&GUID_ROS_USB_MINIPORT_MAX_STREAMS,
                                        sizeof(MaxStreams), &MaxStreams);
            KeReleaseSpinLock(&FdoExtension->MiniportSpinLock, OldIrql);
        }
        if (MpStatus != MP_STATUS_SUCCESS || MaxStreams == 0)
            return STATUS_NOT_SUPPORTED;
        *(PUSHORT)Query->OutputBuffer = (USHORT)min(MaxStreams, MAXUSHORT);
        Query->ResultLength = sizeof(USHORT);
        return STATUS_SUCCESS;
    }

    if (IsEqualGUID(&Query->CapabilityType, &GUID_USB_CAPABILITY_DEVICE_CONNECTION_HIGH_SPEED_COMPATIBLE) ||
        IsEqualGUID(&Query->CapabilityType, &GUID_USB_CAPABILITY_DEVICE_CONNECTION_SUPER_SPEED_COMPATIBLE))
    {
        return STATUS_NOT_SUPPORTED;
    }

    return STATUS_NOT_IMPLEMENTED;
}

/* A caller whose buffer is too small gets the length that is needed and an empty name */
static
NTSTATUS
USBPORT_GetHubName(
    _In_ PDEVICE_OBJECT PdoDevice,
    _In_ PIRP Irp,
    _Inout_ PULONG_PTR Information)
{
    ULONG Length = IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.OutputBufferLength;
    PUSB_HUB_NAME HubName = Irp->AssociatedIrp.SystemBuffer;
    UNICODE_STRING Name;
    NTSTATUS Status;

    if (Length < sizeof(*HubName))
        return STATUS_BUFFER_TOO_SMALL;

    Status = USBPORT_GetSymbolicName(PdoDevice, &Name);
    if (!NT_SUCCESS(Status))
        return Status;

    RtlZeroMemory(HubName, Length);
    HubName->ActualLength = sizeof(*HubName) + Name.Length;
    *Information = sizeof(*HubName);

    if (Length >= HubName->ActualLength)
    {
        RtlCopyMemory(HubName->HubName, Name.Buffer, Name.Length);
        *Information = HubName->ActualLength;
    }

    RtlFreeUnicodeString(&Name);

    return STATUS_SUCCESS;
}

/* The root hub is at the controller itself, the numbers of the ports on the way to it stay 0 */
static
VOID
USBPORT_GetTopologyAddress(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _Out_ PUSB_TOPOLOGY_ADDRESS Address)
{
    RtlZeroMemory(Address, sizeof(*Address));
    Address->PciBusNumber = FdoExtension->BusNumber;
    Address->PciDeviceNumber = FdoExtension->PciDeviceNumber;
    Address->PciFunctionNumber = FdoExtension->PciFunctionNumber;
}

NTSTATUS
NTAPI
USBPORT_PdoInternalDeviceControl(
    _In_ PDEVICE_OBJECT PdoDevice,
    _In_ PIRP Irp)
{
    PUSBPORT_RHDEVICE_EXTENSION PdoExtension = PdoDevice->DeviceExtension;
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    PVOID Argument = IoStack->Parameters.Others.Argument1;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG_PTR Information = 0;

    switch (IoStack->Parameters.DeviceIoControl.IoControlCode)
    {
        case IOCTL_INTERNAL_USB_SUBMIT_URB:
            return USBPORT_HandleSubmitURB(PdoDevice, Irp, URB_FROM_IRP(Irp));

        case IOCTL_INTERNAL_USB_SUBMIT_IDLE_NOTIFICATION:
            return USBPORT_IdleNotification(PdoDevice, Irp);

        case IOCTL_INTERNAL_USB_GET_HUB_COUNT:
            if (Argument)
                ++*(PULONG)Argument;
            break;

        case IOCTL_INTERNAL_USB_GET_ROOTHUB_PDO:
            if (Argument)
                *(PDEVICE_OBJECT *)Argument = PdoDevice;
            if (IoStack->Parameters.Others.Argument2)
                *(PDEVICE_OBJECT *)IoStack->Parameters.Others.Argument2 = PdoDevice;
            break;

        case IOCTL_INTERNAL_USB_GET_PORT_STATUS:
            if (Argument)
                *(PULONG)Argument = USBD_PORT_ENABLED | USBD_PORT_CONNECTED;
            else
                Status = STATUS_INVALID_PARAMETER;
            break;

        case IOCTL_INTERNAL_USB_GET_DEVICE_HANDLE:
            if (Argument)
                *(PUSB_DEVICE_HANDLE *)Argument = &PdoExtension->DeviceHandle;
            else
                Status = STATUS_INVALID_PARAMETER;
            break;

        case IOCTL_INTERNAL_USB_GET_TOPOLOGY_ADDRESS:
            if (Argument)
                USBPORT_GetTopologyAddress(PdoExtension->FdoDevice->DeviceExtension, Argument);
            else
                Status = STATUS_INVALID_PARAMETER;
            break;

        case IOCTL_INTERNAL_USB_GET_HUB_NAME:
            Status = USBPORT_GetHubName(PdoDevice, Irp, &Information);
            break;

        case IOCTL_INTERNAL_REACTOS_USB_GET_DUMP_INTERFACE:
            Status = USBPORT_GetDumpInterface(Argument);
            break;

        case IOCTL_INTERNAL_REACTOS_USB_GET_KEYBOARD_INTERFACE:
            Status = USBPORT_GetKeyboardInterface(Argument);
            break;

        case IOCTL_INTERNAL_REACTOS_USB_QUERY_CAPABILITY:
            Status = USBPORT_QueryUsbCapability(PdoDevice, Argument);
            break;

        /* TODO: reset the ports, record a failure, and hand out the device handle with a reference */
        default:
            Status = STATUS_INVALID_DEVICE_REQUEST;
            break;
    }

    return USBPORT_CompleteControl(Irp, Status, Information);
}
