/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     No hive write fails while the system starts, however long the boot devices take
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>
#include <bootlogpath.h>

#define LOG_HEAD_BYTES (1024 * 1024)

static
ULONG
CountInLog(
    _In_ PUNICODE_STRING Name,
    _In_ PCSTR Marker,
    _Out_ PNTSTATUS OpenStatus)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatus;
    LARGE_INTEGER Offset;
    SIZE_T MarkerLength = strlen(Marker);
    PUCHAR Buffer;
    HANDLE File;
    ULONG Count = 0;
    ULONG Length, Index;
    NTSTATUS Status;

    InitializeObjectAttributes(&ObjectAttributes, Name,
                               OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    *OpenStatus = ZwOpenFile(&File, FILE_READ_DATA | SYNCHRONIZE, &ObjectAttributes, &IoStatus,
                             FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                             FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT);
    if (!NT_SUCCESS(*OpenStatus)) return 0;

    Buffer = ExAllocatePoolWithTag(PagedPool, LOG_HEAD_BYTES, 'FBmC');
    if (Buffer != NULL)
    {
        Offset.QuadPart = 0;
        Status = ZwReadFile(File, NULL, NULL, NULL, &IoStatus, Buffer, LOG_HEAD_BYTES, &Offset, NULL);
        if (NT_SUCCESS(Status))
        {
            Length = (ULONG)IoStatus.Information;
            for (Index = 0; Index + MarkerLength <= Length; Index++)
            {
                if (RtlCompareMemory(Buffer + Index, Marker, MarkerLength) == MarkerLength)
                    Count++;
            }
        }
        else
        {
            *OpenStatus = Status;
        }

        ExFreePoolWithTag(Buffer, 'FBmC');
    }
    else
    {
        *OpenStatus = STATUS_INSUFFICIENT_RESOURCES;
    }

    ZwClose(File);
    return Count;
}

START_TEST(CmBootFlush)
{
    UNICODE_STRING Name;
    NTSTATUS OpenStatus;
    NTSTATUS Status;
    ULONG Count;
    BOOLEAN LiveBoot, HasConfiguredPath;

    Status = KmtGetConfiguredBootLogName(&Name, &LiveBoot, 'FBmC');
    HasConfiguredPath = NT_SUCCESS(Status);
    if (!HasConfiguredPath)
        Status = KmtGetDefaultBootLogName(&Name, LiveBoot, 'FBmC');
    if (skip(NT_SUCCESS(Status), "No boot log to read (0x%lx)\n", Status))
        return;

    Count = CountInLog(&Name, "Failed to write the hive log", &OpenStatus);
    if (!NT_SUCCESS(OpenStatus) && !HasConfiguredPath && !LiveBoot)
    {
        ExFreePoolWithTag(Name.Buffer, 'FBmC');
        Status = KmtGetDefaultBootLogName(&Name, TRUE, 'FBmC');
        if (skip(NT_SUCCESS(Status), "No boot-volume log to read (0x%lx)\n", Status))
            return;
        Count = CountInLog(&Name, "Failed to write the hive log", &OpenStatus);
    }
    if (!skip(NT_SUCCESS(OpenStatus), "%wZ could not be read (0x%lx)\n", &Name, OpenStatus))
        ok(Count == 0, "%wZ records %lu failed hive log writes\n", &Name, Count);

    ExFreePoolWithTag(Name.Buffer, 'FBmC');
}
