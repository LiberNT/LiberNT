/*
 * PROJECT:     LiberNT Filter Manager
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Driver entry and control device
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "fltmgr.h"

#define NDEBUG
#include <debug.h>

DRIVER_INITIALIZE DriverEntry;

FLTP_GLOBALS FltGlobals;

static
NTSTATUS
FltpCreateNamedDevice(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PCWSTR DeviceName,
    _In_ PCWSTR LinkName,
    _Out_ PDEVICE_OBJECT *DeviceObject)
{
    UNICODE_STRING Name, Link;
    NTSTATUS Status;

    RtlInitUnicodeString(&Name, DeviceName);
    Status = IoCreateDevice(DriverObject,
                            0,
                            &Name,
                            FILE_DEVICE_DISK_FILE_SYSTEM,
                            FILE_DEVICE_SECURE_OPEN,
                            FALSE,
                            DeviceObject);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    RtlInitUnicodeString(&Link, LinkName);
    Status = IoCreateSymbolicLink(&Link, &Name);
    if (!NT_SUCCESS(Status))
    {
        IoDeleteDevice(*DeviceObject);
        *DeviceObject = NULL;
        return Status;
    }

    (*DeviceObject)->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}

static
NTSTATUS
FltpFilterByName(
    _In_ PIRP Irp,
    _In_ PIO_STACK_LOCATION Stack)
{
    PFILTER_NAME Input = Irp->AssociatedIrp.SystemBuffer;
    ULONG InputLength = Stack->Parameters.DeviceIoControl.InputBufferLength;
    ULONG Code = Stack->Parameters.DeviceIoControl.IoControlCode;
    UNICODE_STRING Name;
    PFLT_FILTER Filter;
    PVOID Previous;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    if (Input == NULL ||
        InputLength < FIELD_OFFSET(FILTER_NAME, FilterName) ||
        (Input->Length & 1) ||
        InputLength < FIELD_OFFSET(FILTER_NAME, FilterName) + (ULONG)Input->Length)
    {
        return STATUS_INVALID_PARAMETER;
    }

    Name.Buffer = Input->FilterName;
    Name.Length = Name.MaximumLength = Input->Length;

    if (Code != IOCTL_FILTER_CREATE)
    {
        ASSERT(Code == IOCTL_FILTER_LOAD || Code == IOCTL_FILTER_UNLOAD);
        if (!Name.Length)
            return STATUS_INVALID_PARAMETER;
        if (!SeSinglePrivilegeCheck(SeExports->SeLoadDriverPrivilege, Irp->RequestorMode))
            return STATUS_PRIVILEGE_NOT_HELD;
        return Code == IOCTL_FILTER_LOAD ? FltLoadFilter(&Name) : FltUnloadFilter(&Name);
    }

    if (!Stack->FileObject)
        return STATUS_INVALID_HANDLE;
    Status = FltGetFilterFromName(&Name, &Filter);
    if (!NT_SUCCESS(Status))
        return Status;

    ASSERT(Filter != NULL);
    ASSERT(Filter->Base.Signature == FLT_SIGNATURE_FILTER);
    /* A user handle must keep the allocation alive without blocking filter rundown. */
    FltpReferencePointer(&Filter->Base);
    Previous = InterlockedCompareExchangePointer(&Stack->FileObject->FsContext2, Filter, NULL);
    if (Previous)
    {
        FltpDereferencePointer(&Filter->Base);
        Status = STATUS_INVALID_DEVICE_STATE;
    }
    FltObjectDereference(Filter);
    return Status;
}

static
NTSTATUS
FltpQueryFilter(
    _In_ PIRP Irp,
    _In_ PIO_STACK_LOCATION Stack)
{
    PVOID Buffer = Irp->AssociatedIrp.SystemBuffer;
    ULONG Length = Stack->Parameters.DeviceIoControl.OutputBufferLength;
    FILTER_INFORMATION_CLASS Class;
    PFLT_FILTER Filter;
    ULONG Bytes;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    if (!Buffer || Stack->Parameters.DeviceIoControl.InputBufferLength != sizeof(Class) || Length < sizeof(ULONG))
        return STATUS_INVALID_PARAMETER;
    if (!Stack->FileObject)
        return STATUS_INVALID_HANDLE;
    Filter = ReadPointerAcquire(&Stack->FileObject->FsContext2);
    if (!Filter)
        return STATUS_INVALID_HANDLE;

    ASSERT(Filter->Base.Signature == FLT_SIGNATURE_FILTER);
    Status = FltObjectReference(Filter);
    if (!NT_SUCCESS(Status))
        return Status;

    Class = *(FILTER_INFORMATION_CLASS *)Buffer;
    Status = FltGetFilterInformation(Filter, Class, Buffer, Length, &Bytes);
    FltObjectDereference(Filter);
    if (Length == sizeof(ULONG) && Status == STATUS_BUFFER_TOO_SMALL)
    {
        ASSERT(Bytes > sizeof(ULONG));
        *(PULONG)Buffer = Bytes;
        Irp->IoStatus.Information = sizeof(ULONG);
        return STATUS_SUCCESS;
    }
    if (NT_SUCCESS(Status))
    {
        ASSERT(Bytes <= Length);
        Irp->IoStatus.Information = Bytes;
    }
    return Status;
}

NTSTATUS
NTAPI
FltpControlDispatch(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PFLT_FILTER Filter;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(DeviceObject);

    Irp->IoStatus.Information = 0;

    switch (Stack->MajorFunction)
    {
        case IRP_MJ_CREATE:
        case IRP_MJ_CLEANUP:
            Status = STATUS_SUCCESS;
            break;

        case IRP_MJ_CLOSE:
            ASSERT(Stack->FileObject != NULL);
            Filter = InterlockedExchangePointer(&Stack->FileObject->FsContext2, NULL);
            if (Filter)
            {
                ASSERT(Filter->Base.Signature == FLT_SIGNATURE_FILTER);
                FltpDereferencePointer(&Filter->Base);
            }
            Status = STATUS_SUCCESS;
            break;

        case IRP_MJ_DEVICE_CONTROL:
            switch (Stack->Parameters.DeviceIoControl.IoControlCode)
            {
                case IOCTL_FILTER_LOAD:
                case IOCTL_FILTER_UNLOAD:
                case IOCTL_FILTER_CREATE:
                    Status = FltpFilterByName(Irp, Stack);
                    break;

                case IOCTL_FILTER_GET_INFO:
                    Status = FltpQueryFilter(Irp, Stack);
                    break;

                default:
                    Status = STATUS_INVALID_DEVICE_REQUEST;
                    break;
            }
            break;

        default:
            Status = STATUS_INVALID_DEVICE_REQUEST;
            break;
    }

    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    UNICODE_STRING RoutineName = RTL_CONSTANT_STRING(L"IoIs32bitProcess");
    NTSTATUS Status;
    ULONG Index;

    RtlZeroMemory(&FltGlobals, sizeof(FltGlobals));
    FltGlobals.Is32bitProcess = MmGetSystemRoutineAddress(&RoutineName);
    ExInitializeResourceLite(&FltGlobals.Lock);
    InitializeListHead(&FltGlobals.FilterList);
    InitializeListHead(&FltGlobals.VolumeList);
    InitializeListHead(&FltGlobals.TransactionContextList);
    InitializeListHead(&FltGlobals.TransactionList);
    ExInitializeFastMutex(&FltGlobals.TransactionLock);
    KeInitializeGuardedMutex(&FltGlobals.TransactionCreateLock);
    ExInitializeFastMutex(&FltGlobals.AttachLock);
    FltpInitializeLock(&FltGlobals.ContextLock);
    FltpInitializeLock(&FltGlobals.NameLock);
    KeInitializeSpinLock(&FltGlobals.GeneratedLock);

    Status = FltpDuplicateString(&FltGlobals.ServiceKey, RegistryPath);
    if (!NT_SUCCESS(Status))
    {
        goto Fail;
    }

    Status = FltpCreateNamedDevice(DriverObject,
                                   L"\\FileSystem\\Filters\\FltMgr",
                                   L"\\DosDevices\\FltMgr",
                                   &FltGlobals.ControlDevice);
    if (!NT_SUCCESS(Status))
    {
        goto Fail;
    }

    Status = FltpCreateNamedDevice(DriverObject,
                                   L"\\FileSystem\\Filters\\FltMgrMsg",
                                   L"\\DosDevices\\FltMgrMsg",
                                   &FltGlobals.MessageDevice);
    if (!NT_SUCCESS(Status))
    {
        goto Fail;
    }

    Status = FltpInitializePorts(DriverObject);
    if (!NT_SUCCESS(Status))
    {
        goto Fail;
    }

    for (Index = 0; Index <= IRP_MJ_MAXIMUM_FUNCTION; Index++)
    {
        DriverObject->MajorFunction[Index] = FltpDispatch;
    }

    FltpInitializeFastIo(DriverObject);

    Status = FltpRegisterFsFilterCallbacks(DriverObject);
    if (!NT_SUCCESS(Status))
    {
        goto Fail;
    }

    FltGlobals.DriverObject = DriverObject;

    Status = FltpInitializeVolumes(DriverObject);
    if (!NT_SUCCESS(Status))
    {
        FltGlobals.DriverObject = NULL;
        goto Fail;
    }

    return STATUS_SUCCESS;

Fail:
    if (FltGlobals.MessageDevice != NULL)
    {
        UNICODE_STRING Link = RTL_CONSTANT_STRING(L"\\DosDevices\\FltMgrMsg");
        IoDeleteSymbolicLink(&Link);
        IoDeleteDevice(FltGlobals.MessageDevice);
    }
    if (FltGlobals.ControlDevice != NULL)
    {
        UNICODE_STRING Link = RTL_CONSTANT_STRING(L"\\DosDevices\\FltMgr");
        IoDeleteSymbolicLink(&Link);
        IoDeleteDevice(FltGlobals.ControlDevice);
    }
    FltpFreeString(&FltGlobals.ServiceKey);
    ExDeleteResourceLite(&FltGlobals.Lock);
    return Status;
}
