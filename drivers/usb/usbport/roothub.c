/*
 * PROJECT:     ReactOS USB Port Driver
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     USBPort root hub implementation
 * COPYRIGHT:   Copyright 2017 Vadim Galyant <vgal@rambler.ru>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"
#include "roothub.h"

#define USBPORT_ROOT_HUB_CONFIGURATION 0x23
#define USBPORT_ROOT_HUB_INTERVAL      0x0A

/* Milliseconds after which the ports of the controller, and those of its companions as well, have power */
#define USBPORT_OWN_POWER_TIME 10
#define USBPORT_ALL_POWER_TIME 100

static
VOID
USBPORT_InitializeDeviceDescriptor(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _Out_ PUSB_DEVICE_DESCRIPTOR Descriptor)
{
    BOOLEAN IsUsb2 = (FdoExtension->MiniPortInterface->Packet.MiniPortFlags & USB_MINIPORT_FLAGS_USB2) != 0;

    RtlZeroMemory(Descriptor, sizeof(*Descriptor));
    Descriptor->bLength = sizeof(*Descriptor);
    Descriptor->bDescriptorType = USB_DEVICE_DESCRIPTOR_TYPE;
    /* TODO: the root hub of a USB 3.0 controller is one of USB 1.0, usbhub.sys treats it so */
    Descriptor->bcdUSB = IsUsb2 ? 0x0200 : 0x0100;
    Descriptor->bDeviceClass = USB_DEVICE_CLASS_HUB;
    Descriptor->bDeviceSubClass = 1;
    Descriptor->bMaxPacketSize0 = IsUsb2 ? 64 : 8;
    Descriptor->idVendor = FdoExtension->VendorID;
    Descriptor->idProduct = FdoExtension->DeviceID;
    Descriptor->bcdDevice = FdoExtension->RevisionID;
    Descriptor->bNumConfigurations = 1;
}

/* One interface with the status change endpoint, which the client gets as one block */
static
VOID
USBPORT_InitializeConfigurationDescriptor(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _In_ ULONG NumberOfPorts,
    _Out_ PUSBPORT_RH_DESCRIPTORS Descriptors)
{
    PUSB_CONFIGURATION_DESCRIPTOR Configuration = &Descriptors->ConfigDescriptor;
    PUSB_INTERFACE_DESCRIPTOR Interface = &Descriptors->InterfaceDescriptor;
    PUSB_ENDPOINT_DESCRIPTOR Endpoint = &Descriptors->EndPointDescriptor;

    RtlZeroMemory(Configuration, sizeof(*Configuration));
    Configuration->bLength = sizeof(*Configuration);
    Configuration->bDescriptorType = USB_CONFIGURATION_DESCRIPTOR_TYPE;
    Configuration->wTotalLength = sizeof(*Configuration) + sizeof(*Interface) + sizeof(*Endpoint);
    Configuration->bNumInterfaces = 1;
    Configuration->bConfigurationValue = USBPORT_ROOT_HUB_CONFIGURATION;
    Configuration->bmAttributes = USB_CONFIG_SELF_POWERED;

    RtlZeroMemory(Interface, sizeof(*Interface));
    Interface->bLength = sizeof(*Interface);
    Interface->bDescriptorType = USB_INTERFACE_DESCRIPTOR_TYPE;
    Interface->bNumEndpoints = 1;
    Interface->bInterfaceClass = USB_DEVICE_CLASS_HUB;
    Interface->bInterfaceSubClass = 1;
    if (FdoExtension->UsbPortResources.Reserved & USBPORT_RES_INTEGRATED_TT)
        Interface->bInterfaceProtocol = 1;

    Endpoint->bLength = sizeof(*Endpoint);
    Endpoint->bDescriptorType = USB_ENDPOINT_DESCRIPTOR_TYPE;
    Endpoint->bEndpointAddress = USB_ENDPOINT_DIRECTION_MASK | 1;
    Endpoint->bmAttributes = USB_ENDPOINT_TYPE_INTERRUPT;
    Endpoint->wMaxPacketSize = (USHORT)USBPORT_GetPortMapLength(NumberOfPorts);
    Endpoint->bInterval = USBPORT_ROOT_HUB_INTERVAL;
}

/* Two maps with a bit for each port end the descriptor: no device is fixed to its port, all power control bits are 1 */
static
VOID
USBPORT_InitializeHubDescriptor(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _In_ const USBPORT_ROOT_HUB_DATA *HubData,
    _Out_ PUSB_HUB_DESCRIPTOR Descriptor)
{
    BOOLEAN IsUsb3 = FdoExtension->MiniPortInterface->Packet.MiniPortVersion == USB_MINIPORT_VERSION_XHCI;
    ULONG MapLength = USBPORT_GetPortMapLength(HubData->NumberOfPorts);

    Descriptor->bDescriptorLength = (UCHAR)(FIELD_OFFSET(USB_HUB_DESCRIPTOR, bRemoveAndPowerMask) + 2 * MapLength);
    Descriptor->bDescriptorType = IsUsb3 ? USB_30_HUB_DESCRIPTOR_TYPE : USB_20_HUB_DESCRIPTOR_TYPE;
    Descriptor->bNumberOfPorts = (UCHAR)HubData->NumberOfPorts;
    Descriptor->wHubCharacteristics = HubData->HubCharacteristics.AsUSHORT;
    Descriptor->bPowerOnToPowerGood = (UCHAR)HubData->PowerOnToPowerGood;
    Descriptor->bHubControlCurrent = (UCHAR)HubData->HubControlCurrent;
    RtlZeroMemory(Descriptor->bRemoveAndPowerMask, MapLength);
    RtlFillMemory(&Descriptor->bRemoveAndPowerMask[MapLength], MapLength, 0xFF);
}

static
PUSBPORT_RH_DESCRIPTORS
USBPORT_CreateRootHubDescriptors(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _In_ const USBPORT_ROOT_HUB_DATA *HubData)
{
    PUSBPORT_RH_DESCRIPTORS Descriptors;
    SIZE_T Length;

    Length = FIELD_OFFSET(USBPORT_RH_DESCRIPTORS, Descriptor) + FIELD_OFFSET(USB_HUB_DESCRIPTOR, bRemoveAndPowerMask) +
             2 * USBPORT_GetPortMapLength(HubData->NumberOfPorts);

    Descriptors = ExAllocatePoolWithTag(NonPagedPool, Length, USB_PORT_TAG);
    if (!Descriptors)
        return NULL;

    USBPORT_InitializeDeviceDescriptor(FdoExtension, &Descriptors->DeviceDescriptor);
    USBPORT_InitializeConfigurationDescriptor(FdoExtension, HubData->NumberOfPorts, Descriptors);
    USBPORT_InitializeHubDescriptor(FdoExtension, HubData, &Descriptors->Descriptor);

    return Descriptors;
}

/* A program can ask for the number of ports at any time and reads the descriptors under the lock */
VOID
USBPORT_FreeRootHubDescriptors(
    _Inout_ PUSBPORT_RHDEVICE_EXTENSION PdoExtension)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = PdoExtension->FdoDevice->DeviceExtension;
    PUSBPORT_RH_DESCRIPTORS Descriptors;
    KIRQL OldIrql;

    OldIrql = USBPORT_LockRootHub(FdoExtension);
    Descriptors = PdoExtension->RootHubDescriptors;
    PdoExtension->RootHubDescriptors = NULL;
    USBPORT_UnlockRootHub(FdoExtension, OldIrql);

    if (Descriptors)
        ExFreePoolWithTag(Descriptors, USB_PORT_TAG);
}

static
VOID
USBPORT_InitializeRootHubHandle(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _In_ PUSBPORT_RH_DESCRIPTORS Descriptors,
    _Out_ PUSBPORT_DEVICE_HANDLE DeviceHandle)
{
    BOOLEAN IsUsb2 = (FdoExtension->MiniPortInterface->Packet.MiniPortFlags & USB_MINIPORT_FLAGS_USB2) != 0;
    PUSB_ENDPOINT_DESCRIPTOR Endpoint = &DeviceHandle->PipeHandle.EndpointDescriptor;

    RtlZeroMemory(DeviceHandle, sizeof(*DeviceHandle));
    InitializeListHead(&DeviceHandle->PipeHandleList);
    InitializeListHead(&DeviceHandle->TtList);
    DeviceHandle->IsRootHub = TRUE;
    DeviceHandle->Flags = DEVICE_HANDLE_FLAG_ROOTHUB;
    DeviceHandle->DeviceSpeed = IsUsb2 ? UsbHighSpeed : UsbFullSpeed;
    DeviceHandle->DeviceDescriptor = Descriptors->DeviceDescriptor;

    DeviceHandle->PipeHandle.Flags = PIPE_HANDLE_FLAG_CLOSED;
    Endpoint->bLength = sizeof(*Endpoint);
    Endpoint->bDescriptorType = USB_ENDPOINT_DESCRIPTOR_TYPE;
    Endpoint->wMaxPacketSize = 64;
}

NTSTATUS
NTAPI
USBPORT_RootHubCreateDevice(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PDEVICE_OBJECT PdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_RHDEVICE_EXTENSION PdoExtension = PdoDevice->DeviceExtension;
    PUSBPORT_DEVICE_HANDLE DeviceHandle = &PdoExtension->DeviceHandle;
    PUSBPORT_RH_DESCRIPTORS Descriptors;
    USBPORT_ROOT_HUB_DATA HubData;
    NTSTATUS Status;

    RtlZeroMemory(&HubData, sizeof(HubData));
    FdoExtension->MiniPortInterface->Packet.RH_GetRootHubData(FdoExtension->MiniPortExt, &HubData);

    if (!HubData.NumberOfPorts)
        return STATUS_UNSUCCESSFUL;

    Descriptors = USBPORT_CreateRootHubDescriptors(FdoExtension, &HubData);
    if (!Descriptors)
        return STATUS_INSUFFICIENT_RESOURCES;

    USBPORT_InitializeRootHubHandle(FdoExtension, Descriptors, DeviceHandle);
    PdoExtension->RootHubDescriptors = Descriptors;
    PdoExtension->ConfigurationValue = 0;
    USBPORT_AddDeviceHandle(FdoDevice, DeviceHandle);

    Status = USBPORT_OpenPipe(FdoDevice, DeviceHandle, &DeviceHandle->PipeHandle, NULL);

    if (NT_SUCCESS(Status) && (FdoExtension->UsbPortResources.Reserved & USBPORT_RES_INTEGRATED_TT))
        Status = USBPORT_InitializeRootHubTts(FdoDevice, DeviceHandle, HubData.NumberOfPorts);

    if (!NT_SUCCESS(Status))
    {
        USBPORT_RemoveDevice(FdoDevice, DeviceHandle, 0);
        USBPORT_FreeRootHubDescriptors(PdoExtension);
    }

    return Status;
}

/* A controller that has not started yet, or is suspended, has no registers to write to */
static
VOID
USBPORT_PowerAllPorts(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension)
{
    PUSBPORT_REGISTRATION_PACKET Packet = &FdoExtension->MiniPortInterface->Packet;
    USBPORT_ROOT_HUB_DATA HubData;
    KIRQL OldIrql;
    USHORT Port;

    RtlZeroMemory(&HubData, sizeof(HubData));

    OldIrql = USBPORT_LockRootHub(FdoExtension);

    if (USBPORT_ArePortsReachable(FdoExtension))
        Packet->RH_GetRootHubData(FdoExtension->MiniPortExt, &HubData);

    for (Port = 1; Port <= HubData.NumberOfPorts; Port++)
        Packet->RH_SetFeaturePortPower(FdoExtension->MiniPortExt, Port);

    USBPORT_UnlockRootHub(FdoExtension, OldIrql);
}

VOID
USBPORT_PowerCompanionPorts(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PDEVICE_RELATIONS Companions = USBPORT_FindCompanionControllers(FdoDevice, TRUE, TRUE);
    ULONG i;

    if (!Companions)
        return;

    for (i = 0; i < Companions->Count; i++)
    {
        USBPORT_PowerAllPorts(Companions->Objects[i]->DeviceExtension);
        ObDereferenceObject(Companions->Objects[i]);
    }

    ExFreePoolWithTag(Companions, USB_PORT_TAG);
}

/* Before a root hub starts, every device is either at a port of this controller or at one of a companion */
VOID
NTAPI
USBPORT_RootHubPowerAndChirpAllCcPorts(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_REGISTRATION_PACKET Packet = &FdoExtension->MiniPortInterface->Packet;
    USBPORT_ROOT_HUB_DATA HubData;
    USHORT Port;

    USBPORT_PowerAllPorts(FdoExtension);
    USBPORT_Wait(FdoDevice, USBPORT_OWN_POWER_TIME);

    USBPORT_PowerCompanionPorts(FdoDevice);
    USBPORT_Wait(FdoDevice, USBPORT_ALL_POWER_TIME);

    /* The registration packet of an older miniport ends before this function */
    if (FdoExtension->MiniPortInterface->Version < USB20_MINIPORT_INTERFACE_VERSION)
        return;

    RtlZeroMemory(&HubData, sizeof(HubData));
    Packet->RH_GetRootHubData(FdoExtension->MiniPortExt, &HubData);

    /* The miniport waits in this function, so no lock is held */
    for (Port = 1; Port <= HubData.NumberOfPorts; Port++)
        Packet->RH_ChirpRootPort(FdoExtension->MiniPortExt, Port);
}
