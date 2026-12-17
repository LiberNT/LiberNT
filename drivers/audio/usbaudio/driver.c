/*
 * PROJECT:     LiberNT USB Audio Class 1 Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Start and stop of a device
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbaudio.h"

static WCHAR ReferenceString[] = L"GLOBAL";

static
NTSTATUS
NTAPI
DeviceAdd(
    _In_ PKSDEVICE KsDevice)
{
    PDEVICE Device;
    NTSTATUS Status;

    PAGED_CODE();
    Device = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Device), UA_TAG);
    if (Device == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    /* The bag frees it together with the device */
    Status = KsAddItemToObjectBag(KsDevice->Bag, Device, NULL);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Device, UA_TAG);
        return Status;
    }
    KeInitializeMutex(&Device->Mutex, 0);
    KsDevice->Context = Device;
    return STATUS_SUCCESS;
}

static
VOID
CloseUsb(
    _Inout_ PDEVICE Device)
{
    if (Device->Usb == NULL)
        return;
    FreeMidiInput(Device);
    if (Device->Topology != NULL)
        FreeTopology(Device->Topology);
    UaCloseDevice(Device->Usb);
    Device->Topology = NULL;
    Device->Usb = NULL;
}

static
NTSTATUS
NTAPI
DeviceStart(
    _In_ PKSDEVICE KsDevice,
    _In_ PIRP Irp,
    _In_opt_ PCM_RESOURCE_LIST TranslatedResourceList,
    _In_opt_ PCM_RESOURCE_LIST UntranslatedResourceList)
{
    PDEVICE Device = KsDevice->Context;
    PKSFILTERFACTORY Factory;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(Irp);
    UNREFERENCED_PARAMETER(TranslatedResourceList);
    UNREFERENCED_PARAMETER(UntranslatedResourceList);
    PAGED_CODE();

    /* A device that starts again may have been given back in another state */
    CloseUsb(Device);
    Status = UaOpenDevice(KsDevice->NextDeviceObject, &Device->Usb);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = CreateTopology(Device->Usb, &Device->Topology);

    /* The installation file describes the device interfaces with this reference string */
    if (NT_SUCCESS(Status))
    {
        UaNameInterfaces(Device->Usb, KsDevice->PhysicalDeviceObject, ReferenceString, Device->Topology->Filter.Categories, Device->Topology->Filter.CategoriesCount);
        Status = KsCreateFilterFactory(KsDevice->FunctionalDeviceObject, &Device->Topology->Filter, ReferenceString, NULL, KSCREATE_ITEM_FREEONSTOP, NULL, NULL, &Factory);
    }
    if (!NT_SUCCESS(Status))
        CloseUsb(Device);
    return Status;
}

static
VOID
NTAPI
DeviceStop(
    _In_ PKSDEVICE KsDevice,
    _In_ PIRP Irp)
{
    UNREFERENCED_PARAMETER(Irp);
    PAGED_CODE();
    CloseUsb(KsDevice->Context);
}

static
VOID
NTAPI
DeviceSurpriseRemoval(
    _In_ PKSDEVICE KsDevice,
    _In_ PIRP Irp)
{
    PDEVICE Device = KsDevice->Context;

    UNREFERENCED_PARAMETER(Irp);

    /* Streams that still run come to an end with their next transfer */
    if (Device->Usb != NULL)
        WriteRelease(&Device->Usb->Gone, TRUE);
}

static const KSDEVICE_DISPATCH DeviceDispatch =
{
    .Add = DeviceAdd,
    .Start = DeviceStart,
    .Stop = DeviceStop,
    .Remove = DeviceStop,
    .SurpriseRemoval = DeviceSurpriseRemoval
};

static const KSDEVICE_DESCRIPTOR DeviceDescriptor =
{
    .Dispatch = &DeviceDispatch,
    .Version = KSDEVICE_DESCRIPTOR_VERSION
};

NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    return KsInitializeDriver(DriverObject, RegistryPath, &DeviceDescriptor);
}
