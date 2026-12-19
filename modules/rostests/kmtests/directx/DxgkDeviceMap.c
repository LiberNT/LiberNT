/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The display devices published in HARDWARE\DEVICEMAP\VIDEO
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <kmt_test.h>
#include <ntddvdeo.h>
#include "display_core.h"

static VOID
DxgkDeviceMapTestPublish(VOID)
{
    ok_eq_ulong(DxgkDeviceMapCoreMaxAfterPublish(MAXULONG, 0), 0UL);
    ok_eq_ulong(DxgkDeviceMapCoreMaxAfterPublish(MAXULONG, 3), 3UL);
    ok_eq_ulong(DxgkDeviceMapCoreMaxAfterPublish(0, 1), 1UL);
    ok_eq_ulong(DxgkDeviceMapCoreMaxAfterPublish(2, 1), 2UL);
    ok_eq_ulong(DxgkDeviceMapCoreMaxAfterPublish(2, 2), 2UL);
}

static VOID
DxgkDeviceMapTestInterleavedPublish(VOID)
{
    ULONG Stored = 0;

    Stored = DxgkDeviceMapCoreMaxAfterPublish(Stored, 1);
    ok_eq_ulong(Stored, 1UL);
    Stored = DxgkDeviceMapCoreMaxAfterPublish(Stored, 0);
    ok(Stored == 1, "the desktop of one adapter hid \\Device\\Video1 of another: MaxObjectNumber %lu\n", Stored);
}

static NTSTATUS
DxgkDeviceMapQueryValue(
    _In_ HANDLE Key,
    _In_ PCWSTR Name,
    _Out_writes_bytes_(BufferSize) PKEY_VALUE_PARTIAL_INFORMATION Info,
    _In_ ULONG BufferSize)
{
    UNICODE_STRING ValueName;
    ULONG Length;

    RtlInitUnicodeString(&ValueName, Name);
    return ZwQueryValueKey(Key, &ValueName, KeyValuePartialInformation, Info, BufferSize, &Length);
}

static NTSTATUS
DxgkDeviceMapSendSessionRequest(
    _In_ PCWSTR DeviceName)
{
    UNICODE_STRING Name;
    PFILE_OBJECT FileObject;
    PDEVICE_OBJECT DeviceObject;
    IO_STATUS_BLOCK IoStatus;
    KEVENT Event;
    PIRP Irp;
    NTSTATUS Status;

    RtlInitUnicodeString(&Name, DeviceName);
    Status = IoGetDeviceObjectPointer(&Name, FILE_READ_DATA | FILE_WRITE_DATA, &FileObject, &DeviceObject);
    if (!NT_SUCCESS(Status))
        return Status;
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildDeviceIoControlRequest(IOCTL_VIDEO_USE_DEVICE_IN_SESSION, DeviceObject, NULL, 0, NULL, 0, FALSE,
                                        &Event, &IoStatus);
    if (Irp == NULL)
    {
        ObDereferenceObject(FileObject);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    IoGetNextIrpStackLocation(Irp)->FileObject = FileObject;
    Status = IoCallDriver(DeviceObject, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    ObDereferenceObject(FileObject);
    return Status;
}

static VOID
DxgkDeviceMapTestSessionRequest(VOID)
{
    UCHAR Buffer[sizeof(KEY_VALUE_PARTIAL_INFORMATION) + 512];
    PKEY_VALUE_PARTIAL_INFORMATION Info = (PKEY_VALUE_PARTIAL_INFORMATION)Buffer;
    UNICODE_STRING KeyName = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\HARDWARE\\DEVICEMAP\\VIDEO");
    OBJECT_ATTRIBUTES Attributes;
    WCHAR DeviceName[24];
    ULONG MaxObjectNumber, Number, Tested = 0;
    HANDLE Key;
    NTSTATUS Status;

    InitializeObjectAttributes(&Attributes, &KeyName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwOpenKey(&Key, KEY_QUERY_VALUE, &Attributes);
    if (skip(NT_SUCCESS(Status), "no DEVICEMAP\\VIDEO: 0x%lx\n", Status))
        return;
    Status = DxgkDeviceMapQueryValue(Key, L"MaxObjectNumber", Info, sizeof(Buffer));
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status) && Info->Type == REG_DWORD && Info->DataLength == sizeof(ULONG))
    {
        MaxObjectNumber = *(PULONG)Info->Data;
        for (Number = 0; Number <= MaxObjectNumber && Number < 16; Number++)
        {
            RtlStringCchPrintfW(DeviceName, RTL_NUMBER_OF(DeviceName), L"\\Device\\Video%lu", Number);
            if (!NT_SUCCESS(DxgkDeviceMapQueryValue(Key, DeviceName, Info, sizeof(Buffer))))
                continue;
            Status = DxgkDeviceMapSendSessionRequest(DeviceName);
            ok(Status == STATUS_BUFFER_TOO_SMALL, "%ls answered a session request without buffers with 0x%lx\n",
               DeviceName, Status);
            Tested++;
        }
    }
    ZwClose(Key);
    trace("%lu display devices asked for their session\n", Tested);
}

START_TEST(DxgkDeviceMap)
{
    DxgkDeviceMapTestPublish();
    DxgkDeviceMapTestInterleavedPublish();
    DxgkDeviceMapTestSessionRequest();
}
