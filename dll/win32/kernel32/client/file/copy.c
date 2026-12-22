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

/* The name by which the server of both files copies from the source by itself */
static BOOL
CopyGetServerKey(
    HANDLE FileHandleSource,
    HANDLE FileHandleDest,
    SRV_COPYCHUNK_COPY *Copy)
{
    IO_STATUS_BLOCK IoStatusBlock;
    SRV_RESUME_KEY Key;

    if (!CopyIsRemote(FileHandleSource) || !CopyIsRemote(FileHandleDest))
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
    BOOL OnServer;
    ULONG BytesOnServer;
    SRV_COPYCHUNK_COPY ServerCopy;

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
        OnServer = SourceFileSize.QuadPart != 0 && CopyGetServerKey(FileHandleSource, FileHandleDest, &ServerCopy);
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
                if (OnServer)
                {
                    OnServer = CopyOnServer(FileHandleDest, &ServerCopy, BytesCopied, SourceFileSize, &BytesOnServer);
                    if (OnServer)
                    {
                        BytesCopied.QuadPart += BytesOnServer;
                        continue;
                    }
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
                                     &BytesCopied,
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
                                          &BytesCopied,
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
                FileHandleDest = CreateFileW(lpNewFileName,
                                             GENERIC_WRITE | DELETE,
                                             0,
                                             NULL,
                                             (dwCopyFlags & COPY_FILE_FAIL_IF_EXISTS) ? CREATE_NEW : CREATE_ALWAYS,
                                             FileBasic.FileAttributes,
                                             NULL);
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
                    errCode = CopyLoop(FileHandleSource,
                                       FileHandleDest,
                                       FileStandard.EndOfFile,
                                       lpProgressRoutine,
                                       lpData,
                                       pbCancel,
                                       &KeepDestOnError,
                                       (dwCopyFlags & COPY_FILE_NO_BUFFERING) ? BasepGetReadAlignment(FileHandleSource) : 1);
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
