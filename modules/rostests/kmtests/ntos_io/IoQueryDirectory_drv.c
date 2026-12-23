/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Reports the search pattern a driver receives with a directory query
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include "IoQueryDirectory.h"

static KMT_IRP_HANDLER DirectoryHandler;
static KMT_IRP_HANDLER ControlHandler;
static KSTART_ROUTINE ReadPatternThread;

static PDEVICE_OBJECT TestDevice;
static QUERYDIR_STATE State;
static BOOLEAN HoldNext;
static PIRP HeldIrp;
static WCHAR KernelPattern[QUERYDIR_LIMIT / sizeof(WCHAR)];

static
VOID
NTAPI
ReadPatternThread(
    _In_ PVOID Context)
{
    PUNICODE_STRING Name = Context;
    NTSTATUS Status = STATUS_SUCCESS;

    _SEH2_TRY
    {
        RtlCopyMemory(State.Text, Name->Buffer, min(Name->Length, sizeof(State.Text) - sizeof(WCHAR)));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    State.ReadStatus = Status;
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static
VOID
ReadPatternInSystemProcess(
    _In_ PUNICODE_STRING Name)
{
    HANDLE ThreadHandle;
    PVOID Thread;
    NTSTATUS Status;

    Status = PsCreateSystemThread(&ThreadHandle, THREAD_ALL_ACCESS, NULL, NULL, NULL, ReadPatternThread, Name);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    Status = ObReferenceObjectByHandle(ThreadHandle, SYNCHRONIZE, *PsThreadType, KernelMode, &Thread, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Status = KeWaitForSingleObject(Thread, Executive, KernelMode, FALSE, NULL);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ObDereferenceObject(Thread);
    }
    ZwClose(ThreadHandle);
}

static
NTSTATUS
DirectoryHandler(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PIO_STACK_LOCATION IoStackLocation)
{
    PUNICODE_STRING Name = IoStackLocation->Parameters.QueryDirectory.FileName;
    ULONG_PTR LowLimit, HighLimit;

    UNREFERENCED_PARAMETER(DeviceObject);

    ok_irql(PASSIVE_LEVEL);

    State.Calls++;
    State.BufferFlags = Irp->Flags & (IRP_BUFFERED_IO | IRP_DEALLOCATE_BUFFER | IRP_INPUT_OPERATION);
    State.HasSystemBuffer = Irp->AssociatedIrp.SystemBuffer != NULL;
    State.HasMdl = Irp->MdlAddress != NULL;

    if (IoStackLocation->MinorFunction != IRP_MN_QUERY_DIRECTORY)
    {
        ok_eq_uint(IoStackLocation->MinorFunction, IRP_MN_NOTIFY_CHANGE_DIRECTORY);
        Irp->IoStatus.Status = STATUS_NO_MORE_FILES;
        Irp->IoStatus.Information = 0;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_NO_MORE_FILES;
    }

    State.HasName = Name != NULL;
    if (Name != NULL)
    {
        IoGetStackLimits(&LowLimit, &HighLimit);
        State.NameInSystemSpace = (PVOID)Name > MmHighestUserAddress;
        State.TextInSystemSpace = (PVOID)Name->Buffer > MmHighestUserAddress;
        State.NameOnStack = (ULONG_PTR)Name >= LowLimit && (ULONG_PTR)Name < HighLimit;
        State.TextIsCallersBuffer = Name->Buffer == KernelPattern;
        State.Length = Name->Length;
        State.MaximumLength = Name->MaximumLength;
    }

    if (HoldNext)
    {
        HoldNext = FALSE;
        IoMarkIrpPending(Irp);
        HeldIrp = Irp;
        return STATUS_PENDING;
    }

    if (Name != NULL)
        ReadPatternInSystemProcess(Name);

    Irp->IoStatus.Status = STATUS_NO_MORE_FILES;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_NO_MORE_FILES;
}

static
VOID
ReleaseHeldRequest(VOID)
{
    PIRP Irp = HeldIrp;
    PUNICODE_STRING Name;

    if (Irp == NULL)
        return;

    HeldIrp = NULL;
    Name = IoGetCurrentIrpStackLocation(Irp)->Parameters.QueryDirectory.FileName;
    if (Name != NULL && State.NameInSystemSpace && State.TextInSystemSpace && !State.NameOnStack)
        ReadPatternInSystemProcess(Name);

    Irp->IoStatus.Status = STATUS_NO_MORE_FILES;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

static
NTSTATUS
QueryFromKernel(VOID)
{
    UNICODE_STRING DeviceName = RTL_CONSTANT_STRING(L"\\Device\\" IO_QUERYDIR_DEVICE);
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatus;
    UNICODE_STRING Pattern;
    UCHAR Buffer[64];
    HANDLE Handle;
    NTSTATUS Status;
    ULONG i;

    InitializeObjectAttributes(&ObjectAttributes, &DeviceName, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = ZwOpenFile(&Handle, FILE_LIST_DIRECTORY | SYNCHRONIZE, &ObjectAttributes, &IoStatus, 0,
                        FILE_SYNCHRONOUS_IO_NONALERT);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return Status;

    for (i = 0; i < RTL_NUMBER_OF(KernelPattern); i++)
        KernelPattern[i] = L'k';
    Pattern.Buffer = KernelPattern;
    Pattern.Length = sizeof(KernelPattern);
    Pattern.MaximumLength = sizeof(KernelPattern);

    Status = ZwQueryDirectoryFile(Handle, NULL, NULL, NULL, &IoStatus, Buffer, sizeof(Buffer),
                                  FileNamesInformation, FALSE, &Pattern, TRUE);
    ok_eq_hex(Status, STATUS_NO_MORE_FILES);
    ZwClose(Handle);
    return STATUS_SUCCESS;
}

static
NTSTATUS
ControlHandler(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PIO_STACK_LOCATION IoStackLocation)
{
    ULONG_PTR Information = 0;
    NTSTATUS Status = STATUS_SUCCESS;

    UNREFERENCED_PARAMETER(DeviceObject);

    switch (IoStackLocation->Parameters.DeviceIoControl.IoControlCode)
    {
        case IOCTL_QUERYDIR_STATE:
            if (IoStackLocation->Parameters.DeviceIoControl.OutputBufferLength < sizeof(State))
            {
                Status = STATUS_BUFFER_TOO_SMALL;
                break;
            }
            RtlCopyMemory(Irp->AssociatedIrp.SystemBuffer, &State, sizeof(State));
            Information = sizeof(State);
            RtlZeroMemory(&State, sizeof(State));
            State.ReadStatus = STATUS_NOT_FOUND;
            break;

        case IOCTL_QUERYDIR_HOLD:
            HoldNext = TRUE;
            break;

        case IOCTL_QUERYDIR_RELEASE:
            HoldNext = FALSE;
            ReleaseHeldRequest();
            break;

        case IOCTL_QUERYDIR_MODE:
            if (IoStackLocation->Parameters.DeviceIoControl.InputBufferLength < sizeof(ULONG))
            {
                Status = STATUS_INVALID_PARAMETER;
                break;
            }
            TestDevice->Flags &= ~(DO_BUFFERED_IO | DO_DIRECT_IO);
            if (*(PULONG)Irp->AssociatedIrp.SystemBuffer == QUERYDIR_MODE_BUFFERED)
                TestDevice->Flags |= DO_BUFFERED_IO;
            else if (*(PULONG)Irp->AssociatedIrp.SystemBuffer == QUERYDIR_MODE_DIRECT)
                TestDevice->Flags |= DO_DIRECT_IO;
            break;

        case IOCTL_QUERYDIR_KERNEL:
            Status = QueryFromKernel();
            break;

        default:
            Status = STATUS_INVALID_DEVICE_REQUEST;
            break;
    }

    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Information;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

NTSTATUS
TestEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PCUNICODE_STRING RegistryPath,
    _Out_ PCWSTR *DeviceName,
    _Inout_ INT *Flags)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Device\\" IO_QUERYDIR_DEVICE);
    NTSTATUS Status;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(RegistryPath);
    UNREFERENCED_PARAMETER(Flags);

    *DeviceName = L"IoQueryDirectory";
    State.ReadStatus = STATUS_NOT_FOUND;

    Status = IoCreateDevice(DriverObject, 0, &Name, FILE_DEVICE_UNKNOWN, 0, FALSE, &TestDevice);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return Status;

    KmtRegisterIrpHandler(IRP_MJ_DIRECTORY_CONTROL, TestDevice, DirectoryHandler);
    KmtRegisterIrpHandler(IRP_MJ_DEVICE_CONTROL, TestDevice, ControlHandler);
    TestDevice->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}

VOID
TestUnload(
    _In_ PDRIVER_OBJECT DriverObject)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(DriverObject);

    if (TestDevice == NULL)
        return;

    ok_eq_pointer(HeldIrp, NULL);
    KmtUnregisterIrpHandler(IRP_MJ_DIRECTORY_CONTROL, TestDevice, DirectoryHandler);
    KmtUnregisterIrpHandler(IRP_MJ_DEVICE_CONTROL, TestDevice, ControlHandler);
    IoDeleteDevice(TestDevice);
    TestDevice = NULL;
}
