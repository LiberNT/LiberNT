/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Record the filtered PCI requirements and both resource lists at device start
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>

typedef struct _FILTER
{
    PDEVICE_OBJECT Lower;
    PDEVICE_OBJECT Pdo;
    IO_REMOVE_LOCK Lock;
} FILTER, *PFILTER;

static VOID
Record(PWSTR Name, PVOID Data, ULONG Size)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    RtlWriteRegistryValue(RTL_REGISTRY_ABSOLUTE, L"\\Registry\\Machine\\SOFTWARE\\KmtIoPciStartLists", Name, REG_BINARY, Data, Size);
}

static VOID
RecordList(PWSTR Name, PCM_RESOURCE_LIST List)
{
    if (List && List->Count == 1 && List->List->PartialResourceList.Count <= 64)
        Record(Name, List, FIELD_OFFSET(CM_RESOURCE_LIST, List[0].PartialResourceList.PartialDescriptors[List->List->PartialResourceList.Count]));
}

static VOID
RecordStart(PDEVICE_OBJECT Pdo, PIO_STACK_LOCATION Stack)
{
    PCI_SLOT_NUMBER Slot = {0};
    ULONG Bus, Address, Size;
    UCHAR Pin;
    union
    {
        IO_RESOURCE_REQUIREMENTS_LIST List;
        UCHAR Bytes[1024];
    } Cached;

    RecordList(L"Raw", Stack->Parameters.StartDevice.AllocatedResources);
    RecordList(L"Translated", Stack->Parameters.StartDevice.AllocatedResourcesTranslated);
    if (NT_SUCCESS(IoGetDeviceProperty(Pdo, DevicePropertyResourceRequirements, sizeof(Cached), &Cached, &Size)) && Size <= sizeof(Cached))
        Record(L"Cached", &Cached, Size);
    if (NT_SUCCESS(IoGetDeviceProperty(Pdo, DevicePropertyBusNumber, sizeof(Bus), &Bus, &Size)) &&
        NT_SUCCESS(IoGetDeviceProperty(Pdo, DevicePropertyAddress, sizeof(Address), &Address, &Size)))
    {
        Slot.u.bits.DeviceNumber = Address >> 16;
        Slot.u.bits.FunctionNumber = Address & 0xFFFF;
        C_ASSERT(FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.InterruptPin) == FIELD_OFFSET(PCI_COMMON_CONFIG, u.type1.InterruptPin));
        if (HalGetBusDataByOffset(PCIConfiguration, Bus, Slot.u.AsULONG, &Pin, FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.InterruptPin), sizeof(Pin)) == sizeof(Pin))
            Record(L"Pin", &Pin, sizeof(Pin));
    }
}

static NTSTATUS NTAPI
Dispatch(PDEVICE_OBJECT Device, PIRP Irp)
{
    PFILTER Filter = Device->DeviceExtension;
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PDEVICE_OBJECT Lower;
    NTSTATUS Status = IoAcquireRemoveLock(&Filter->Lock, Irp);

    if (!NT_SUCCESS(Status))
    {
        Irp->IoStatus.Status = Status;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return Status;
    }
    Lower = Filter->Lower;
    ASSERT(Lower != NULL);
    if (Stack->MajorFunction == IRP_MJ_PNP)
    {
        if (Stack->MinorFunction == IRP_MN_REMOVE_DEVICE)
        {
            IoSkipCurrentIrpStackLocation(Irp);
            Status = IoCallDriver(Lower, Irp);
            IoReleaseRemoveLockAndWait(&Filter->Lock, Irp);
            IoDetachDevice(Lower);
            IoDeleteDevice(Device);
            return Status;
        }
        if (Stack->MinorFunction == IRP_MN_FILTER_RESOURCE_REQUIREMENTS && IoForwardIrpSynchronously(Lower, Irp))
        {
            PIO_RESOURCE_REQUIREMENTS_LIST List = (PVOID)Irp->IoStatus.Information;

            Status = Irp->IoStatus.Status;
            if ((NT_SUCCESS(Status) || Status == STATUS_NOT_SUPPORTED) && List && List->ListSize <= 1024)
                Record(L"Filtered", List, List->ListSize);
            IoReleaseRemoveLock(&Filter->Lock, Irp);
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            return Status;
        }
        if (Stack->MinorFunction == IRP_MN_START_DEVICE)
            RecordStart(Filter->Pdo, Stack);
    }
    IoSkipCurrentIrpStackLocation(Irp);
    Status = IoCallDriver(Lower, Irp);
    IoReleaseRemoveLock(&Filter->Lock, Irp);
    return Status;
}

static NTSTATUS NTAPI
AddDevice(PDRIVER_OBJECT Driver, PDEVICE_OBJECT Pdo)
{
    PDEVICE_OBJECT Device;
    PFILTER Filter;
    NTSTATUS Status = IoCreateDevice(Driver, sizeof(*Filter), NULL, Pdo->DeviceType, 0, FALSE, &Device);

    if (!NT_SUCCESS(Status))
        return Status;
    Filter = Device->DeviceExtension;
    Filter->Pdo = Pdo;
    IoInitializeRemoveLock(&Filter->Lock, 'sPcK', 0, 0);
    Status = IoAttachDeviceToDeviceStackSafe(Device, Pdo, &Filter->Lower);
    if (!NT_SUCCESS(Status))
    {
        IoDeleteDevice(Device);
        return Status;
    }
    Device->Flags |= Filter->Lower->Flags & (DO_BUFFERED_IO | DO_DIRECT_IO | DO_POWER_PAGABLE | DO_POWER_INRUSH);
    Device->Characteristics = Filter->Lower->Characteristics;
    Device->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}

static VOID NTAPI
Unload(PDRIVER_OBJECT Driver)
{
    UNREFERENCED_PARAMETER(Driver);
    ASSERT(!Driver->DeviceObject);
}

NTSTATUS NTAPI
DriverEntry(PDRIVER_OBJECT Driver, PUNICODE_STRING Path)
{
    UNREFERENCED_PARAMETER(Path);
    Driver->DriverExtension->AddDevice = AddDevice;
    Driver->DriverUnload = Unload;
    for (ULONG I = 0; I <= IRP_MJ_MAXIMUM_FUNCTION; ++I)
        Driver->MajorFunction[I] = Dispatch;
    return STATUS_SUCCESS;
}
