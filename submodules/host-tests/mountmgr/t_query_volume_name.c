/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     QueryVolumeName frees what it allocated and closes the volume on every failure
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/mountmgr/database.c"
#include <hostrt.h>
#include <stdlib.h>

static int Outstanding, AllocationsLeft = -1, OpenHandles, Queries;
static NTSTATUS QueryResults[2];
static const WCHAR Target[] = L"\\??\\Volume{00000000-0000-0000-0000-000000000001}\\";

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag)
{
    if (AllocationsLeft == 0)
        return NULL;
    if (AllocationsLeft > 0)
        AllocationsLeft--;
    Outstanding++;
    return calloc(1, NumberOfBytes);
}

VOID NTAPI ExFreePoolWithTag(PVOID P, ULONG Tag)
{
    Outstanding--;
    free(P);
}

NTSTATUS NTAPI ZwOpenFile(PHANDLE FileHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes,
                          PIO_STATUS_BLOCK IoStatusBlock, ULONG ShareAccess, ULONG OpenOptions)
{
    *FileHandle = (HANDLE)1;
    OpenHandles++;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    OpenHandles--;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwFsControlFile(HANDLE FileHandle, HANDLE Event, PIO_APC_ROUTINE ApcRoutine, PVOID ApcContext,
                               PIO_STATUS_BLOCK IoStatusBlock, ULONG FsControlCode, PVOID InputBuffer,
                               ULONG InputBufferLength, PVOID OutputBuffer, ULONG OutputBufferLength)
{
    PREPARSE_DATA_BUFFER Reparse = OutputBuffer;

    Reparse->MountPointReparseBuffer.SubstituteNameOffset = 0;
    Reparse->MountPointReparseBuffer.SubstituteNameLength = sizeof(Target) - sizeof(WCHAR);
    memcpy(Reparse->MountPointReparseBuffer.PathBuffer, Target, sizeof(Target) - sizeof(WCHAR));
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwQueryInformationFile(HANDLE FileHandle, PIO_STATUS_BLOCK IoStatusBlock, PVOID FileInformation,
                                      ULONG Length, FILE_INFORMATION_CLASS FileInformationClass)
{
    PFILE_NAME_INFORMATION Name = FileInformation;
    NTSTATUS Status = QueryResults[Queries++];

    Name->FileNameLength = 4 * sizeof(WCHAR);
    if (Status == STATUS_SUCCESS)
        memcpy(Name->FileName, L"\\abc", Name->FileNameLength);
    return Status;
}

static NTSTATUS Run(NTSTATUS First, NTSTATUS Second, int Allocations, PUNICODE_STRING VolumeName)
{
    static WCHAR SymbolicBuffer[64];
    UNICODE_STRING SymbolicName = { 0, sizeof(SymbolicBuffer), SymbolicBuffer };
    FILE_REPARSE_POINT_INFORMATION Information;

    RtlZeroMemory(&Information, sizeof(Information));
    Outstanding = 0;
    OpenHandles = 0;
    Queries = 0;
    QueryResults[0] = First;
    QueryResults[1] = Second;
    AllocationsLeft = Allocations;
    VolumeName->Buffer = NULL;
    return QueryVolumeName(NULL, &Information, NULL, &SymbolicName, VolumeName);
}

int main(void)
{
    UNICODE_STRING VolumeName;

    HOST_CHECK(Run(STATUS_ACCESS_DENIED, STATUS_SUCCESS, -1, &VolumeName) == STATUS_ACCESS_DENIED);
    HOST_CHECK_MSG(Outstanding == 0 && OpenHandles == 0, "a failed file name query leaked %d blocks", Outstanding);
    HOST_CHECK(Run(STATUS_BUFFER_OVERFLOW, STATUS_INVALID_DEVICE_REQUEST, -1, &VolumeName) == STATUS_INVALID_DEVICE_REQUEST);
    HOST_CHECK_MSG(Outstanding == 0 && OpenHandles == 0, "a failed second file name query leaked %d blocks", Outstanding);
    HOST_CHECK(Run(STATUS_BUFFER_OVERFLOW, STATUS_SUCCESS, 3, &VolumeName) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK_MSG(Outstanding == 0 && OpenHandles == 0, "a volume name that could not be allocated leaked %d blocks",
                   Outstanding);
    HOST_CHECK(Run(STATUS_BUFFER_OVERFLOW, STATUS_SUCCESS, -1, &VolumeName) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Outstanding == 1 && OpenHandles == 0 && VolumeName.Length == 4 * sizeof(WCHAR),
                   "a returned volume name left %d blocks", Outstanding);
    return HOST_CHECK_DONE();
}
