/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Filter that gives a device the power capabilities the test asks for
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include "IoPowerData.h"

NTKERNELAPI NTSTATUS NTAPI ObReferenceObjectByName(PUNICODE_STRING Name, ULONG Attributes, PACCESS_STATE AccessState,
                                                   ACCESS_MASK Access, POBJECT_TYPE Type, KPROCESSOR_MODE Mode,
                                                   PVOID ParseContext, PVOID *Object);
extern NTSYSAPI POBJECT_TYPE IoDriverObjectType;

static PDEVICE_OBJECT ControlDevice;
static PDEVICE_OBJECT Filter;
static PDEVICE_OBJECT Lower;
static EX_RUNDOWN_REF Rundown;
static POWER_DATA_ANSWER Answer;

static
NTSTATUS
Complete(
    _In_ PIRP Irp,
    _In_ NTSTATUS Status)
{
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static
NTSTATUS
AnswerCapabilities(
    _In_ PIRP Irp)
{
    PDEVICE_CAPABILITIES Capabilities = IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceCapabilities.Capabilities;
    NTSTATUS Status = STATUS_UNSUCCESSFUL;

    if (IoForwardIrpSynchronously(Lower, Irp))
        Status = Irp->IoStatus.Status;
    if (NT_SUCCESS(Status))
    {
        Capabilities->DeviceD1 = Answer.DeviceD1;
        Capabilities->DeviceD2 = Answer.DeviceD2;
        Capabilities->WakeFromD0 = Answer.WakeFrom & 1;
        Capabilities->WakeFromD1 = (Answer.WakeFrom >> 1) & 1;
        Capabilities->WakeFromD2 = (Answer.WakeFrom >> 2) & 1;
        Capabilities->WakeFromD3 = (Answer.WakeFrom >> 3) & 1;
        Capabilities->WarmEjectSupported = Answer.WarmEject;
        Capabilities->SystemWake = Answer.SystemWake;
        Capabilities->DeviceWake = Answer.DeviceWake;
        RtlCopyMemory(Capabilities->DeviceState, Answer.DeviceState, sizeof(Answer.DeviceState));
        Capabilities->D1Latency = Answer.Latency[0];
        Capabilities->D2Latency = Answer.Latency[1];
        Capabilities->D3Latency = Answer.Latency[2];
    }
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

/* Devices of the Plug and Play manager itself, which a caller can find without opening them */
static
PDEVICE_OBJECT
FindRootDevice(
    _In_ PCUNICODE_STRING Name)
{
    UNICODE_STRING DriverName = RTL_CONSTANT_STRING(L"\\Driver\\PnpManager");
    PDEVICE_OBJECT Devices[128], Found = NULL;
    struct
    {
        OBJECT_NAME_INFORMATION Information;
        WCHAR Buffer[128];
    } Current;
    PDRIVER_OBJECT Driver;
    ULONG Count = 0, Index, Length;

    if (!NT_SUCCESS(ObReferenceObjectByName(&DriverName, OBJ_CASE_INSENSITIVE, NULL, 0, IoDriverObjectType, KernelMode,
                                            NULL, (PVOID *)&Driver)))
    {
        return NULL;
    }
    if (!NT_SUCCESS(IoEnumerateDeviceObjectList(Driver, Devices, sizeof(Devices), &Count)))
        Count = min(Count, RTL_NUMBER_OF(Devices));
    ObDereferenceObject(Driver);

    for (Index = 0; Index < Count; Index++)
    {
        if (Found == NULL &&
            NT_SUCCESS(ObQueryNameString(Devices[Index], &Current.Information, sizeof(Current), &Length)) &&
            RtlEqualUnicodeString(&Current.Information.Name, Name, TRUE))
        {
            Found = Devices[Index];
        }
        else
        {
            ObDereferenceObject(Devices[Index]);
        }
    }
    return Found;
}

static
NTSTATUS
Attach(
    _In_reads_bytes_(Length) PWSTR Buffer,
    _In_ ULONG Length)
{
    PDEVICE_OBJECT Target;
    UNICODE_STRING Name;
    NTSTATUS Status;

    if (Filter != NULL || Length > 0x1000)
        return STATUS_INVALID_DEVICE_REQUEST;

    Name.Buffer = Buffer;
    Name.Length = Name.MaximumLength = (USHORT)Length;
    Target = FindRootDevice(&Name);
    if (Target == NULL)
        return STATUS_NO_SUCH_DEVICE;

    Status = IoCreateDevice(ControlDevice->DriverObject, 0, NULL, Target->DeviceType, 0, FALSE, &Filter);
    if (NT_SUCCESS(Status))
    {
        ExInitializeRundownProtection(&Rundown);
        Lower = IoGetAttachedDeviceReference(Target);
        Filter->Flags |= Lower->Flags & (DO_BUFFERED_IO | DO_DIRECT_IO | DO_POWER_PAGABLE | DO_POWER_INRUSH);
        Filter->Characteristics = Lower->Characteristics;
        ObDereferenceObject(Lower);
        Status = IoAttachDeviceToDeviceStackSafe(Filter, Target, &Lower);
        if (NT_SUCCESS(Status))
        {
            Filter->Flags &= ~DO_DEVICE_INITIALIZING;
        }
        else
        {
            IoDeleteDevice(Filter);
            Filter = NULL;
        }
    }
    ObDereferenceObject(Target);
    return Status;
}

static
VOID
Detach(VOID)
{
    if (Filter == NULL)
        return;
    IoDetachDevice(Lower);
    ExWaitForRundownProtectionRelease(&Rundown);
    IoDeleteDevice(Filter);
    Filter = NULL;
}

static
NTSTATUS
Control(
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    ULONG Length = Stack->Parameters.DeviceIoControl.InputBufferLength;

    switch ((Stack->Parameters.DeviceIoControl.IoControlCode >> 2) & 0x3FF)
    {
        case IOCTL_POWER_DATA_ATTACH:
            return Complete(Irp, Attach(Irp->AssociatedIrp.SystemBuffer, Length));

        case IOCTL_POWER_DATA_ANSWER:
            if (Length != sizeof(Answer))
                return Complete(Irp, STATUS_INVALID_PARAMETER);
            RtlCopyMemory(&Answer, Irp->AssociatedIrp.SystemBuffer, sizeof(Answer));
            return Complete(Irp, STATUS_SUCCESS);

        case IOCTL_POWER_DATA_DETACH:
            Detach();
            return Complete(Irp, STATUS_SUCCESS);

        default:
            return Complete(Irp, STATUS_INVALID_DEVICE_REQUEST);
    }
}

static
NTSTATUS
NTAPI
Dispatch(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    BOOLEAN Protected;
    NTSTATUS Status;

    if (DeviceObject == ControlDevice)
    {
        if (Stack->MajorFunction == IRP_MJ_DEVICE_CONTROL)
            return Control(Irp);
        if (Stack->MajorFunction == IRP_MJ_CREATE || Stack->MajorFunction == IRP_MJ_CLOSE ||
            Stack->MajorFunction == IRP_MJ_CLEANUP)
        {
            return Complete(Irp, STATUS_SUCCESS);
        }
        return Complete(Irp, STATUS_INVALID_DEVICE_REQUEST);
    }

    Protected = ExAcquireRundownProtection(&Rundown);
    if (Stack->MajorFunction == IRP_MJ_PNP && Stack->MinorFunction == IRP_MN_QUERY_CAPABILITIES)
    {
        Status = AnswerCapabilities(Irp);
    }
    else
    {
        IoSkipCurrentIrpStackLocation(Irp);
        Status = IoCallDriver(Lower, Irp);
    }
    if (Protected)
        ExReleaseRundownProtection(&Rundown);
    return Status;
}

static
VOID
NTAPI
Unload(
    _In_ PDRIVER_OBJECT DriverObject)
{
    UNREFERENCED_PARAMETER(DriverObject);

    Detach();
    IoDeleteDevice(ControlDevice);
}

NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Device\\Kmtest-IoPowerData");
    ULONG Index;

    UNREFERENCED_PARAMETER(RegistryPath);

    for (Index = 0; Index <= IRP_MJ_MAXIMUM_FUNCTION; Index++)
        DriverObject->MajorFunction[Index] = Dispatch;
    DriverObject->DriverUnload = Unload;
    return IoCreateDevice(DriverObject, 0, &Name, FILE_DEVICE_UNKNOWN, FILE_DEVICE_SECURE_OPEN, TRUE, &ControlDevice);
}
