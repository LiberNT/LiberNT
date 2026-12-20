/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Reports the attribute list a driver receives with an extended attribute query
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include "IoQueryEa.h"

static KMT_IRP_HANDLER QueryEaHandler;
static KMT_IRP_HANDLER ControlHandler;
static KSTART_ROUTINE ReadListThread;

static PDEVICE_OBJECT TestDevice;
static QUERYEA_STATE State;
static ULONG KernelList[4];

static
VOID
NTAPI
ReadListThread(
    _In_ PVOID Context)
{
    NTSTATUS Status = STATUS_SUCCESS;

    _SEH2_TRY
    {
        RtlCopyMemory(State.List, Context, min(State.ListLength, sizeof(State.List)));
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
ReadListInSystemProcess(
    _In_ PVOID List)
{
    HANDLE ThreadHandle;
    PVOID Thread;
    NTSTATUS Status;

    Status = PsCreateSystemThread(&ThreadHandle, THREAD_ALL_ACCESS, NULL, NULL, NULL, ReadListThread, List);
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
QueryEaHandler(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PIO_STACK_LOCATION IoStackLocation)
{
    PVOID List = IoStackLocation->Parameters.QueryEa.EaList;

    UNREFERENCED_PARAMETER(DeviceObject);

    ok_irql(PASSIVE_LEVEL);

    State.Calls++;
    State.BufferFlags = Irp->Flags & (IRP_BUFFERED_IO | IRP_DEALLOCATE_BUFFER | IRP_INPUT_OPERATION);
    State.HasSystemBuffer = Irp->AssociatedIrp.SystemBuffer != NULL;
    State.HasList = List != NULL;
    State.ListInSystemSpace = List > MmHighestUserAddress;
    State.ListIsCallersBuffer = List == KernelList;
    State.ListLength = IoStackLocation->Parameters.QueryEa.EaListLength;

    /* An address the service did not check is only read when it is a user address */
    if (List != NULL && (!State.ListInSystemSpace || State.ListLength <= sizeof(State.List)))
        ReadListInSystemProcess(List);

    Irp->IoStatus.Status = STATUS_NO_EAS_ON_FILE;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_NO_EAS_ON_FILE;
}

static
NTSTATUS
QueryFromKernel(VOID)
{
    UNICODE_STRING DeviceName = RTL_CONSTANT_STRING(L"\\Device\\" IO_QUERYEA_DEVICE);
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatus;
    ULONG Buffer[8];
    HANDLE Handle;
    NTSTATUS Status;

    InitializeObjectAttributes(&ObjectAttributes, &DeviceName, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = ZwOpenFile(&Handle, FILE_READ_EA | SYNCHRONIZE, &ObjectAttributes, &IoStatus, 0,
                        FILE_SYNCHRONOUS_IO_NONALERT);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return Status;

    RtlFillMemory(KernelList, sizeof(KernelList), 0x5A);
    Status = ZwQueryEaFile(Handle, &IoStatus, Buffer, sizeof(Buffer), FALSE, KernelList, sizeof(KernelList), NULL, TRUE);
    ok_eq_hex(Status, STATUS_NO_EAS_ON_FILE);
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
    ULONG ControlCode = IoStackLocation->Parameters.DeviceIoControl.IoControlCode;
    ULONG_PTR Information = 0;
    NTSTATUS Status = STATUS_INVALID_DEVICE_REQUEST;

    UNREFERENCED_PARAMETER(DeviceObject);

    if (ControlCode == IOCTL_QUERYEA_STATE &&
        IoStackLocation->Parameters.DeviceIoControl.OutputBufferLength >= sizeof(State))
    {
        RtlCopyMemory(Irp->AssociatedIrp.SystemBuffer, &State, sizeof(State));
        RtlZeroMemory(&State, sizeof(State));
        State.ReadStatus = STATUS_NOT_FOUND;
        Information = sizeof(State);
        Status = STATUS_SUCCESS;
    }
    else if (ControlCode == IOCTL_QUERYEA_KERNEL)
    {
        Status = QueryFromKernel();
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
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Device\\" IO_QUERYEA_DEVICE);
    NTSTATUS Status;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(RegistryPath);
    UNREFERENCED_PARAMETER(Flags);

    *DeviceName = L"IoQueryEa";

    Status = IoCreateDevice(DriverObject, 0, &Name, FILE_DEVICE_UNKNOWN, 0, FALSE, &TestDevice);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return Status;

    KmtRegisterIrpHandler(IRP_MJ_QUERY_EA, TestDevice, QueryEaHandler);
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

    KmtUnregisterIrpHandler(IRP_MJ_QUERY_EA, TestDevice, QueryEaHandler);
    KmtUnregisterIrpHandler(IRP_MJ_DEVICE_CONTROL, TestDevice, ControlHandler);
    IoDeleteDevice(TestDevice);
    TestDevice = NULL;
}
