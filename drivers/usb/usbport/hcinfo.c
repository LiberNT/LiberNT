/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What a host controller is, where it is and what the registry says about it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"

/* In bits for each ms, for a high speed bus */
#define USBPORT_USB2_BUS_BANDWIDTH 448000

static
NTSTATUS
USBPORT_QueryBusInterface(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ const GUID *InterfaceType,
    _In_ USHORT Size,
    _Out_writes_bytes_(Size) PINTERFACE BusInterface)
{
    IO_STACK_LOCATION Request;

    RtlZeroMemory(BusInterface, Size);

    RtlZeroMemory(&Request, sizeof(Request));
    Request.MinorFunction = IRP_MN_QUERY_INTERFACE;
    Request.Parameters.QueryInterface.InterfaceType = InterfaceType;
    Request.Parameters.QueryInterface.Size = Size;
    Request.Parameters.QueryInterface.Version = 1;
    Request.Parameters.QueryInterface.Interface = BusInterface;

    return USBPORT_SendPnpRequest(FdoDevice, &Request);
}

/* A controller that the firmware describes is on no PCI bus and has no numbers, but it works */
VOID
USBPORT_IdentifyController(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PBUS_INTERFACE_STANDARD Bus = &FdoExtension->BusInterface;
    PCI_COMMON_CONFIG Config;
    ULONG Length = 0;

    PAGED_CODE();

    if (NT_SUCCESS(USBPORT_QueryBusInterface(FdoDevice, &GUID_BUS_INTERFACE_STANDARD, sizeof(*Bus), (PINTERFACE)Bus)))
        Length = Bus->GetBusData(Bus->Context, PCI_WHICHSPACE_CONFIG, &Config, 0, PCI_COMMON_HDR_LENGTH);

    if (Length != PCI_COMMON_HDR_LENGTH)
        RtlZeroMemory(&Config, sizeof(Config));

    FdoExtension->VendorID = Config.VendorID;
    FdoExtension->DeviceID = Config.DeviceID;
    FdoExtension->RevisionID = Config.RevisionID;
    FdoExtension->ProgIf = Config.ProgIf;
    FdoExtension->SubClass = Config.SubClass;
    FdoExtension->BaseClass = Config.BaseClass;
}

static
NTSTATUS
USBPORT_QueryCapabilities(
    _In_ PDEVICE_OBJECT LowerDevice,
    _Out_ PDEVICE_CAPABILITIES Capabilities)
{
    PIO_STACK_LOCATION Stack;
    NTSTATUS Status;
    PIRP Irp;

    RtlZeroMemory(Capabilities, sizeof(*Capabilities));
    Capabilities->Size = sizeof(*Capabilities);
    Capabilities->Version = 1;
    Capabilities->Address = MAXULONG;
    Capabilities->UINumber = MAXULONG;

    Irp = IoAllocateIrp((CCHAR)(LowerDevice->StackSize + 1), FALSE);
    if (!Irp)
        return STATUS_INSUFFICIENT_RESOURCES;

    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_PNP;
    Stack->MinorFunction = IRP_MN_QUERY_CAPABILITIES;
    Stack->Parameters.DeviceCapabilities.Capabilities = Capabilities;

    IoForwardIrpSynchronously(LowerDevice, Irp);
    Status = Irp->IoStatus.Status;
    IoFreeIrp(Irp);

    return Status;
}

NTSTATUS
USBPORT_LocateController(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PDEVICE_CAPABILITIES Capabilities = &FdoExtension->Capabilities;
    NTSTATUS Status;
    ULONG Length;

    PAGED_CODE();

    Status = USBPORT_QueryCapabilities(FdoExtension->CommonExtension.LowerDevice, Capabilities);
    if (!NT_SUCCESS(Status))
        return Status;

    /* The address on a PCI bus (DEVICE_CAPABILITIES documentation) */
    FdoExtension->PciDeviceNumber = Capabilities->Address >> 16;
    FdoExtension->PciFunctionNumber = Capabilities->Address & 0xFFFF;

    return IoGetDeviceProperty(FdoExtension->CommonExtension.LowerPdoDevice,
                               DevicePropertyBusNumber,
                               sizeof(FdoExtension->BusNumber),
                               &FdoExtension->BusNumber,
                               &Length);
}

/* A function of the same device that is a USB 2.0 controller takes the high speed devices of these ports */
static
BOOLEAN
USBPORT_HasUsb2Controller(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PCI_DEVICE_PRESENCE_PARAMETERS Parameters;
    PCI_DEVICE_PRESENT_INTERFACE Bus;
    BOOLEAN IsPresent = FALSE;

    if (!NT_SUCCESS(USBPORT_QueryBusInterface(FdoDevice, &GUID_PCI_DEVICE_PRESENT_INTERFACE, sizeof(Bus),
                                              (PINTERFACE)&Bus)))
    {
        return FALSE;
    }

    /* An older bus driver ends its interface before IsDevicePresentEx */
    if (Bus.Size >= sizeof(Bus))
    {
        RtlZeroMemory(&Parameters, sizeof(Parameters));
        Parameters.Size = sizeof(Parameters);
        Parameters.BaseClass = PCI_CLASS_SERIAL_BUS_CTLR;
        Parameters.SubClass = PCI_SUBCLASS_SB_USB;
        Parameters.ProgIf = PCI_INTERFACE_USB_ID_EHCI;
        Parameters.Flags = PCI_USE_LOCAL_BUS | PCI_USE_LOCAL_DEVICE | PCI_USE_CLASS_SUBCLASS | PCI_USE_PROGIF;
        IsPresent = Bus.IsDevicePresentEx(Bus.Context, &Parameters);
    }

    Bus.InterfaceDereference(Bus.Context);
    return IsPresent;
}

static
NTSTATUS
NTAPI
USBPORT_TakeOption(
    _In_ PWSTR ValueName,
    _In_ ULONG ValueType,
    _In_ PVOID ValueData,
    _In_ ULONG ValueLength,
    _In_opt_ PVOID Context,
    _In_ PVOID EntryContext)
{
    UNREFERENCED_PARAMETER(ValueName);
    UNREFERENCED_PARAMETER(Context);

    /* A value of another type is no reason to leave the next ones out */
    if (ValueType == REG_DWORD && ValueLength == sizeof(ULONG))
        *(PULONG)EntryContext = *(PULONG)ValueData;

    return STATUS_SUCCESS;
}

/* These are for all controllers of the system. TODO: ForceHcD3NoWakeArm */
static
VOID
USBPORT_ReadCommonOptions(
    _Out_ PULONG DisableSelectiveSuspend,
    _Out_ PULONG DisableCcDetect)
{
    RTL_QUERY_REGISTRY_TABLE Table[3];

    *DisableSelectiveSuspend = 0;
    *DisableCcDetect = 0;

    RtlZeroMemory(Table, sizeof(Table));
    Table[0].QueryRoutine = USBPORT_TakeOption;
    Table[0].Name = L"DisableSelectiveSuspend";
    Table[0].EntryContext = DisableSelectiveSuspend;
    Table[1].QueryRoutine = USBPORT_TakeOption;
    Table[1].Name = L"DisableCcDetect";
    Table[1].EntryContext = DisableCcDetect;

    RtlQueryRegistryValues(RTL_REGISTRY_SERVICES, L"usb", Table, NULL, NULL);
}

/* An option of this controller, in its driver key */
static
ULONG
USBPORT_ReadOption(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PCWSTR Name,
    _In_ ULONG NameLength,
    _In_ ULONG Default)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    ULONG Value;

    if (!NT_SUCCESS(USBPORT_GetRegistryKeyValueFullInfo(FdoDevice, FdoExtension->CommonExtension.LowerPdoDevice, TRUE,
                                                        Name, NameLength, &Value, sizeof(Value))))
    {
        return Default;
    }

    return Value;
}

/* TODO: CommonBuffer2GBLimit: common buffers below 2 GB for controllers that cannot reach more */
VOID
USBPORT_ReadOptions(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_REGISTRATION_PACKET Packet = &FdoExtension->MiniPortInterface->Packet;
    ULONG DisableSelectiveSuspend, DisableCcDetect, Bandwidth, i;
    ULONG Flags = 0;

    PAGED_CODE();

    USBPORT_ReadCommonOptions(&DisableSelectiveSuspend, &DisableCcDetect);

    if (!DisableSelectiveSuspend && !(Packet->MiniPortFlags & USB_MINIPORT_FLAGS_DISABLE_SS) &&
        !USBPORT_ReadOption(FdoDevice, L"HcDisableAllSelectiveSuspend", sizeof(L"HcDisableAllSelectiveSuspend"), 0))
    {
        Flags |= USBPORT_FLAG_SELECTIVE_SUSPEND;
    }

    if (Packet->MiniPortFlags & USB_MINIPORT_FLAGS_POLLING)
        Flags |= USBPORT_FLAG_HC_POLLING;

    if (Packet->MiniPortFlags & USB_MINIPORT_FLAGS_WAKE_SUPPORT)
        Flags |= USBPORT_FLAG_HC_WAKE_SUPPORT;

    if (!DisableCcDetect && FdoExtension->BaseClass == PCI_CLASS_SERIAL_BUS_CTLR &&
        FdoExtension->SubClass == PCI_SUBCLASS_SB_USB && FdoExtension->ProgIf < PCI_INTERFACE_USB_ID_EHCI &&
        USBPORT_HasUsb2Controller(FdoDevice))
    {
        Flags |= USBPORT_FLAG_COMPANION_HC;
    }

    InterlockedAnd((PLONG)&FdoExtension->Flags, ~(USBPORT_FLAG_SELECTIVE_SUSPEND | USBPORT_FLAG_HC_POLLING |
                                                 USBPORT_FLAG_HC_WAKE_SUPPORT | USBPORT_FLAG_COMPANION_HC));
    InterlockedOr((PLONG)&FdoExtension->Flags, Flags);

    Bandwidth = Packet->MiniPortBusBandwidth;
    if (Packet->MiniPortFlags & USB_MINIPORT_FLAGS_USB2)
        Bandwidth = USBPORT_USB2_BUS_BANDWIDTH;

    Bandwidth = USBPORT_ReadOption(FdoDevice, L"TotalBusBandwidth", sizeof(L"TotalBusBandwidth"), Bandwidth);
    FdoExtension->TotalBusBandwidth = Bandwidth;

    /* USB 1.1, 5.5.4 and 5.6.4: periodic transfers get no more than 90 % of a frame */
    for (i = 0; i < RTL_NUMBER_OF(FdoExtension->Bandwidth); i++)
        FdoExtension->Bandwidth[i] = Bandwidth - Bandwidth / 10;
}
