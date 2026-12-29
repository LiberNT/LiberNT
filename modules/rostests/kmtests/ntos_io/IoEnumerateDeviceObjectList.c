/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Device list truncation, ordering and ownership
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

static
VOID
CheckDeviceList(
    _In_reads_(3) PDEVICE_OBJECT *Devices,
    _In_ ULONG Bytes,
    _In_ KIRQL Level)
{
    PDEVICE_OBJECT List[4];
    LONG_PTR Before[3], After;
    ULONG Count = MAXULONG, Index, Copied = min(Bytes / sizeof(*List), 3);
    NTSTATUS Status;
    KIRQL OldIrql, Returned;

    for (Index = 0; Index < 3; Index++)
        Before[Index] = OBJECT_TO_OBJECT_HEADER(Devices[Index])->PointerCount;
    RtlFillMemory(List, sizeof(List), 0x55);
    KeRaiseIrql(Level, &OldIrql);
    Status = IoEnumerateDeviceObjectList(KmtDriverObject, Bytes ? List : NULL, Bytes, &Count);
    Returned = KeGetCurrentIrql();
    KeLowerIrql(OldIrql);

    ok_eq_uint(Returned, Level);
    ok_eq_hex(Status, Copied < 3 ? STATUS_BUFFER_TOO_SMALL : STATUS_SUCCESS);
    ok_eq_ulong(Count, 3);
    for (Index = 0; Index < 3; Index++)
    {
        After = OBJECT_TO_OBJECT_HEADER(Devices[Index])->PointerCount;
        if (Index < Copied)
            ok_eq_pointer(List[Index], Devices[Index]);
        ok(After == Before[Index] + (Index < Copied),
           "size %lu, device %lu, reference delta %Id\n", Bytes, Index, After - Before[Index]);
        if (After == Before[Index] + 1)
            ObDereferenceObject(Devices[Index]);
        ok_eq_longptr(OBJECT_TO_OBJECT_HEADER(Devices[Index])->PointerCount, Before[Index]);
    }
    for (Index = Copied * sizeof(*List); Index < sizeof(List); Index++)
        ok_eq_uint(((PUCHAR)List)[Index], 0x55);
}

START_TEST(IoEnumerateDeviceObjectList)
{
    PDEVICE_OBJECT Devices[3];
    NTSTATUS Status;

    Devices[2] = KmtDriverObject->DeviceObject;
    if (!ok(Devices[2] && !Devices[2]->NextDevice, "Expected the kmtest control device alone\n"))
        return;
    Status = IoCreateDevice(KmtDriverObject, 0, NULL, FILE_DEVICE_UNKNOWN, 0, FALSE, &Devices[1]);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    Status = IoCreateDevice(KmtDriverObject, 0, NULL, FILE_DEVICE_UNKNOWN, 0, FALSE, &Devices[0]);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        CheckDeviceList(Devices, 0, PASSIVE_LEVEL);
        CheckDeviceList(Devices, sizeof(*Devices) - 1, PASSIVE_LEVEL);
        CheckDeviceList(Devices, sizeof(*Devices), APC_LEVEL);
        CheckDeviceList(Devices, sizeof(Devices) - 1, DISPATCH_LEVEL);
        CheckDeviceList(Devices, sizeof(Devices), DISPATCH_LEVEL);
        CheckDeviceList(Devices, sizeof(Devices) + sizeof(*Devices), PASSIVE_LEVEL);
        IoDeleteDevice(Devices[0]);
    }
    IoDeleteDevice(Devices[1]);
    ok_eq_pointer(KmtDriverObject->DeviceObject, Devices[2]);
}
