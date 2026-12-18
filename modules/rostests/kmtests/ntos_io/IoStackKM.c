/*
 * PROJECT:         LiberNT kernel-mode tests
 * LICENSE:         GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:         Kernel-Mode Test Suite device stack API
 */

#include <kmt_test.h>

#define NDEBUG
#include <debug.h>

static PDEVICE_OBJECT DetachSource;
static PDEVICE_OBJECT DetachTarget;
static LONG DetachCalls;

static
VOID
NTAPI
TestFastIoDetachDevice(
    _In_ PDEVICE_OBJECT SourceDevice,
    _In_ PDEVICE_OBJECT TargetDevice)
{
    DetachCalls++;
    DetachSource = SourceDevice;
    DetachTarget = TargetDevice;
    IoDetachDevice(TargetDevice);
    IoDeleteDevice(SourceDevice);
}

static
VOID
TestDeleteAttached(VOID)
{
    FAST_IO_DISPATCH FastIo;
    PFAST_IO_DISPATCH OldFastIo;
    PDEVICE_OBJECT Lower = NULL;
    PDEVICE_OBJECT Upper = NULL;
    NTSTATUS Status;

    Status = IoCreateDevice(KmtDriverObject, 0, NULL, FILE_DEVICE_UNKNOWN, 0, FALSE, &Lower);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return;
    Status = IoCreateDevice(KmtDriverObject, 0, NULL, FILE_DEVICE_UNKNOWN, 0, FALSE, &Upper);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        IoDeleteDevice(Lower);
        return;
    }
    Lower->Flags &= ~DO_DEVICE_INITIALIZING;
    Upper->Flags &= ~DO_DEVICE_INITIALIZING;
    ok_eq_pointer(IoAttachDeviceToDeviceStack(Upper, Lower), Lower);

    RtlZeroMemory(&FastIo, sizeof(FastIo));
    FastIo.SizeOfFastIoDispatch = sizeof(FastIo);
    FastIo.FastIoDetachDevice = TestFastIoDetachDevice;
    DetachCalls = 0;
    DetachSource = DetachTarget = NULL;
    OldFastIo = KmtDriverObject->FastIoDispatch;
    KmtDriverObject->FastIoDispatch = &FastIo;

    /* The device deleted under an attached device has its attacher told to detach */
    IoDeleteDevice(Lower);

    KmtDriverObject->FastIoDispatch = OldFastIo;
    ok_eq_long(DetachCalls, 1L);
    ok_eq_pointer(DetachSource, Upper);
    ok_eq_pointer(DetachTarget, Lower);
    if (DetachCalls == 0)
    {
        IoDetachDevice(Lower);
        IoDeleteDevice(Upper);
    }
}

START_TEST(IoStackKM)
{
    PDEVICE_OBJECT Lower = NULL;
    PDEVICE_OBJECT Upper = NULL;
    PDEVICE_OBJECT Attached;
    PDEVICE_OBJECT Result;
    NTSTATUS Status;

    Status = IoCreateDevice(KmtDriverObject, 0, NULL, FILE_DEVICE_UNKNOWN, 0, FALSE, &Lower);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return;

    Status = IoCreateDevice(KmtDriverObject, 0, NULL, FILE_DEVICE_UNKNOWN, 0, FALSE, &Upper);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        IoDeleteDevice(Lower);
        return;
    }

    /* Dynamically created devices are ready for stack operations now. */
    Lower->Flags &= ~DO_DEVICE_INITIALIZING;
    Upper->Flags &= ~DO_DEVICE_INITIALIZING;

    Attached = IoGetAttachedDeviceReference(Lower);
    ok_eq_pointer(Attached, Lower);
    ObDereferenceObject(Attached);

    Result = IoAttachDeviceToDeviceStack(Upper, Lower);
    ok_eq_pointer(Result, Lower);
    if (!Result)
    {
        IoDeleteDevice(Upper);
        IoDeleteDevice(Lower);
        return;
    }

    Attached = IoGetAttachedDeviceReference(Lower);
    ok_eq_pointer(Attached, Upper);
    ObDereferenceObject(Attached);

    IoDetachDevice(Lower);

    Attached = IoGetAttachedDeviceReference(Lower);
    ok_eq_pointer(Attached, Lower);
    ObDereferenceObject(Attached);

    IoDeleteDevice(Upper);
    IoDeleteDevice(Lower);

    TestDeleteAttached();
}
