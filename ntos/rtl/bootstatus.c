/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Lock on the boot status data file
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>

#define NDEBUG
#include <debug.h>

#include "../../sdk/lib/rtl/bootstatus.h"

static EX_PUSH_LOCK RtlpBootStatusLock;

VOID
NTAPI
RtlpAcquireBootStatusLock(VOID)
{
    PAGED_CODE();

    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&RtlpBootStatusLock);
}

VOID
NTAPI
RtlpReleaseBootStatusLock(VOID)
{
    PAGED_CODE();

    ExReleasePushLockExclusive(&RtlpBootStatusLock);
    KeLeaveCriticalRegion();
}

/*
 * @implemented
 */
NTSTATUS
NTAPI
RtlLockBootStatusData(
    _Out_ PHANDLE FileHandle)
{
    UNICODE_STRING FileName = RTL_CONSTANT_STRING(RTL_BOOT_STATUS_FILE);
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatusBlock;
    NTSTATUS Status;

    PAGED_CODE();

    *FileHandle = NULL;

    InitializeObjectAttributes(&ObjectAttributes, &FileName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);

    RtlpAcquireBootStatusLock();
    Status = ZwOpenFile(FileHandle,
                        FILE_READ_DATA | FILE_WRITE_DATA | SYNCHRONIZE,
                        &ObjectAttributes,
                        &IoStatusBlock,
                        0,
                        FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE);
    RtlpReleaseBootStatusLock();

    return Status;
}

/*
 * @implemented
 */
NTSTATUS
NTAPI
RtlUnlockBootStatusData(
    _In_ HANDLE FileHandle)
{
    IO_STATUS_BLOCK IoStatusBlock;
    NTSTATUS Status;

    PAGED_CODE();

    RtlpAcquireBootStatusLock();
    ZwFlushBuffersFile(FileHandle, &IoStatusBlock);
    Status = ZwClose(FileHandle);
    RtlpReleaseBootStatusLock();

    return Status;
}
