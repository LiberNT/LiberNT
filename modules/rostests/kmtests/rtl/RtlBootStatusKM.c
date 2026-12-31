/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the lock on the boot status data file
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

#define DATA_SIZE 0xc8
#define BOOT_ATTEMPT_ITEM 8
#define BOOT_ATTEMPT_OFFSET 0x30
#define CHECKSUM_OFFSET 0x32

NTSYSAPI NTSTATUS NTAPI RtlLockBootStatusData(PHANDLE FileHandle);
NTSYSAPI NTSTATUS NTAPI RtlUnlockBootStatusData(HANDLE FileHandle);
NTSYSAPI NTSTATUS NTAPI RtlGetSetBootStatusData(HANDLE FileHandle, BOOLEAN Read, ULONG Item, PVOID Buffer, ULONG BufferSize, PULONG ReturnLength);

START_TEST(RtlBootStatusKM)
{
    UNICODE_STRING FileName = RTL_CONSTANT_STRING(L"\\SystemRoot\\bootstat.dat");
    static UCHAR Data[0x10800];
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatusBlock;
    LARGE_INTEGER Position;
    NTSTATUS Status;
    HANDLE File;
    ULONG Length;
    UCHAR Value;

    InitializeObjectAttributes(&ObjectAttributes, &FileName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwCreateFile(&File, GENERIC_READ | GENERIC_WRITE | DELETE | SYNCHRONIZE, &ObjectAttributes, &IoStatusBlock, NULL,
                          FILE_ATTRIBUTE_SYSTEM, 0, FILE_CREATE, FILE_SYNCHRONOUS_IO_NONALERT, NULL, 0);
    if (!NT_SUCCESS(Status))
    {
        skip(FALSE, "The file is there already, status 0x%lx\n", Status);
        return;
    }

    RtlFillMemory(Data, sizeof(Data), 0xfe);
    RtlZeroMemory(Data, DATA_SIZE);
    Data[0] = DATA_SIZE;
    Data[CHECKSUM_OFFSET] = (UCHAR)(0 - DATA_SIZE);
    Position.QuadPart = 0;
    Status = ZwWriteFile(File, NULL, NULL, NULL, &IoStatusBlock, Data, sizeof(Data), &Position, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ZwClose(File);

    File = NULL;
    Status = RtlLockBootStatusData(&File);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!skip(NT_SUCCESS(Status), "No lock\n"))
    {
        ok(ObReferenceObjectByHandle(File, 0, NULL, KernelMode, (PVOID *)&Position, NULL) == STATUS_SUCCESS, "Not a handle: %p\n", File);
        ObDereferenceObject(*(PVOID *)&Position);

        Value = 0x99;
        Length = 0x99;
        Status = RtlGetSetBootStatusData(File, TRUE, BOOT_ATTEMPT_ITEM, &Value, sizeof(Value), &Length);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ok_eq_uint(Value, 0);
        ok_eq_ulong(Length, 1UL);

        Value = 0x21;
        Status = RtlGetSetBootStatusData(File, FALSE, BOOT_ATTEMPT_ITEM, &Value, sizeof(Value), &Length);
        ok_eq_hex(Status, STATUS_SUCCESS);
        Status = RtlGetSetBootStatusData(File, TRUE, BOOT_ATTEMPT_ITEM, &Value, 0, &Length);
        ok_eq_hex(Status, STATUS_BUFFER_TOO_SMALL);

        RtlUnlockBootStatusData(File);
    }

    Status = ZwOpenFile(&File, GENERIC_READ | DELETE | SYNCHRONIZE, &ObjectAttributes, &IoStatusBlock, 0,
                        FILE_SYNCHRONOUS_IO_NONALERT | FILE_DELETE_ON_CLOSE);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (skip(NT_SUCCESS(Status), "The file is still open\n"))
        return;

    Position.QuadPart = 0;
    Status = ZwReadFile(File, NULL, NULL, NULL, &IoStatusBlock, Data, DATA_SIZE, &Position, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_uint(Data[BOOT_ATTEMPT_OFFSET], 0x21);
    ok_eq_uint(Data[CHECKSUM_OFFSET], (UCHAR)(0 - DATA_SIZE - 0x21));
    ZwClose(File);
}
