/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Function driver that records the order of its first requests and whether its device opens around its start
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntddk.h>
#include <ntstrsafe.h>

DRIVER_INITIALIZE DriverEntry;

#define FUNCTION_NAME L"\\Device\\KmtestStartState"
#define CONTROL_NAME L"\\Device\\KmtestStartControl"
#define INITIALIZING_NAME L"\\Device\\KmtestStartInitializing"

static const GUID FixtureInterface = {0x5a0d2c71, 0x94e3, 0x4b6f, {0x8c, 0x1d, 0x37, 0x5e, 0xa2, 0x60, 0xf9, 0x14}};

typedef struct _FIXTURE_EXTENSION
{
    PDEVICE_OBJECT LowerDevice;
    PDEVICE_OBJECT PhysicalDevice;
    PDEVICE_OBJECT ControlDevice;
    PDEVICE_OBJECT InitializingDevice;
    UNICODE_STRING InterfaceName;
    volatile LONG Queries;
    volatile LONG Started;
    volatile LONG StateQueried;
    volatile LONG RelationsQueried;
} FIXTURE_EXTENSION, *PFIXTURE_EXTENSION;

static WCHAR ResultsPath[300];

static VOID FixtureRecord(PCWSTR Name, ULONG Value)
{
    RtlWriteRegistryValue(RTL_REGISTRY_ABSOLUTE, ResultsPath, Name, REG_DWORD, &Value, sizeof(Value));
}

static BOOLEAN ReadSwitch(PDEVICE_OBJECT Pdo, PWSTR Name)
{
    RTL_QUERY_REGISTRY_TABLE Query[2] = {0};
    ULONG Value = 0;
    HANDLE Key;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Pdo != NULL);
    Status = IoOpenDeviceRegistryKey(Pdo, PLUGPLAY_REGKEY_DEVICE, KEY_QUERY_VALUE, &Key);
    if (!NT_SUCCESS(Status))
        return FALSE;
    Query[0].Flags = RTL_QUERY_REGISTRY_DIRECT | RTL_QUERY_REGISTRY_TYPECHECK;
    Query[0].Name = Name;
    Query[0].EntryContext = &Value;
    Query[0].DefaultType = (REG_DWORD << RTL_QUERY_REGISTRY_TYPECHECK_SHIFT) | REG_NONE;
    Status = RtlQueryRegistryValues(RTL_REGISTRY_HANDLE, (PCWSTR)Key, Query, NULL, NULL);
    ZwClose(Key);
    return NT_SUCCESS(Status) && Value != 0;
}

static VOID FixtureRecordOpen(PCWSTR Phase, PCWSTR Kind, NTSTATUS Status)
{
    WCHAR Name[64];

    RtlStringCbPrintfW(Name, sizeof(Name), L"%s%s", Phase, Kind);
    FixtureRecord(Name, (ULONG)Status);
}

static NTSTATUS FixtureOpenPointer(PUNICODE_STRING Name)
{
    PFILE_OBJECT FileObject;
    PDEVICE_OBJECT DeviceObject;
    NTSTATUS Status;

    Status = IoGetDeviceObjectPointer(Name, FILE_READ_ATTRIBUTES, &FileObject, &DeviceObject);
    if (NT_SUCCESS(Status))
        ObDereferenceObject(FileObject);
    return Status;
}

static NTSTATUS FixtureOpenFile(HANDLE Root, PCWSTR Path, ACCESS_MASK Access, PHANDLE Handle)
{
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    UNICODE_STRING Name;

    RtlInitUnicodeString(&Name, Path);
    InitializeObjectAttributes(&Attributes, &Name, OBJ_KERNEL_HANDLE, Root, NULL);
    return ZwCreateFile(Handle, Access | SYNCHRONIZE, &Attributes, &IoStatus, NULL, 0,
                        FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_OPEN, FILE_SYNCHRONOUS_IO_NONALERT, NULL, 0);
}

static NTSTATUS FixtureTryFile(HANDLE Root, PCWSTR Path, ACCESS_MASK Access)
{
    HANDLE Handle;
    NTSTATUS Status = FixtureOpenFile(Root, Path, Access, &Handle);

    if (NT_SUCCESS(Status))
        ZwClose(Handle);
    return Status;
}

static VOID NTAPI FixtureOpenThread(PVOID Context)
{
    *(NTSTATUS *)Context = FixtureTryFile(NULL, FUNCTION_NAME, FILE_READ_DATA);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static NTSTATUS FixtureOpenFromThread(VOID)
{
    NTSTATUS OpenStatus = STATUS_PENDING;
    PVOID ThreadObject;
    NTSTATUS Status;
    HANDLE Thread;

    Status = PsCreateSystemThread(&Thread, SYNCHRONIZE, NULL, NULL, NULL, FixtureOpenThread, &OpenStatus);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = ObReferenceObjectByHandle(Thread, SYNCHRONIZE, *PsThreadType, KernelMode, &ThreadObject, NULL);
    ASSERT(NT_SUCCESS(Status));
    KeWaitForSingleObject(ThreadObject, Executive, KernelMode, FALSE, NULL);
    ObDereferenceObject(ThreadObject);
    ZwClose(Thread);
    return OpenStatus;
}

static VOID FixtureRecordOpens(PFIXTURE_EXTENSION Extension, PCWSTR Phase)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(FUNCTION_NAME);
    UNICODE_STRING ControlName = RTL_CONSTANT_STRING(CONTROL_NAME);
    UNICODE_STRING InitializingName = RTL_CONSTANT_STRING(INITIALIZING_NAME);
    WCHAR Buffer[128];
    HANDLE Control;
    ULONG Length;
    NTSTATUS Status;

    FixtureRecordOpen(Phase, L"Function", FixtureOpenPointer(&Name));
    FixtureRecordOpen(Phase, L"Data", FixtureTryFile(NULL, FUNCTION_NAME, FILE_READ_DATA));
    FixtureRecordOpen(Phase, L"Path", FixtureTryFile(NULL, FUNCTION_NAME L"\\file", FILE_READ_DATA));
    FixtureRecordOpen(Phase, L"Thread", FixtureOpenFromThread());
    FixtureRecordOpen(Phase, L"Interface", FixtureOpenPointer(&Extension->InterfaceName));
    FixtureRecordOpen(Phase, L"Control", FixtureOpenPointer(&ControlName));
    FixtureRecordOpen(Phase, L"Initializing", FixtureOpenPointer(&InitializingName));

    Status = FixtureOpenFile(NULL, CONTROL_NAME, FILE_READ_DATA, &Control);
    if (NT_SUCCESS(Status))
    {
        Status = FixtureTryFile(Control, L"file", FILE_READ_DATA);
        ZwClose(Control);
    }
    FixtureRecordOpen(Phase, L"Relative", Status);

    Status = IoGetDeviceProperty(Extension->PhysicalDevice, DevicePropertyPhysicalDeviceObjectName, sizeof(Buffer),
                                 Buffer, &Length);
    if (NT_SUCCESS(Status))
    {
        RtlInitUnicodeString(&Name, Buffer);
        Status = FixtureOpenPointer(&Name);
    }
    FixtureRecordOpen(Phase, L"Physical", Status);
}

static NTSTATUS FixtureForward(PFIXTURE_EXTENSION Extension, PIRP Irp)
{
    IoSkipCurrentIrpStackLocation(Irp);
    return IoCallDriver(Extension->LowerDevice, Irp);
}

static NTSTATUS NTAPI FixturePnp(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PFIXTURE_EXTENSION Extension = DeviceObject->DeviceExtension;
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PDEVICE_OBJECT Lower = Extension->LowerDevice;
    NTSTATUS Status;

    switch (Stack->MinorFunction)
    {
        case IRP_MN_START_DEVICE:
            if (!IoForwardIrpSynchronously(Lower, Irp))
                Irp->IoStatus.Status = STATUS_UNSUCCESSFUL;
            Status = Irp->IoStatus.Status;
            if (NT_SUCCESS(Status))
                Status = IoSetDeviceInterfaceState(&Extension->InterfaceName, TRUE);
            Irp->IoStatus.Status = Status;
            FixtureRecordOpens(Extension, L"Start");
            FixtureRecord(L"QueryRemoves", 0);
            if (NT_SUCCESS(Status))
                InterlockedExchange(&Extension->Started, 1);
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            return Status;

        case IRP_MN_FILTER_RESOURCE_REQUIREMENTS:
            FixtureRecordOpens(Extension, L"Before");
            return FixtureForward(Extension, Irp);

        case IRP_MN_QUERY_PNP_DEVICE_STATE:
            if (ReadSwitch(Extension->PhysicalDevice, L"NotDisableable"))
            {
                Irp->IoStatus.Information |= PNP_DEVICE_NOT_DISABLEABLE;
                Irp->IoStatus.Status = STATUS_SUCCESS;
            }
            if (InterlockedCompareExchange(&Extension->Started, 0, 0) != 0)
                InterlockedExchange(&Extension->StateQueried, 1);
            return FixtureForward(Extension, Irp);

        case IRP_MN_QUERY_DEVICE_RELATIONS:
            if (Stack->Parameters.QueryDeviceRelations.Type == BusRelations &&
                InterlockedCompareExchange(&Extension->Started, 0, 0) != 0 &&
                InterlockedExchange(&Extension->RelationsQueried, 1) == 0)
            {
                FixtureRecord(L"StateFirst", (ULONG)InterlockedCompareExchange(&Extension->StateQueried, 0, 0));
                FixtureRecordOpens(Extension, L"After");
            }
            return FixtureForward(Extension, Irp);

        case IRP_MN_REMOVE_DEVICE:
            Status = IoSetDeviceInterfaceState(&Extension->InterfaceName, FALSE);
            if (!NT_SUCCESS(Status))
                DbgPrint("IoStartStateOrder: the interface stays enabled, %lx\n", Status);
            Irp->IoStatus.Status = STATUS_SUCCESS;
            IoSkipCurrentIrpStackLocation(Irp);
            Status = IoCallDriver(Lower, Irp);
            IoDetachDevice(Lower);
            IoDeleteDevice(Extension->InitializingDevice);
            IoDeleteDevice(Extension->ControlDevice);
            RtlFreeUnicodeString(&Extension->InterfaceName);
            IoDeleteDevice(DeviceObject);
            return Status;

        case IRP_MN_QUERY_REMOVE_DEVICE:
            if (ReadSwitch(Extension->PhysicalDevice, L"VetoRemove"))
            {
                LONG Count = InterlockedIncrement(&Extension->Queries);

                ASSERT(Count > 0);
                FixtureRecord(L"QueryRemoves", Count);
                Irp->IoStatus.Status = STATUS_UNSUCCESSFUL;
                IoCompleteRequest(Irp, IO_NO_INCREMENT);
                return STATUS_UNSUCCESSFUL;
            }
            Irp->IoStatus.Status = STATUS_SUCCESS;
            return FixtureForward(Extension, Irp);

        case IRP_MN_CANCEL_REMOVE_DEVICE:
        case IRP_MN_SURPRISE_REMOVAL:
        case IRP_MN_QUERY_STOP_DEVICE:
        case IRP_MN_CANCEL_STOP_DEVICE:
        case IRP_MN_STOP_DEVICE:
            Irp->IoStatus.Status = STATUS_SUCCESS;
            return FixtureForward(Extension, Irp);

        default:
            return FixtureForward(Extension, Irp);
    }
}

static NTSTATUS NTAPI FixturePower(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PFIXTURE_EXTENSION Extension = DeviceObject->DeviceExtension;

    PoStartNextPowerIrp(Irp);
    IoSkipCurrentIrpStackLocation(Irp);
    return PoCallDriver(Extension->LowerDevice, Irp);
}

static NTSTATUS NTAPI FixtureCreateClose(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    UNREFERENCED_PARAMETER(DeviceObject);

    Irp->IoStatus.Status = STATUS_SUCCESS;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI FixtureAddDevice(PDRIVER_OBJECT DriverObject, PDEVICE_OBJECT Pdo)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(FUNCTION_NAME);
    UNICODE_STRING ControlName = RTL_CONSTANT_STRING(CONTROL_NAME);
    UNICODE_STRING InitializingName = RTL_CONSTANT_STRING(INITIALIZING_NAME);
    PFIXTURE_EXTENSION Extension;
    PDEVICE_OBJECT Fdo;
    NTSTATUS Status;

    Status = IoCreateDevice(DriverObject, sizeof(FIXTURE_EXTENSION), &Name, FILE_DEVICE_UNKNOWN,
                            FILE_DEVICE_SECURE_OPEN, FALSE, &Fdo);
    if (!NT_SUCCESS(Status))
        return Status;

    Extension = Fdo->DeviceExtension;
    RtlZeroMemory(Extension, sizeof(*Extension));
    Extension->PhysicalDevice = Pdo;

    Status = IoRegisterDeviceInterface(Pdo, &FixtureInterface, NULL, &Extension->InterfaceName);
    if (!NT_SUCCESS(Status))
    {
        IoDeleteDevice(Fdo);
        return Status;
    }
    Status = IoCreateDevice(DriverObject, 0, &ControlName, FILE_DEVICE_UNKNOWN, 0, FALSE, &Extension->ControlDevice);
    if (!NT_SUCCESS(Status))
    {
        RtlFreeUnicodeString(&Extension->InterfaceName);
        IoDeleteDevice(Fdo);
        return Status;
    }
    Extension->ControlDevice->Flags &= ~DO_DEVICE_INITIALIZING;
    Status = IoCreateDevice(DriverObject, 0, &InitializingName, FILE_DEVICE_UNKNOWN, 0, FALSE,
                            &Extension->InitializingDevice);
    if (!NT_SUCCESS(Status))
    {
        IoDeleteDevice(Extension->ControlDevice);
        RtlFreeUnicodeString(&Extension->InterfaceName);
        IoDeleteDevice(Fdo);
        return Status;
    }
    FixtureRecordOpens(Extension, L"Unattached");

    Extension->LowerDevice = IoAttachDeviceToDeviceStack(Fdo, Pdo);
    if (!Extension->LowerDevice)
    {
        IoDeleteDevice(Extension->InitializingDevice);
        IoDeleteDevice(Extension->ControlDevice);
        RtlFreeUnicodeString(&Extension->InterfaceName);
        IoDeleteDevice(Fdo);
        return STATUS_NO_SUCH_DEVICE;
    }

    Fdo->Flags |= DO_POWER_PAGABLE;
    Fdo->Flags &= ~DO_DEVICE_INITIALIZING;
    FixtureRecordOpens(Extension, L"Attached");
    return STATUS_SUCCESS;
}

static VOID NTAPI FixtureUnload(PDRIVER_OBJECT DriverObject)
{
    UNREFERENCED_PARAMETER(DriverObject);
}

NTSTATUS NTAPI DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    WCHAR ServicePath[260];

    if (RegistryPath->Length >= sizeof(ServicePath))
        return STATUS_NAME_TOO_LONG;
    RtlCopyMemory(ServicePath, RegistryPath->Buffer, RegistryPath->Length);
    ServicePath[RegistryPath->Length / sizeof(WCHAR)] = UNICODE_NULL;
    RtlStringCbPrintfW(ResultsPath, sizeof(ResultsPath), L"%s\\Results", ServicePath);
    RtlCreateRegistryKey(RTL_REGISTRY_ABSOLUTE, ResultsPath);

    DriverObject->DriverUnload = FixtureUnload;
    DriverObject->DriverExtension->AddDevice = FixtureAddDevice;
    DriverObject->MajorFunction[IRP_MJ_CREATE] = FixtureCreateClose;
    DriverObject->MajorFunction[IRP_MJ_CLOSE] = FixtureCreateClose;
    DriverObject->MajorFunction[IRP_MJ_PNP] = FixturePnp;
    DriverObject->MajorFunction[IRP_MJ_POWER] = FixturePower;
    return STATUS_SUCCESS;
}
