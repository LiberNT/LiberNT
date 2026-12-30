/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Filter engine service state test
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>
#include <ndis.h>
#include <fwpsk.h>
#include <fwpmk.h>

#define NDEBUG
#include <debug.h>

#include "wfp_state.h"

static KMT_MESSAGE_HANDLER TestMessageHandler;

static WFPSTATE_REPORT Report;
static FAST_MUTEX ReportLock;
static HANDLE ChangeHandle;

static
VOID
NTAPI
StateChanged(
    _Inout_ VOID *Context,
    _In_ FWPM_SERVICE_STATE NewState)
{
    KIRQL Irql = KeGetCurrentIrql();
    FWPM_SERVICE_STATE Current = FwpmBfeStateGet0();

    ExAcquireFastMutex(&ReportLock);
    if (Context != &Report)
        Report.WrongContext++;
    if (Irql != PASSIVE_LEVEL)
        Report.WrongIrql++;
    if (Current != NewState)
        Report.Mismatched++;
    if (Report.Count < WFPSTATE_MAX_CHANGES)
        Report.Changes[Report.Count] = NewState;
    Report.Count++;
    ExReleaseFastMutex(&ReportLock);
}

static
VOID
TestParameters(
    _In_ PDEVICE_OBJECT DeviceObject)
{
    HANDLE Handle = NULL;
    KIRQL Irql;
    NTSTATUS Status;

    Status = FwpmBfeStateSubscribeChanges0(NULL, StateChanged, &Report, &Handle);
    ok_eq_hex(Status, STATUS_FWP_NULL_POINTER);
    ok_eq_pointer(Handle, NULL);
    Status = FwpmBfeStateSubscribeChanges0(DeviceObject, NULL, &Report, &Handle);
    ok_eq_hex(Status, STATUS_FWP_NULL_POINTER);
    ok_eq_pointer(Handle, NULL);
    Status = FwpmBfeStateSubscribeChanges0(DeviceObject, StateChanged, &Report, NULL);
    ok_eq_hex(Status, STATUS_FWP_NULL_POINTER);
    Status = FwpmBfeStateUnsubscribeChanges0(NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);

    KeRaiseIrql(APC_LEVEL, &Irql);
    Status = FwpmBfeStateSubscribeChanges0(DeviceObject, StateChanged, &Report, &Handle);
    KeLowerIrql(Irql);
    ok_eq_hex(Status, STATUS_NOT_SUPPORTED);
    ok_eq_pointer(Handle, NULL);
}

static
VOID
Unsubscribe(VOID)
{
    NTSTATUS Status;

    if (ChangeHandle == NULL)
        return;
    Status = FwpmBfeStateUnsubscribeChanges0(ChangeHandle);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ChangeHandle = NULL;
}

NTSTATUS
TestEntry(
    IN PDRIVER_OBJECT DriverObject,
    IN PCUNICODE_STRING RegistryPath,
    OUT PCWSTR *DeviceName,
    IN OUT INT *Flags)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(DriverObject);
    UNREFERENCED_PARAMETER(RegistryPath);
    UNREFERENCED_PARAMETER(Flags);

    ExInitializeFastMutex(&ReportLock);
    *DeviceName = L"WfpState";
    KmtRegisterMessageHandler(0, NULL, TestMessageHandler);
    return STATUS_SUCCESS;
}

VOID
TestUnload(
    IN PDRIVER_OBJECT DriverObject)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(DriverObject);

    Unsubscribe();
}

static
NTSTATUS
TestMessageHandler(
    IN PDEVICE_OBJECT DeviceObject,
    IN ULONG ControlCode,
    IN PVOID Buffer OPTIONAL,
    IN SIZE_T InLength,
    IN OUT PSIZE_T OutLength)
{
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(InLength);

    if (Buffer == NULL || *OutLength < sizeof(Report))
        return STATUS_BUFFER_TOO_SMALL;

    switch (ControlCode)
    {
        case IOCTL_WFPSTATE_SUBSCRIBE:
            TestParameters(DeviceObject);
            RtlZeroMemory(&Report, sizeof(Report));
            Status = FwpmBfeStateSubscribeChanges0(DeviceObject, StateChanged, &Report, &ChangeHandle);
            ok_eq_hex(Status, STATUS_SUCCESS);
            ok(ChangeHandle != NULL, "No handle\n");
            break;

        case IOCTL_WFPSTATE_QUERY:
            break;

        case IOCTL_WFPSTATE_UNSUBSCRIBE:
            Unsubscribe();
            break;

        default:
            return STATUS_NOT_SUPPORTED;
    }

    ExAcquireFastMutex(&ReportLock);
    Report.Current = FwpmBfeStateGet0();
    RtlCopyMemory(Buffer, &Report, sizeof(Report));
    ExReleaseFastMutex(&ReportLock);
    *OutLength = sizeof(Report);
    return STATUS_SUCCESS;
}
