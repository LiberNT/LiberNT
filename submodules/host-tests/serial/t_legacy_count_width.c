/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Legacy serial mouse enumeration stores the read count in a pointer-sized object
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/serial/serenum/detect.c"
#include <hostrt.h>

static PIO_STATUS_BLOCK ReadIoStatus;
static ULONG ReadRequests;
static ULONG_PTR ReadInformation;

NTSTATUS NTAPI
ObOpenObjectByPointer(
    PVOID Object,
    ULONG HandleAttributes,
    PACCESS_STATE PassedAccessState,
    ACCESS_MASK DesiredAccess,
    POBJECT_TYPE ObjectType,
    KPROCESSOR_MODE AccessMode,
    PHANDLE Handle)
{
    *Handle = (HANDLE)1;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
ZwClose(HANDLE Handle)
{
    return STATUS_SUCCESS;
}

PIRP NTAPI
IoBuildDeviceIoControlRequest(
    ULONG IoControlCode,
    PDEVICE_OBJECT DeviceObject,
    PVOID InputBuffer,
    ULONG InputBufferLength,
    PVOID OutputBuffer,
    ULONG OutputBufferLength,
    BOOLEAN InternalDeviceIoControl,
    PKEVENT Event,
    PIO_STATUS_BLOCK IoStatusBlock)
{
    IoStatusBlock->Status = STATUS_SUCCESS;
    IoStatusBlock->Information = 0;
    return (PIRP)1;
}

PIRP NTAPI
IoBuildSynchronousFsdRequest(
    ULONG MajorFunction,
    PDEVICE_OBJECT DeviceObject,
    PVOID Buffer,
    ULONG Length,
    PLARGE_INTEGER StartingOffset,
    PKEVENT Event,
    PIO_STATUS_BLOCK IoStatusBlock)
{
    ReadIoStatus = IoStatusBlock;
    ReadRequests++;
    return (PIRP)1;
}

NTSTATUS NTAPI
KeWaitForSingleObject(
    PVOID Object,
    KWAIT_REASON WaitReason,
    KPROCESSOR_MODE WaitMode,
    BOOLEAN Alertable,
    PLARGE_INTEGER Timeout)
{
    return STATUS_SUCCESS;
}

NTSTATUS FASTCALL
IofCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    if (ReadIoStatus != NULL)
    {
        ReadIoStatus->Status = STATUS_SUCCESS;
        ReadIoStatus->Information = ReadInformation;
    }
    return STATUS_SUCCESS;
}

int main(void)
{
    static const ULONG_PTR Counts[] = { 0, 1, 15, 16 };
    DEVICE_OBJECT DeviceObject;
    DEVICE_OBJECT LowerDevice;
    NTSTATUS Status;
    ULONG Index;

    RtlZeroMemory(&DeviceObject, sizeof(DeviceObject));
    RtlZeroMemory(&LowerDevice, sizeof(LowerDevice));
    for (Index = 0; Index < sizeof(Counts) / sizeof(Counts[0]); Index++)
    {
        ReadIoStatus = NULL;
        ReadRequests = 0;
        ReadInformation = Counts[Index];
        Status = SerenumDetectLegacyDevice(&DeviceObject, &LowerDevice);
        HOST_CHECK(Status == STATUS_DEVICE_NOT_CONNECTED);
        HOST_CHECK(ReadRequests == 1);
    }
    return HOST_CHECK_DONE();
}
