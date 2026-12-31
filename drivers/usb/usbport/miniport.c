/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Miniport drivers and the controllers that they are loaded for
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"

/* Guards the list of miniports and those of the started controllers */
KSPIN_LOCK USBPORT_SpinLock;

/* The miniports import this driver, so its DriverEntry does not run */
static LIST_ENTRY USBPORT_MiniPortDrivers = {&USBPORT_MiniPortDrivers, &USBPORT_MiniPortDrivers};

static
PUSBPORT_MINIPORT_INTERFACE
USBPORT_FindMiniPort(
    _In_ PDRIVER_OBJECT DriverObject)
{
    PUSBPORT_MINIPORT_INTERFACE Found = NULL;
    PUSBPORT_MINIPORT_INTERFACE MiniPortInterface;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    KeAcquireSpinLock(&USBPORT_SpinLock, &OldIrql);

    for (Entry = USBPORT_MiniPortDrivers.Flink; Entry != &USBPORT_MiniPortDrivers; Entry = Entry->Flink)
    {
        MiniPortInterface = CONTAINING_RECORD(Entry, USBPORT_MINIPORT_INTERFACE, DriverLink);
        if (MiniPortInterface->DriverObject == DriverObject)
            Found = MiniPortInterface;
    }

    KeReleaseSpinLock(&USBPORT_SpinLock, OldIrql);

    return Found;
}

static
NTSTATUS
USBPORT_CreateControllerDevice(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ SIZE_T ExtensionLength,
    _Outptr_ PDEVICE_OBJECT *FdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension;
    UNICODE_STRING DeviceName;
    WCHAR NameBuffer[32];
    NTSTATUS Status;
    ULONG Number = 0;

    if (ExtensionLength > MAXULONG)
        return STATUS_INTEGER_OVERFLOW;

    do
    {
        RtlStringCbPrintfW(NameBuffer, sizeof(NameBuffer), L"\\Device\\USBFDO-%u", Number++);
        RtlInitUnicodeString(&DeviceName, NameBuffer);

        Status = IoCreateDevice(DriverObject,
                                (ULONG)ExtensionLength,
                                &DeviceName,
                                FILE_DEVICE_CONTROLLER,
                                FILE_DEVICE_SECURE_OPEN,
                                FALSE,
                                FdoDevice);
    } while (Status == STATUS_OBJECT_NAME_COLLISION);

    if (NT_SUCCESS(Status))
    {
        FdoExtension = (*FdoDevice)->DeviceExtension;
        FdoExtension->FdoNameNumber = Number - 1;
    }

    return Status;
}

static
VOID
USBPORT_InitializeControllerExtension(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PDEVICE_OBJECT PdoDevice,
    _In_ PUSBPORT_MINIPORT_INTERFACE MiniPortInterface)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;

    FdoExtension->CommonExtension.SelfDevice = FdoDevice;
    FdoExtension->CommonExtension.LowerPdoDevice = PdoDevice;
    FdoExtension->CommonExtension.DevicePowerState = PowerDeviceD3;

    /* Until the resources name the bus, a controller is taken for a PCI one */
    FdoExtension->BusInterfaceType = PCIBus;

    FdoExtension->MiniPortInterface = MiniPortInterface;
    FdoExtension->MiniPortExt = FdoExtension + 1;

    if (MiniPortInterface->Packet.MiniPortFlags & USB_MINIPORT_FLAGS_USB2)
    {
        FdoExtension->Usb2Extension = (PUSB2_HC_EXTENSION)((PUCHAR)FdoExtension->MiniPortExt +
                                                           MiniPortInterface->Packet.MiniPortExtensionSize);
        USB2_InitController(FdoExtension->Usb2Extension);
    }

    KeInitializeSemaphore(&FdoExtension->DeviceSemaphore, 1, 1);
    USBPORT_InitializeAsyncCallbacks(FdoExtension);

    InitializeListHead(&FdoExtension->EndpointList);
    InitializeListHead(&FdoExtension->DoneTransferList);
    InitializeListHead(&FdoExtension->WorkerList);
    InitializeListHead(&FdoExtension->EpStateChangeList);
    InitializeListHead(&FdoExtension->MapTransferList);
    InitializeListHead(&FdoExtension->DeviceHandleList);
    InitializeListHead(&FdoExtension->IdleIrpList);
    InitializeListHead(&FdoExtension->BadRequestList);
    InitializeListHead(&FdoExtension->EndpointClosedList);
    InitializeListHead(&FdoExtension->Aux.TransportRegistrationList);
    InitializeListHead(&FdoExtension->Aux.TimeSyncTrackingList);
    FdoExtension->Aux.NextTimeSyncId = 1;
}

static
NTSTATUS
NTAPI
USBPORT_AddDevice(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PDEVICE_OBJECT PdoDevice)
{
    PUSBPORT_MINIPORT_INTERFACE MiniPortInterface;
    PUSBPORT_DEVICE_EXTENSION FdoExtension;
    PDEVICE_OBJECT LowerDevice;
    PDEVICE_OBJECT FdoDevice;
    SIZE_T ExtensionLength;
    NTSTATUS Status;

    MiniPortInterface = USBPORT_FindMiniPort(DriverObject);
    if (!MiniPortInterface)
        return STATUS_UNSUCCESSFUL;

    ExtensionLength = sizeof(USBPORT_DEVICE_EXTENSION) + sizeof(USB2_HC_EXTENSION) +
                      MiniPortInterface->Packet.MiniPortExtensionSize;

    Status = USBPORT_CreateControllerDevice(DriverObject, ExtensionLength, &FdoDevice);
    if (!NT_SUCCESS(Status))
        return Status;

    USBPORT_InitializeControllerExtension(FdoDevice, PdoDevice, MiniPortInterface);

    LowerDevice = IoAttachDeviceToDeviceStack(FdoDevice, PdoDevice);
    if (!LowerDevice)
    {
        IoDeleteDevice(FdoDevice);
        return STATUS_UNSUCCESSFUL;
    }

    FdoExtension = FdoDevice->DeviceExtension;
    FdoExtension->CommonExtension.LowerDevice = LowerDevice;

    /* Power requests make the thread wait, so they have to come at PASSIVE_LEVEL */
    FdoDevice->Flags |= DO_POWER_PAGABLE | (LowerDevice->Flags & (DO_BUFFERED_IO | DO_DIRECT_IO | DO_POWER_INRUSH));
    FdoDevice->Flags &= ~DO_DEVICE_INITIALIZING;

    return STATUS_SUCCESS;
}

static
VOID
NTAPI
USBPORT_Unload(
    _In_ PDRIVER_OBJECT DriverObject)
{
    PUSBPORT_MINIPORT_INTERFACE MiniPortInterface;
    KIRQL OldIrql;

    MiniPortInterface = USBPORT_FindMiniPort(DriverObject);
    if (!MiniPortInterface)
        KeBugCheckEx(BUGCODE_USB_DRIVER, USBPORT_BUGCODE_INTERNAL_ERROR, 0, 0, 0);

    if (MiniPortInterface->DriverUnload)
        MiniPortInterface->DriverUnload(DriverObject);

    KeAcquireSpinLock(&USBPORT_SpinLock, &OldIrql);
    RemoveEntryList(&MiniPortInterface->DriverLink);
    KeReleaseSpinLock(&USBPORT_SpinLock, OldIrql);

    ExFreePoolWithTag(MiniPortInterface, USB_PORT_TAG);
}

static
VOID
USBPORT_SetServices(
    _Inout_ PUSBPORT_REGISTRATION_PACKET Packet)
{
    Packet->UsbPortDbgPrint = USBPORT_DbgPrint;
    Packet->UsbPortTestDebugBreak = USBPORT_TestDebugBreak;
    Packet->UsbPortAssertFailure = USBPORT_AssertFailure;
    Packet->UsbPortGetMiniportRegistryKeyValue = USBPORT_GetMiniportRegistryKeyValue;
    Packet->UsbPortInvalidateRootHub = USBPORT_InvalidateRootHub;
    Packet->UsbPortInvalidateEndpoint = USBPORT_InvalidateEndpoint;
    Packet->UsbPortCompleteTransfer = USBPORT_MiniportCompleteTransfer;
    Packet->UsbPortCompleteIsoTransfer = USBPORT_CompleteIsoTransfer;
    Packet->UsbPortLogEntry = USBPORT_LogEntry;
    Packet->UsbPortGetMappedVirtualAddress = USBPORT_GetMappedVirtualAddress;
    Packet->UsbPortRequestAsyncCallback = USBPORT_RequestAsyncCallback;
    Packet->UsbPortReadWriteConfigSpace = USBPORT_ReadWriteConfigSpace;
    Packet->UsbPortWait = USBPORT_Wait;
    Packet->UsbPortInvalidateController = USBPORT_InvalidateController;
    Packet->UsbPortBugCheck = USBPORT_BugCheck;
    Packet->UsbPortNotifyDoubleBuffer = USBPORT_NotifyDoubleBuffer;
}

static
VOID
USBPORT_SetDispatchRoutines(
    _Inout_ PDRIVER_OBJECT DriverObject)
{
    DriverObject->DriverExtension->AddDevice = USBPORT_AddDevice;
    DriverObject->DriverUnload = USBPORT_Unload;
    DriverObject->MajorFunction[IRP_MJ_CREATE] = USBPORT_Dispatch;
    DriverObject->MajorFunction[IRP_MJ_CLOSE] = USBPORT_Dispatch;
    DriverObject->MajorFunction[IRP_MJ_DEVICE_CONTROL] = USBPORT_Dispatch;
    DriverObject->MajorFunction[IRP_MJ_INTERNAL_DEVICE_CONTROL] = USBPORT_Dispatch;
    DriverObject->MajorFunction[IRP_MJ_PNP] = USBPORT_Dispatch;
    DriverObject->MajorFunction[IRP_MJ_POWER] = USBPORT_Dispatch;
    DriverObject->MajorFunction[IRP_MJ_SYSTEM_CONTROL] = USBPORT_Dispatch;
}

ULONG
NTAPI
USBPORT_GetHciMn(VOID)
{
    return USBPORT_HCI_MN;
}

/* The miniport calls this from its DriverEntry, with its own routines in Packet, and gets those of this driver */
NTSTATUS
NTAPI
USBPORT_RegisterUSBPortDriver(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ ULONG Version,
    _Inout_ PUSBPORT_REGISTRATION_PACKET Packet)
{
    PUSBPORT_MINIPORT_INTERFACE MiniPortInterface;
    SIZE_T PacketLength = sizeof(*Packet);

    if (Version < USB10_MINIPORT_INTERFACE_VERSION)
        return STATUS_UNSUCCESSFUL;

    /* The packet of the first version ends earlier */
    if (Version < USB20_MINIPORT_INTERFACE_VERSION)
        PacketLength = FIELD_OFFSET(USBPORT_REGISTRATION_PACKET, RH_ChirpRootPort);

    MiniPortInterface = ExAllocatePoolWithTag(NonPagedPool, sizeof(*MiniPortInterface), USB_PORT_TAG);
    if (!MiniPortInterface)
        return STATUS_INSUFFICIENT_RESOURCES;

    USBPORT_SetServices(Packet);

    RtlZeroMemory(MiniPortInterface, sizeof(*MiniPortInterface));
    RtlCopyMemory(&MiniPortInterface->Packet, Packet, PacketLength);
    MiniPortInterface->DriverObject = DriverObject;
    MiniPortInterface->DriverUnload = DriverObject->DriverUnload;
    MiniPortInterface->Version = Version;

    USBPORT_SetDispatchRoutines(DriverObject);

    ExInterlockedInsertTailList(&USBPORT_MiniPortDrivers, &MiniPortInterface->DriverLink, &USBPORT_SpinLock);

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    UNREFERENCED_PARAMETER(DriverObject);
    UNREFERENCED_PARAMETER(RegistryPath);

    return STATUS_SUCCESS;
}
