/*
 * PROJECT:     LiberNT USB port driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     USB 2 controllers with their companions, and the start of their root hubs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"

/* Started controllers. USBPORT_SpinLock guards both lists */
static LIST_ENTRY USBPORT_USB1FdoList = {&USBPORT_USB1FdoList, &USBPORT_USB1FdoList};
static LIST_ENTRY USBPORT_USB2FdoList = {&USBPORT_USB2FdoList, &USBPORT_USB2FdoList};

VOID
USBPORT_ReferenceRootHubCallbackData(
    _Inout_opt_ PUSBPORT_ROOT_HUB_CALLBACK_DATA CallbackData)
{
    if (CallbackData)
        InterlockedIncrement(&CallbackData->RefCount);
}

VOID
USBPORT_DereferenceRootHubCallbackData(
    _Inout_opt_ PUSBPORT_ROOT_HUB_CALLBACK_DATA CallbackData)
{
    if (CallbackData && InterlockedDecrement(&CallbackData->RefCount) == 0)
        ExFreePoolWithTag(CallbackData, USB_PORT_TAG);
}

static
VOID
USBPORT_AddFdo(
    _In_ PDEVICE_OBJECT FdoDevice,
    _Inout_ PLIST_ENTRY List)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;

    InterlockedOr((PLONG)&FdoExtension->Flags, USBPORT_FLAG_REGISTERED_FDO);
    ExInterlockedInsertTailList(List, &FdoExtension->ControllerLink, &USBPORT_SpinLock);
}

VOID
NTAPI
USBPORT_AddUSB1Fdo(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    USBPORT_AddFdo(FdoDevice, &USBPORT_USB1FdoList);
}

VOID
NTAPI
USBPORT_AddUSB2Fdo(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    USBPORT_AddFdo(FdoDevice, &USBPORT_USB2FdoList);
}

VOID
NTAPI
USBPORT_RemoveUSBxFdo(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    KIRQL OldIrql;

    KeAcquireSpinLock(&USBPORT_SpinLock, &OldIrql);
    RemoveEntryList(&FdoExtension->ControllerLink);
    FdoExtension->ControllerLink.Flink = NULL;
    FdoExtension->ControllerLink.Blink = NULL;
    KeReleaseSpinLock(&USBPORT_SpinLock, OldIrql);

    InterlockedAnd((PLONG)&FdoExtension->Flags, ~USBPORT_FLAG_REGISTERED_FDO);
}

/* A USB 2 controller and its companions are functions of one PCI device */
static
BOOLEAN
USBPORT_IsSamePciDevice(
    _In_ PUSBPORT_DEVICE_EXTENSION Left,
    _In_ PUSBPORT_DEVICE_EXTENSION Right)
{
    return Left->BusNumber == Right->BusNumber && Left->PciDeviceNumber == Right->PciDeviceNumber;
}

/* The caller dereferences the controller. Without the reference it can be deleted as soon as the lock is released */
static
PDEVICE_OBJECT
USBPORT_ReferenceUSB2Controller(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_DEVICE_EXTENSION Usb2Extension;
    PDEVICE_OBJECT Usb2FdoDevice = NULL;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    KeAcquireSpinLock(&USBPORT_SpinLock, &OldIrql);

    for (Entry = USBPORT_USB2FdoList.Flink; Entry != &USBPORT_USB2FdoList && !Usb2FdoDevice; Entry = Entry->Flink)
    {
        Usb2Extension = CONTAINING_RECORD(Entry, USBPORT_DEVICE_EXTENSION, ControllerLink);
        if (USBPORT_IsSamePciDevice(Usb2Extension, FdoExtension))
        {
            Usb2FdoDevice = Usb2Extension->CommonExtension.SelfDevice;
            ObReferenceObject(Usb2FdoDevice);
        }
    }

    KeReleaseSpinLock(&USBPORT_SpinLock, OldIrql);

    return Usb2FdoDevice;
}

BOOLEAN
NTAPI
USBPORT_FindUSB2Controller(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PDEVICE_OBJECT Usb2FdoDevice = USBPORT_ReferenceUSB2Controller(FdoDevice);

    if (Usb2FdoDevice)
        ObDereferenceObject(Usb2FdoDevice);

    return Usb2FdoDevice != NULL;
}

/* The companion with the next higher PCI function number: the order does not depend on which one started first */
static
PUSBPORT_DEVICE_EXTENSION
USBPORT_NextCompanion(
    _In_ PUSBPORT_DEVICE_EXTENSION Usb2Extension,
    _In_opt_ PUSBPORT_DEVICE_EXTENSION Previous)
{
    PUSBPORT_DEVICE_EXTENSION Extension, Next = NULL;
    PLIST_ENTRY Entry;

    for (Entry = USBPORT_USB1FdoList.Flink; Entry != &USBPORT_USB1FdoList; Entry = Entry->Flink)
    {
        Extension = CONTAINING_RECORD(Entry, USBPORT_DEVICE_EXTENSION, ControllerLink);
        if ((Extension->Flags & USBPORT_FLAG_COMPANION_HC) &&
            USBPORT_IsSamePciDevice(Extension, Usb2Extension) &&
            (!Previous || Extension->PciFunctionNumber > Previous->PciFunctionNumber) &&
            (!Next || Extension->PciFunctionNumber < Next->PciFunctionNumber))
        {
            Next = Extension;
        }
    }

    return Next;
}

/* The caller frees the list, and dereferences the devices if it asked for references */
PDEVICE_RELATIONS
NTAPI
USBPORT_FindCompanionControllers(
    _In_ PDEVICE_OBJECT USB2FdoDevice,
    _In_ BOOLEAN IsObRefer,
    _In_ BOOLEAN IsFDOsReturned)
{
    PUSBPORT_DEVICE_EXTENSION Usb2Extension = USB2FdoDevice->DeviceExtension;
    PUSBPORT_DEVICE_EXTENSION Extension = NULL;
    PDEVICE_RELATIONS Companions = NULL;
    PDEVICE_OBJECT Device;
    ULONG Count = 0;
    KIRQL OldIrql;

    KeAcquireSpinLock(&USBPORT_SpinLock, &OldIrql);

    while ((Extension = USBPORT_NextCompanion(Usb2Extension, Extension)) != NULL)
        Count++;

    if (Count)
        Companions = ExAllocatePoolWithTag(NonPagedPool, FIELD_OFFSET(DEVICE_RELATIONS, Objects[Count]), USB_PORT_TAG);

    if (Companions)
    {
        Companions->Count = 0;
        while ((Extension = USBPORT_NextCompanion(Usb2Extension, Extension)) != NULL)
        {
            Device = IsFDOsReturned ? Extension->CommonExtension.SelfDevice : Extension->CommonExtension.LowerPdoDevice;
            if (IsObRefer)
                ObReferenceObject(Device);
            Companions->Objects[Companions->Count++] = Device;
        }
    }

    KeReleaseSpinLock(&USBPORT_SpinLock, OldIrql);

    return Companions;
}

/* Lets the worker thread of a started controller start the root hub */
static
VOID
USBPORT_RequestRootHubStart(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;

    InterlockedOr((PLONG)&FdoExtension->Flags, USBPORT_FLAG_RH_INIT_CALLBACK);
    USBPORT_SignalWorkerThread(FdoDevice);
}

static
BOOLEAN
USBPORT_IsRootHubWaiting(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _Out_ PULONGLONG Since)
{
    PUSBPORT_ROOT_HUB_CALLBACK_DATA CallbackData = FdoExtension->RootHubCallbackData;
    BOOLEAN IsWaiting;
    KIRQL OldIrql;

    *Since = 0;
    if (!CallbackData)
        return FALSE;

    KeAcquireSpinLock(&CallbackData->Lock, &OldIrql);
    IsWaiting = CallbackData->Callback != NULL;
    *Since = CallbackData->Timestamp;
    KeReleaseSpinLock(&CallbackData->Lock, OldIrql);

    return IsWaiting;
}

/*
 * The USB 2 controller switches the power of all ports on and finds the devices that are its own. Only then a
 * companion looks for devices, or it would take them. A companion does not wait for ever: the USB 2 controller can
 * be disabled.
 */
static
BOOLEAN
USBPORT_IsCompanionHeld(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ ULONGLONG Since)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_DEVICE_EXTENSION Usb2Extension;
    PDEVICE_OBJECT Usb2FdoDevice;
    BOOLEAN IsHeld = TRUE;

    if (!(FdoExtension->Flags & USBPORT_FLAG_COMPANION_HC) ||
        KeQueryInterruptTime() - Since >= USBPORT_COMPANION_WAIT_TIMEOUT)
    {
        return FALSE;
    }

    Usb2FdoDevice = USBPORT_ReferenceUSB2Controller(FdoDevice);
    if (Usb2FdoDevice)
    {
        Usb2Extension = Usb2FdoDevice->DeviceExtension;
        if (Usb2Extension->CommonExtension.PnpStateFlags & USBPORT_PNP_STATE_STARTED)
        {
            IsHeld = !(Usb2Extension->Flags & (USBPORT_FLAG_POWER_AND_CHIRP_OK | USBPORT_FLAG_HC_SUSPEND));
            if (IsHeld)
                USBPORT_RequestRootHubStart(Usb2FdoDevice);
        }
        ObDereferenceObject(Usb2FdoDevice);
    }

    return IsHeld;
}

static
VOID
USBPORT_StartCompanionRootHubs(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PDEVICE_RELATIONS Companions = USBPORT_FindCompanionControllers(FdoDevice, TRUE, TRUE);
    ULONGLONG Since;
    ULONG i;

    /* Without memory for the list, the timers of the companions start them */
    if (!Companions)
        return;

    for (i = 0; i < Companions->Count; i++)
    {
        if (USBPORT_IsRootHubWaiting(Companions->Objects[i]->DeviceExtension, &Since))
            USBPORT_RequestRootHubStart(Companions->Objects[i]);
        ObDereferenceObject(Companions->Objects[i]);
    }

    ExFreePoolWithTag(Companions, USB_PORT_TAG);
}

/* Tells the hub driver once that it can look for devices */
static
VOID
USBPORT_DoRootHubCallback(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension)
{
    PUSBPORT_ROOT_HUB_CALLBACK_DATA CallbackData = FdoExtension->RootHubCallbackData;
    PRH_INIT_CALLBACK Callback;
    PVOID Context;
    KIRQL OldIrql;

    if (!CallbackData)
        return;

    KeAcquireSpinLock(&CallbackData->Lock, &OldIrql);
    Callback = CallbackData->Callback;
    Context = CallbackData->Context;
    CallbackData->Callback = NULL;
    CallbackData->Context = NULL;
    CallbackData->Caller = NULL;
    CallbackData->Timestamp = 0;
    KeReleaseSpinLock(&CallbackData->Lock, OldIrql);

    if (Callback)
        Callback(Context);
}

/* The worker thread calls this after USBPORT_RequestRootHubStart */
VOID
USBPORT_StartRootHub(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;

    PAGED_CODE();

    /* A request that comes from here on starts another run */
    InterlockedAnd((PLONG)&FdoExtension->Flags, ~USBPORT_FLAG_RH_INIT_CALLBACK);

    if (FdoExtension->MiniPortInterface->Packet.MiniPortFlags & USB_MINIPORT_FLAGS_USB2)
    {
        if (!(FdoExtension->Flags & (USBPORT_FLAG_HC_SUSPEND | USBPORT_FLAG_POWER_AND_CHIRP_OK)))
        {
            USBPORT_RootHubPowerAndChirpAllCcPorts(FdoDevice);
            InterlockedOr((PLONG)&FdoExtension->Flags, USBPORT_FLAG_POWER_AND_CHIRP_OK);
        }
        USBPORT_StartCompanionRootHubs(FdoDevice);
    }

    USBPORT_DoRootHubCallback(FdoExtension);
}

/* The timer of the controller calls this. It asks again until the hub driver has been told */
VOID
NTAPI
USBPORT_SynchronizeControllersStart(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    ULONGLONG Since;

    if (USBPORT_IsRootHubWaiting(FdoExtension, &Since) && !USBPORT_IsCompanionHeld(FdoDevice, Since))
        USBPORT_RequestRootHubStart(FdoDevice);
}
