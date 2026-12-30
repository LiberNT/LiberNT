/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A low priority file system is asked to mount a volume after every other file system
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <kmt_test.h>
#include <ntstrsafe.h>

#define NDEBUG
#include <debug.h>

static PDEVICE_OBJECT TestDevices[5];
static ULONG TestPosition[RTL_NUMBER_OF(TestDevices)];
static ULONG TestSeen;

static
VOID
NTAPI
TestNotification(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ BOOLEAN FsActive)
{
    ULONG Index;

    if (!FsActive)
        return;
    for (Index = 0; Index < RTL_NUMBER_OF(TestDevices); Index++)
    {
        if (DeviceObject == TestDevices[Index])
            TestPosition[Index] = ++TestSeen;
    }
}

START_TEST(IoFileSystemPriority)
{
    static const BOOLEAN LowPriority[] = { TRUE, FALSE, TRUE, FALSE, TRUE };
    static const ULONG Expected[] = { 3, 2, 4, 1, 5 };
    NTSTATUS Status;
    UNICODE_STRING Name;
    WCHAR Buffer[48];
    ULONG Index, Count;

    C_ASSERT(RTL_NUMBER_OF(LowPriority) == RTL_NUMBER_OF(TestDevices));
    C_ASSERT(RTL_NUMBER_OF(Expected) == RTL_NUMBER_OF(TestDevices));

    TestSeen = 0;
    RtlZeroMemory(TestPosition, sizeof(TestPosition));
    for (Count = 0; Count < RTL_NUMBER_OF(TestDevices); Count++)
    {
        Status = RtlStringCbPrintfW(Buffer, sizeof(Buffer), L"\\Device\\KmtFileSystemPriority%lu", Count);
        ok_eq_hex(Status, STATUS_SUCCESS);
        RtlInitUnicodeString(&Name, Buffer);
        Status = IoCreateDevice(KmtDriverObject, 0, &Name, FILE_DEVICE_CD_ROM_FILE_SYSTEM, 0, FALSE,
                                &TestDevices[Count]);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (!NT_SUCCESS(Status))
            break;
        if (LowPriority[Count])
            TestDevices[Count]->Flags |= DO_LOW_PRIORITY_FILESYSTEM;
        IoRegisterFileSystem(TestDevices[Count]);
        ok((TestDevices[Count]->Flags & DO_DEVICE_INITIALIZING) == 0, "File system %lu is still initializing\n", Count);
    }

    if (Count == RTL_NUMBER_OF(TestDevices))
    {
        Status = IoRegisterFsRegistrationChange(KmtDriverObject, TestNotification);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            ok_eq_ulong(TestSeen, (ULONG)RTL_NUMBER_OF(TestDevices));
            for (Index = 0; Index < RTL_NUMBER_OF(TestDevices); Index++)
                ok(TestPosition[Index] == Expected[Index], "File system %lu is asked at position %lu instead of %lu\n",
                   Index, TestPosition[Index], Expected[Index]);
            IoUnregisterFsRegistrationChange(KmtDriverObject, TestNotification);
        }
    }

    while (Count-- > 0)
    {
        IoUnregisterFileSystem(TestDevices[Count]);
        IoDeleteDevice(TestDevices[Count]);
        TestDevices[Count] = NULL;
    }
}
