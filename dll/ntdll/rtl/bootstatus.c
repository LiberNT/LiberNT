/*
 * PROJECT:     LiberNT NT User-Mode DLL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Boot status data file of a caller
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdll.h>

#define NDEBUG
#include <debug.h>

#include "../../../sdk/lib/rtl/bootstatus.h"

/* The data is followed by a filler */
#define BOOT_STATUS_FILE_SIZE 0x10800
#define BOOT_STATUS_FILLER 0xfe

static RTL_SRWLOCK RtlpBootStatusLock = RTL_SRWLOCK_INIT;

VOID
NTAPI
RtlpAcquireBootStatusLock(VOID)
{
    RtlAcquireSRWLockExclusive(&RtlpBootStatusLock);
}

VOID
NTAPI
RtlpReleaseBootStatusLock(VOID)
{
    RtlReleaseSRWLockExclusive(&RtlpBootStatusLock);
}

/*
 * @implemented
 */
NTSTATUS
NTAPI
RtlCreateBootStatusDataFile(
    _In_opt_ PCWSTR Path)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatusBlock;
    UNICODE_STRING FileName;
    LARGE_INTEGER Position;
    UCHAR Filler[0x400];
    HANDLE FileHandle;
    NTSTATUS Status;

    C_ASSERT(BOOT_STATUS_FILE_SIZE % sizeof(Filler) == 0);

    RtlInitUnicodeString(&FileName, Path != NULL ? Path : RTL_BOOT_STATUS_FILE);
    InitializeObjectAttributes(&ObjectAttributes, &FileName, OBJ_CASE_INSENSITIVE, NULL, NULL);

    Status = NtCreateFile(&FileHandle,
                          FILE_READ_DATA | FILE_WRITE_DATA | SYNCHRONIZE,
                          &ObjectAttributes,
                          &IoStatusBlock,
                          NULL,
                          FILE_ATTRIBUTE_SYSTEM,
                          0,
                          FILE_CREATE,
                          FILE_SYNCHRONOUS_IO_NONALERT,
                          NULL,
                          0);
    if (!NT_SUCCESS(Status))
        return Status;

    RtlFillMemory(Filler, sizeof(Filler), BOOT_STATUS_FILLER);
    for (Position.QuadPart = 0; Position.QuadPart < BOOT_STATUS_FILE_SIZE; Position.QuadPart += sizeof(Filler))
    {
        Status = NtWriteFile(FileHandle, NULL, NULL, NULL, &IoStatusBlock, Filler, sizeof(Filler), &Position, NULL);
        if (!NT_SUCCESS(Status))
            break;
    }

    if (NT_SUCCESS(Status))
        Status = RtlpWriteDefaultBootStatusData(FileHandle);

    NtClose(FileHandle);
    return Status;
}

/*
 * @implemented
 */
NTSTATUS
NTAPI
RtlCheckBootStatusIntegrity(
    _In_ HANDLE FileHandle,
    _Out_ PBOOLEAN Verified)
{
    return RtlpVerifyBootStatusData(FileHandle, Verified);
}

/*
 * @implemented
 */
NTSTATUS
NTAPI
RtlRestoreBootStatusDefaults(
    _In_ HANDLE FileHandle)
{
    return RtlpWriteDefaultBootStatusData(FileHandle);
}

/*
 * @implemented
 */
NTSTATUS
NTAPI
RtlLockBootStatusData(
    _Out_ PHANDLE FileHandle)
{
    /* A process has no lock on the file, it uses RtlGetSystemBootStatus and RtlSetSystemBootStatus */
    *FileHandle = NULL;
    return STATUS_NOT_SUPPORTED;
}

/*
 * @implemented
 */
NTSTATUS
NTAPI
RtlUnlockBootStatusData(
    _In_ HANDLE FileHandle)
{
    UNREFERENCED_PARAMETER(FileHandle);
    return STATUS_SUCCESS;
}
