/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Reports one custom device event for the waiters of IoPlugPlayEvent
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <kmt_test.h>

static const GUID TestEvent = {0x7c4e91d2, 0x3b60, 0x4a1f, {0xa5, 0x17, 0x62, 0x0d, 0xf8, 0x94, 0xbe, 0x33}};

START_TEST(IoPlugPlayEventReport)
{
    UNICODE_STRING VolumeName = RTL_CONSTANT_STRING(L"\\GLOBAL??\\C:");
    TARGET_DEVICE_CUSTOM_NOTIFICATION Notification = { 0 };
    PDEVICE_OBJECT DeviceObject, Pdo;
    PFILE_OBJECT FileObject;
    NTSTATUS Status;

    Status = IoGetDeviceObjectPointer(&VolumeName, FILE_READ_ATTRIBUTES, &FileObject, &DeviceObject);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return;

    Pdo = IoGetDeviceAttachmentBaseRef(FileObject->DeviceObject);

    Notification.Version = 1;
    Notification.Size = sizeof(Notification);
    Notification.Event = TestEvent;
    Notification.NameBufferOffset = -1;

    Status = IoReportTargetDeviceChange(Pdo, &Notification);
    ok_eq_hex(Status, STATUS_SUCCESS);

    ObDereferenceObject(Pdo);
    ObDereferenceObject(FileObject);
}
