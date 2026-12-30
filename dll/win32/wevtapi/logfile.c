/*
 * PROJECT:     LiberNT Windows Event Log API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Read and write saved event log files
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <wchar.h>
#include "logfile.h"
#include <evtformat.h>

#define NDEBUG
#include <libernt/debug.h>

#define SUFFIX_SIGNATURE   0x4e4c5645
#define SMALLEST_LOG_FILE  128

typedef struct _RECORD_SUFFIX
{
    DWORD RecordId;
    DWORD ChannelSize;
    DWORD Signature;
    DWORD Length;
} RECORD_SUFFIX, *PRECORD_SUFFIX;

C_ASSERT(sizeof(RECORD_SUFFIX) == 4 * sizeof(DWORD));

struct _LOG_WRITER
{
    HANDLE File;
    DWORD End;
    DWORD Count;
    DWORD Size;
    PBYTE Buffer;
};

static PWSTR
AllocateText(DWORD Length)
{
    return HeapAlloc(GetProcessHeap(), 0, Length * sizeof(WCHAR));
}

static DWORD
GetFullPath(PCWSTR Path, PWSTR *FullPath)
{
    DWORD Length, Size = GetFullPathNameW(Path, 0, NULL, NULL);

    *FullPath = NULL;
    if (Size == 0)
        return GetLastError();
    if ((*FullPath = AllocateText(Size)) == NULL)
        return ERROR_OUTOFMEMORY;
    Length = GetFullPathNameW(Path, Size, *FullPath, NULL);
    if (Length != 0 && Length < Size)
        return ERROR_SUCCESS;
    HeapFree(GetProcessHeap(), 0, *FullPath);
    *FullPath = NULL;
    return ERROR_INVALID_PARAMETER;
}

static DWORD
GetFinalPath(HANDLE File, PWSTR *FinalPath)
{
    DWORD Length, Error, Size = GetFinalPathNameByHandleW(File, NULL, 0, VOLUME_NAME_DOS);

    *FinalPath = NULL;
    if (Size == 0)
        return GetLastError();
    if ((*FinalPath = AllocateText(Size + 1)) == NULL)
        return ERROR_OUTOFMEMORY;
    Length = GetFinalPathNameByHandleW(File, *FinalPath, Size + 1, VOLUME_NAME_DOS);
    if (Length != 0 && Length <= Size)
        return ERROR_SUCCESS;
    Error = Length == 0 ? GetLastError() : ERROR_INVALID_PARAMETER;
    HeapFree(GetProcessHeap(), 0, *FinalPath);
    *FinalPath = NULL;
    return Error;
}

static BOOL
IsDirectory(PCWSTR Path)
{
    const DWORD Attributes = GetFileAttributesW(Path);

    return Attributes != INVALID_FILE_ATTRIBUTES && (Attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

/* TODO: read the .evtx files that Windows writes, they are refused as a file of another type */
static DWORD
CheckLogFile(HANDLE File)
{
    EVENTLOGHEADER Header;
    LARGE_INTEGER Size;
    DWORD Read;

    if (!GetFileSizeEx(File, &Size) || !ReadFile(File, &Header, sizeof(Header), &Read, NULL))
        return GetLastError();
    if (Read == sizeof(Header) && Header.HeaderSize == sizeof(Header) && Header.Signature == LOGFILE_SIGNATURE)
        return ERROR_SUCCESS;
    return Size.QuadPart <= SMALLEST_LOG_FILE ? ERROR_UNIDENTIFIED_ERROR : ERROR_FILE_NOT_SUPPORTED;
}

static DWORD
OpenCheckedFile(PCWSTR Path, PWSTR *FinalPath, PHANDLE Log)
{
    HANDLE File;
    DWORD Error;

    *FinalPath = NULL;
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                       OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
    {
        Error = GetLastError();
        return IsDirectory(Path) ? ERROR_INVALID_PARAMETER : Error;
    }
    Error = CheckLogFile(File);
    if (Error == ERROR_SUCCESS)
        Error = GetFinalPath(File, FinalPath);
    if (Error == ERROR_SUCCESS)
    {
        *Log = OpenBackupEventLogW(NULL, *FinalPath);
        if (*Log == NULL)
            Error = GetLastError();
        if (Error == ERROR_EVENTLOG_FILE_CORRUPT)
            Error = ERROR_FILE_NOT_SUPPORTED;
    }
    CloseHandle(File);
    if (Error != ERROR_SUCCESS && *FinalPath != NULL)
    {
        HeapFree(GetProcessHeap(), 0, *FinalPath);
        *FinalPath = NULL;
    }
    ASSERT((*Log != NULL) == (Error == ERROR_SUCCESS));
    return Error;
}

DWORD
OpenLogFile(
    _In_ PCWSTR Path,
    _Outptr_ PWSTR *FullPath,
    _Outptr_opt_ PWSTR *FinalPath,
    _Out_ PHANDLE Log)
{
    PWSTR Final;
    DWORD Error;

    *Log = NULL;
    *FullPath = NULL;
    if (FinalPath != NULL)
        *FinalPath = NULL;
    if (*Path == UNICODE_NULL)
        return ERROR_INVALID_PARAMETER;
    Error = GetFullPath(Path, FullPath);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = OpenCheckedFile(*FullPath, &Final, Log);
    if (Error != ERROR_SUCCESS)
    {
        HeapFree(GetProcessHeap(), 0, *FullPath);
        *FullPath = NULL;
        return Error;
    }
    ASSERT(Final != NULL);
    if (FinalPath != NULL)
        *FinalPath = Final;
    else
        HeapFree(GetProcessHeap(), 0, Final);
    return ERROR_SUCCESS;
}

static const RECORD_SUFFIX *
FindSuffix(const EVENTLOGRECORD *Record)
{
    const DWORD Length = Record->Length;
    const RECORD_SUFFIX *Suffix;
    DWORD Start;
    PCWSTR End;

    if (Length < sizeof(*Record) + sizeof(*Suffix) || Length % sizeof(DWORD) != 0)
        return NULL;
    Suffix = (const RECORD_SUFFIX *)((const BYTE *)Record + Length - sizeof(*Suffix));
    if (Suffix->Signature != SUFFIX_SIGNATURE || Suffix->ChannelSize < 2 * sizeof(WCHAR) ||
        Suffix->ChannelSize % sizeof(DWORD) != 0 ||
        Suffix->ChannelSize > Length - sizeof(*Record) - sizeof(*Suffix))
    {
        return NULL;
    }
    Start = Length - sizeof(*Suffix) - Suffix->ChannelSize;
    if (Record->DataOffset < sizeof(*Record) || Record->DataOffset > Start ||
        Record->DataLength > Start - Record->DataOffset ||
        Start - Record->DataOffset - Record->DataLength > sizeof(DWORD))
    {
        return NULL;
    }
    End = (PCWSTR)Suffix;
    return End[-1] == UNICODE_NULL ? Suffix : NULL;
}

DWORD
GetEventRecordId(
    _In_ const EVENTLOGRECORD *Record)
{
    const RECORD_SUFFIX *Suffix = FindSuffix(Record);

    return Suffix != NULL ? Suffix->RecordId : Record->RecordNumber;
}

PCWSTR
GetSavedChannel(
    _In_ const EVENTLOGRECORD *Record)
{
    const RECORD_SUFFIX *Suffix = FindSuffix(Record);

    return Suffix != NULL ? (PCWSTR)((const BYTE *)Suffix - Suffix->ChannelSize) : NULL;
}

PCWSTR
GetEventPath(
    _In_ const EVENTLOGRECORD *Event)
{
    return (PCWSTR)((const BYTE *)Event + Event->Length);
}

PCWSTR
GetEventChannel(
    _In_ const EVENTLOGRECORD *Event)
{
    PCWSTR Saved = GetSavedChannel(Event);

    return Saved != NULL ? Saved : GetEventPath(Event);
}

static DWORD
WriteBytes(HANDLE File, const VOID *Data, DWORD Size)
{
    DWORD Written;

    if (!WriteFile(File, Data, Size, &Written, NULL))
        return GetLastError();
    return Written == Size ? ERROR_SUCCESS : ERROR_WRITE_FAULT;
}

static DWORD
WriteHeader(PLOG_WRITER Writer, DWORD Flags)
{
    EVENTLOGHEADER Header = { 0 };

    Header.HeaderSize = sizeof(Header);
    Header.Signature = LOGFILE_SIGNATURE;
    Header.MajorVersion = MAJORVER;
    Header.MinorVersion = MINORVER;
    Header.StartOffset = sizeof(Header);
    Header.EndOffset = Writer->End;
    Header.CurrentRecordNumber = Writer->Count + 1;
    Header.OldestRecordNumber = Writer->Count != 0 ? 1 : 0;
    Header.MaxSize = Writer->End + sizeof(EVENTLOGEOF);
    Header.Flags = Flags;
    Header.EndHeaderSize = sizeof(Header);
    return WriteBytes(Writer->File, &Header, sizeof(Header));
}

static DWORD
FinishFile(PLOG_WRITER Writer)
{
    EVENTLOGEOF End = { 0 };
    DWORD Error;

    End.RecordSizeBeginning = sizeof(End);
    End.Ones = 0x11111111;
    End.Twos = 0x22222222;
    End.Threes = 0x33333333;
    End.Fours = 0x44444444;
    End.BeginRecord = sizeof(EVENTLOGHEADER);
    End.EndRecord = Writer->End;
    End.CurrentRecordNumber = Writer->Count + 1;
    End.OldestRecordNumber = Writer->Count != 0 ? 1 : 0;
    End.RecordSizeEnd = sizeof(End);
    Error = WriteBytes(Writer->File, &End, sizeof(End));
    if (Error != ERROR_SUCCESS)
        return Error;
    if (SetFilePointer(Writer->File, 0, NULL, FILE_BEGIN) == INVALID_SET_FILE_POINTER)
        return GetLastError();
    return WriteHeader(Writer, 0);
}

DWORD
CreateLogFile(
    _In_ PCWSTR Path,
    _In_ BOOL Overwrite,
    _Outptr_ PLOG_WRITER *Writer)
{
    PLOG_WRITER New;
    DWORD Error;

    *Writer = NULL;
    if (IsDirectory(Path))
        return ERROR_INVALID_PARAMETER;
    New = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*New));
    if (New == NULL)
        return ERROR_OUTOFMEMORY;
    New->File = CreateFileW(Path, GENERIC_WRITE | DELETE, 0, NULL, Overwrite ? CREATE_ALWAYS : CREATE_NEW,
                            FILE_ATTRIBUTE_NORMAL, NULL);
    if (New->File == INVALID_HANDLE_VALUE)
    {
        Error = GetLastError();
        HeapFree(GetProcessHeap(), 0, New);
        return Error;
    }
    New->End = sizeof(EVENTLOGHEADER);
    Error = WriteHeader(New, ELF_LOGFILE_HEADER_DIRTY);
    if (Error != ERROR_SUCCESS)
        return CloseLogFile(New, Error);
    *Writer = New;
    return ERROR_SUCCESS;
}

static DWORD
GetContentSize(const EVENTLOGRECORD *Record)
{
    const RECORD_SUFFIX *Suffix = FindSuffix(Record);

    if (Suffix != NULL)
        return Record->Length - sizeof(*Suffix) - Suffix->ChannelSize;
    return Record->Length - sizeof(DWORD);
}

DWORD
WriteLogEvent(
    _Inout_ PLOG_WRITER Writer,
    _In_ const EVENTLOGRECORD *Record,
    _In_ PCWSTR Channel)
{
    const DWORD Content = GetContentSize(Record);
    const DWORD NameSize = (DWORD)(wcslen(Channel) + 1) * sizeof(WCHAR);
    const DWORD ChannelSize = max((NameSize + sizeof(DWORD) - 1) & ~(sizeof(DWORD) - 1), 2 * sizeof(WCHAR));
    const DWORD Length = Content + ChannelSize + sizeof(RECORD_SUFFIX);
    PEVENTLOGRECORD Copy;
    PRECORD_SUFFIX Suffix;
    PBYTE Buffer;
    DWORD Error;

    ASSERT(Content >= sizeof(*Record));
    ASSERT(Content % sizeof(DWORD) == 0);

    if (Length > MAXDWORD - sizeof(EVENTLOGEOF) - Writer->End)
        return ERROR_FILE_TOO_LARGE;
    if (Length > Writer->Size)
    {
        Buffer = HeapAlloc(GetProcessHeap(), 0, Length);
        if (Buffer == NULL)
            return ERROR_OUTOFMEMORY;
        if (Writer->Buffer != NULL)
            HeapFree(GetProcessHeap(), 0, Writer->Buffer);
        Writer->Buffer = Buffer;
        Writer->Size = Length;
    }
    CopyMemory(Writer->Buffer, Record, Content);
    ZeroMemory(Writer->Buffer + Content, Length - Content);
    CopyMemory(Writer->Buffer + Content, Channel, NameSize);
    Copy = (PEVENTLOGRECORD)Writer->Buffer;
    Copy->Length = Length;
    Copy->RecordNumber = Writer->Count + 1;
    if (Copy->DataLength == 0)
        Copy->DataOffset = Content;
    Suffix = (PRECORD_SUFFIX)(Writer->Buffer + Content + ChannelSize);
    Suffix->RecordId = GetEventRecordId(Record);
    Suffix->ChannelSize = ChannelSize;
    Suffix->Signature = SUFFIX_SIGNATURE;
    Suffix->Length = Length;
    ASSERT(FindSuffix(Copy) == Suffix);

    Error = WriteBytes(Writer->File, Writer->Buffer, Length);
    if (Error != ERROR_SUCCESS)
        return Error;
    Writer->End += Length;
    Writer->Count++;
    return ERROR_SUCCESS;
}

DWORD
CloseLogFile(
    _In_ PLOG_WRITER Writer,
    _In_ DWORD Status)
{
    FILE_DISPOSITION_INFO Disposition = { TRUE };

    if (Status == ERROR_SUCCESS)
        Status = FinishFile(Writer);
    if (Status != ERROR_SUCCESS)
        SetFileInformationByHandle(Writer->File, FileDispositionInfo, &Disposition, sizeof(Disposition));
    CloseHandle(Writer->File);
    if (Writer->Buffer != NULL)
        HeapFree(GetProcessHeap(), 0, Writer->Buffer);
    HeapFree(GetProcessHeap(), 0, Writer);
    return Status;
}
