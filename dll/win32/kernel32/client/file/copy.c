/*
 * COPYRIGHT:       See COPYING in the top level directory
 * PROJECT:         ReactOS system libraries
 * FILE:            dll/win32/kernel32/client/file/copy.c
 * PURPOSE:         Copying files
 * PROGRAMMER:      Ariadne (ariadne@xs4all.nl)
 * UPDATE HISTORY:
 *                  01/11/98 Created
 *                  07/02/99 Moved to separate file
 */

/* INCLUDES ****************************************************************/

#include <k32.h>
#define NDEBUG
#include <debug.h>

DEBUG_CHANNEL(kernel32file);

/* FUNCTIONS ****************************************************************/


#define COPY_BUFFER_SIZE 0x100000
#define COPY_RESTART_CHUNK_SIZE 0x10000
#define COPY_RESTART_INTERVAL 0x40000
#define COPY_RESTART_MINIMUM_SIZE 0x80000
#define COPY_RESTART_SIGNATURE 0x00387A9B

/* Windows 11 keeps this over the first bytes of an unfinished restartable copy */
typedef struct _BASEP_COPY_RESTART_STATE
{
    ULONG Signature;
    ULONG AlternateStreams;
    LARGE_INTEGER CreationTime;
    LARGE_INTEGER LastWriteTime;
    LARGE_INTEGER StreamSize;
    LARGE_INTEGER TotalSize;
    LARGE_INTEGER BytesCopied;
    ULONG Stream;
    ULONG Checksum;
} BASEP_COPY_RESTART_STATE, *PBASEP_COPY_RESTART_STATE;

C_ASSERT(FIELD_OFFSET(BASEP_COPY_RESTART_STATE, CreationTime) == 8);
C_ASSERT(FIELD_OFFSET(BASEP_COPY_RESTART_STATE, LastWriteTime) == 16);
C_ASSERT(FIELD_OFFSET(BASEP_COPY_RESTART_STATE, StreamSize) == 24);
C_ASSERT(FIELD_OFFSET(BASEP_COPY_RESTART_STATE, TotalSize) == 32);
C_ASSERT(FIELD_OFFSET(BASEP_COPY_RESTART_STATE, BytesCopied) == 40);
C_ASSERT(FIELD_OFFSET(BASEP_COPY_RESTART_STATE, Checksum) == 52);
C_ASSERT(sizeof(BASEP_COPY_RESTART_STATE) == 56);
C_ASSERT(COPY_RESTART_INTERVAL % COPY_RESTART_CHUNK_SIZE == 0);
C_ASSERT(COPY_RESTART_MINIMUM_SIZE > COPY_RESTART_INTERVAL);

static ULONG
BasepGetReadAlignment(
    HANDLE FileHandleSource)
{
    FILE_FS_SIZE_INFORMATION SizeInformation;
    IO_STATUS_BLOCK IoStatusBlock;
    NTSTATUS Status;

    Status = NtQueryVolumeInformationFile(FileHandleSource,
                                          &IoStatusBlock,
                                          &SizeInformation,
                                          sizeof(SizeInformation),
                                          FileFsSizeInformation);
    if (!NT_SUCCESS(Status) ||
        SizeInformation.BytesPerSector == 0 ||
        SizeInformation.BytesPerSector > COPY_BUFFER_SIZE ||
        (SizeInformation.BytesPerSector & (SizeInformation.BytesPerSector - 1)) != 0)
    {
        return PAGE_SIZE;
    }
    return SizeInformation.BytesPerSector;
}

static BOOL
BasepIsFileEnd(
    HANDLE FileHandle,
    LONGLONG Offset)
{
    FILE_STANDARD_INFORMATION FileStandard;
    IO_STATUS_BLOCK IoStatusBlock;
    NTSTATUS Status;

    Status = NtQueryInformationFile(FileHandle,
                                    &IoStatusBlock,
                                    &FileStandard,
                                    sizeof(FileStandard),
                                    FileStandardInformation);
    return NT_SUCCESS(Status) && FileStandard.EndOfFile.QuadPart <= Offset;
}

static NTSTATUS
CopyLoop (
    HANDLE			FileHandleSource,
    HANDLE			FileHandleDest,
    LARGE_INTEGER		SourceFileSize,
    LPPROGRESS_ROUTINE	lpProgressRoutine,
    LPVOID			lpData,
    BOOL			*pbCancel,
    BOOL                 *KeepDest,
    ULONG                ReadAlignment
)
{
    NTSTATUS errCode;
    IO_STATUS_BLOCK IoStatusBlock;
    UCHAR *lpBuffer = NULL;
    SIZE_T RegionSize = COPY_BUFFER_SIZE;
    FILE_END_OF_FILE_INFORMATION EndOfFile;
    LARGE_INTEGER BytesCopied;
    DWORD CallbackReason;
    DWORD ProgressResult;
    BOOL SourceEnded = FALSE;
    ULONG BytesToRead;
    BOOL EndOfFileFound;

    *KeepDest = FALSE;

    /* The destination takes the source's size before any data, so the writes below never extend it */
    if (SourceFileSize.QuadPart > 0)
    {
        EndOfFile.EndOfFile = SourceFileSize;
        (VOID)NtSetInformationFile(FileHandleDest,
                                   &IoStatusBlock,
                                   &EndOfFile,
                                   sizeof(EndOfFile),
                                   FileEndOfFileInformation);
    }

    errCode = NtAllocateVirtualMemory(NtCurrentProcess(),
                                      (PVOID *)&lpBuffer,
                                      0,
                                      &RegionSize,
                                      MEM_RESERVE | MEM_COMMIT,
                                      PAGE_READWRITE);

    if (NT_SUCCESS(errCode))
    {
        BytesCopied.QuadPart = 0;
        EndOfFileFound = FALSE;
        CallbackReason = CALLBACK_STREAM_SWITCH;
        while (! EndOfFileFound &&
                NT_SUCCESS(errCode) &&
                (NULL == pbCancel || ! *pbCancel))
        {
            if (NULL != lpProgressRoutine)
            {
                ProgressResult = (*lpProgressRoutine)(SourceFileSize,
                                                      BytesCopied,
                                                      SourceFileSize,
                                                      BytesCopied,
                                                      1,
                                                      CallbackReason,
                                                      FileHandleSource,
                                                      FileHandleDest,
                                                      lpData);
                switch (ProgressResult)
                {
                case PROGRESS_CANCEL:
                    TRACE("Progress callback requested cancel\n");
                    errCode = STATUS_REQUEST_ABORTED;
                    break;
                case PROGRESS_STOP:
                    TRACE("Progress callback requested stop\n");
                    errCode = STATUS_REQUEST_ABORTED;
                    *KeepDest = TRUE;
                    break;
                case PROGRESS_QUIET:
                    lpProgressRoutine = NULL;
                    break;
                case PROGRESS_CONTINUE:
                default:
                    break;
                }
                CallbackReason = CALLBACK_CHUNK_FINISHED;
            }
            if (NT_SUCCESS(errCode))
            {
                if (SourceEnded || BytesCopied.QuadPart >= SourceFileSize.QuadPart)
                {
                    EndOfFileFound = TRUE;
                    break;
                }
                BytesToRead = (ULONG)RegionSize;
                if (SourceFileSize.QuadPart - BytesCopied.QuadPart < (LONGLONG)RegionSize)
                    BytesToRead = (ULONG)(SourceFileSize.QuadPart - BytesCopied.QuadPart);
                /* an unbuffered handle takes whole sectors only */
                BytesToRead = (BytesToRead + ReadAlignment - 1) / ReadAlignment * ReadAlignment;
                ASSERT(BytesToRead <= RegionSize);

                errCode = NtReadFile(FileHandleSource,
                                     NULL,
                                     NULL,
                                     NULL,
                                     (PIO_STATUS_BLOCK)&IoStatusBlock,
                                     lpBuffer,
                                     BytesToRead,
                                     NULL,
                                     NULL);
                /* With sync read, 0 length + status success mean EOF:
                 * https://learn.microsoft.com/en-us/windows/win32/api/fileapi/nf-fileapi-readfile
                 */
                if (NT_SUCCESS(errCode) && IoStatusBlock.Information == 0)
                {
                    errCode = STATUS_END_OF_FILE;
                }
                if (NT_SUCCESS(errCode) && ReadAlignment > 1)
                {
                    if ((LONGLONG)IoStatusBlock.Information >= SourceFileSize.QuadPart - BytesCopied.QuadPart)
                        IoStatusBlock.Information = (ULONG_PTR)(SourceFileSize.QuadPart - BytesCopied.QuadPart);
                    else if (IoStatusBlock.Information % ReadAlignment != 0)
                        SourceEnded = BasepIsFileEnd(FileHandleSource, BytesCopied.QuadPart + IoStatusBlock.Information);
                }
                if (NT_SUCCESS(errCode) && (NULL == pbCancel || ! *pbCancel))
                {
                    errCode = NtWriteFile(FileHandleDest,
                                          NULL,
                                          NULL,
                                          NULL,
                                          (PIO_STATUS_BLOCK)&IoStatusBlock,
                                          lpBuffer,
                                          IoStatusBlock.Information,
                                          NULL,
                                          NULL);
                    if (NT_SUCCESS(errCode))
                    {
                        BytesCopied.QuadPart += IoStatusBlock.Information;
                    }
                    else
                    {
                        WARN("Error 0x%08x reading writing to dest\n", errCode);
                    }
                }
                else if (!NT_SUCCESS(errCode))
                {
                    if (STATUS_END_OF_FILE == errCode)
                    {
                        EndOfFileFound = TRUE;
                        errCode = STATUS_SUCCESS;
                    }
                    else
                    {
                        WARN("Error 0x%08x reading from source\n", errCode);
                    }
                }
            }
        }

        if (! EndOfFileFound && (NULL != pbCancel && *pbCancel))
        {
            TRACE("User requested cancel\n");
            errCode = STATUS_REQUEST_ABORTED;
        }

        NtFreeVirtualMemory(NtCurrentProcess(),
                            (PVOID *)&lpBuffer,
                            &RegionSize,
                            MEM_RELEASE);
    }
    else
    {
        TRACE("Error 0x%08x allocating buffer of %lu bytes\n", errCode, RegionSize);
    }

    return errCode;
}

static BOOL
BasepIsRemoteFile(
    HANDLE FileHandle)
{
    FILE_FS_DEVICE_INFORMATION DeviceInformation;
    IO_STATUS_BLOCK IoStatusBlock;
    NTSTATUS Status;

    Status = NtQueryVolumeInformationFile(FileHandle,
                                          &IoStatusBlock,
                                          &DeviceInformation,
                                          sizeof(DeviceInformation),
                                          FileFsDeviceInformation);
    return NT_SUCCESS(Status) && (DeviceInformation.Characteristics & FILE_REMOTE_DEVICE);
}

static ULONG
BasepCopyRestartChecksum(
    const BASEP_COPY_RESTART_STATE *State)
{
    USHORT Words[FIELD_OFFSET(BASEP_COPY_RESTART_STATE, Checksum) / sizeof(USHORT)];
    ULONG Sum = 0, i;

    RtlCopyMemory(Words, State, sizeof(Words));
    for (i = 0; i < ARRAYSIZE(Words); i++)
        Sum += Words[i];
    while (Sum >> 16)
        Sum = (Sum & 0xFFFF) + (Sum >> 16);
    return Sum;
}

static VOID
BasepInitializeCopyRestart(
    PBASEP_COPY_RESTART_STATE State,
    const FILE_BASIC_INFORMATION *FileBasic,
    LARGE_INTEGER SourceFileSize)
{
    RtlZeroMemory(State, sizeof(*State));
    State->Signature = COPY_RESTART_SIGNATURE;
    State->CreationTime = FileBasic->CreationTime;
    State->LastWriteTime = FileBasic->LastWriteTime;
    State->StreamSize = SourceFileSize;
    State->TotalSize = SourceFileSize;
}

static BOOL
BasepReadCopyRestart(
    HANDLE FileHandleDest,
    PBASEP_COPY_RESTART_STATE Expected)
{
    BASEP_COPY_RESTART_STATE State;
    FILE_STANDARD_INFORMATION FileStandard;
    IO_STATUS_BLOCK IoStatusBlock;
    LARGE_INTEGER Offset;
    NTSTATUS Status;

    ASSERT(Expected->BytesCopied.QuadPart == 0);

    Offset.QuadPart = 0;
    Status = NtReadFile(FileHandleDest, NULL, NULL, NULL, &IoStatusBlock, &State, sizeof(State), &Offset, NULL);
    if (!NT_SUCCESS(Status) ||
        IoStatusBlock.Information != sizeof(State) ||
        State.Checksum != BasepCopyRestartChecksum(&State) ||
        State.Signature != Expected->Signature ||
        State.AlternateStreams != Expected->AlternateStreams ||
        State.CreationTime.QuadPart != Expected->CreationTime.QuadPart ||
        State.LastWriteTime.QuadPart != Expected->LastWriteTime.QuadPart ||
        State.StreamSize.QuadPart != Expected->StreamSize.QuadPart ||
        State.TotalSize.QuadPart != Expected->TotalSize.QuadPart ||
        State.Stream != 0 ||
        State.BytesCopied.QuadPart < COPY_RESTART_INTERVAL ||
        State.BytesCopied.QuadPart > Expected->StreamSize.QuadPart ||
        (State.BytesCopied.QuadPart % COPY_RESTART_CHUNK_SIZE != 0 &&
         State.BytesCopied.QuadPart != Expected->StreamSize.QuadPart))
    {
        return FALSE;
    }

    Status = NtQueryInformationFile(FileHandleDest,
                                    &IoStatusBlock,
                                    &FileStandard,
                                    sizeof(FileStandard),
                                    FileStandardInformation);
    if (!NT_SUCCESS(Status) || FileStandard.EndOfFile.QuadPart != Expected->StreamSize.QuadPart)
        return FALSE;

    Expected->BytesCopied = State.BytesCopied;
    return TRUE;
}

static NTSTATUS
BasepWriteCopyRestart(
    HANDLE FileHandleDest,
    PBASEP_COPY_RESTART_STATE State)
{
    IO_STATUS_BLOCK IoStatusBlock;
    LARGE_INTEGER Offset;
    NTSTATUS Status;

    ASSERT(State->BytesCopied.QuadPart >= COPY_RESTART_INTERVAL);
    ASSERT(State->BytesCopied.QuadPart <= State->StreamSize.QuadPart);

    /* the saved position must never reach the disk before the data it covers */
    Status = NtFlushBuffersFile(FileHandleDest, &IoStatusBlock);
    if (!NT_SUCCESS(Status))
        return Status;

    State->Checksum = BasepCopyRestartChecksum(State);
    Offset.QuadPart = 0;
    Status = NtWriteFile(FileHandleDest, NULL, NULL, NULL, &IoStatusBlock, State, sizeof(*State), &Offset, NULL);
    if (NT_SUCCESS(Status) && IoStatusBlock.Information != sizeof(*State))
        Status = STATUS_DISK_FULL;
    return Status;
}

static NTSTATUS
BasepCopyRestartable(
    HANDLE FileHandleSource,
    HANDLE FileHandleDest,
    PBASEP_COPY_RESTART_STATE State,
    LPPROGRESS_ROUTINE lpProgressRoutine,
    LPVOID lpData,
    BOOL *pbCancel,
    BOOL *KeepDest,
    ULONG ReadAlignment)
{
    const LARGE_INTEGER SourceFileSize = State->StreamSize;
    LARGE_INTEGER Position = State->BytesCopied;
    LARGE_INTEGER StreamPosition;
    LARGE_INTEGER Offset;
    FILE_END_OF_FILE_INFORMATION EndOfFile;
    IO_STATUS_BLOCK IoStatusBlock;
    DWORD CallbackReason = CALLBACK_STREAM_SWITCH;
    DWORD ProgressResult;
    PUCHAR Buffer = NULL;
    SIZE_T RegionSize = COPY_RESTART_CHUNK_SIZE;
    ULONG Length;
    BOOL SourceEnded = FALSE;
    NTSTATUS Status;

    ASSERT(SourceFileSize.QuadPart >= COPY_RESTART_MINIMUM_SIZE);
    ASSERT(Position.QuadPart >= 0);
    ASSERT(Position.QuadPart <= SourceFileSize.QuadPart);
    ASSERT(ReadAlignment != 0);
    ASSERT(COPY_RESTART_CHUNK_SIZE % ReadAlignment == 0);

    *KeepDest = FALSE;

    if (Position.QuadPart == 0)
    {
        EndOfFile.EndOfFile = SourceFileSize;
        (VOID)NtSetInformationFile(FileHandleDest,
                                   &IoStatusBlock,
                                   &EndOfFile,
                                   sizeof(EndOfFile),
                                   FileEndOfFileInformation);
    }

    Status = NtAllocateVirtualMemory(NtCurrentProcess(),
                                     (PVOID *)&Buffer,
                                     0,
                                     &RegionSize,
                                     MEM_RESERVE | MEM_COMMIT,
                                     PAGE_READWRITE);
    if (!NT_SUCCESS(Status))
        return Status;

    for (;;)
    {
        if (pbCancel != NULL && *pbCancel)
        {
            Status = STATUS_REQUEST_ABORTED;
            break;
        }

        if (lpProgressRoutine != NULL)
        {
            StreamPosition.QuadPart = CallbackReason == CALLBACK_STREAM_SWITCH ? 0 : Position.QuadPart;
            ProgressResult = (*lpProgressRoutine)(SourceFileSize,
                                                  Position,
                                                  SourceFileSize,
                                                  StreamPosition,
                                                  1,
                                                  CallbackReason,
                                                  FileHandleSource,
                                                  FileHandleDest,
                                                  lpData);
            CallbackReason = CALLBACK_CHUNK_FINISHED;
            if (ProgressResult == PROGRESS_CANCEL || ProgressResult == PROGRESS_STOP)
            {
                Status = STATUS_REQUEST_ABORTED;
                *KeepDest = ProgressResult == PROGRESS_STOP;
                break;
            }
            if (ProgressResult == PROGRESS_QUIET)
                lpProgressRoutine = NULL;
        }

        if (SourceEnded || Position.QuadPart >= SourceFileSize.QuadPart)
            break;

        Length = (ULONG)min(SourceFileSize.QuadPart - Position.QuadPart, COPY_RESTART_CHUNK_SIZE);
        Length = (Length + ReadAlignment - 1) / ReadAlignment * ReadAlignment;
        ASSERT(Length <= RegionSize);

        Status = NtReadFile(FileHandleSource, NULL, NULL, NULL, &IoStatusBlock, Buffer, Length, &Position, NULL);
        if (Status == STATUS_END_OF_FILE || (NT_SUCCESS(Status) && IoStatusBlock.Information == 0))
        {
            Status = STATUS_SUCCESS;
            break;
        }
        if (!NT_SUCCESS(Status))
        {
            WARN("Error 0x%08x reading from source\n", Status);
            break;
        }

        Length = (ULONG)min(SourceFileSize.QuadPart - Position.QuadPart, (LONGLONG)IoStatusBlock.Information);
        if (Length % ReadAlignment != 0 && Position.QuadPart + Length < SourceFileSize.QuadPart)
            SourceEnded = BasepIsFileEnd(FileHandleSource, Position.QuadPart + Length);

        Status = NtWriteFile(FileHandleDest, NULL, NULL, NULL, &IoStatusBlock, Buffer, Length, &Position, NULL);
        if (NT_SUCCESS(Status) && IoStatusBlock.Information == 0)
            Status = STATUS_DISK_FULL;
        if (!NT_SUCCESS(Status))
        {
            WARN("Error 0x%08x writing to dest\n", Status);
            break;
        }
        ASSERT(IoStatusBlock.Information <= Length);
        Position.QuadPart += IoStatusBlock.Information;

        if (Position.QuadPart % COPY_RESTART_INTERVAL == 0 || Position.QuadPart == SourceFileSize.QuadPart)
        {
            State->BytesCopied = Position;
            Status = BasepWriteCopyRestart(FileHandleDest, State);
            if (!NT_SUCCESS(Status))
            {
                WARN("Error 0x%08x saving the position\n", Status);
                break;
            }
        }
    }

    if (!NT_SUCCESS(Status) && Status != STATUS_REQUEST_ABORTED)
        *KeepDest = TRUE;

    if (NT_SUCCESS(Status) && State->BytesCopied.QuadPart != 0)
    {
        Offset.QuadPart = 0;
        Length = (sizeof(*State) + ReadAlignment - 1) / ReadAlignment * ReadAlignment;
        ASSERT(Length <= RegionSize);
        Status = NtReadFile(FileHandleSource, NULL, NULL, NULL, &IoStatusBlock, Buffer, Length, &Offset, NULL);
        if (NT_SUCCESS(Status) && IoStatusBlock.Information < sizeof(*State))
            Status = STATUS_END_OF_FILE;
        if (NT_SUCCESS(Status))
        {
            Status = NtWriteFile(FileHandleDest, NULL, NULL, NULL, &IoStatusBlock, Buffer, sizeof(*State), &Offset, NULL);
            if (NT_SUCCESS(Status) && IoStatusBlock.Information != sizeof(*State))
                Status = STATUS_DISK_FULL;
            if (!NT_SUCCESS(Status))
                *KeepDest = TRUE;
        }
    }

    NtFreeVirtualMemory(NtCurrentProcess(),
                        (PVOID *)&Buffer,
                        &RegionSize,
                        MEM_RELEASE);
    return Status;
}

static BOOL
BasepSetReadOnly(
    HANDLE FileHandle,
    BOOL ReadOnly)
{
    FILE_BASIC_INFORMATION FileBasic;
    IO_STATUS_BLOCK IoStatusBlock;
    ULONG Attributes;

    if (!NT_SUCCESS(NtQueryInformationFile(FileHandle, &IoStatusBlock, &FileBasic, sizeof(FileBasic), FileBasicInformation)))
        return FALSE;
    Attributes = FileBasic.FileAttributes & ~FILE_ATTRIBUTE_READONLY;
    if (ReadOnly)
        Attributes |= FILE_ATTRIBUTE_READONLY;
    RtlZeroMemory(&FileBasic, sizeof(FileBasic));
    FileBasic.FileAttributes = Attributes != 0 ? Attributes : FILE_ATTRIBUTE_NORMAL;
    return NT_SUCCESS(NtSetInformationFile(FileHandle, &IoStatusBlock, &FileBasic, sizeof(FileBasic), FileBasicInformation));
}

static HANDLE
BasepOpenUnfinishedCopy(
    HANDLE FileHandleSource,
    LPCWSTR lpNewFileName,
    ULONG SourceAttributes,
    PBASEP_COPY_RESTART_STATE State,
    BOOL *DestExists,
    BOOL *ReadOnlyCleared)
{
    HANDLE FileHandleDest;
    BOOL Unfinished;

    *DestExists = FALSE;
    *ReadOnlyCleared = FALSE;

    FileHandleDest = CreateFileW(lpNewFileName, GENERIC_READ | GENERIC_WRITE | DELETE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (FileHandleDest == INVALID_HANDLE_VALUE &&
        GetLastError() == ERROR_ACCESS_DENIED &&
        (SourceAttributes & FILE_ATTRIBUTE_READONLY) &&
        GetFileAttributesW(lpNewFileName) == SourceAttributes)
    {
        FileHandleDest = CreateFileW(lpNewFileName, GENERIC_READ | FILE_WRITE_ATTRIBUTES, 0, NULL, OPEN_EXISTING, 0, NULL);
        if (FileHandleDest == INVALID_HANDLE_VALUE)
            return INVALID_HANDLE_VALUE;
        *DestExists = TRUE;
        Unfinished = (BasepIsRemoteFile(FileHandleSource) || BasepIsRemoteFile(FileHandleDest)) &&
                     BasepReadCopyRestart(FileHandleDest, State) &&
                     BasepSetReadOnly(FileHandleDest, FALSE);
        NtClose(FileHandleDest);
        State->BytesCopied.QuadPart = 0;
        if (!Unfinished)
            return INVALID_HANDLE_VALUE;
        *ReadOnlyCleared = TRUE;
        FileHandleDest = CreateFileW(lpNewFileName, GENERIC_READ | GENERIC_WRITE | DELETE, 0, NULL, OPEN_EXISTING, 0, NULL);
    }
    if (FileHandleDest == INVALID_HANDLE_VALUE)
        return INVALID_HANDLE_VALUE;

    *DestExists = TRUE;
    if ((BasepIsRemoteFile(FileHandleSource) || BasepIsRemoteFile(FileHandleDest)) &&
        BasepReadCopyRestart(FileHandleDest, State))
    {
        return FileHandleDest;
    }
    NtClose(FileHandleDest);
    return INVALID_HANDLE_VALUE;
}

static NTSTATUS
SetLastWriteTime(
    HANDLE FileHandle,
    LARGE_INTEGER LastWriteTime
)
{
    NTSTATUS errCode = STATUS_SUCCESS;
    IO_STATUS_BLOCK IoStatusBlock;
    FILE_BASIC_INFORMATION FileBasic;

    errCode = NtQueryInformationFile (FileHandle,
                                      &IoStatusBlock,
                                      &FileBasic,
                                      sizeof(FILE_BASIC_INFORMATION),
                                      FileBasicInformation);
    if (!NT_SUCCESS(errCode))
    {
        WARN("Error 0x%08x obtaining FileBasicInformation\n", errCode);
    }
    else
    {
        FileBasic.LastWriteTime.QuadPart = LastWriteTime.QuadPart;
        errCode = NtSetInformationFile (FileHandle,
                                        &IoStatusBlock,
                                        &FileBasic,
                                        sizeof(FILE_BASIC_INFORMATION),
                                        FileBasicInformation);
        if (!NT_SUCCESS(errCode))
        {
            WARN("Error 0x%0x setting LastWriteTime\n", errCode);
        }
    }

    return errCode;
}

static BOOL
BasepIsStreamName(
    LPCWSTR Name,
    ULONG Length)
{
    while (Length > 2 && Name[Length - 1] != L'\\' && Name[Length - 1] != L':')
        Length--;
    return Length > 2 && Name[Length - 1] == L':';
}

static BOOL
BasepIsStreamOpen(
    HANDLE FileHandle)
{
    PFILE_NAME_INFORMATION Name = NULL;
    SIZE_T Size = FIELD_OFFSET(FILE_NAME_INFORMATION, FileName) + UNICODE_STRING_MAX_BYTES;
    IO_STATUS_BLOCK IoStatusBlock;
    BOOL IsStream = TRUE;

    if (!NT_SUCCESS(NtAllocateVirtualMemory(NtCurrentProcess(), (PVOID *)&Name, 0, &Size,
                                            MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE)))
        return TRUE;
    if (NT_SUCCESS(NtQueryInformationFile(FileHandle, &IoStatusBlock, Name, (ULONG)Size, FileNameInformation)))
        IsStream = BasepIsStreamName(Name->FileName, Name->FileNameLength / sizeof(WCHAR));
    Size = 0;
    NtFreeVirtualMemory(NtCurrentProcess(), (PVOID *)&Name, &Size, MEM_RELEASE);
    return IsStream;
}

static BOOL
BasepIsSameDestination(
    HANDLE FileHandleSource,
    LPCWSTR lpNewFileName,
    BOOL IsStream)
{
    FILE_INTERNAL_INFORMATION SourceId, DestId;
    ULONG SourceVolumeBuffer[(sizeof(FILE_FS_VOLUME_INFORMATION) + MAX_PATH * sizeof(WCHAR)) / sizeof(ULONG)];
    ULONG DestVolumeBuffer[(sizeof(FILE_FS_VOLUME_INFORMATION) + MAX_PATH * sizeof(WCHAR)) / sizeof(ULONG)];
    PFILE_FS_VOLUME_INFORMATION SourceVolume = (PFILE_FS_VOLUME_INFORMATION)SourceVolumeBuffer;
    PFILE_FS_VOLUME_INFORMATION DestVolume = (PFILE_FS_VOLUME_INFORMATION)DestVolumeBuffer;
    IO_STATUS_BLOCK IoStatusBlock;
    HANDLE FileHandleDest;
    BOOL SameFile = FALSE;

    FileHandleDest = CreateFileW(lpNewFileName,
                                 0,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE,
                                 NULL,
                                 OPEN_EXISTING,
                                 0,
                                 NULL);
    if (FileHandleDest == INVALID_HANDLE_VALUE)
        return FALSE;

    if (NT_SUCCESS(NtQueryInformationFile(FileHandleSource, &IoStatusBlock, &SourceId,
                                          sizeof(SourceId), FileInternalInformation)) &&
        NT_SUCCESS(NtQueryInformationFile(FileHandleDest, &IoStatusBlock, &DestId,
                                          sizeof(DestId), FileInternalInformation)) &&
        SourceId.IndexNumber.QuadPart == DestId.IndexNumber.QuadPart &&
        NT_SUCCESS(NtQueryVolumeInformationFile(FileHandleSource, &IoStatusBlock, SourceVolume,
                                                sizeof(SourceVolumeBuffer), FileFsVolumeInformation)) &&
        NT_SUCCESS(NtQueryVolumeInformationFile(FileHandleDest, &IoStatusBlock, DestVolume,
                                                sizeof(DestVolumeBuffer), FileFsVolumeInformation)) &&
        SourceVolume->VolumeSerialNumber == DestVolume->VolumeSerialNumber)
    {
        SameFile = TRUE;
    }

    NtClose(FileHandleDest);
    if (!SameFile || IsStream)
        return SameFile;

    /* a snapshot has the numbers of its file, but the open source does not keep others from opening the file */
    FileHandleDest = CreateFileW(lpNewFileName,
                                 GENERIC_READ,
                                 FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                 NULL,
                                 OPEN_EXISTING,
                                 0,
                                 NULL);
    if (FileHandleDest == INVALID_HANDLE_VALUE)
        return TRUE;
    NtClose(FileHandleDest);
    return FALSE;
}

BOOL
BasepCopyFileExW(IN LPCWSTR lpExistingFileName,
                 IN LPCWSTR lpNewFileName,
                 IN LPPROGRESS_ROUTINE lpProgressRoutine OPTIONAL,
                 IN LPVOID lpData OPTIONAL,
                 IN LPBOOL pbCancel OPTIONAL,
                 IN DWORD dwCopyFlags,
                 IN DWORD dwBasepFlags,
                 OUT LPHANDLE lpExistingHandle,
                 OUT LPHANDLE lpNewHandle)
{
    NTSTATUS errCode;
    HANDLE FileHandleSource, FileHandleDest;
    IO_STATUS_BLOCK IoStatusBlock;
    FILE_STANDARD_INFORMATION FileStandard;
    FILE_BASIC_INFORMATION FileBasic;
    BOOL RC = FALSE;
    BOOL KeepDestOnError = FALSE;
    BOOL NoDeleteAccess = FALSE;
    BOOL SourceIsWritten = FALSE;
    BOOL IsStream;
    BOOL Restartable = FALSE;
    BOOL DestExists = FALSE;
    BOOL ReadOnlyCleared = FALSE;
    BASEP_COPY_RESTART_STATE RestartState;
    ULONG ReadAlignment;
    DWORD SystemError;

    FileHandleSource = CreateFileW(lpExistingFileName,
                                   GENERIC_READ,
                                   FILE_SHARE_READ | FILE_SHARE_DELETE,
                                   NULL,
                                   OPEN_EXISTING,
                                   FILE_ATTRIBUTE_NORMAL |
                                   ((dwCopyFlags & COPY_FILE_NO_BUFFERING) ? FILE_FLAG_NO_BUFFERING : 0),
                                   NULL);
    if (FileHandleSource == INVALID_HANDLE_VALUE && GetLastError() == ERROR_SHARING_VIOLATION)
    {
        SourceIsWritten = TRUE;
        FileHandleSource = CreateFileW(lpExistingFileName,
                                       GENERIC_READ,
                                       FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                       NULL,
                                       OPEN_EXISTING,
                                       FILE_ATTRIBUTE_NORMAL |
                                       ((dwCopyFlags & COPY_FILE_NO_BUFFERING) ? FILE_FLAG_NO_BUFFERING : 0),
                                       NULL);
    }
    if (INVALID_HANDLE_VALUE != FileHandleSource)
    {
        IsStream = BasepIsStreamOpen(FileHandleSource) || BasepIsStreamName(lpNewFileName, (ULONG)wcslen(lpNewFileName));
        errCode = NtQueryInformationFile(FileHandleSource,
                                         &IoStatusBlock,
                                         &FileStandard,
                                         sizeof(FILE_STANDARD_INFORMATION),
                                         FileStandardInformation);
        if (!NT_SUCCESS(errCode))
        {
            TRACE("Status 0x%08x obtaining FileStandardInformation for source\n", errCode);
            BaseSetLastNTError(errCode);
        }
        else
        {
            errCode = NtQueryInformationFile(FileHandleSource,
                                             &IoStatusBlock,&FileBasic,
                                             sizeof(FILE_BASIC_INFORMATION),
                                             FileBasicInformation);
            if (!NT_SUCCESS(errCode))
            {
                TRACE("Status 0x%08x obtaining FileBasicInformation for source\n", errCode);
                BaseSetLastNTError(errCode);
            }
            /* a source that others may write to, or another stream of the destination, does not keep the copy from emptying it */
            else if (!(dwCopyFlags & COPY_FILE_FAIL_IF_EXISTS) &&
                     (SourceIsWritten || IsStream) &&
                     BasepIsSameDestination(FileHandleSource, lpNewFileName, IsStream))
            {
                SetLastError(ERROR_SHARING_VIOLATION);
            }
            else
            {
                FileHandleDest = INVALID_HANDLE_VALUE;
                ReadAlignment = (dwCopyFlags & COPY_FILE_NO_BUFFERING) ? BasepGetReadAlignment(FileHandleSource) : 1;
                if ((dwCopyFlags & COPY_FILE_RESTARTABLE) &&
                    !IsStream &&
                    FileStandard.EndOfFile.QuadPart >= COPY_RESTART_MINIMUM_SIZE &&
                    ReadAlignment <= COPY_RESTART_CHUNK_SIZE)
                {
                    Restartable = TRUE;
                    BasepInitializeCopyRestart(&RestartState, &FileBasic, FileStandard.EndOfFile);
                    FileHandleDest = BasepOpenUnfinishedCopy(FileHandleSource,
                                                             lpNewFileName,
                                                             FileBasic.FileAttributes,
                                                             &RestartState,
                                                             &DestExists,
                                                             &ReadOnlyCleared);
                    ASSERT((FileHandleDest != INVALID_HANDLE_VALUE) == (RestartState.BytesCopied.QuadPart != 0));
                }
                if (INVALID_HANDLE_VALUE == FileHandleDest)
                {
                    FileHandleDest = CreateFileW(lpNewFileName,
                                                 GENERIC_WRITE | DELETE,
                                                 0,
                                                 NULL,
                                                 (dwCopyFlags & COPY_FILE_FAIL_IF_EXISTS) ? CREATE_NEW : CREATE_ALWAYS,
                                                 FileBasic.FileAttributes,
                                                 NULL);
                }
                if (INVALID_HANDLE_VALUE == FileHandleDest && GetLastError() == ERROR_SHARING_VIOLATION)
                {
                    FileHandleDest = CreateFileW(lpNewFileName,
                                                 GENERIC_WRITE | DELETE,
                                                 FILE_SHARE_READ | FILE_SHARE_WRITE,
                                                 NULL,
                                                 (dwCopyFlags & COPY_FILE_FAIL_IF_EXISTS) ? CREATE_NEW : CREATE_ALWAYS,
                                                 FileBasic.FileAttributes,
                                                 NULL);
                }
                if (INVALID_HANDLE_VALUE == FileHandleDest && GetLastError() == ERROR_SHARING_VIOLATION)
                {
                    NoDeleteAccess = TRUE;
                    FileHandleDest = CreateFileW(lpNewFileName,
                                                 GENERIC_WRITE,
                                                 FILE_SHARE_READ | FILE_SHARE_WRITE,
                                                 NULL,
                                                 (dwCopyFlags & COPY_FILE_FAIL_IF_EXISTS) ? CREATE_NEW : CREATE_ALWAYS,
                                                 FileBasic.FileAttributes,
                                                 NULL);
                }
                if (INVALID_HANDLE_VALUE != FileHandleDest)
                {
                    if (!(dwCopyFlags & COPY_FILE_FAIL_IF_EXISTS) && GetLastError() == ERROR_ALREADY_EXISTS)
                        SetLastError(ERROR_SUCCESS);
                    if (Restartable && (BasepIsRemoteFile(FileHandleSource) || BasepIsRemoteFile(FileHandleDest)))
                    {
                        errCode = BasepCopyRestartable(FileHandleSource,
                                                       FileHandleDest,
                                                       &RestartState,
                                                       lpProgressRoutine,
                                                       lpData,
                                                       pbCancel,
                                                       &KeepDestOnError,
                                                       ReadAlignment);
                    }
                    else
                    {
                        errCode = CopyLoop(FileHandleSource,
                                           FileHandleDest,
                                           FileStandard.EndOfFile,
                                           lpProgressRoutine,
                                           lpData,
                                           pbCancel,
                                           &KeepDestOnError,
                                           ReadAlignment);
                    }
                    if (!NT_SUCCESS(errCode))
                    {
                        BaseSetLastNTError(errCode);
                    }
                    else
                    {
                        LARGE_INTEGER t;

                        t.QuadPart = FileBasic.LastWriteTime.QuadPart;
                        errCode = SetLastWriteTime(FileHandleDest, t);
                        if (!NT_SUCCESS(errCode))
                        {
                            BaseSetLastNTError(errCode);
                        }
                        else
                        {
                            RC = TRUE;
                        }
                    }
                    if (ReadOnlyCleared && (RC || KeepDestOnError))
                        BasepSetReadOnly(FileHandleDest, TRUE);
                    NtClose(FileHandleDest);
                    if (! RC && ! KeepDestOnError && ! NoDeleteAccess)
                    {
                        SystemError = GetLastError();
                        SetFileAttributesW(lpNewFileName, FILE_ATTRIBUTE_NORMAL);
                        DeleteFileW(lpNewFileName);
                        SetLastError(SystemError);
                    }
                }
                else
                {
                    if (DestExists && GetLastError() == ERROR_FILE_EXISTS)
                        SetLastError(ERROR_ALREADY_EXISTS);
                    if (ReadOnlyCleared)
                    {
                        SystemError = GetLastError();
                        SetFileAttributesW(lpNewFileName, FileBasic.FileAttributes);
                        SetLastError(SystemError);
                    }
                    WARN("Error %lu during opening of dest file\n", GetLastError());
                }
            }
        }
        NtClose(FileHandleSource);
    }
    else
    {
        WARN("Error %lu during opening of source file\n", GetLastError());
    }

    return RC;
}

/*
 * @implemented
 */
BOOL
WINAPI
CopyFileExW(IN LPCWSTR lpExistingFileName,
            IN LPCWSTR lpNewFileName,
            IN LPPROGRESS_ROUTINE lpProgressRoutine OPTIONAL,
            IN LPVOID lpData OPTIONAL,
            IN LPBOOL pbCancel OPTIONAL,
            IN DWORD dwCopyFlags)
{
    BOOL Ret = FALSE;
    HANDLE ExistingHandle, NewHandle;

    ExistingHandle = INVALID_HANDLE_VALUE;
    NewHandle = INVALID_HANDLE_VALUE;

    _SEH2_TRY
    {
        Ret = BasepCopyFileExW(lpExistingFileName,
                               lpNewFileName,
                               lpProgressRoutine,
                               lpData,
                               pbCancel,
                               dwCopyFlags,
                               0,
                               &ExistingHandle,
                               &NewHandle);
    }
    _SEH2_FINALLY
    {
        if (ExistingHandle != INVALID_HANDLE_VALUE)
        {
            CloseHandle(ExistingHandle);
        }

        if (NewHandle != INVALID_HANDLE_VALUE)
        {
            CloseHandle(NewHandle);
        }
    }
    _SEH2_END;

    return Ret;
}

/*
 * @implemented
 */
BOOL
WINAPI
CopyFileW(IN LPCWSTR lpExistingFileName,
          IN LPCWSTR lpNewFileName,
          IN BOOL bFailIfExists)
{
    return CopyFileExW(lpExistingFileName,
                       lpNewFileName,
                       NULL,
                       NULL,
                       NULL,
                       (bFailIfExists ? COPY_FILE_FAIL_IF_EXISTS : 0));
}


/*
 * @implemented
 */
BOOL
WINAPI
PrivCopyFileExW(IN LPCWSTR lpExistingFileName,
                IN LPCWSTR lpNewFileName,
                IN LPPROGRESS_ROUTINE lpProgressRoutine,
                IN LPVOID lpData,
                IN LPBOOL pbCancel,
                IN DWORD dwCopyFlags)
{
    BOOL Ret = FALSE;
    HANDLE ExistingHandle, NewHandle;

    ExistingHandle = INVALID_HANDLE_VALUE;
    NewHandle = INVALID_HANDLE_VALUE;

    /* Check for incompatible flags */
    if (dwCopyFlags & COPY_FILE_FAIL_IF_EXISTS && dwCopyFlags & BASEP_COPY_REPLACE)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    _SEH2_TRY
    {
        Ret = BasepCopyFileExW(lpExistingFileName,
                               lpNewFileName,
                               lpProgressRoutine,
                               lpData,
                               pbCancel,
                               dwCopyFlags & BASEP_COPY_PUBLIC_MASK,
                               dwCopyFlags & BASEP_COPY_BASEP_MASK,
                               &ExistingHandle,
                               &NewHandle);
    }
    _SEH2_FINALLY
    {
        if (ExistingHandle != INVALID_HANDLE_VALUE)
        {
            CloseHandle(ExistingHandle);
        }

        if (NewHandle != INVALID_HANDLE_VALUE)
        {
            CloseHandle(NewHandle);
        }
    }
    _SEH2_END;

    return Ret;
}

/* EOF */
