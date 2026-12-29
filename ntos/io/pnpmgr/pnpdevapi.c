/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The device API device: the configuration manager's queries that any process may make
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include "../ioint.h"
#include <drivers/cmapi.h>
#define NDEBUG
#include <debug.h>

/* Any process opens it, sandboxed ones included: its requests only read the PnP manager's state */
/* FIXME: a low-integrity caller asking for write access is refused, Windows 11 lets it open the device for writing */
#define PNP_DEVAPI_SDDL L"D:P(A;;GA;;;SY)(A;;GA;;;WD)(A;;GA;;;AC)"

static const UNICODE_STRING PnpDevApiDriverName = RTL_CONSTANT_STRING(L"\\Driver\\DeviceApi");

static
NTSTATUS
NTAPI
PnpDevApiCreateClose(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    UNREFERENCED_PARAMETER(DeviceObject);

    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

static
NTSTATUS
PnpDevApiGetPresentInterfaces(
    _In_ PIRP Irp,
    _In_ PIO_STACK_LOCATION Stack)
{
    ULONG InputLength = Stack->Parameters.DeviceIoControl.InputBufferLength;
    ULONG OutputLength = Stack->Parameters.DeviceIoControl.OutputBufferLength;
    CMAPI_INTERFACE_LIST_REQUEST Request;
    PZZWSTR List = NULL;
    PCWSTR Entry;
    ULONG Size;
    NTSTATUS Status;

    if (InputLength < sizeof(Request)) return STATUS_INVALID_PARAMETER;
    RtlCopyMemory(&Request, Irp->AssociatedIrp.SystemBuffer, sizeof(Request));

    Status = IoGetDeviceInterfaces(&Request.InterfaceClassGuid, NULL, 0, &List);
    if (!NT_SUCCESS(Status)) return Status;

    for (Entry = List; *Entry != UNICODE_NULL; Entry += wcslen(Entry) + 1);
    Size = (ULONG)((Entry - List) + 1) * sizeof(WCHAR);

    if (OutputLength < Size)
    {
        if (OutputLength < sizeof(ULONG))
        {
            Status = STATUS_BUFFER_TOO_SMALL;
        }
        else
        {
            *(PULONG)Irp->AssociatedIrp.SystemBuffer = Size;
            Irp->IoStatus.Information = sizeof(ULONG);
            Status = STATUS_BUFFER_OVERFLOW;
        }
    }
    else
    {
        RtlCopyMemory(Irp->AssociatedIrp.SystemBuffer, List, Size);
        Irp->IoStatus.Information = Size;
        Status = STATUS_SUCCESS;
    }

    ExFreePool(List);
    return Status;
}

static
NTSTATUS
PnpDevApiGetDeviceStatus(
    _In_ PIRP Irp,
    _In_ PIO_STACK_LOCATION Stack)
{
    ULONG InputLength = Stack->Parameters.DeviceIoControl.InputBufferLength;
    PWSTR Instance = Irp->AssociatedIrp.SystemBuffer;
    PLUGPLAY_CONTROL_STATUS_DATA Data = { 0 };
    PCMAPI_DEVICE_STATUS Result;
    NTSTATUS Status;

    if (Stack->Parameters.DeviceIoControl.OutputBufferLength < sizeof(*Result)) return STATUS_BUFFER_TOO_SMALL;

    if (InputLength < 2 * sizeof(WCHAR) ||
        InputLength > CMAPI_MAX_DEVICE_ID_CHARS * sizeof(WCHAR) ||
        InputLength % sizeof(WCHAR) != 0 ||
        wcsnlen(Instance, InputLength / sizeof(WCHAR)) != InputLength / sizeof(WCHAR) - 1)
    {
        return STATUS_INVALID_PARAMETER;
    }

    RtlInitUnicodeString(&Data.DeviceInstance, Instance);
    Data.Operation = PNP_GET_DEVICE_STATUS;
    if (!PiPlugPlayControlDevice(PlugPlayControlDeviceStatus, &Data, sizeof(Data), KernelMode, &Status))
    {
        ASSERT(FALSE);
        return STATUS_INVALID_DEVICE_REQUEST;
    }
    if (!NT_SUCCESS(Status)) return Status;

    Result = Irp->AssociatedIrp.SystemBuffer;
    Result->Status = Data.DeviceStatus;
    Result->Problem = Data.DeviceProblem;
    Irp->IoStatus.Information = sizeof(*Result);
    return STATUS_SUCCESS;
}

static
NTSTATUS
PnpDevApiGetDeviceProperty(
    _In_ PIRP Irp,
    _In_ PIO_STACK_LOCATION Stack)
{
    ULONG InputLength = Stack->Parameters.DeviceIoControl.InputBufferLength;
    ULONG OutputLength = Stack->Parameters.DeviceIoControl.OutputBufferLength;
    PCMAPI_PROPERTY_REQUEST Request = Irp->AssociatedIrp.SystemBuffer;
    PCMAPI_PROPERTY_RESULT Result = Irp->AssociatedIrp.SystemBuffer;
    UNICODE_STRING Instance;
    PDEVICE_OBJECT Pdo;
    DEVPROPKEY Key;
    DEVPROPTYPE Type;
    ULONG Size, Chars;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Irp->IoStatus.Information == 0);

    if (OutputLength < sizeof(*Result))
        return STATUS_BUFFER_TOO_SMALL;
    if (InputLength < FIELD_OFFSET(CMAPI_PROPERTY_REQUEST, Instance) + 2 * sizeof(WCHAR) ||
        InputLength > FIELD_OFFSET(CMAPI_PROPERTY_REQUEST, Instance) + sizeof(Request->Instance) ||
        InputLength % sizeof(WCHAR))
        return STATUS_INVALID_PARAMETER;

    Chars = (InputLength - FIELD_OFFSET(CMAPI_PROPERTY_REQUEST, Instance)) / sizeof(WCHAR);
    ASSERT(Chars <= RTL_NUMBER_OF(Request->Instance));
    if (wcsnlen(Request->Instance, Chars) != Chars - 1)
        return STATUS_INVALID_PARAMETER;

    Key = Request->Key;
    if (!CmApiIsLiveProperty(&Key))
        return STATUS_ACCESS_DENIED;

    RtlInitUnicodeString(&Instance, Request->Instance);
    ASSERT(Instance.Length == (Chars - 1) * sizeof(WCHAR));
    Pdo = IopGetDeviceObjectFromDeviceInstance(&Instance);
    if (!Pdo)
        return STATUS_NO_SUCH_DEVICE;

    Status = IoGetDevicePropertyData(Pdo, &Key, LOCALE_NEUTRAL, 0, OutputLength - sizeof(*Result), Result + 1, &Size, &Type);
    ObDereferenceObject(Pdo);
    if (Status != STATUS_BUFFER_TOO_SMALL && !NT_SUCCESS(Status))
        return Status;

    Result->Type = Type;
    Result->Size = Size;
    Irp->IoStatus.Information = sizeof(*Result);
    if (Status == STATUS_BUFFER_TOO_SMALL)
    {
        ASSERT(Size > OutputLength - sizeof(*Result));
        return STATUS_BUFFER_OVERFLOW;
    }
    ASSERT(Size <= OutputLength - sizeof(*Result));
    Irp->IoStatus.Information += Size;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
PnpDevApiDeviceControl(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(DeviceObject);

    PAGED_CODE();

    Irp->IoStatus.Information = 0;
    switch (Stack->Parameters.DeviceIoControl.IoControlCode)
    {
        case IOCTL_CMAPI_GET_PRESENT_INTERFACES:
            Status = PnpDevApiGetPresentInterfaces(Irp, Stack);
            break;

        case IOCTL_CMAPI_GET_DEVICE_STATUS:
            Status = PnpDevApiGetDeviceStatus(Irp, Stack);
            break;

        case IOCTL_CMAPI_GET_DEVICE_PROPERTY:
            Status = PnpDevApiGetDeviceProperty(Irp, Stack);
            break;

        /* TODO: the other configuration manager queries (the device tree, notifications) */
        default:
            Status = STATUS_INVALID_DEVICE_REQUEST;
            break;
    }

    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static
NTSTATUS
NTAPI
PnpDevApiDriverInit(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_opt_ PUNICODE_STRING RegistryPath)
{
    UNICODE_STRING DeviceName = RTL_CONSTANT_STRING(CMAPI_DEVICE_NAME);
    UNICODE_STRING Sddl = RTL_CONSTANT_STRING(PNP_DEVAPI_SDDL);
    PDEVICE_OBJECT DeviceObject;
    ULONG Index;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(RegistryPath);

    for (Index = 0; Index <= IRP_MJ_MAXIMUM_FUNCTION; Index++)
    {
        DriverObject->MajorFunction[Index] = IopInvalidDeviceRequest;
    }
    DriverObject->MajorFunction[IRP_MJ_CREATE] = PnpDevApiCreateClose;
    DriverObject->MajorFunction[IRP_MJ_CLOSE] = PnpDevApiCreateClose;
    DriverObject->MajorFunction[IRP_MJ_DEVICE_CONTROL] = PnpDevApiDeviceControl;

    Status = IoCreateDeviceSecure(DriverObject,
                                  0,
                                  &DeviceName,
                                  FILE_DEVICE_UNKNOWN,
                                  FILE_DEVICE_SECURE_OPEN,
                                  FALSE,
                                  &Sddl,
                                  NULL,
                                  &DeviceObject);
    if (!NT_SUCCESS(Status)) return Status;

    InterlockedAnd((PLONG)&DeviceObject->Flags, ~DO_DEVICE_INITIALIZING);
    return STATUS_SUCCESS;
}

/* PUBLIC FUNCTIONS ***********************************************************/

NTSTATUS
PnpDevApiInitialize(VOID)
{
    UNICODE_STRING DirectoryName = RTL_CONSTANT_STRING(L"\\Device\\DeviceApi");
    OBJECT_ATTRIBUTES ObjectAttributes;
    HANDLE Directory;
    NTSTATUS Status;

    PAGED_CODE();

    InitializeObjectAttributes(&ObjectAttributes,
                               &DirectoryName,
                               OBJ_CASE_INSENSITIVE | OBJ_PERMANENT | OBJ_KERNEL_HANDLE,
                               NULL,
                               SePublicDefaultUnrestrictedSd);
    Status = ZwCreateDirectoryObject(&Directory, DIRECTORY_ALL_ACCESS, &ObjectAttributes);
    if (!NT_SUCCESS(Status)) return Status;
    ZwClose(Directory);

    return IoCreateDriver((PUNICODE_STRING)&PnpDevApiDriverName, PnpDevApiDriverInit);
}
