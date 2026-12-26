/*
 * PROJECT:     LiberNT Win32 base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A server copies a file between its own shares
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* MS-SMB2 2.2.31, 2.2.31.1 and 2.2.32.1 */
#define FSCTL_SRV_REQUEST_RESUME_KEY 0x00140078
#define FSCTL_SRV_COPYCHUNK_WRITE    0x001480F2

typedef struct _SRV_RESUME_KEY
{
    UCHAR Key[24];
    ULONG ContextLength;
    UCHAR Context[4];
} SRV_RESUME_KEY;

typedef struct _SRV_COPYCHUNK_COPY
{
    UCHAR SourceKey[24];
    ULONG ChunkCount;
    ULONG Reserved;
    struct
    {
        LARGE_INTEGER SourceOffset;
        LARGE_INTEGER TargetOffset;
        ULONG Length;
        ULONG Reserved;
    } Chunks[16];
} SRV_COPYCHUNK_COPY;
C_ASSERT(sizeof(SRV_COPYCHUNK_COPY) == 32 + 16 * 24);

typedef struct _SRV_COPYCHUNK_RESPONSE
{
    ULONG ChunksWritten;
    ULONG ChunkBytesWritten;
    ULONG TotalBytesWritten;
} SRV_COPYCHUNK_RESPONSE;

/* The most that every server takes in one chunk (MS-SMB2 3.3.3) */
#define SRV_CHUNK_SIZE 0x100000

static BOOL
CopyIsRemote(
    HANDLE FileHandle)
{
    FILE_FS_DEVICE_INFORMATION Device;
    IO_STATUS_BLOCK IoStatusBlock;

    return NT_SUCCESS(NtQueryVolumeInformationFile(FileHandle, &IoStatusBlock, &Device, sizeof(Device),
                                                   FileFsDeviceInformation)) &&
           (Device.Characteristics & FILE_REMOTE_DEVICE);
}

typedef union _COPY_REMOTE_NAME
{
    FILE_NAME_INFORMATION Info;
    UCHAR Buffer[sizeof(FILE_NAME_INFORMATION) + 512 * sizeof(WCHAR)];
} COPY_REMOTE_NAME;

/* A remote file is \\server\share\path, with the first backslash left out */
static BOOL
CopyGetServerName(
    HANDLE FileHandle,
    COPY_REMOTE_NAME *Name,
    PUNICODE_STRING Server)
{
    IO_STATUS_BLOCK IoStatusBlock;
    ULONG Chars, i;
    NTSTATUS Status;

    Status = NtQueryInformationFile(FileHandle, &IoStatusBlock, Name, sizeof(*Name), FileNameInformation);
    if (!NT_SUCCESS(Status) && Status != STATUS_BUFFER_OVERFLOW)
        return FALSE;
    Chars = min(Name->Info.FileNameLength, sizeof(*Name) - FIELD_OFFSET(FILE_NAME_INFORMATION, FileName)) / sizeof(WCHAR);
    if (Chars == 0 || Name->Info.FileName[0] != L'\\')
        return FALSE;
    for (i = 1; i < Chars && Name->Info.FileName[i] != L'\\'; i++)
        ;
    if (i == 1 || i == Chars)
        return FALSE;
    Server->Buffer = &Name->Info.FileName[1];
    Server->Length = Server->MaximumLength = (USHORT)((i - 1) * sizeof(WCHAR));
    return TRUE;
}

/* Another server may know the key of one of its own files by the same bytes, and would copy that one */
static BOOL
CopyIsSameServer(
    HANDLE FileHandleSource,
    HANDLE FileHandleDest)
{
    COPY_REMOTE_NAME SourceName, DestName;
    UNICODE_STRING SourceServer, DestServer;

    return CopyGetServerName(FileHandleSource, &SourceName, &SourceServer) &&
           CopyGetServerName(FileHandleDest, &DestName, &DestServer) &&
           RtlEqualUnicodeString(&SourceServer, &DestServer, TRUE);
}

/* The name by which the server of both files copies from the source by itself */
static BOOL
CopyGetServerKey(
    HANDLE FileHandleSource,
    HANDLE FileHandleDest,
    SRV_COPYCHUNK_COPY *Copy)
{
    IO_STATUS_BLOCK IoStatusBlock;
    SRV_RESUME_KEY Key;

    if (!CopyIsRemote(FileHandleSource) || !CopyIsRemote(FileHandleDest) || !CopyIsSameServer(FileHandleSource, FileHandleDest))
        return FALSE;
    if (!NT_SUCCESS(NtFsControlFile(FileHandleSource, NULL, NULL, NULL, &IoStatusBlock, FSCTL_SRV_REQUEST_RESUME_KEY,
                                    NULL, 0, &Key, sizeof(Key))) ||
        IoStatusBlock.Information < sizeof(Key.Key))
        return FALSE;
    RtlZeroMemory(Copy, sizeof(*Copy));
    RtlCopyMemory(Copy->SourceKey, Key.Key, sizeof(Copy->SourceKey));
    return TRUE;
}

/* FALSE when the server did not copy: it is another one, or it takes no such request */
static BOOL
CopyOnServer(
    HANDLE FileHandleDest,
    SRV_COPYCHUNK_COPY *Copy,
    LARGE_INTEGER Offset,
    LARGE_INTEGER Size,
    PULONG Copied)
{
    SRV_COPYCHUNK_RESPONSE Response;
    IO_STATUS_BLOCK IoStatusBlock;
    ULONG Wanted = 0, Length;

    for (Copy->ChunkCount = 0; Copy->ChunkCount < _countof(Copy->Chunks) && Offset.QuadPart < Size.QuadPart; Copy->ChunkCount++)
    {
        Length = (ULONG)min(Size.QuadPart - Offset.QuadPart, SRV_CHUNK_SIZE);
        Copy->Chunks[Copy->ChunkCount].SourceOffset = Offset;
        Copy->Chunks[Copy->ChunkCount].TargetOffset = Offset;
        Copy->Chunks[Copy->ChunkCount].Length = Length;
        Offset.QuadPart += Length;
        Wanted += Length;
    }
    if (!NT_SUCCESS(NtFsControlFile(FileHandleDest, NULL, NULL, NULL, &IoStatusBlock, FSCTL_SRV_COPYCHUNK_WRITE, Copy,
                                    FIELD_OFFSET(SRV_COPYCHUNK_COPY, Chunks[Copy->ChunkCount]), &Response, sizeof(Response))) ||
        IoStatusBlock.Information != sizeof(Response) || Response.TotalBytesWritten != Wanted)
        return FALSE;
    *Copied = Wanted;
    return TRUE;
}
