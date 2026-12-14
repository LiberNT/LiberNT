/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Reports the identifier list and start identifier a driver receives with a quota query
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include "IoQueryQuota.h"

static KMT_IRP_HANDLER QueryQuotaHandler;
static KMT_IRP_HANDLER ControlHandler;
static KSTART_ROUTINE ReadInputThread;

static PDEVICE_OBJECT TestDevice;
static QUERYQUOTA_STATE State;

typedef struct _READ_INPUT_CONTEXT
{
    PVOID List;
    PVOID StartSid;
} READ_INPUT_CONTEXT, *PREAD_INPUT_CONTEXT;

static
VOID
NTAPI
ReadInputThread(
    _In_ PVOID Context)
{
    PREAD_INPUT_CONTEXT Input = Context;
    NTSTATUS Status;

    if (Input->List != NULL)
    {
        Status = STATUS_SUCCESS;
        _SEH2_TRY
        {
            RtlCopyMemory(State.List, Input->List, min(State.ListLength, sizeof(State.List)));
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
        State.ListReadStatus = Status;
    }

    if (Input->StartSid != NULL)
    {
        Status = STATUS_SUCCESS;
        _SEH2_TRY
        {
            RtlCopyMemory(State.StartSid, Input->StartSid, sizeof(State.StartSid));
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
        State.StartSidReadStatus = Status;
    }

    PsTerminateSystemThread(STATUS_SUCCESS);
}

static
VOID
ReadInputInSystemProcess(
    _In_ PREAD_INPUT_CONTEXT Input)
{
    HANDLE ThreadHandle;
    PVOID Thread;
    NTSTATUS Status;

    Status = PsCreateSystemThread(&ThreadHandle, THREAD_ALL_ACCESS, NULL, NULL, NULL, ReadInputThread, Input);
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
QueryQuotaHandler(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PIO_STACK_LOCATION IoStackLocation)
{
    READ_INPUT_CONTEXT Input;

    UNREFERENCED_PARAMETER(DeviceObject);

    ok_irql(PASSIVE_LEVEL);

    Input.List = IoStackLocation->Parameters.QueryQuota.SidList;
    Input.StartSid = IoStackLocation->Parameters.QueryQuota.StartSid;

    State.Calls++;
    State.StackFlags = IoStackLocation->Flags;
    State.HasList = Input.List != NULL;
    State.ListInSystemSpace = Input.List > MmHighestUserAddress;
    State.ListLength = IoStackLocation->Parameters.QueryQuota.SidListLength;
    State.HasStartSid = Input.StartSid != NULL;
    State.StartSidInSystemSpace = Input.StartSid > MmHighestUserAddress;

    if (State.ListInSystemSpace && State.ListLength > sizeof(State.List))
        Input.List = NULL;
    if (Input.List != NULL || Input.StartSid != NULL)
        ReadInputInSystemProcess(&Input);

    Irp->IoStatus.Status = STATUS_NO_MORE_ENTRIES;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_NO_MORE_ENTRIES;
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

    if (ControlCode == IOCTL_QUERYQUOTA_STATE &&
        IoStackLocation->Parameters.DeviceIoControl.OutputBufferLength >= sizeof(State))
    {
        RtlCopyMemory(Irp->AssociatedIrp.SystemBuffer, &State, sizeof(State));
        RtlZeroMemory(&State, sizeof(State));
        State.ListReadStatus = STATUS_NOT_FOUND;
        State.StartSidReadStatus = STATUS_NOT_FOUND;
        Information = sizeof(State);
        Status = STATUS_SUCCESS;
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
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Device\\" IO_QUERYQUOTA_DEVICE);
    NTSTATUS Status;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(RegistryPath);
    UNREFERENCED_PARAMETER(Flags);

    *DeviceName = L"IoQueryQuota";

    State.ListReadStatus = STATUS_NOT_FOUND;
    State.StartSidReadStatus = STATUS_NOT_FOUND;

    Status = IoCreateDevice(DriverObject, 0, &Name, FILE_DEVICE_UNKNOWN, 0, FALSE, &TestDevice);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return Status;

    KmtRegisterIrpHandler(IRP_MJ_QUERY_QUOTA, TestDevice, QueryQuotaHandler);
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

    KmtUnregisterIrpHandler(IRP_MJ_QUERY_QUOTA, TestDevice, QueryQuotaHandler);
    KmtUnregisterIrpHandler(IRP_MJ_DEVICE_CONTROL, TestDevice, ControlHandler);
    IoDeleteDevice(TestDevice);
    TestDevice = NULL;
}
