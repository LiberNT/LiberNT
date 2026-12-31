/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Copying of files with their attributes and streams
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>
#include "../../include/fileops.h"
#include "servercopy.h"

#define NDEBUG
#include <debug.h>

#define COPY_CHUNK_SIZE 0x100000

/* The public flags, documented or not, that Windows 11 takes */
#define COPY_VALID_FLAGS 0x16E4B88F

#define COPY_PRIVATE_FLAGS 0xFF0

#define COPY_KEPT_ATTRIBUTES (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM | \
                              FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_NOT_CONTENT_INDEXED)

typedef struct _COPY_CONTEXT
{
    LPPROGRESS_ROUTINE Routine;
    PVOID Data;
    LPBOOL Cancel;
    LARGE_INTEGER TotalSize;
    LARGE_INTEGER TotalCopied;
    ULONG StreamNumber;
    BOOLEAN KeepDestination;
    BOOLEAN Unbuffered;
    PVOID Buffer;
    /* The saved position and the file that holds it, for a restartable copy only */
    PCOPY_RESTART_STATE Restart;
    HANDLE RestartFile;
} COPY_CONTEXT, *PCOPY_CONTEXT;

/* FALSE with ERROR_REQUEST_ABORTED when the caller ends the copy */
static BOOL
ReportProgress(
    _Inout_ PCOPY_CONTEXT Context,
    _In_ DWORD Reason,
    _In_ LONGLONG StreamSize,
    _In_ LONGLONG StreamCopied,
    _In_ HANDLE Source,
    _In_ HANDLE Destination)
{
    LARGE_INTEGER Size, Copied;

    if (Context->Cancel && *(volatile BOOL *)Context->Cancel)
    {
        SetLastError(ERROR_REQUEST_ABORTED);
        return FALSE;
    }
    if (!Context->Routine)
        return TRUE;

    Size.QuadPart = StreamSize;
    Copied.QuadPart = StreamCopied;
    switch (Context->Routine(Context->TotalSize, Context->TotalCopied, Size, Copied, Context->StreamNumber, Reason,
                             Source, Destination, Context->Data))
    {
        case PROGRESS_QUIET:
            Context->Routine = NULL;
            return TRUE;
        case PROGRESS_STOP:
            Context->KeepDestination = TRUE;
            break;
        case PROGRESS_CANCEL:
            break;
        default:
            return TRUE;
    }
    SetLastError(ERROR_REQUEST_ABORTED);
    return FALSE;
}

/* A handle without buffering reads whole sectors only */
static ULONG
GetReadAlignment(
    _In_ HANDLE File)
{
    FILE_FS_SIZE_INFORMATION Size;
    IO_STATUS_BLOCK Io;

    if (!NT_SUCCESS(NtQueryVolumeInformationFile(File, &Io, &Size, sizeof(Size), FileFsSizeInformation)) ||
        Size.BytesPerSector == 0 || Size.BytesPerSector > COPY_CHUNK_SIZE ||
        (Size.BytesPerSector & (Size.BytesPerSector - 1)) != 0)
        return PAGE_SIZE;
    return Size.BytesPerSector;
}

static LONGLONG
GetStreamSize(
    _In_ HANDLE File)
{
    FILE_STANDARD_INFORMATION Standard;
    IO_STATUS_BLOCK Io;

    if (!NT_SUCCESS(NtQueryInformationFile(File, &Io, &Standard, sizeof(Standard), FileStandardInformation)))
        return -1;
    return Standard.EndOfFile.QuadPart;
}

/* Copies a stream from the position Copied on; Index is 0 for the main stream */
static BOOL
CopyData(
    _Inout_ PCOPY_CONTEXT Context,
    _In_ HANDLE Source,
    _In_ HANDLE Destination,
    _In_ ULONG Index,
    _In_ LONGLONG Copied,
    _In_ LONGLONG Size,
    _In_ ULONG Alignment)
{
    PCOPY_RESTART_STATE Restart = Context->Restart;
    const ULONG Chunk = Restart ? COPY_RESTART_CHUNK_SIZE : COPY_CHUNK_SIZE;
    FILE_END_OF_FILE_INFORMATION End;
    LARGE_INTEGER Offset, StreamSize;
    SRV_COPYCHUNK_COPY ServerCopy;
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;
    ULONG Length, Read, Written;
    BOOL AtEnd = FALSE, OnServer;

    ASSERT(Alignment != 0);
    ASSERT(Chunk % Alignment == 0);
    ASSERT(Copied >= 0);
    ASSERT(Copied <= Size || Index != 0);

    /* the writes below then never extend the file; a volume without room for it reports that on the write */
    if (Size > 0 && Copied == 0)
    {
        End.EndOfFile.QuadPart = Size;
        NtSetInformationFile(Destination, &Io, &End, sizeof(End), FileEndOfFileInformation);
    }

    Context->StreamNumber++;
    Context->TotalCopied.QuadPart += Copied;
    if (!ReportProgress(Context, CALLBACK_STREAM_SWITCH, Size, 0, Source, Destination))
        return FALSE;

    /* Windows 11 never continues behind a finished named stream, and reports no reason */
    if (Index != 0 && Copied != 0 && Copied >= Size)
    {
        Context->KeepDestination = TRUE;
        SetLastError(Copied == Size ? ERROR_SUCCESS : ERROR_NO_SYSTEM_RESOURCES);
        return FALSE;
    }

    StreamSize.QuadPart = Size;
    /* Windows 11 copies the data itself when it is not to be buffered: the locks of the files count then */
    OnServer = !Restart && !Context->Unbuffered && Copied < Size && CopyGetServerKey(Source, Destination, &ServerCopy);

    while (Copied < Size && !AtEnd)
    {
        Offset.QuadPart = Copied;
        OnServer = OnServer && CopyOnServer(Destination, &ServerCopy, Offset, StreamSize, &Read);
        if (OnServer)
        {
            ASSERT(Read != 0);
            ASSERT(Read <= Size - Copied);
            Copied += Read;
            Context->TotalCopied.QuadPart += Read;
            if (!ReportProgress(Context, CALLBACK_CHUNK_FINISHED, Size, Copied, Source, Destination))
                return FALSE;
            continue;
        }

        Length = (ULONG)min(Size - Copied, Chunk);
        Length = (Length + Alignment - 1) / Alignment * Alignment;
        ASSERT(Length <= Chunk);

        Status = NtReadFile(Source, NULL, NULL, NULL, &Io, Context->Buffer, Length, &Offset, NULL);
        if (Status == STATUS_PENDING)
        {
            NtWaitForSingleObject(Source, FALSE, NULL);
            Status = Io.Status;
        }
        if (Status == STATUS_END_OF_FILE)
            break;
        if (!NT_SUCCESS(Status))
            goto Failed;
        Read = (ULONG)Io.Information;
        if (Read == 0)
            break;
        ASSERT(Read <= Length);

        /* the source may have grown since its size was read; a partial sector is its end when it shrank */
        if (Read > Size - Copied)
            Read = (ULONG)(Size - Copied);
        else if (Read % Alignment != 0)
            AtEnd = GetStreamSize(Source) <= Copied + Read;

        for (Written = 0; Written < Read; Written += (ULONG)Io.Information)
        {
            Offset.QuadPart = Copied + Written;
            Status = NtWriteFile(Destination, NULL, NULL, NULL, &Io, (PUCHAR)Context->Buffer + Written,
                                 Read - Written, &Offset, NULL);
            if (Status == STATUS_PENDING)
            {
                NtWaitForSingleObject(Destination, FALSE, NULL);
                Status = Io.Status;
            }
            if (NT_SUCCESS(Status) && Io.Information == 0)
                Status = STATUS_DISK_FULL;
            if (!NT_SUCCESS(Status))
                goto Failed;
        }

        Copied += Read;
        Context->TotalCopied.QuadPart += Read;
        if (Restart && (Copied % COPY_RESTART_INTERVAL == 0 || Copied == Size))
        {
            Status = BasepSaveCopyRestart(Context->RestartFile, Destination, Restart, Index, Copied);
            if (!NT_SUCCESS(Status))
                goto Failed;
        }
        if (!ReportProgress(Context, CALLBACK_CHUNK_FINISHED, Size, Copied, Source, Destination))
            return FALSE;
    }

    return TRUE;

Failed:
    /* what is there already may be continued */
    if (Restart)
        Context->KeepDestination = TRUE;
    BaseSetLastNTError(Status);
    return FALSE;
}

/* TRUE for the part after the last backslash naming a stream; a drive letter is not one */
static BOOL
IsStreamName(
    _In_reads_(Length) PCWSTR Name,
    _In_ SIZE_T Length)
{
    for (; Length > 2; Length--)
    {
        if (Name[Length - 1] == L'\\')
            return FALSE;
        if (Name[Length - 1] == L':')
            return TRUE;
    }
    return FALSE;
}

/* A path may lead to a stream through a link or a device name, so the file itself is asked */
static BOOL
IsStreamHandle(
    _In_ HANDLE File)
{
    static const ULONG Size = FIELD_OFFSET(FILE_NAME_INFORMATION, FileName) + UNICODE_STRING_MAX_BYTES;
    PFILE_NAME_INFORMATION Name = RtlAllocateHeap(RtlGetProcessHeap(), 0, Size);
    IO_STATUS_BLOCK Io;
    BOOL Stream = TRUE;

    if (!Name)
        return TRUE;
    if (NT_SUCCESS(NtQueryInformationFile(File, &Io, Name, Size, FileNameInformation)))
        Stream = IsStreamName(Name->FileName, Name->FileNameLength / sizeof(WCHAR));
    RtlFreeHeap(RtlGetProcessHeap(), 0, Name);
    return Stream;
}

static BOOL
QueryIdentity(
    _In_ HANDLE File,
    _Out_ PLARGE_INTEGER Index,
    _Out_ PULONG Serial)
{
    union
    {
        FILE_FS_VOLUME_INFORMATION Information;
        UCHAR Room[sizeof(FILE_FS_VOLUME_INFORMATION) + MAX_PATH * sizeof(WCHAR)];
    } Volume;
    FILE_INTERNAL_INFORMATION Internal;
    IO_STATUS_BLOCK Io;

    if (!NT_SUCCESS(NtQueryInformationFile(File, &Io, &Internal, sizeof(Internal), FileInternalInformation)) ||
        !NT_SUCCESS(NtQueryVolumeInformationFile(File, &Io, &Volume, sizeof(Volume), FileFsVolumeInformation)))
        return FALSE;
    *Index = Internal.IndexNumber;
    *Serial = Volume.Information.VolumeSerialNumber;
    return TRUE;
}

/* TRUE when the copy would empty the file it reads from */
static BOOL
IsSameFile(
    _In_ HANDLE Source,
    _In_ PCWSTR NewName,
    _In_ BOOL Stream)
{
    LARGE_INTEGER SourceIndex, OtherIndex;
    ULONG SourceSerial, OtherSerial;
    HANDLE Other;
    BOOL Same;

    Other = CreateFileW(NewName, 0, FILE_SHARE_ALL, NULL, OPEN_EXISTING, 0, NULL);
    if (Other == INVALID_HANDLE_VALUE)
        return FALSE;
    Same = QueryIdentity(Source, &SourceIndex, &SourceSerial) && QueryIdentity(Other, &OtherIndex, &OtherSerial) &&
           SourceIndex.QuadPart == OtherIndex.QuadPart && SourceSerial == OtherSerial;
    NtClose(Other);
    if (!Same || Stream)
        return Same;

    /* a file in a snapshot has the same numbers, but this open source does not lock the original against reading */
    Other = CreateFileW(NewName, GENERIC_READ, FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    if (Other == INVALID_HANDLE_VALUE)
        return TRUE;
    NtClose(Other);
    return FALSE;
}

static HANDLE
OpenSource(
    _In_ PCWSTR Name,
    _In_ DWORD Flags,
    _Out_opt_ PBOOL Written)
{
    HANDLE File;

    Flags |= FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN;
    if (Written)
        *Written = FALSE;
    File = CreateFileW(Name, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, Flags, NULL);
    if (File == INVALID_HANDLE_VALUE && GetLastError() == ERROR_SHARING_VIOLATION)
    {
        if (Written)
            *Written = TRUE;
        File = CreateFileW(Name, GENERIC_READ, FILE_SHARE_ALL, NULL, OPEN_EXISTING, Flags, NULL);
    }
    return File;
}

/* Nobody else gets at the destination, unless it is already open and that holder shares it */
static HANDLE
OpenDestination(
    _In_ PCWSTR Name,
    _In_ DWORD Attributes,
    _In_ BOOL FailIfExists,
    _Out_ PBOOL CanDelete)
{
    static const struct
    {
        ACCESS_MASK Access;
        DWORD Share;
    } Ways[] =
    {
        { GENERIC_WRITE | DELETE, 0 },
        { GENERIC_WRITE | DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE },
        { GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE },
    };
    HANDLE File = INVALID_HANDLE_VALUE;
    ULONG Way;

    for (Way = 0; Way < RTL_NUMBER_OF(Ways); Way++)
    {
        File = CreateFileW(Name, Ways[Way].Access, Ways[Way].Share, NULL, FailIfExists ? CREATE_NEW : CREATE_ALWAYS,
                           Attributes, NULL);
        *CanDelete = (Ways[Way].Access & DELETE) != 0;
        if (File != INVALID_HANDLE_VALUE || GetLastError() != ERROR_SHARING_VIOLATION)
            break;
    }
    return File;
}

BOOL
BasepHasNamedStreams(
    _In_ HANDLE File)
{
    union
    {
        FILE_FS_ATTRIBUTE_INFORMATION Information;
        UCHAR Room[sizeof(FILE_FS_ATTRIBUTE_INFORMATION) + MAX_PATH * sizeof(WCHAR)];
    } Volume;
    IO_STATUS_BLOCK Io;

    return NT_SUCCESS(NtQueryVolumeInformationFile(File, &Io, &Volume, sizeof(Volume), FileFsAttributeInformation)) &&
           (Volume.Information.FileSystemAttributes & FILE_NAMED_STREAMS);
}

/* The next named stream at or after Stream, or NULL */
static PFILE_STREAM_INFORMATION
SkipToNamedStream(
    _In_opt_ PFILE_STREAM_INFORMATION Stream)
{
    while (Stream && (Stream->StreamNameLength <= 2 * sizeof(WCHAR) || Stream->StreamName[1] == L':'))
        Stream = Stream->NextEntryOffset ? (PFILE_STREAM_INFORMATION)((PUCHAR)Stream + Stream->NextEntryOffset) : NULL;
    return Stream;
}

static PFILE_STREAM_INFORMATION
NextNamedStream(
    _In_ PFILE_STREAM_INFORMATION Stream)
{
    if (Stream->NextEntryOffset == 0)
        return NULL;
    return SkipToNamedStream((PFILE_STREAM_INFORMATION)((PUCHAR)Stream + Stream->NextEntryOffset));
}

/* The heap block with the streams of Source and the first named one in it, or NULL when it has none */
static PFILE_STREAM_INFORMATION
ReadStreams(
    _In_ HANDLE Source,
    _Out_ PFILE_STREAM_INFORMATION *First,
    _Out_ PULONG Count,
    _Out_ PLONGLONG NamedSize)
{
    PFILE_STREAM_INFORMATION Streams, Stream;
    ULONG Size = 0x1000;
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;

    *First = NULL;
    *Count = 0;
    *NamedSize = 0;
    if (!BasepHasNamedStreams(Source))
        return NULL;
    for (;;)
    {
        Streams = RtlAllocateHeap(RtlGetProcessHeap(), 0, Size);
        if (!Streams)
            return NULL;
        Io.Information = 0;
        Status = NtQueryInformationFile(Source, &Io, Streams, Size, FileStreamInformation);
        if (NT_SUCCESS(Status) && Io.Information != 0)
            break;
        RtlFreeHeap(RtlGetProcessHeap(), 0, Streams);
        if ((Status != STATUS_BUFFER_OVERFLOW && Status != STATUS_BUFFER_TOO_SMALL) || Size >= 0x1000000)
            return NULL;
        Size *= 2;
    }

    *First = SkipToNamedStream(Streams);
    if (!*First)
    {
        RtlFreeHeap(RtlGetProcessHeap(), 0, Streams);
        return NULL;
    }
    for (Stream = *First; Stream; Stream = NextNamedStream(Stream))
    {
        ++*Count;
        *NamedSize += Stream->StreamSize.QuadPart;
    }
    return Streams;
}

static PWSTR
JoinStreamName(
    _In_ PCWSTR File,
    _In_ PFILE_STREAM_INFORMATION Stream)
{
    SIZE_T Length = wcslen(File) * sizeof(WCHAR);
    PWSTR Name = RtlAllocateHeap(RtlGetProcessHeap(), 0, Length + Stream->StreamNameLength + sizeof(WCHAR));

    if (!Name)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    RtlCopyMemory(Name, File, Length);
    RtlCopyMemory((PUCHAR)Name + Length, Stream->StreamName, Stream->StreamNameLength);
    Name[(Length + Stream->StreamNameLength) / sizeof(WCHAR)] = UNICODE_NULL;
    return Name;
}

static BOOL
CopyNamedStream(
    _Inout_ PCOPY_CONTEXT Context,
    _In_ PCWSTR ExistingName,
    _In_ PCWSTR NewName,
    _In_ PFILE_STREAM_INFORMATION Stream,
    _In_ ULONG Index,
    _In_ LONGLONG Start)
{
    PWSTR SourceName = JoinStreamName(ExistingName, Stream);
    PWSTR DestinationName = JoinStreamName(NewName, Stream);
    HANDLE Source = INVALID_HANDLE_VALUE, Destination = INVALID_HANDLE_VALUE;
    LONGLONG Size;
    BOOL Copied = FALSE, CanDelete;

    if (SourceName && DestinationName)
    {
        Source = OpenSource(SourceName, 0, NULL);
        if (Source != INVALID_HANDLE_VALUE && Start != 0)
            Destination = CreateFileW(DestinationName, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
        else if (Source != INVALID_HANDLE_VALUE)
            Destination = OpenDestination(DestinationName, 0, FALSE, &CanDelete);
        if (Start != 0 && Destination == INVALID_HANDLE_VALUE)
            Context->KeepDestination = TRUE;
    }
    if (Destination != INVALID_HANDLE_VALUE)
    {
        Size = GetStreamSize(Source);
        /* A stream that was cut below the position is copied from its start */
        if (Start != 0 && GetStreamSize(Destination) < Start)
            Start = 0;
        if (Size >= 0)
            Copied = CopyData(Context, Source, Destination, Index, Start, Size, 1);
        else
            SetLastError(ERROR_READ_FAULT);
        NtClose(Destination);
    }
    if (Source != INVALID_HANDLE_VALUE)
        NtClose(Source);
    if (SourceName)
        RtlFreeHeap(RtlGetProcessHeap(), 0, SourceName);
    if (DestinationName)
        RtlFreeHeap(RtlGetProcessHeap(), 0, DestinationName);
    return Copied;
}

/* Copies every stream, or what an unfinished copy lacks when Context->Restart has a position */
static BOOL
CopyStreams(
    _Inout_ PCOPY_CONTEXT Context,
    _In_ HANDLE Source,
    _In_ HANDLE Destination,
    _In_ PCWSTR ExistingName,
    _In_ PCWSTR NewName,
    _In_opt_ PFILE_STREAM_INFORMATION Stream,
    _In_ LONGLONG Size,
    _In_ ULONG Alignment)
{
    PCOPY_RESTART_STATE Restart = Context->Restart;
    LONGLONG Start = Restart ? Restart->BytesCopied.QuadPart : 0;
    ULONG First = Restart ? Restart->Stream : 0, Index;
    NTSTATUS Status;

    ASSERT(First == 0 || Start != 0);

    if (First == 0)
    {
        if (!CopyData(Context, Source, Destination, 0, Start, Size, Alignment))
            return FALSE;
        Start = 0;
    }
    else
    {
        Context->StreamNumber = First;
        Context->TotalCopied.QuadPart = Size;
        if (!ReportProgress(Context, CALLBACK_STREAM_SWITCH, Size, Size, Source, Destination))
            return FALSE;
    }

    for (Index = 1; Stream; Index++, Stream = NextNamedStream(Stream))
    {
        if (Index < First)
        {
            Context->TotalCopied.QuadPart += Stream->StreamSize.QuadPart;
            continue;
        }
        if (!CopyNamedStream(Context, ExistingName, NewName, Stream, Index, Index == First ? Start : 0))
            return FALSE;
    }

    if (Restart && Restart->BytesCopied.QuadPart != 0)
    {
        ASSERT(Size != 0);
        Status = BasepFinishCopyRestart(Source, Destination, Context->Buffer, Size, Alignment,
                                        &Context->KeepDestination);
        if (!NT_SUCCESS(Status))
        {
            BaseSetLastNTError(Status);
            return FALSE;
        }
    }
    return TRUE;
}

static BOOL
CopySymbolicLink(
    _In_ HANDLE Source,
    _In_ PCWSTR NewName,
    _In_ BOOL FailIfExists)
{
    PREPARSE_DATA_BUFFER Data;
    HANDLE Destination;
    NTSTATUS Status;

    Status = BasepReadReparsePoint(Source, &Data);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }
    Destination = CreateFileW(NewName, GENERIC_WRITE | DELETE, 0, NULL, FailIfExists ? CREATE_NEW : CREATE_ALWAYS,
                              FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (Destination == INVALID_HANDLE_VALUE)
    {
        RtlFreeHeap(RtlGetProcessHeap(), 0, Data);
        return FALSE;
    }
    Status = BasepWriteReparsePoint(Destination, Data);
    if (!NT_SUCCESS(Status))
        BasepDeleteByHandle(Destination);
    NtClose(Destination);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Data);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }
    SetLastError(ERROR_SUCCESS);
    return TRUE;
}

BOOL
BasepCopyFile(
    _In_ LPCWSTR lpExistingFileName,
    _In_ LPCWSTR lpNewFileName,
    _In_opt_ LPPROGRESS_ROUTINE lpProgressRoutine,
    _In_opt_ LPVOID lpData,
    _In_opt_ LPBOOL pbCancel,
    _In_ DWORD dwCopyFlags,
    _In_ BOOL Flush)
{
    COPY_CONTEXT Context = { lpProgressRoutine, lpData, pbCancel };
    BOOL FailIfExists = (dwCopyFlags & COPY_FILE_FAIL_IF_EXISTS) != 0;
    BOOL Unbuffered = (dwCopyFlags & COPY_FILE_NO_BUFFERING) != 0;
    PFILE_STREAM_INFORMATION Streams = NULL, First = NULL;
    HANDLE Source, Destination = INVALID_HANDLE_VALUE;
    FILE_ATTRIBUTE_TAG_INFORMATION Tag;
    BOOL Written, IsStream, CanDelete, Copied = FALSE;
    BOOL Restartable = FALSE, Exists = FALSE, ReadOnlyCleared = FALSE;
    COPY_RESTART_STATE Restart;
    ULONG Alignment;
    FILE_BASIC_INFORMATION Basic, Times;
    SIZE_T BufferSize = COPY_CHUNK_SIZE;
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;
    LONGLONG Size, NamedSize = 0;
    ULONG NamedCount = 0;
    DWORD Error;

    if (dwCopyFlags & COPY_FILE_COPY_SYMLINK)
    {
        Source = CreateFileW(lpExistingFileName, GENERIC_READ, FILE_SHARE_ALL, NULL, OPEN_EXISTING,
                             FILE_FLAG_OPEN_REPARSE_POINT, NULL);
        if (Source == INVALID_HANDLE_VALUE)
            return FALSE;
        if (NT_SUCCESS(NtQueryInformationFile(Source, &Io, &Tag, sizeof(Tag), FileAttributeTagInformation)) &&
            (Tag.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && Tag.ReparseTag == IO_REPARSE_TAG_SYMLINK)
        {
            Copied = CopySymbolicLink(Source, lpNewFileName, FailIfExists);
            Error = GetLastError();
            NtClose(Source);
            SetLastError(Error);
            return Copied;
        }
        NtClose(Source);
    }

    Source = OpenSource(lpExistingFileName, Unbuffered ? FILE_FLAG_NO_BUFFERING : 0, &Written);
    if (Source == INVALID_HANDLE_VALUE)
        return FALSE;

    Size = GetStreamSize(Source);
    Status = NtQueryInformationFile(Source, &Io, &Basic, sizeof(Basic), FileBasicInformation);
    if (NT_SUCCESS(Status) && Size < 0)
        Status = STATUS_UNSUCCESSFUL;
    if (NT_SUCCESS(Status))
        Status = NtAllocateVirtualMemory(NtCurrentProcess(), &Context.Buffer, 0, &BufferSize,
                                         MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!NT_SUCCESS(Status))
    {
        NtClose(Source);
        BaseSetLastNTError(Status);
        return FALSE;
    }

    Context.Unbuffered = Unbuffered != FALSE;
    IsStream = IsStreamHandle(Source) || (lpNewFileName && IsStreamName(lpNewFileName, wcslen(lpNewFileName)));
    Alignment = Unbuffered ? GetReadAlignment(Source) : 1;
    if (!FailIfExists && (Written || IsStream) && lpNewFileName && IsSameFile(Source, lpNewFileName, IsStream))
        SetLastError(ERROR_SHARING_VIOLATION);
    else
    {
        if (!IsStream)
            Streams = ReadStreams(Source, &First, &NamedCount, &NamedSize);
        if ((dwCopyFlags & COPY_FILE_RESTARTABLE) && !IsStream && lpNewFileName && Alignment <= COPY_RESTART_CHUNK_SIZE &&
            Size + NamedSize >= COPY_RESTART_MINIMUM_SIZE)
        {
            Restartable = TRUE;
            BasepInitializeCopyRestart(&Restart, &Basic, Size, NamedCount, NamedSize);
            Destination = BasepOpenUnfinishedCopy(Source, lpNewFileName, Basic.FileAttributes, &Restart, &Exists,
                                                  &ReadOnlyCleared);
            CanDelete = TRUE;
            ASSERT((Destination != INVALID_HANDLE_VALUE) == (Restart.BytesCopied.QuadPart != 0));
        }
        if (Destination == INVALID_HANDLE_VALUE)
            Destination = OpenDestination(lpNewFileName, Basic.FileAttributes & COPY_KEPT_ATTRIBUTES, FailIfExists,
                                          &CanDelete);
        if (Destination == INVALID_HANDLE_VALUE)
        {
            Error = GetLastError();
            if (ReadOnlyCleared)
                SetFileAttributesW(lpNewFileName, Basic.FileAttributes);
            SetLastError(Exists && Error == ERROR_FILE_EXISTS ? ERROR_ALREADY_EXISTS : Error);
        }
    }

    if (Destination != INVALID_HANDLE_VALUE)
    {
        if (First && !BasepHasNamedStreams(Destination))
        {
            First = NULL;
            NamedCount = 0;
            NamedSize = 0;
        }
        Context.TotalSize.QuadPart = Size + NamedSize;
        if (Restartable && Context.TotalSize.QuadPart >= COPY_RESTART_MINIMUM_SIZE &&
            (BasepIsRemoteFile(Source) || BasepIsRemoteFile(Destination)))
        {
            Restart.AlternateStreams = NamedCount;
            Restart.TotalSize = Context.TotalSize;
            Context.Restart = &Restart;
            Context.RestartFile = Destination;
        }
        Copied = CopyStreams(&Context, Source, Destination, lpExistingFileName, lpNewFileName, First, Size, Alignment);

        if (Copied)
        {
            RtlZeroMemory(&Times, sizeof(Times));
            Times.LastWriteTime = Basic.LastWriteTime;
            NtSetInformationFile(Destination, &Io, &Times, sizeof(Times), FileBasicInformation);
            if (Flush)
                NtFlushBuffersFile(Destination, &Io);
            SetLastError(ERROR_SUCCESS);
        }
        else if (!Context.KeepDestination && CanDelete)
        {
            Error = GetLastError();
            BasepDeleteByHandle(Destination);
            SetLastError(Error);
        }
        Error = GetLastError();
        if (ReadOnlyCleared && (Copied || Context.KeepDestination))
            BasepSetReadOnly(Destination, TRUE);
        NtClose(Destination);
        SetLastError(Error);
    }

    Error = GetLastError();
    if (Streams)
        RtlFreeHeap(RtlGetProcessHeap(), 0, Streams);
    BufferSize = 0;
    NtFreeVirtualMemory(NtCurrentProcess(), &Context.Buffer, &BufferSize, MEM_RELEASE);
    NtClose(Source);
    SetLastError(Error);
    return Copied;
}

/*
 * @implemented
 */
BOOL
WINAPI
CopyFileExW(
    _In_ LPCWSTR lpExistingFileName,
    _In_ LPCWSTR lpNewFileName,
    _In_opt_ LPPROGRESS_ROUTINE lpProgressRoutine,
    _In_opt_ LPVOID lpData,
    _In_opt_ LPBOOL pbCancel,
    _In_ DWORD dwCopyFlags)
{
    if (dwCopyFlags & ~COPY_VALID_FLAGS)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    return BasepCopyFile(lpExistingFileName, lpNewFileName, lpProgressRoutine, lpData, pbCancel, dwCopyFlags, FALSE);
}

/*
 * @implemented
 */
BOOL
WINAPI
CopyFileW(
    _In_ LPCWSTR lpExistingFileName,
    _In_ LPCWSTR lpNewFileName,
    _In_ BOOL bFailIfExists)
{
    return BasepCopyFile(lpExistingFileName, lpNewFileName, NULL, NULL, NULL,
                         bFailIfExists ? COPY_FILE_FAIL_IF_EXISTS : 0, FALSE);
}

/*
 * @implemented
 */
BOOL
WINAPI
PrivCopyFileExW(
    _In_ LPCWSTR lpExistingFileName,
    _In_ LPCWSTR lpNewFileName,
    _In_opt_ LPPROGRESS_ROUTINE lpProgressRoutine,
    _In_opt_ LPVOID lpData,
    _In_opt_ LPBOOL pbCancel,
    _In_ DWORD dwCopyFlags)
{
    /* TODO: copy the owner, the group and the access lists that the private flags ask for */
    return BasepCopyFile(lpExistingFileName, lpNewFileName, lpProgressRoutine, lpData, pbCancel,
                         dwCopyFlags & COPY_VALID_FLAGS & ~(DWORD)COPY_PRIVATE_FLAGS, FALSE);
}
