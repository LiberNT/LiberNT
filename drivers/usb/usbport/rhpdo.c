/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The device object of the root hub
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"
#include "roothub.h"

/* It stays with the device object, so a root hub that is disabled and enabled again finds it */
static
PUSBPORT_ROOT_HUB_CALLBACK_DATA
USBPORT_CreateCallbackData(VOID)
{
    PUSBPORT_ROOT_HUB_CALLBACK_DATA CallbackData;

    CallbackData = ExAllocatePoolZero(NonPagedPool, sizeof(*CallbackData), USB_PORT_TAG);
    if (CallbackData)
    {
        CallbackData->RefCount = 1;
        KeInitializeSpinLock(&CallbackData->Lock);
    }

    return CallbackData;
}

static
NTSTATUS
USBPORT_CreateNamedDevice(
    _In_ PDRIVER_OBJECT DriverObject,
    _Out_ PDEVICE_OBJECT *PdoDevice)
{
    WCHAR Buffer[32];
    UNICODE_STRING Name;
    ULONG Number = 0;
    NTSTATUS Status;

    do
    {
        RtlStringCbPrintfW(Buffer, sizeof(Buffer), L"\\Device\\USBPDO-%lu", Number++);
        RtlInitUnicodeString(&Name, Buffer);
        Status = IoCreateDevice(DriverObject,
                                sizeof(USBPORT_RHDEVICE_EXTENSION),
                                &Name,
                                FILE_DEVICE_BUS_EXTENDER,
                                FILE_DEVICE_SECURE_OPEN,
                                FALSE,
                                PdoDevice);
    } while (Status == STATUS_OBJECT_NAME_COLLISION);

    return Status;
}

NTSTATUS
USBPORT_CreateRootHubDevice(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_RHDEVICE_EXTENSION PdoExtension;
    PDEVICE_OBJECT PdoDevice;
    NTSTATUS Status;

    PAGED_CODE();

    if (!FdoExtension->RootHubCallbackData)
        FdoExtension->RootHubCallbackData = USBPORT_CreateCallbackData();

    if (!FdoExtension->RootHubCallbackData)
        return STATUS_INSUFFICIENT_RESOURCES;

    Status = USBPORT_CreateNamedDevice(FdoExtension->MiniPortInterface->DriverObject, &PdoDevice);
    if (!NT_SUCCESS(Status))
        return Status;

    PdoExtension = PdoDevice->DeviceExtension;
    RtlZeroMemory(PdoExtension, sizeof(*PdoExtension));
    PdoExtension->CommonExtension.SelfDevice = PdoDevice;
    PdoExtension->CommonExtension.IsPDO = TRUE;
    PdoExtension->FdoDevice = FdoDevice;
    PdoExtension->RootHubCallbackData = FdoExtension->RootHubCallbackData;
    USBPORT_ReferenceRootHubCallbackData(FdoExtension->RootHubCallbackData);

    USBPORT_AdjustDeviceCapabilities(FdoDevice, PdoDevice);

    FdoExtension->RootHubPdo = PdoDevice;
    FdoExtension->RootHubPdoExtension = PdoExtension;

    /* Requests go on to the stack of the controller */
    PdoDevice->StackSize = FdoDevice->StackSize;
    PdoDevice->Flags |= DO_POWER_PAGABLE;
    PdoDevice->Flags &= ~DO_DEVICE_INITIALIZING;

    return STATUS_SUCCESS;
}

/* The registers of a controller that has been stopped before its root hub are not mapped any more */
static
VOID
USBPORT_DisableRootHubInterrupt(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension)
{
    KIRQL OldIrql;

    /* The DPC of the miniport changes the same register */
    KeAcquireSpinLock(&FdoExtension->MiniportInterruptsSpinLock, &OldIrql);
    if (USBPORT_ArePortsReachable(FdoExtension))
        FdoExtension->MiniPortInterface->Packet.RH_DisableIrq(FdoExtension->MiniPortExt);
    KeReleaseSpinLock(&FdoExtension->MiniportInterruptsSpinLock, OldIrql);
}

/*
 * The controller goes on: its timer, and later another start of the root hub, need it.
 * TODO: a USB 2 controller gives its ports to the companions
 */
VOID
USBPORT_StopRootHub(
    _In_ PDEVICE_OBJECT PdoDevice)
{
    PUSBPORT_RHDEVICE_EXTENSION PdoExtension = PdoDevice->DeviceExtension;
    PDEVICE_OBJECT FdoDevice = PdoExtension->FdoDevice;
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_DEVICE_HANDLE DeviceHandle = &PdoExtension->DeviceHandle;

    PAGED_CODE();

    /* A hub driver that is still waiting for the start of its root hub must not wait for ever */
    USBPORT_DoRootHubCallback(FdoExtension);
    USBPORT_DisableInterface(&PdoExtension->CommonExtension);

    USBPORT_ResumeController(FdoDevice);
    USBPORT_DisableRootHubInterrupt(FdoExtension);
    USBPORT_EndPdoWaitWake(FdoDevice, STATUS_CANCELLED);

    if (USBPORT_ValidateDeviceHandle(FdoDevice, DeviceHandle))
        USBPORT_RemoveDevice(FdoDevice, DeviceHandle, 0);

    RtlZeroMemory(DeviceHandle, sizeof(*DeviceHandle));
    InitializeListHead(&DeviceHandle->PipeHandleList);
    InitializeListHead(&DeviceHandle->TtList);

    USBPORT_FreeRootHubDescriptors(PdoExtension);
    PdoExtension->ConfigurationValue = 0;
    PdoExtension->CommonExtension.DevicePowerState = PowerDeviceD3;
}

/* The caller deletes the device object of the controller after it */
VOID
USBPORT_DeleteRootHubDevice(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PDEVICE_OBJECT PdoDevice = FdoExtension->RootHubPdo;
    PUSBPORT_RHDEVICE_EXTENSION PdoExtension;

    PAGED_CODE();

    if (PdoDevice)
    {
        PdoExtension = PdoDevice->DeviceExtension;
        USBPORT_DereferenceRootHubCallbackData(PdoExtension->RootHubCallbackData);
        PdoExtension->RootHubCallbackData = NULL;

        FdoExtension->RootHubPdo = NULL;
        FdoExtension->RootHubPdoExtension = NULL;
        IoDeleteDevice(PdoDevice);
    }

    USBPORT_DereferenceRootHubCallbackData(FdoExtension->RootHubCallbackData);
    FdoExtension->RootHubCallbackData = NULL;
}
