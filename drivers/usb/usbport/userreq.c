/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What programs ask the host controller about itself and its bus
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"
#include "endpoint.h"
#include "roothub.h"

/* The version of the driver stack, Windows Vista and later have this one */
#define USBPORT_TRACKING_CODE 3

typedef
USB_USER_ERROR_CODE
USBPORT_USER_REQUEST(
    _In_ PDEVICE_OBJECT FdoDevice,
    _Inout_ PUSBUSER_REQUEST_HEADER Header);

/* TODO: tell the types of UHCI and OHCI controllers apart, and name those of USB 3 */
static
USB_CONTROLLER_FLAVOR
USBPORT_GetControllerFlavor(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension)
{
    if (FdoExtension->BaseClass != PCI_CLASS_SERIAL_BUS_CTLR || FdoExtension->SubClass != PCI_SUBCLASS_SB_USB)
        return USB_HcGeneric;

    switch (FdoExtension->ProgIf)
    {
        case PCI_INTERFACE_USB_ID_UHCI:
            return UHCI_Generic;

        case PCI_INTERFACE_USB_ID_OHCI:
            return OHCI_Generic;

        case PCI_INTERFACE_USB_ID_EHCI:
            return EHCI_Generic;

        default:
            return USB_HcGeneric;
    }
}

static
USB_USER_ERROR_CODE
USBPORT_DescribeController(
    _In_ PDEVICE_OBJECT FdoDevice,
    _Inout_ PUSBUSER_REQUEST_HEADER Header)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_RHDEVICE_EXTENSION PdoExtension = USBPORT_GetRootHubExtension(FdoExtension);
    PUSB_CONTROLLER_INFO_0 Information = &((PUSBUSER_CONTROLLER_INFO_0)Header)->Info0;
    USBPORT_HUB_CHARACTERISTICS Characteristics;
    KIRQL OldIrql;

    RtlZeroMemory(Information, sizeof(*Information));
    Information->PciVendorId = FdoExtension->VendorID;
    Information->PciDeviceId = FdoExtension->DeviceID;
    Information->PciRevision = FdoExtension->RevisionID;
    Information->ControllerFlavor = USBPORT_GetControllerFlavor(FdoExtension);

    if (FdoExtension->Flags & USBPORT_FLAG_SELECTIVE_SUSPEND)
        Information->HcFeatureFlags |= USB_HC_FEATURE_FLAG_SEL_SUSPEND;

    if (FdoExtension->Flags & USBPORT_FLAG_LEGACY_SUPPORT)
        Information->HcFeatureFlags |= USB_HC_FEATURE_LEGACY_BIOS;

    /* The root hub can be stopped at any time, its descriptors are freed then */
    OldIrql = USBPORT_LockRootHub(FdoExtension);
    if (PdoExtension && PdoExtension->RootHubDescriptors)
    {
        Information->NumberOfRootPorts = PdoExtension->RootHubDescriptors->Descriptor.bNumberOfPorts;

        Characteristics.AsUSHORT = PdoExtension->RootHubDescriptors->Descriptor.wHubCharacteristics;
        if (Characteristics.Usb20HubCharacteristics.PowerControlMode &&
            !Characteristics.Usb20HubCharacteristics.NoPowerSwitching)
        {
            Information->HcFeatureFlags |= USB_HC_FEATURE_FLAG_PORT_POWER_SWITCHING;
        }
    }
    USBPORT_UnlockRootHub(FdoExtension, OldIrql);

    return UsbUserSuccess;
}

/*
 * Behind the header is the length of the name with its terminator, then the name. ActualBufferLength tells how long the
 * buffer has to be.
 */
static
USB_USER_ERROR_CODE
USBPORT_GetControllerKey(
    _In_ PDEVICE_OBJECT FdoDevice,
    _Inout_ PUSBUSER_REQUEST_HEADER Header)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSB_UNICODE_NAME Name = &((PUSBUSER_CONTROLLER_UNICODE_NAME)Header)->UnicodeName;
    ULONG Length = Header->RequestBufferLength - sizeof(USBUSER_CONTROLLER_UNICODE_NAME);
    ULONG KeyLength = 0;
    NTSTATUS Status;

    RtlZeroMemory(Name, sizeof(*Name) + Length);

    Status = IoGetDeviceProperty(
        FdoExtension->CommonExtension.LowerPdoDevice, DevicePropertyDriverKeyName, Length, Name->String, &KeyLength);

    Header->ActualBufferLength = sizeof(USBUSER_CONTROLLER_UNICODE_NAME) + KeyLength;

    if (NT_SUCCESS(Status))
    {
        Name->Length = KeyLength + sizeof(UNICODE_NULL);
        return UsbUserSuccess;
    }

    return Status == STATUS_BUFFER_TOO_SMALL ? UsbUserBufferTooSmall : UsbUserInvalidParameter;
}

/* A name that does not fit is cut. A controller without a root hub has an empty one */
static
USB_USER_ERROR_CODE
USBPORT_GetRootHubName(
    _In_ PDEVICE_OBJECT FdoDevice,
    _Inout_ PUSBUSER_REQUEST_HEADER Header)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSB_UNICODE_NAME Name = &((PUSBUSER_CONTROLLER_UNICODE_NAME)Header)->UnicodeName;
    ULONG Length = Header->RequestBufferLength - sizeof(USBUSER_CONTROLLER_UNICODE_NAME);
    USB_USER_ERROR_CODE Code = UsbUserSuccess;
    UNICODE_STRING HubName;

    RtlZeroMemory(Name, sizeof(*Name) + Length);

    if (!FdoExtension->RootHubPdo)
        return UsbUserSuccess;

    if (!NT_SUCCESS(USBPORT_GetSymbolicName(FdoExtension->RootHubPdo, &HubName)))
        return UsbUserInvalidParameter;

    Header->ActualBufferLength = sizeof(USBUSER_CONTROLLER_UNICODE_NAME) + HubName.Length;
    RtlCopyMemory(Name->String, HubName.Buffer, min(HubName.Length, Length));

    if (HubName.Length > Length)
        Code = UsbUserBufferTooSmall;
    else
        Name->Length = HubName.Length + sizeof(UNICODE_NULL);

    RtlFreeUnicodeString(&HubName);

    return Code;
}

static
ULONG
USBPORT_CountDevices(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension)
{
    PLIST_ENTRY Entry;
    ULONG Count = 0;
    KIRQL OldIrql;

    KeAcquireSpinLock(&FdoExtension->DeviceHandleSpinLock, &OldIrql);

    for (Entry = FdoExtension->DeviceHandleList.Flink; Entry != &FdoExtension->DeviceHandleList; Entry = Entry->Flink)
    {
        if (!(CONTAINING_RECORD(Entry, USBPORT_DEVICE_HANDLE, DeviceHandleLink)->Flags & DEVICE_HANDLE_FLAG_REMOVED))
            Count++;
    }

    KeReleaseSpinLock(&FdoExtension->DeviceHandleSpinLock, OldIrql);

    return Count;
}

static
VOID
USBPORT_AddBandwidth(
    _Inout_ PUSB_BANDWIDTH_INFO Information,
    _In_ PUSBPORT_ENDPOINT_PROPERTIES Properties,
    _In_ ULONG BusTime)
{
    if (Properties->TransferType == USBPORT_TRANSFER_TYPE_ISOCHRONOUS)
    {
        Information->AllocedIso += BusTime;
        return;
    }

    /* The period of a high speed endpoint counts microframes, it goes to the value with the same number */
    switch (Properties->Period)
    {
        case 1:
            Information->AllocedInterrupt_1ms += BusTime;
            break;

        case 2:
            Information->AllocedInterrupt_2ms += BusTime;
            break;

        case 4:
            Information->AllocedInterrupt_4ms += BusTime;
            break;

        case 8:
            Information->AllocedInterrupt_8ms += BusTime;
            break;

        case 16:
            Information->AllocedInterrupt_16ms += BusTime;
            break;

        case 32:
            Information->AllocedInterrupt_32ms += BusTime;
            break;
    }
}

/* All values but the first two are bits in 32 ms, that is the longest period of an endpoint in the schedule */
static
USB_USER_ERROR_CODE
USBPORT_DescribeBandwidth(
    _In_ PDEVICE_OBJECT FdoDevice,
    _Inout_ PUSBUSER_REQUEST_HEADER Header)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    BOOLEAN IsUsb2 = (FdoExtension->MiniPortInterface->Packet.MiniPortFlags & USB_MINIPORT_FLAGS_USB2) != 0;
    PUSB_BANDWIDTH_INFO Information = &((PUSBUSER_BANDWIDTH_INFO_REQUEST)Header)->BandwidthInformation;
    ULONG Frames = RTL_NUMBER_OF(FdoExtension->Bandwidth);
    ULONG Intervals = IsUsb2 ? Frames * USB2_MICROFRAMES : Frames;
    PUSBPORT_ENDPOINT_PROPERTIES Properties;
    PUSBPORT_ENDPOINT Endpoint;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    RtlZeroMemory(Information, sizeof(*Information));
    Information->DeviceCount = USBPORT_CountDevices(FdoExtension);
    Information->TotalBusBandwidth = FdoExtension->TotalBusBandwidth;
    Information->Total32secBandwidth = FdoExtension->TotalBusBandwidth * Frames;

    /* USB 2.0, 5.5.4: what periodic transfers have to leave to the others in a microframe or a frame */
    Information->AllocedBulkAndControl = FdoExtension->TotalBusBandwidth / (IsUsb2 ? 5 : 10) * Frames;

    KeAcquireSpinLock(&FdoExtension->EndpointListSpinLock, &OldIrql);

    for (Entry = FdoExtension->EndpointList.Flink; Entry != &FdoExtension->EndpointList; Entry = Entry->Flink)
    {
        Endpoint = CONTAINING_RECORD(Entry, USBPORT_ENDPOINT, EndpointLink);
        Properties = &Endpoint->EndpointProperties;

        if (USBPORT_ReservesBandwidth(Endpoint) && Properties->Period)
            USBPORT_AddBandwidth(Information, Properties, Properties->UsbBandwidth * (Intervals / Properties->Period));
    }

    KeReleaseSpinLock(&FdoExtension->EndpointListSpinLock, OldIrql);

    return UsbUserSuccess;
}

static
WDMUSB_POWER_STATE
USBPORT_NameSystemState(
    _In_ SYSTEM_POWER_STATE State)
{
    return State <= PowerSystemShutdown ? WdmUsbPowerSystemUnspecified + State : WdmUsbPowerNotMapped;
}

static
WDMUSB_POWER_STATE
USBPORT_NameDeviceState(
    _In_ DEVICE_POWER_STATE State)
{
    return State <= PowerDeviceD3 ? WdmUsbPowerDeviceUnspecified + State : WdmUsbPowerNotMapped;
}

/* The caller names the state of the system that it asks about. The last two values are for a system that sleeps */
static
USB_USER_ERROR_CODE
USBPORT_DescribePower(
    _In_ PDEVICE_OBJECT FdoDevice,
    _Inout_ PUSBUSER_REQUEST_HEADER Header)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_RHDEVICE_EXTENSION PdoExtension = USBPORT_GetRootHubExtension(FdoExtension);
    PUSB_POWER_INFO Information = &((PUSBUSER_POWER_INFO_REQUEST)Header)->PowerInformation;
    PDEVICE_CAPABILITIES Controller = &FdoExtension->Capabilities;
    PDEVICE_CAPABILITIES RootHub;
    DEVICE_POWER_STATE DeviceState;
    ULONG SystemState;

    if (!PdoExtension || !(PdoExtension->CommonExtension.PnpStateFlags & USBPORT_PNP_STATE_STARTED))
        return UsbUserDeviceNotStarted;

    RootHub = &PdoExtension->Capabilities;

    Information->HcDeviceWake = USBPORT_NameDeviceState(Controller->DeviceWake);
    Information->HcSystemWake = USBPORT_NameSystemState(Controller->SystemWake);
    Information->RhDeviceWake = USBPORT_NameDeviceState(RootHub->DeviceWake);
    Information->RhSystemWake = USBPORT_NameSystemState(RootHub->SystemWake);
    /* TODO: remember the last sleep state of the system */
    Information->LastSystemSleepState = WdmUsbPowerSystemUnspecified;
    Information->CanWakeup = FALSE;
    Information->IsPowered = FALSE;

    SystemState = Information->SystemState - WdmUsbPowerSystemUnspecified;
    if (SystemState < PowerSystemWorking || SystemState > PowerSystemHibernate)
        return UsbUserSuccess;

    DeviceState = Controller->DeviceState[SystemState];
    Information->HcDevicePowerState = USBPORT_NameDeviceState(DeviceState);
    Information->RhDevicePowerState = USBPORT_NameDeviceState(RootHub->DeviceState[SystemState]);

    if (SystemState != PowerSystemWorking && DeviceState != PowerDeviceUnspecified)
    {
        Information->CanWakeup = SystemState <= (ULONG)Controller->SystemWake;
        Information->IsPowered = Information->CanWakeup || DeviceState != PowerDeviceD3;
    }

    return UsbUserSuccess;
}

static
USB_USER_ERROR_CODE
USBPORT_DescribeDriver(
    _In_ PDEVICE_OBJECT FdoDevice,
    _Inout_ PUSBUSER_REQUEST_HEADER Header)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    BOOLEAN IsUsb2 = (FdoExtension->MiniPortInterface->Packet.MiniPortFlags & USB_MINIPORT_FLAGS_USB2) != 0;
    PUSB_DRIVER_VERSION_PARAMETERS Version = &((PUSBUSER_GET_DRIVER_VERSION)Header)->Parameters;

    RtlZeroMemory(Version, sizeof(*Version));
    Version->DriverTrackingCode = USBPORT_TRACKING_CODE;
    Version->USBDI_Version = USBDI_VERSION;
    Version->USBUSER_Version = USBUSER_VERSION;
#if DBG
    Version->CheckedPortDriver = TRUE;
#endif
    Version->USB_Version = IsUsb2 ? 0x0200 : 0x0110;

    return UsbUserSuccess;
}

static
USB_USER_ERROR_CODE
USBPORT_DescribeStatistics(
    _In_ PDEVICE_OBJECT FdoDevice,
    _Inout_ PUSBUSER_REQUEST_HEADER Header)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_RHDEVICE_EXTENSION PdoExtension = USBPORT_GetRootHubExtension(FdoExtension);
    PUSB_BUS_STATISTICS_0 Statistics = &((PUSBUSER_BUS_STATISTICS_0_REQUEST)Header)->BusStatistics0;
    LARGE_INTEGER SystemTime;
    ULONG CurrentFrame;

    KeQuerySystemTime(&SystemTime);
    if (!USBPORT_GetCurrentFrame(FdoExtension, &CurrentFrame))
        CurrentFrame = 0;

    /* TODO: count the bytes of each transfer type, the interrupts, the resets and what the worker does */
    RtlZeroMemory(Statistics, sizeof(*Statistics));
    Statistics->DeviceCount = USBPORT_CountDevices(FdoExtension);
    Statistics->CurrentSystemTime = SystemTime;
    Statistics->CurrentUsbFrame = CurrentFrame;
    Statistics->RootHubDevicePowerState = PowerDeviceD3;

    if (PdoExtension && (PdoExtension->CommonExtension.PnpStateFlags & USBPORT_PNP_STATE_STARTED))
    {
        Statistics->RootHubEnabled = TRUE;
        Statistics->RootHubDevicePowerState = (UCHAR)PdoExtension->CommonExtension.DevicePowerState;
    }

    return UsbUserSuccess;
}

/* TODO: pass requests through to the miniport, and those that test a root port or send one packet */
static
const struct
{
    ULONG Request;
    ULONG Length;
    USBPORT_USER_REQUEST *Handler;
} USBPORT_UserRequests[] =
{
    { USBUSER_GET_CONTROLLER_INFO_0, sizeof(USBUSER_CONTROLLER_INFO_0), USBPORT_DescribeController },
    { USBUSER_GET_CONTROLLER_DRIVER_KEY, sizeof(USBUSER_CONTROLLER_UNICODE_NAME), USBPORT_GetControllerKey },
    { USBUSER_GET_POWER_STATE_MAP, sizeof(USBUSER_POWER_INFO_REQUEST), USBPORT_DescribePower },
    { USBUSER_GET_BANDWIDTH_INFORMATION, sizeof(USBUSER_BANDWIDTH_INFO_REQUEST), USBPORT_DescribeBandwidth },
    { USBUSER_GET_BUS_STATISTICS_0, sizeof(USBUSER_BUS_STATISTICS_0_REQUEST), USBPORT_DescribeStatistics },
    { USBUSER_GET_ROOTHUB_SYMBOLIC_NAME, sizeof(USBUSER_CONTROLLER_UNICODE_NAME), USBPORT_GetRootHubName },
    { USBUSER_GET_USB_DRIVER_VERSION, sizeof(USBUSER_GET_DRIVER_VERSION), USBPORT_DescribeDriver },
};

/* RequestBufferLength is right, the buffer has at least a header */
static
VOID
USBPORT_AnswerUserRequest(
    _In_ PDEVICE_OBJECT FdoDevice,
    _Inout_ PUSBUSER_REQUEST_HEADER Header)
{
    ULONG i;

    Header->ActualBufferLength = sizeof(*Header);

    for (i = 0; i < RTL_NUMBER_OF(USBPORT_UserRequests); i++)
    {
        if (USBPORT_UserRequests[i].Request != Header->UsbUserRequest)
            continue;

        Header->ActualBufferLength = USBPORT_UserRequests[i].Length;
        if (Header->RequestBufferLength < USBPORT_UserRequests[i].Length)
            Header->UsbUserStatusCode = UsbUserBufferTooSmall;
        else
            Header->UsbUserStatusCode = USBPORT_UserRequests[i].Handler(FdoDevice, Header);

        return;
    }

    Header->UsbUserStatusCode = UsbUserInvalidRequestCode;
}

/* A program gets the status code only when the IRP succeeds, so that a request that fails is a success for the IRP */
NTSTATUS
USBPORT_HandleUserRequest(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PIRP Irp,
    _Out_ PULONG_PTR Information)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    PUSBUSER_REQUEST_HEADER Header = Irp->AssociatedIrp.SystemBuffer;
    ULONG Length = IoStack->Parameters.DeviceIoControl.OutputBufferLength;

    *Information = 0;

    if (IoStack->Parameters.DeviceIoControl.InputBufferLength != Length)
        return STATUS_INVALID_PARAMETER;

    if (Length < sizeof(*Header))
        return STATUS_BUFFER_TOO_SMALL;

    if (Header->RequestBufferLength == Length)
    {
        USBPORT_AnswerUserRequest(FdoDevice, Header);
    }
    else
    {
        Header->UsbUserStatusCode = UsbUserInvalidHeaderParameter;
        Header->ActualBufferLength = sizeof(*Header);
    }

    *Information = min(Length, Header->ActualBufferLength);

    return STATUS_SUCCESS;
}

/*
 * The control codes that are older than the user requests and return one of the two names. A caller whose buffer is too
 * small gets the length that is needed and an empty name.
 */
NTSTATUS
USBPORT_GetLegacyName(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PIRP Irp,
    _In_ ULONG UserRequest,
    _Out_ PULONG_PTR Information)
{
    ULONG OutputLength = IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.OutputBufferLength;
    PUSB_UNICODE_NAME Output = Irp->AssociatedIrp.SystemBuffer;
    ULONG Length = sizeof(USBUSER_CONTROLLER_UNICODE_NAME);
    PUSBUSER_CONTROLLER_UNICODE_NAME Request;
    USB_USER_ERROR_CODE Code;

    *Information = 0;

    if (OutputLength < sizeof(*Output))
        return STATUS_BUFFER_TOO_SMALL;

    for (;;)
    {
        Request = ExAllocatePoolWithTag(PagedPool, Length, USB_PORT_TAG);
        if (!Request)
            return STATUS_INSUFFICIENT_RESOURCES;

        RtlZeroMemory(Request, Length);
        Request->Header.UsbUserRequest = UserRequest;
        Request->Header.RequestBufferLength = Length;
        USBPORT_AnswerUserRequest(FdoDevice, &Request->Header);

        Code = Request->Header.UsbUserStatusCode;
        if (Code != UsbUserBufferTooSmall)
            break;

        Length = Request->Header.ActualBufferLength;
        ExFreePoolWithTag(Request, USB_PORT_TAG);
    }

    if (Code == UsbUserSuccess)
    {
        Length = FIELD_OFFSET(USB_UNICODE_NAME, String) + Request->UnicodeName.Length;
        *Information = Length;

        if (OutputLength < Length)
        {
            Output->String[0] = UNICODE_NULL;
            *Information = sizeof(*Output);
        }
        else
        {
            RtlCopyMemory(Output->String, Request->UnicodeName.String, Request->UnicodeName.Length);
        }

        Output->Length = Length;
    }

    ExFreePoolWithTag(Request, USB_PORT_TAG);

    return Code == UsbUserSuccess ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL;
}
