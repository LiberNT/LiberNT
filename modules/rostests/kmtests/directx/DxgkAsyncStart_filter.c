/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Lower filter of the display-only test adapter that reports the first device state query and holds bus relations queries on request
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntifs.h>

/* A test releases the query long before this; it frees the PnP thread when a test was interrupted */
#define HOLD_TIMEOUT_100NS (-60LL * 10 * 1000 * 1000)

DRIVER_INITIALIZE DriverEntry;

typedef struct _FILTER_EXTENSION
{
    PDEVICE_OBJECT LowerDevice;
    PKEVENT Queried;
    HANDLE QueriedHandle;
    PKEVENT HoldRelations;
    HANDLE HoldRelationsHandle;
    PKEVENT RelationsHeld;
    HANDLE RelationsHeldHandle;
    PKEVENT ReleaseRelations;
    HANDLE ReleaseRelationsHandle;
    volatile LONG QuerySeen;
} FILTER_EXTENSION, *PFILTER_EXTENSION;

static VOID FilterCloseEvents(PFILTER_EXTENSION Extension)
{
    if (Extension->QueriedHandle)
        ZwClose(Extension->QueriedHandle);
    if (Extension->HoldRelationsHandle)
        ZwClose(Extension->HoldRelationsHandle);
    if (Extension->RelationsHeldHandle)
        ZwClose(Extension->RelationsHeldHandle);
    if (Extension->ReleaseRelationsHandle)
        ZwClose(Extension->ReleaseRelationsHandle);
}

static PKEVENT FilterOpenEvent(PCWSTR Name, PHANDLE Handle)
{
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING EventName;
    PKEVENT Event;
    NTSTATUS Status;

    /* An event the test did not create starts reset, so it asks for nothing */
    RtlInitUnicodeString(&EventName, Name);
    InitializeObjectAttributes(&Attributes, &EventName, OBJ_OPENIF | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwCreateEvent(Handle, EVENT_ALL_ACCESS, &Attributes, NotificationEvent, FALSE);
    if (!NT_SUCCESS(Status))
    {
        *Handle = NULL;
        return NULL;
    }
    Status = ObReferenceObjectByHandle(*Handle, EVENT_ALL_ACCESS, *ExEventObjectType, KernelMode, (PVOID *)&Event, NULL);
    if (!NT_SUCCESS(Status))
        return NULL;

    /* The open handle keeps the event */
    ObDereferenceObject(Event);
    return Event;
}

static NTSTATUS NTAPI FilterPassThrough(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PFILTER_EXTENSION Extension = DeviceObject->DeviceExtension;

    IoSkipCurrentIrpStackLocation(Irp);
    return IoCallDriver(Extension->LowerDevice, Irp);
}

static NTSTATUS NTAPI FilterPower(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PFILTER_EXTENSION Extension = DeviceObject->DeviceExtension;

    PoStartNextPowerIrp(Irp);
    IoSkipCurrentIrpStackLocation(Irp);
    return PoCallDriver(Extension->LowerDevice, Irp);
}

static NTSTATUS NTAPI FilterPnp(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PFILTER_EXTENSION Extension = DeviceObject->DeviceExtension;
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PDEVICE_OBJECT Lower = Extension->LowerDevice;
    LARGE_INTEGER Timeout;
    NTSTATUS Status;

    /* The device state is queried only once the start request has completed */
    if (Stack->MinorFunction == IRP_MN_QUERY_PNP_DEVICE_STATE &&
        InterlockedExchange(&Extension->QuerySeen, 1) == 0 && Extension->Queried)
    {
        KeSetEvent(Extension->Queried, IO_NO_INCREMENT, FALSE);
    }

    if (Stack->MinorFunction == IRP_MN_QUERY_DEVICE_RELATIONS &&
        Stack->Parameters.QueryDeviceRelations.Type == BusRelations &&
        KeReadStateEvent(Extension->HoldRelations))
    {
        KeSetEvent(Extension->RelationsHeld, IO_NO_INCREMENT, FALSE);
        Timeout.QuadPart = HOLD_TIMEOUT_100NS;
        KeWaitForSingleObject(Extension->ReleaseRelations, Executive, KernelMode, FALSE, &Timeout);
        KeClearEvent(Extension->RelationsHeld);
    }

    if (Stack->MinorFunction != IRP_MN_REMOVE_DEVICE)
    {
        IoSkipCurrentIrpStackLocation(Irp);
        return IoCallDriver(Lower, Irp);
    }

    IoSkipCurrentIrpStackLocation(Irp);
    Status = IoCallDriver(Lower, Irp);
    IoDetachDevice(Lower);
    FilterCloseEvents(Extension);
    IoDeleteDevice(DeviceObject);
    return Status;
}

static NTSTATUS NTAPI FilterAddDevice(PDRIVER_OBJECT DriverObject, PDEVICE_OBJECT Pdo)
{
    PFILTER_EXTENSION Extension;
    PDEVICE_OBJECT Filter;
    NTSTATUS Status;

    Status = IoCreateDevice(DriverObject, sizeof(FILTER_EXTENSION), NULL, FILE_DEVICE_UNKNOWN,
                            FILE_DEVICE_SECURE_OPEN, FALSE, &Filter);
    if (!NT_SUCCESS(Status))
        return Status;

    Extension = Filter->DeviceExtension;
    RtlZeroMemory(Extension, sizeof(*Extension));
    Extension->Queried = FilterOpenEvent(L"\\BaseNamedObjects\\KmtestDxgkStartQueried", &Extension->QueriedHandle);
    Extension->HoldRelations = FilterOpenEvent(L"\\BaseNamedObjects\\KmtestDxgkHoldRelations",
                                               &Extension->HoldRelationsHandle);
    Extension->RelationsHeld = FilterOpenEvent(L"\\BaseNamedObjects\\KmtestDxgkRelationsHeld",
                                               &Extension->RelationsHeldHandle);
    Extension->ReleaseRelations = FilterOpenEvent(L"\\BaseNamedObjects\\KmtestDxgkReleaseRelations",
                                                  &Extension->ReleaseRelationsHandle);
    if (!Extension->Queried || !Extension->HoldRelations || !Extension->RelationsHeld || !Extension->ReleaseRelations)
    {
        FilterCloseEvents(Extension);
        IoDeleteDevice(Filter);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Extension->LowerDevice = IoAttachDeviceToDeviceStack(Filter, Pdo);
    if (!Extension->LowerDevice)
    {
        FilterCloseEvents(Extension);
        IoDeleteDevice(Filter);
        return STATUS_NO_SUCH_DEVICE;
    }

    Filter->Flags |= Extension->LowerDevice->Flags & (DO_BUFFERED_IO | DO_DIRECT_IO | DO_POWER_PAGABLE);
    Filter->DeviceType = Extension->LowerDevice->DeviceType;
    Filter->Characteristics = Extension->LowerDevice->Characteristics;
    Filter->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}

static VOID NTAPI FilterUnload(PDRIVER_OBJECT DriverObject)
{
    UNREFERENCED_PARAMETER(DriverObject);
}

NTSTATUS NTAPI DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    ULONG Index;

    UNREFERENCED_PARAMETER(RegistryPath);

    for (Index = 0; Index <= IRP_MJ_MAXIMUM_FUNCTION; Index++)
        DriverObject->MajorFunction[Index] = FilterPassThrough;
    DriverObject->MajorFunction[IRP_MJ_PNP] = FilterPnp;
    DriverObject->MajorFunction[IRP_MJ_POWER] = FilterPower;
    DriverObject->DriverExtension->AddDevice = FilterAddDevice;
    DriverObject->DriverUnload = FilterUnload;
    return STATUS_SUCCESS;
}
