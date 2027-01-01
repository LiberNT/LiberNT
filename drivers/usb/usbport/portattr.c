/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the firmware, the registry and the miniport know about the ports of the root hub
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"
#include "roothub.h"
#include <acpiioct.h>

/* The registry values PortAttr01, PortAttr02 ... and CompanionHub01, CompanionHub02 ... */
#define USBPORT_PORT_VALUE_LENGTH 16

/* ACPI 6.5, 9.14: the connector types of _UPC that matter here */
#define USBPORT_UPC_MINI_AB            0x01
#define USBPORT_UPC_USB3_MICRO_B       0x05
#define USBPORT_UPC_USB3_MICRO_AB      0x06
#define USBPORT_UPC_TYPEC_USB2         0x08
#define USBPORT_UPC_TYPEC_SWITCH       0x09
#define USBPORT_UPC_TYPEC_NO_SWITCH    0x0A
#define USBPORT_UPC_PROPRIETARY        0xFF

/* The capabilities of a type C connector, the third value of _UPC */
#define USBPORT_UPC_TYPEC_RETIMER_MASK 0x00000003
#define USBPORT_UPC_TYPEC_PCIE         0x00000004
#define USBPORT_UPC_TYPEC_DISPLAY      0x00000008
#define USBPORT_UPC_TYPEC_USB4         0x00000010
#define USBPORT_UPC_TYPEC_TBT3         0x00000020

/* ACPI 6.5, 6.1.8: bit 64 of _PLD tells whether the user can see the connector */
#define USBPORT_PLD_VISIBLE_BYTE       8
#define USBPORT_PLD_VISIBLE            0x01

typedef struct _USBPORT_ACPI_REQUEST
{
    ACPI_EVAL_INPUT_BUFFER_EX Input;
    union
    {
        ACPI_EVAL_OUTPUT_BUFFER Output;
        UCHAR Space[256];
    };
} USBPORT_ACPI_REQUEST, *PUSBPORT_ACPI_REQUEST;

static
NTSTATUS
USBPORT_CallAcpi(
    _In_ PDEVICE_OBJECT AcpiDevice,
    _In_ ULONG IoControlCode,
    _In_reads_bytes_(InputLength) PVOID Input,
    _In_ ULONG InputLength,
    _Out_writes_bytes_(OutputLength) PVOID Output,
    _In_ ULONG OutputLength)
{
    IO_STATUS_BLOCK IoStatus = { 0 };
    NTSTATUS Status;
    KEVENT Done;
    PIRP Irp;

    KeInitializeEvent(&Done, SynchronizationEvent, FALSE);

    Irp = IoBuildDeviceIoControlRequest(
        IoControlCode, AcpiDevice, Input, InputLength, Output, OutputLength, FALSE, &Done, &IoStatus);
    if (!Irp)
        return STATUS_INSUFFICIENT_RESOURCES;

    Status = IoCallDriver(AcpiDevice, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Done, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }

    return Status;
}

/* The elements of a package that a method returns are the arguments of the output */
static
BOOLEAN
USBPORT_EvaluateAcpi(
    _In_ PDEVICE_OBJECT AcpiDevice,
    _Inout_ PUSBPORT_ACPI_REQUEST Request,
    _In_ PCSTR Object,
    _In_ PCSTR Method)
{
    RtlZeroMemory(Request, sizeof(*Request));
    Request->Input.Signature = ACPI_EVAL_INPUT_BUFFER_SIGNATURE_EX;

    if (!NT_SUCCESS(RtlStringCbPrintfA(Request->Input.MethodName,
                                       sizeof(Request->Input.MethodName),
                                       "%s.%s",
                                       Object,
                                       Method)))
    {
        return FALSE;
    }

    return NT_SUCCESS(USBPORT_CallAcpi(AcpiDevice,
                                       IOCTL_ACPI_EVAL_METHOD_EX,
                                       &Request->Input,
                                       sizeof(Request->Input),
                                       Request->Space,
                                       sizeof(Request->Space)));
}

/* Returns the next argument, or NULL behind the last one */
static
PACPI_METHOD_ARGUMENT
USBPORT_NextAcpiArgument(
    _In_ PUSBPORT_ACPI_REQUEST Request,
    _In_opt_ PACPI_METHOD_ARGUMENT Argument)
{
    ULONG Length = min(Request->Output.Length, sizeof(Request->Space));
    ULONG Offset;

    Argument = Argument ? ACPI_METHOD_NEXT_ARGUMENT(Argument) : Request->Output.Argument;
    Offset = (ULONG)((PUCHAR)Argument - Request->Space);

    if (Length < sizeof(ACPI_METHOD_ARGUMENT) ||
        Offset > Length - sizeof(ACPI_METHOD_ARGUMENT) ||
        ACPI_METHOD_ARGUMENT_LENGTH_FROM_ARGUMENT(Argument) > Length - Offset)
    {
        return NULL;
    }

    return Argument;
}

/* Returns how many of the values are there */
static
ULONG
USBPORT_GetAcpiIntegers(
    _In_ PUSBPORT_ACPI_REQUEST Request,
    _Out_writes_to_(Count, return) PULONG Values,
    _In_ ULONG Count)
{
    PACPI_METHOD_ARGUMENT Argument = NULL;
    ULONG i;

    for (i = 0; i < min(Count, Request->Output.Count); i++)
    {
        Argument = USBPORT_NextAcpiArgument(Request, Argument);
        if (!Argument || Argument->Type != ACPI_METHOD_ARGUMENT_INTEGER)
            break;

        Values[i] = Argument->Argument;
    }

    return i;
}

static
BOOLEAN
USBPORT_GetAcpiAddress(
    _In_ PDEVICE_OBJECT AcpiDevice,
    _Inout_ PUSBPORT_ACPI_REQUEST Request,
    _In_ PCSTR Object,
    _Out_ PULONG Address)
{
    return USBPORT_EvaluateAcpi(AcpiDevice, Request, Object, "_ADR") &&
           USBPORT_GetAcpiIntegers(Request, Address, 1) == 1;
}

static
ULONG
USBPORT_GetTypeCAttributes(
    _In_ ULONG Capabilities)
{
    ULONG Attributes = USB_PORTATTR_TYPEC_CONNECTOR;

    if (Capabilities & USBPORT_UPC_TYPEC_PCIE)
        Attributes |= USB_PORTATTR_TYPEC_PCIE_TUNNELING;
    if (Capabilities & USBPORT_UPC_TYPEC_DISPLAY)
        Attributes |= USB_PORTATTR_TYPEC_DP_ALT_MODE;
    if (Capabilities & USBPORT_UPC_TYPEC_USB4)
        Attributes |= USB_PORTATTR_TYPEC_USB4_CAPABLE;
    if (Capabilities & USBPORT_UPC_TYPEC_TBT3)
        Attributes |= USB_PORTATTR_TYPEC_TBT3_CAPABLE;

    return Attributes | (Capabilities & USBPORT_UPC_TYPEC_RETIMER_MASK) << USB_PORTATTR_TYPEC_RETIMER_SHIFT;
}

/* _UPC has the values: can a device be connected, type of the connector, capabilities, reserved */
static
ULONG
USBPORT_GetConnectorAttributes(
    _In_ PDEVICE_OBJECT AcpiDevice,
    _Inout_ PUSBPORT_ACPI_REQUEST Request,
    _In_ PCSTR Port)
{
    ULONG Values[3] = { 0 };
    ULONG Attributes = 0;
    PACPI_METHOD_ARGUMENT Location;

    if (!USBPORT_EvaluateAcpi(AcpiDevice, Request, Port, "_UPC") || USBPORT_GetAcpiIntegers(Request, Values, 3) < 2)
        return 0;

    if (!Values[0])
        Attributes |= USB_PORTATTR_NO_CONNECTOR;

    switch (Values[1])
    {
        case USBPORT_UPC_MINI_AB:
        case USBPORT_UPC_USB3_MICRO_B:
        case USBPORT_UPC_USB3_MICRO_AB:
            Attributes |= USB_PORTATTR_MINI_CONNECTOR;
            break;

        case USBPORT_UPC_TYPEC_USB2:
        case USBPORT_UPC_TYPEC_SWITCH:
        case USBPORT_UPC_TYPEC_NO_SWITCH:
            Attributes |= USBPORT_GetTypeCAttributes(Values[2]);
            break;

        case USBPORT_UPC_PROPRIETARY:
            Attributes |= USB_PORTATTR_OEM_CONNECTOR;
            break;
    }

    /* A connector inside of the case is none for the user */
    if (USBPORT_EvaluateAcpi(AcpiDevice, Request, Port, "_PLD"))
    {
        Location = Request->Output.Count ? USBPORT_NextAcpiArgument(Request, NULL) : NULL;
        if (Location &&
            Location->Type == ACPI_METHOD_ARGUMENT_BUFFER &&
            Location->DataLength > USBPORT_PLD_VISIBLE_BYTE &&
            !(Location->Data[USBPORT_PLD_VISIBLE_BYTE] & USBPORT_PLD_VISIBLE))
        {
            Attributes |= USB_PORTATTR_NO_CONNECTOR;
        }
    }

    return Attributes;
}

/* The caller frees the list. It has full paths, the controller comes first and an object before what is below it */
static
PACPI_ENUM_CHILDREN_OUTPUT_BUFFER
USBPORT_ListAcpiObjects(
    _In_ PDEVICE_OBJECT AcpiDevice)
{
    ACPI_ENUM_CHILDREN_INPUT_BUFFER Input = { ACPI_ENUM_CHILDREN_INPUT_BUFFER_SIGNATURE, ENUM_CHILDREN_MULTILEVEL };
    PACPI_ENUM_CHILDREN_OUTPUT_BUFFER List = NULL;
    NTSTATUS Status = STATUS_BUFFER_OVERFLOW;
    ULONG Length = PAGE_SIZE;
    ULONG Try;

    for (Try = 0; Try < 2 && Status == STATUS_BUFFER_OVERFLOW; Try++)
    {
        List = ExAllocatePoolWithTag(PagedPool, Length, USB_PORT_TAG);
        if (!List)
            return NULL;

        Status = USBPORT_CallAcpi(AcpiDevice, IOCTL_ACPI_ENUM_CHILDREN, &Input, sizeof(Input), List, Length);
        if (NT_SUCCESS(Status))
            return List;

        /* The number is the length that the list needs */
        if (Status == STATUS_BUFFER_OVERFLOW)
            Length = List->NumberOfChildren;

        ExFreePoolWithTag(List, USB_PORT_TAG);
    }

    return NULL;
}

/* A name that begins with an underscore is a method or a value, not a device */
static
BOOLEAN
USBPORT_IsAcpiChild(
    _In_ PCSTR Parent,
    _In_ PCSTR Name)
{
    SIZE_T Length = strlen(Parent);

    return !strncmp(Name, Parent, Length) &&
           Name[Length] == '.' &&
           Name[Length + 1] != '_' &&
           !strchr(&Name[Length + 1], '.');
}

/*
 * The controller has a child with the address 0, the root hub, and the children of that are the ports, with the number
 * of the port as their address. What is below a port belongs to another hub.
 */
static
VOID
USBPORT_AddFirmwareAttributes(
    _In_ PUSBPORT_CONTROLLER FdoExtension,
    _Inout_ PUSB_EXTHUB_INFORMATION_0 Information)
{
    PDEVICE_OBJECT AcpiDevice = FdoExtension->CommonExtension.LowerDevice;
    PACPI_ENUM_CHILDREN_OUTPUT_BUFFER List;
    PUSBPORT_ACPI_REQUEST Request;
    PACPI_ENUM_CHILD Object;
    PCSTR RootHub = NULL;
    ULONG Address;
    ULONG i;

    List = USBPORT_ListAcpiObjects(AcpiDevice);
    if (!List)
        return;

    Request = ExAllocatePoolWithTag(PagedPool, sizeof(*Request), USB_PORT_TAG);
    if (Request)
    {
        for (i = 0, Object = List->Children;
             i < List->NumberOfChildren;
             i++, Object = ACPI_ENUM_CHILD_NEXT(Object))
        {
            if (!USBPORT_IsAcpiChild(RootHub ? RootHub : List->Children[0].Name, Object->Name) ||
                !USBPORT_GetAcpiAddress(AcpiDevice, Request, Object->Name, &Address))
            {
                continue;
            }

            if (!RootHub)
            {
                if (Address == 0)
                    RootHub = Object->Name;
            }
            else if (Address != 0 && Address <= Information->NumberOfPorts)
            {
                Information->Port[Address - 1].PortAttributes |=
                    USBPORT_GetConnectorAttributes(AcpiDevice, Request, Object->Name);
            }
        }

        ExFreePoolWithTag(Request, USB_PORT_TAG);
    }

    ExFreePoolWithTag(List, USB_PORT_TAG);
}

/* The value of the port, or PortAttrX for all ports without one */
static
ULONG
USBPORT_GetRegistryAttributes(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ USHORT Port)
{
    PUSBPORT_CONTROLLER FdoExtension = FdoDevice->DeviceExtension;
    PDEVICE_OBJECT ControllerPdo = FdoExtension->CommonExtension.LowerPdoDevice;
    WCHAR Name[USBPORT_PORT_VALUE_LENGTH];
    ULONG Attributes = 0;

    if (!NT_SUCCESS(RtlStringCbPrintfW(Name, sizeof(Name), L"PortAttr%02u", Port)) ||
        !NT_SUCCESS(USBPORT_GetRegistryKeyValueFullInfo(
            FdoDevice, ControllerPdo, FALSE, Name, sizeof(Name), &Attributes, sizeof(Attributes))))
    {
        USBPORT_GetRegistryKeyValueFullInfo(
            FdoDevice, ControllerPdo, FALSE, L"PortAttrX", sizeof(L"PortAttrX"), &Attributes, sizeof(Attributes));
    }

    return Attributes;
}

/* The hub driver reads the name of the companion's root hub from the key of this root hub */
static
VOID
USBPORT_StoreCompanionName(
    _In_ PDEVICE_OBJECT PdoDevice,
    _In_ USHORT Port,
    _In_ PDEVICE_OBJECT CompanionFdo)
{
    PDEVICE_OBJECT CompanionRootHub = ((PUSBPORT_CONTROLLER)CompanionFdo->DeviceExtension)->RootHubPdo;
    WCHAR ValueName[USBPORT_PORT_VALUE_LENGTH];
    UNICODE_STRING HubName;

    if (!CompanionRootHub || !NT_SUCCESS(USBPORT_GetSymbolicName(CompanionRootHub, &HubName)))
        return;

    if (NT_SUCCESS(RtlStringCbPrintfW(ValueName, sizeof(ValueName), L"CompanionHub%02u", Port)))
    {
        USBPORT_SetRegistryKeyValue(
            PdoDevice, FALSE, REG_SZ, ValueName, HubName.Buffer, HubName.Length + sizeof(UNICODE_NULL));
    }

    RtlFreeUnicodeString(&HubName);
}

/* The miniport of a USB 2 controller knows to which companion a port is wired, and which port it is there */
static
ULONG
USBPORT_GetCompanionAttributes(
    _In_ PDEVICE_OBJECT PdoDevice,
    _In_ PUSBPORT_CONTROLLER FdoExtension,
    _In_ USHORT Port,
    _In_opt_ PDEVICE_RELATIONS Companions)
{
    PUSBPORT_REGISTRATION_PACKET Packet = &FdoExtension->MiniPortInterface->Packet;
    USBPORT_COMPANION_PORT_INFO Companion;
    ULONG Index;
    ULONG Number;

    if (!Packet->QueryCompanionPortInfo ||
        !Packet->QueryCompanionPortInfo(FdoExtension->MiniPortExt, Port, &Companion))
    {
        return 0;
    }

    if (Companions && Companion.CompanionIndex && Companion.CompanionIndex <= Companions->Count)
        USBPORT_StoreCompanionName(PdoDevice, Port, Companions->Objects[Companion.CompanionIndex - 1]);

    Index = (ULONG)Companion.CompanionIndex << USB_PORTATTR_COMPANION_INDEX_SHIFT;
    Number = (ULONG)Companion.CompanionPortNumber << USB_PORTATTR_COMPANION_PORT_SHIFT;

    return (Index & USB_PORTATTR_COMPANION_INDEX_MASK) | (Number & USB_PORTATTR_COMPANION_PORT_MASK);
}

/* Only a USB 2 controller can hand a port over to its companion */
static
BOOLEAN
USBPORT_IsPortOwnedByCompanion(
    _In_ PUSBPORT_CONTROLLER FdoExtension,
    _In_ USHORT Port)
{
    USB_PORT_STATUS_AND_CHANGE PortStatus = { 0 };
    MPSTATUS Status = MP_STATUS_HW_ERROR;
    KIRQL OldIrql;

    OldIrql = USBPORT_LockRootHub(FdoExtension);
    if (USBPORT_ArePortsReachable(FdoExtension))
        Status = FdoExtension->MiniPortInterface->Packet.RH_GetPortStatus(FdoExtension->MiniPortExt, Port, &PortStatus);
    USBPORT_UnlockRootHub(FdoExtension, OldIrql);

    return Status == MP_STATUS_SUCCESS &&
           (PortStatus.PortStatus.Usb20PortStatus.Reserved1 & USB20_PORT_STATUS_RESERVED1_OWNED_BY_COMPANION);
}

static
ULONG
USBPORT_GetControllerAttributes(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ USHORT Port)
{
    PUSBPORT_CONTROLLER FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_REGISTRATION_PACKET Packet = &FdoExtension->MiniPortInterface->Packet;
    ULONG MiniportAttributes = 0;
    ULONG Attributes = 0;

    if (Packet->MiniPortFlags & USB_MINIPORT_FLAGS_USB2)
    {
        Attributes = USB_PORTATTR_SHARED_USB2;
        if (USBPORT_IsPortOwnedByCompanion(FdoExtension, Port))
            Attributes |= USB_PORTATTR_OWNED_BY_CC;
    }
    else if ((FdoExtension->Flags & USBPORT_HC_COMPANION) && USBPORT_FindUSB2Controller(FdoDevice))
    {
        Attributes = USB_PORTATTR_NO_OVERCURRENT_UI;
    }

    if (Packet->QueryPortAttributes &&
        Packet->QueryPortAttributes(FdoExtension->MiniPortExt, Port, &MiniportAttributes))
    {
        Attributes |= MiniportAttributes;
    }

    return Attributes;
}

VOID
USBPORT_DescribeRootHubPorts(
    _In_ PDEVICE_OBJECT PdoDevice,
    _Out_ PUSB_EXTHUB_INFORMATION_0 Information)
{
    PUSBPORT_ROOT_HUB PdoExtension = PdoDevice->DeviceExtension;
    PUSBPORT_CONTROLLER FdoExtension = PdoExtension->FdoDevice->DeviceExtension;
    PDEVICE_RELATIONS Companions = NULL;
    USHORT Port;
    ULONG i;

    RtlZeroMemory(Information, sizeof(*Information));
    Information->NumberOfPorts = PdoExtension->HubDescriptors->Hub.bNumberOfPorts;

    USBPORT_AddFirmwareAttributes(FdoExtension, Information);

    if (FdoExtension->MiniPortInterface->Packet.MiniPortFlags & USB_MINIPORT_FLAGS_USB2)
        Companions = USBPORT_FindCompanionControllers(PdoExtension->FdoDevice, TRUE, TRUE);

    for (Port = 1; Port <= Information->NumberOfPorts; Port++)
    {
        Information->Port[Port - 1].PhysicalPortNumber = Port;
        Information->Port[Port - 1].PortLabelNumber = Port - 1;
        Information->Port[Port - 1].PortAttributes |=
            USBPORT_GetControllerAttributes(PdoExtension->FdoDevice, Port) |
            USBPORT_GetRegistryAttributes(PdoExtension->FdoDevice, Port) |
            USBPORT_GetCompanionAttributes(PdoDevice, FdoExtension, Port, Companions);
    }

    if (!Companions)
        return;

    for (i = 0; i < Companions->Count; i++)
        ObDereferenceObject(Companions->Objects[i]);

    ExFreePoolWithTag(Companions, USB_PORT_TAG);
}
