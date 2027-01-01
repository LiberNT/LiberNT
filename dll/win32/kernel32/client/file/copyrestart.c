/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Saved position of an unfinished restartable copy
 * COPYRIGHT:   Copyright 2026 Eitan Hadar
 *              Copyright 2026 LiberNT
 */

#include <k32.h>
#include "../../include/fileops.h"

#define NDEBUG
#include <debug.h>

#define COPY_RESTART_SIGNATURE 0x00387A9B

C_ASSERT(FIELD_OFFSET(COPY_RESTART_STATE, CreationTime) == 8);
C_ASSERT(FIELD_OFFSET(COPY_RESTART_STATE, LastWriteTime) == 16);
C_ASSERT(FIELD_OFFSET(COPY_RESTART_STATE, StreamSize) == 24);
C_ASSERT(FIELD_OFFSET(COPY_RESTART_STATE, TotalSize) == 32);
C_ASSERT(FIELD_OFFSET(COPY_RESTART_STATE, BytesCopied) == 40);
C_ASSERT(FIELD_OFFSET(COPY_RESTART_STATE, Checksum) == 52);
C_ASSERT(sizeof(COPY_RESTART_STATE) == 56);
C_ASSERT(COPY_RESTART_INTERVAL % COPY_RESTART_CHUNK_SIZE == 0);
C_ASSERT(COPY_RESTART_MINIMUM_SIZE > COPY_RESTART_INTERVAL);

BOOL
BasepIsRemoteFile(
    _In_ HANDLE File)
{
    FILE_FS_DEVICE_INFORMATION Device;
    IO_STATUS_BLOCK Io;

    return NT_SUCCESS(NtQueryVolumeInformationFile(File, &Io, &Device, sizeof(Device), FileFsDeviceInformation)) &&
           (Device.Characteristics & FILE_REMOTE_DEVICE);
}

static ULONG
ChecksumState(
    _In_ const COPY_RESTART_STATE *State)
{
    USHORT Words[FIELD_OFFSET(COPY_RESTART_STATE, Checksum) / sizeof(USHORT)];
    ULONG Sum = 0, i;

    RtlCopyMemory(Words, State, sizeof(Words));
    for (i = 0; i < RTL_NUMBER_OF(Words); i++)
        Sum += Words[i];
    while (Sum >> 16)
        Sum = (Sum & 0xFFFF) + (Sum >> 16);
    return Sum;
}

VOID
BasepInitializeCopyRestart(
    _Out_ PCOPY_RESTART_STATE State,
    _In_ const FILE_BASIC_INFORMATION *Basic,
    _In_ LONGLONG Size,
    _In_ ULONG NamedCount,
    _In_ LONGLONG NamedSize)
{
    RtlZeroMemory(State, sizeof(*State));
    State->Signature = COPY_RESTART_SIGNATURE;
    State->CreationTime = Basic->CreationTime;
    State->LastWriteTime = Basic->LastWriteTime;
    State->StreamSize.QuadPart = Size;
    State->TotalSize.QuadPart = Size + NamedSize;
    State->AlternateStreams = NamedCount;
}

/* Takes the saved position over into Expected when the rest of the saved state is the same */
static BOOL
ReadState(
    _In_ HANDLE Destination,
    _Inout_ PCOPY_RESTART_STATE Expected)
{
    FILE_STANDARD_INFORMATION Standard;
    COPY_RESTART_STATE State;
    LARGE_INTEGER Offset;
    LONGLONG StreamSize;
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;

    ASSERT(Expected->BytesCopied.QuadPart == 0);
    ASSERT(Expected->Stream == 0);

    if (Expected->AlternateStreams != 0 && !BasepHasNamedStreams(Destination))
    {
        Expected->AlternateStreams = 0;
        Expected->TotalSize = Expected->StreamSize;
    }
    if (Expected->TotalSize.QuadPart < COPY_RESTART_MINIMUM_SIZE || Expected->StreamSize.QuadPart == 0)
        return FALSE;

    Offset.QuadPart = 0;
    Status = NtReadFile(Destination, NULL, NULL, NULL, &Io, &State, sizeof(State), &Offset, NULL);
    if (!NT_SUCCESS(Status) ||
        Io.Information != sizeof(State) ||
        State.Checksum != ChecksumState(&State) ||
        State.Signature != Expected->Signature ||
        State.AlternateStreams != Expected->AlternateStreams ||
        State.CreationTime.QuadPart != Expected->CreationTime.QuadPart ||
        State.LastWriteTime.QuadPart != Expected->LastWriteTime.QuadPart ||
        State.StreamSize.QuadPart != Expected->StreamSize.QuadPart ||
        State.TotalSize.QuadPart != Expected->TotalSize.QuadPart ||
        State.Stream > Expected->AlternateStreams)
        return FALSE;

    StreamSize = State.Stream == 0 ? State.StreamSize.QuadPart : State.TotalSize.QuadPart - State.StreamSize.QuadPart;
    if (State.BytesCopied.QuadPart <= 0 ||
        State.BytesCopied.QuadPart > StreamSize ||
        (State.Stream == 0 && State.BytesCopied.QuadPart % COPY_RESTART_INTERVAL != 0 &&
         State.BytesCopied.QuadPart != StreamSize))
        return FALSE;

    if (!NT_SUCCESS(NtQueryInformationFile(Destination, &Io, &Standard, sizeof(Standard), FileStandardInformation)) ||
        Standard.EndOfFile.QuadPart != max(Expected->StreamSize.QuadPart, (LONGLONG)sizeof(State)))
        return FALSE;

    Expected->BytesCopied = State.BytesCopied;
    Expected->Stream = State.Stream;
    return TRUE;
}

/* Data is the stream that the position belongs to, File the main stream */
NTSTATUS
BasepSaveCopyRestart(
    _In_ HANDLE File,
    _In_ HANDLE Data,
    _Inout_ PCOPY_RESTART_STATE State,
    _In_ ULONG Stream,
    _In_ LONGLONG BytesCopied)
{
    LARGE_INTEGER Offset;
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;

    ASSERT(BytesCopied > 0);
    ASSERT(Stream <= State->AlternateStreams);
    ASSERT(Stream >= State->Stream);
    ASSERT(Stream != 0 || BytesCopied <= State->StreamSize.QuadPart);

    /* Windows 11 leaves the state in the finished copy of an empty main stream */
    if (State->StreamSize.QuadPart == 0)
        return STATUS_SUCCESS;

    /* the saved position must never reach the disk before the data it covers */
    State->Stream = Stream;
    State->BytesCopied.QuadPart = BytesCopied;
    Status = NtFlushBuffersFile(Data, &Io);
    if (!NT_SUCCESS(Status))
        return Status;

    State->Checksum = ChecksumState(State);
    Offset.QuadPart = 0;
    Status = NtWriteFile(File, NULL, NULL, NULL, &Io, State, sizeof(*State), &Offset, NULL);
    if (NT_SUCCESS(Status) && Io.Information != sizeof(*State))
        Status = STATUS_DISK_FULL;
    return Status;
}

/* Puts the first bytes of the source back over the saved state */
NTSTATUS
BasepFinishCopyRestart(
    _In_ HANDLE Source,
    _In_ HANDLE Destination,
    _Out_writes_bytes_(COPY_RESTART_CHUNK_SIZE) PVOID Buffer,
    _In_ LONGLONG Size,
    _In_ ULONG Alignment,
    _Inout_ PBOOLEAN KeepDestination)
{
    ULONG Length = (sizeof(COPY_RESTART_STATE) + Alignment - 1) / Alignment * Alignment;
    ULONG Covered = (ULONG)min(Size, (LONGLONG)sizeof(COPY_RESTART_STATE));
    FILE_END_OF_FILE_INFORMATION End;
    LARGE_INTEGER Offset;
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;

    ASSERT(Covered != 0);
    ASSERT(Length <= COPY_RESTART_CHUNK_SIZE);

    Offset.QuadPart = 0;
    Status = NtReadFile(Source, NULL, NULL, NULL, &Io, Buffer, Length, &Offset, NULL);
    if (NT_SUCCESS(Status) && Io.Information < Covered)
        Status = STATUS_END_OF_FILE;
    if (!NT_SUCCESS(Status))
        return Status;

    Status = NtWriteFile(Destination, NULL, NULL, NULL, &Io, Buffer, Covered, &Offset, NULL);
    if (NT_SUCCESS(Status) && Io.Information != Covered)
        Status = STATUS_DISK_FULL;
    if (NT_SUCCESS(Status) && Covered < sizeof(COPY_RESTART_STATE))
    {
        End.EndOfFile.QuadPart = Size;
        Status = NtSetInformationFile(Destination, &Io, &End, sizeof(End), FileEndOfFileInformation);
    }
    if (!NT_SUCCESS(Status))
        *KeepDestination = TRUE;
    return Status;
}

BOOL
BasepSetReadOnly(
    _In_ HANDLE File,
    _In_ BOOL ReadOnly)
{
    FILE_BASIC_INFORMATION Basic;
    ULONG Attributes;
    IO_STATUS_BLOCK Io;

    if (!NT_SUCCESS(NtQueryInformationFile(File, &Io, &Basic, sizeof(Basic), FileBasicInformation)))
        return FALSE;
    Attributes = Basic.FileAttributes & ~FILE_ATTRIBUTE_READONLY;
    if (ReadOnly)
        Attributes |= FILE_ATTRIBUTE_READONLY;
    RtlZeroMemory(&Basic, sizeof(Basic));
    Basic.FileAttributes = Attributes ? Attributes : FILE_ATTRIBUTE_NORMAL;
    return NT_SUCCESS(NtSetInformationFile(File, &Io, &Basic, sizeof(Basic), FileBasicInformation));
}

/* The destination with a position to continue from in State, or INVALID_HANDLE_VALUE */
HANDLE
BasepOpenUnfinishedCopy(
    _In_ HANDLE Source,
    _In_ PCWSTR NewName,
    _In_ ULONG SourceAttributes,
    _Inout_ PCOPY_RESTART_STATE State,
    _Out_ PBOOL Exists,
    _Out_ PBOOL ReadOnlyCleared)
{
    HANDLE File;
    BOOL Unfinished;

    *Exists = FALSE;
    *ReadOnlyCleared = FALSE;

    File = CreateFileW(NewName, GENERIC_READ | GENERIC_WRITE | DELETE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE && GetLastError() == ERROR_ACCESS_DENIED &&
        (SourceAttributes & FILE_ATTRIBUTE_READONLY) && GetFileAttributesW(NewName) == SourceAttributes)
    {
        File = CreateFileW(NewName, GENERIC_READ | FILE_WRITE_ATTRIBUTES, 0, NULL, OPEN_EXISTING, 0, NULL);
        if (File == INVALID_HANDLE_VALUE)
            return INVALID_HANDLE_VALUE;
        *Exists = TRUE;
        Unfinished = (BasepIsRemoteFile(Source) || BasepIsRemoteFile(File)) && ReadState(File, State) &&
                     BasepSetReadOnly(File, FALSE);
        NtClose(File);
        State->BytesCopied.QuadPart = 0;
        State->Stream = 0;
        if (!Unfinished)
            return INVALID_HANDLE_VALUE;
        *ReadOnlyCleared = TRUE;
        File = CreateFileW(NewName, GENERIC_READ | GENERIC_WRITE | DELETE, 0, NULL, OPEN_EXISTING, 0, NULL);
    }
    if (File == INVALID_HANDLE_VALUE)
        return INVALID_HANDLE_VALUE;

    *Exists = TRUE;
    if ((BasepIsRemoteFile(Source) || BasepIsRemoteFile(File)) && ReadState(File, State))
        return File;
    NtClose(File);
    return INVALID_HANDLE_VALUE;
}
