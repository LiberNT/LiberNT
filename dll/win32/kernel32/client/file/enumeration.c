/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Enumeration of directory entries, streams and hard link names
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>
#include "../../include/fileops.h"

#define NDEBUG
#include <debug.h>

#define DEVICE_FIND_HANDLE ((HANDLE)1)
#define FIND_BUFFER_SIZE 0x1000
#define FIND_LARGE_BUFFER_SIZE 0x10000

typedef enum _FIND_KIND
{
    FindKindClosed,
    FindKindFiles,
    FindKindStreams,
    FindKindLinks
} FIND_KIND;

typedef struct _FIND_STATE
{
    FIND_KIND Kind;
    RTL_CRITICAL_SECTION Lock;
    HANDLE Directory;
    BOOLEAN Basic;
    ULONG BufferSize;
    PVOID Buffer;
    PVOID Next;
    PVOID End;
} FIND_STATE, *PFIND_STATE;

BOOL
BasepGetNtPath(
    _In_opt_ PCWSTR Name,
    _Out_ PUNICODE_STRING NtName,
    _Out_opt_ PWSTR *FilePart)
{
    if (RtlDosPathNameToNtPathName_U(Name, NtName, (PCWSTR *)FilePart, NULL))
        return TRUE;
    SetLastError(ERROR_PATH_NOT_FOUND);
    return FALSE;
}

static PFIND_STATE
CreateState(
    _In_ FIND_KIND Kind,
    _In_opt_ PVOID Buffer)
{
    PFIND_STATE State = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*State));
    NTSTATUS Status = STATUS_NO_MEMORY;

    if (State)
    {
        Status = RtlInitializeCriticalSection(&State->Lock);
        if (NT_SUCCESS(Status))
        {
            State->Kind = Kind;
            State->Buffer = Buffer;
            State->Next = Buffer;
            return State;
        }
        RtlFreeHeap(RtlGetProcessHeap(), 0, State);
    }
    BaseSetLastNTError(Status);
    return NULL;
}

static VOID
DestroyState(
    _In_ PFIND_STATE State)
{
    ASSERT(State->Kind == FindKindClosed);

    if (State->Directory)
        NtClose(State->Directory);
    RtlDeleteCriticalSection(&State->Lock);
    RtlFreeHeap(RtlGetProcessHeap(), 0, State->Buffer);
    RtlFreeHeap(RtlGetProcessHeap(), 0, State);
}

static PFIND_STATE
LockState(
    _In_ HANDLE Find,
    _In_ FIND_KIND Kind)
{
    PFIND_STATE State = Find;

    if (Find != NULL && Find != INVALID_HANDLE_VALUE && Find != DEVICE_FIND_HANDLE)
    {
        RtlEnterCriticalSection(&State->Lock);
        if (State->Kind == Kind)
            return State;
        RtlLeaveCriticalSection(&State->Lock);
    }
    SetLastError(ERROR_INVALID_HANDLE);
    return NULL;
}

static VOID
CopyEntry(
    _In_ PFIND_STATE State,
    _Out_ LPWIN32_FIND_DATAW Data)
{
    PFILE_BOTH_DIR_INFORMATION Both = State->Next;
    PFILE_FULL_DIR_INFORMATION Full = State->Next;
    PCWSTR Name = State->Basic ? Full->FileName : Both->FileName;
    ULONG Length, ShortLength = 0;

    C_ASSERT(FIELD_OFFSET(FILE_BOTH_DIR_INFORMATION, EaSize) == FIELD_OFFSET(FILE_FULL_DIR_INFORMATION, EaSize));

    Data->dwFileAttributes = Both->FileAttributes;
    Data->ftCreationTime.dwLowDateTime = Both->CreationTime.LowPart;
    Data->ftCreationTime.dwHighDateTime = Both->CreationTime.HighPart;
    Data->ftLastAccessTime.dwLowDateTime = Both->LastAccessTime.LowPart;
    Data->ftLastAccessTime.dwHighDateTime = Both->LastAccessTime.HighPart;
    Data->ftLastWriteTime.dwLowDateTime = Both->LastWriteTime.LowPart;
    Data->ftLastWriteTime.dwHighDateTime = Both->LastWriteTime.HighPart;
    Data->nFileSizeLow = Both->EndOfFile.LowPart;
    Data->nFileSizeHigh = Both->EndOfFile.HighPart;
    /* the size of the extended attributes holds the tag of a reparse point */
    Data->dwReserved0 = (Both->FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) ? Both->EaSize : 0;
    Data->dwReserved1 = 0;

    Length = min(Both->FileNameLength, sizeof(Data->cFileName) - sizeof(WCHAR));
    RtlCopyMemory(Data->cFileName, Name, Length);
    Data->cFileName[Length / sizeof(WCHAR)] = UNICODE_NULL;
    if (!State->Basic)
    {
        ShortLength = min((ULONG)Both->ShortNameLength, sizeof(Data->cAlternateFileName) - sizeof(WCHAR));
        RtlCopyMemory(Data->cAlternateFileName, Both->ShortName, ShortLength);
    }
    Data->cAlternateFileName[ShortLength / sizeof(WCHAR)] = UNICODE_NULL;

    State->Next = Both->NextEntryOffset ? (PUCHAR)Both + Both->NextEntryOffset : NULL;
    ASSERT(State->Next == NULL || (PUCHAR)State->Next < (PUCHAR)State->Buffer + State->BufferSize);
}

static NTSTATUS
ReadEntries(
    _Inout_ PFIND_STATE State,
    _In_opt_ PUNICODE_STRING Mask)
{
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;

    State->Next = NULL;
    Status = NtQueryDirectoryFile(State->Directory, NULL, NULL, NULL, &Io, State->Buffer, State->BufferSize,
                                  State->Basic ? FileFullDirectoryInformation : FileBothDirectoryInformation,
                                  FALSE, Mask, Mask != NULL);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Io.Information == 0)
        return STATUS_NO_MORE_FILES;
    State->Next = State->Buffer;
    return STATUS_SUCCESS;
}

/* The DOS meaning of the wildcards, see FsRtlIsNameInExpression */
static VOID
TranslateMask(
    _In_ PCWSTR Name,
    _Inout_ PUNICODE_STRING Mask)
{
    ULONG Index, Count = Mask->Length / sizeof(WCHAR);
    SIZE_T NameLength = wcslen(Name);

    for (Index = 0; Index < Count; Index++)
    {
        if (Mask->Buffer[Index] == L'?')
            Mask->Buffer[Index] = L'>';
        else if (Mask->Buffer[Index] == L'.' && Index + 1 < Count &&
                 (Mask->Buffer[Index + 1] == L'*' || Mask->Buffer[Index + 1] == L'?'))
            Mask->Buffer[Index] = L'"';
    }

    /* the conversion to an NT path drops the last dot of "*." */
    if (Count && NameLength > 1 && Name[NameLength - 1] == L'.' && Mask->Buffer[Count - 1] == L'*')
        Mask->Buffer[Count - 1] = L'<';
}

static HANDLE
FindDevice(
    _In_ PCWSTR Name,
    _In_ ULONG Device,
    _Out_ LPWIN32_FIND_DATAW Data)
{
    ULONG Length = Device & 0xffff;

    RtlZeroMemory(Data, sizeof(*Data));
    Data->dwFileAttributes = FILE_ATTRIBUTE_ARCHIVE;
    ASSERT(Length < sizeof(Data->cFileName));
    RtlCopyMemory(Data->cFileName, (PUCHAR)Name + (Device >> 16), Length);
    return DEVICE_FIND_HANDLE;
}

/*
 * @implemented
 */
HANDLE
WINAPI
FindFirstFileExW(
    _In_ LPCWSTR lpFileName,
    _In_ FINDEX_INFO_LEVELS fInfoLevelId,
    _Out_ LPVOID lpFindFileData,
    _In_ FINDEX_SEARCH_OPS fSearchOp,
    _In_opt_ LPVOID lpSearchFilter,
    _In_ DWORD dwAdditionalFlags)
{
    UNICODE_STRING NtName, DirectoryName, Mask;
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK Io;
    PFIND_STATE State;
    HANDLE Directory;
    NTSTATUS Status;
    PWSTR FilePart;
    ULONG Device;

    if ((ULONG)fInfoLevelId >= FindExInfoMaxInfoLevel ||
        (dwAdditionalFlags & ~(FIND_FIRST_EX_CASE_SENSITIVE | FIND_FIRST_EX_LARGE_FETCH |
                               FIND_FIRST_EX_ON_DISK_ENTRIES_ONLY)) ||
        (ULONG)fSearchOp > FindExSearchLimitToDevices)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return INVALID_HANDLE_VALUE;
    }
    /* FindExSearchLimitToDirectories is only a hint, the caller has to look at the attributes */
    if (fSearchOp == FindExSearchLimitToDevices)
    {
        SetLastError(ERROR_NOT_SUPPORTED);
        return INVALID_HANDLE_VALUE;
    }

    if (!BasepGetNtPath(lpFileName, &NtName, &FilePart))
        return INVALID_HANDLE_VALUE;

    Device = RtlIsDosDeviceName_U(lpFileName);
    if (FilePart == NULL && Device != 0)
    {
        RtlFreeUnicodeString(&NtName);
        return FindDevice(lpFileName, Device, lpFindFileData);
    }

    DirectoryName = NtName;
    if (FilePart != NULL)
        DirectoryName.Length = (USHORT)((FilePart - NtName.Buffer) * sizeof(WCHAR));
    ASSERT(DirectoryName.Length <= NtName.Length);
    Mask.Buffer = FilePart;
    Mask.Length = NtName.Length - DirectoryName.Length;
    Mask.MaximumLength = Mask.Length;

    InitializeObjectAttributes(&Attributes, &DirectoryName,
                               (dwAdditionalFlags & FIND_FIRST_EX_CASE_SENSITIVE) ? 0 : OBJ_CASE_INSENSITIVE,
                               NULL, NULL);
    Status = NtOpenFile(&Directory, FILE_LIST_DIRECTORY | SYNCHRONIZE, &Attributes, &Io, FILE_SHARE_ALL,
                        FILE_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT | FILE_OPEN_FOR_BACKUP_INTENT);
    if (!NT_SUCCESS(Status))
    {
        RtlFreeUnicodeString(&NtName);
        if (Status == STATUS_OBJECT_NAME_NOT_FOUND)
            Status = STATUS_OBJECT_PATH_NOT_FOUND;
        /* nothing is below a name such as \??\C: that has no directory */
        else if (Status == STATUS_OBJECT_TYPE_MISMATCH)
            Status = STATUS_OBJECT_NAME_INVALID;
        BaseSetLastNTError(Status);
        return INVALID_HANDLE_VALUE;
    }

    if (Mask.Length == 0 || Device != 0)
    {
        NtClose(Directory);
        RtlFreeUnicodeString(&NtName);
        if (Device)
            return FindDevice(lpFileName, Device, lpFindFileData);
        SetLastError(ERROR_FILE_NOT_FOUND);
        return INVALID_HANDLE_VALUE;
    }

    State = CreateState(FindKindFiles, NULL);
    if (!State)
    {
        NtClose(Directory);
        RtlFreeUnicodeString(&NtName);
        return INVALID_HANDLE_VALUE;
    }
    State->Directory = Directory;
    State->Basic = (fInfoLevelId == FindExInfoBasic);
    State->BufferSize = (dwAdditionalFlags & FIND_FIRST_EX_LARGE_FETCH) ? FIND_LARGE_BUFFER_SIZE : FIND_BUFFER_SIZE;
    State->Buffer = RtlAllocateHeap(RtlGetProcessHeap(), 0, State->BufferSize);

    if (State->Buffer)
    {
        TranslateMask(lpFileName, &Mask);
        Status = ReadEntries(State, &Mask);
    }
    else
    {
        Status = STATUS_NO_MEMORY;
    }
    RtlFreeUnicodeString(&NtName);

    if (!NT_SUCCESS(Status))
    {
        State->Kind = FindKindClosed;
        DestroyState(State);
        BaseSetLastNTError(Status);
        return INVALID_HANDLE_VALUE;
    }

    CopyEntry(State, lpFindFileData);
    return State;
}

/*
 * @implemented
 */
HANDLE
WINAPI
FindFirstFileW(
    _In_ LPCWSTR lpFileName,
    _Out_ LPWIN32_FIND_DATAW lpFindFileData)
{
    return FindFirstFileExW(lpFileName, FindExInfoStandard, lpFindFileData, FindExSearchNameMatch, NULL, 0);
}

/*
 * @implemented
 */
BOOL
WINAPI
FindNextFileW(
    _In_ HANDLE hFindFile,
    _Out_ LPWIN32_FIND_DATAW lpFindFileData)
{
    NTSTATUS Status = STATUS_SUCCESS;
    PFIND_STATE State;

    if (hFindFile == DEVICE_FIND_HANDLE)
    {
        SetLastError(ERROR_NO_MORE_FILES);
        return FALSE;
    }

    State = LockState(hFindFile, FindKindFiles);
    if (!State)
        return FALSE;

    if (State->Next == NULL)
        Status = ReadEntries(State, NULL);
    if (NT_SUCCESS(Status))
        CopyEntry(State, lpFindFileData);
    RtlLeaveCriticalSection(&State->Lock);

    if (NT_SUCCESS(Status))
        return TRUE;
    BaseSetLastNTError(Status);
    return FALSE;
}

/*
 * @implemented
 */
BOOL
WINAPI
FindClose(
    _In_ HANDLE hFindFile)
{
    PFIND_STATE State = hFindFile;
    BOOL Closed = FALSE;

    if (hFindFile == DEVICE_FIND_HANDLE)
        return TRUE;
    if (hFindFile == INVALID_HANDLE_VALUE)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }

    _SEH2_TRY
    {
        RtlEnterCriticalSection(&State->Lock);
        Closed = (State->Kind == FindKindFiles || State->Kind == FindKindStreams || State->Kind == FindKindLinks);
        State->Kind = FindKindClosed;
        RtlLeaveCriticalSection(&State->Lock);
        if (Closed)
            DestroyState(State);
        else
            SetLastError(ERROR_INVALID_HANDLE);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        BaseSetLastNTError(_SEH2_GetExceptionCode());
        Closed = FALSE;
    }
    _SEH2_END;

    return Closed;
}

static BOOL
FindDataToAnsi(
    _In_ LPWIN32_FIND_DATAW DataW,
    _Out_ LPWIN32_FIND_DATAA DataA)
{
    UNICODE_STRING Name;
    ANSI_STRING Ansi;
    NTSTATUS Status;

    RtlCopyMemory(DataA, DataW, FIELD_OFFSET(WIN32_FIND_DATAA, cFileName));
    C_ASSERT(FIELD_OFFSET(WIN32_FIND_DATAA, cFileName) == FIELD_OFFSET(WIN32_FIND_DATAW, cFileName));

    RtlInitUnicodeString(&Name, DataW->cFileName);
    RtlInitEmptyAnsiString(&Ansi, DataA->cFileName, sizeof(DataA->cFileName));
    Status = RtlUnicodeStringToAnsiString(&Ansi, &Name, FALSE);
    if (NT_SUCCESS(Status))
    {
        RtlInitUnicodeString(&Name, DataW->cAlternateFileName);
        RtlInitEmptyAnsiString(&Ansi, DataA->cAlternateFileName, sizeof(DataA->cAlternateFileName));
        Status = RtlUnicodeStringToAnsiString(&Ansi, &Name, FALSE);
    }
    if (NT_SUCCESS(Status))
        return TRUE;
    BaseSetLastNTError(Status);
    return FALSE;
}

/*
 * @implemented
 */
HANDLE
WINAPI
FindFirstFileExA(
    _In_ LPCSTR lpFileName,
    _In_ FINDEX_INFO_LEVELS fInfoLevelId,
    _Out_ LPVOID lpFindFileData,
    _In_ FINDEX_SEARCH_OPS fSearchOp,
    _In_opt_ LPVOID lpSearchFilter,
    _In_ DWORD dwAdditionalFlags)
{
    WIN32_FIND_DATAW Data;
    UNICODE_STRING Name;
    HANDLE Find;

    if (!Basep8BitStringToDynamicUnicodeString(&Name, lpFileName))
        return INVALID_HANDLE_VALUE;
    Find = FindFirstFileExW(Name.Buffer, fInfoLevelId, &Data, fSearchOp, lpSearchFilter, dwAdditionalFlags);
    RtlFreeUnicodeString(&Name);

    if (Find != INVALID_HANDLE_VALUE && !FindDataToAnsi(&Data, lpFindFileData))
    {
        FindClose(Find);
        Find = INVALID_HANDLE_VALUE;
    }
    return Find;
}

/*
 * @implemented
 */
HANDLE
WINAPI
FindFirstFileA(
    _In_ LPCSTR lpFileName,
    _Out_ LPWIN32_FIND_DATAA lpFindFileData)
{
    return FindFirstFileExA(lpFileName, FindExInfoStandard, lpFindFileData, FindExSearchNameMatch, NULL, 0);
}

/*
 * @implemented
 */
BOOL
WINAPI
FindNextFileA(
    _In_ HANDLE hFindFile,
    _Out_ LPWIN32_FIND_DATAA lpFindFileData)
{
    WIN32_FIND_DATAW Data;

    return FindNextFileW(hFindFile, &Data) && FindDataToAnsi(&Data, lpFindFileData);
}

/* Queries a class of variable size into a heap block that grows as needed */
static NTSTATUS
QueryVariable(
    _In_ HANDLE File,
    _In_ FILE_INFORMATION_CLASS Class,
    _In_ ULONG Size,
    _Outptr_ PVOID *Buffer,
    _Out_ PULONG_PTR Length)
{
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;

    for (;;)
    {
        *Buffer = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, Size);
        if (!*Buffer)
            return STATUS_NO_MEMORY;

        Io.Information = 0;
        Status = NtQueryInformationFile(File, &Io, *Buffer, Size, Class);
        *Length = Io.Information;
        if (NT_SUCCESS(Status))
            return Status;

        RtlFreeHeap(RtlGetProcessHeap(), 0, *Buffer);
        *Buffer = NULL;
        if ((Status != STATUS_BUFFER_OVERFLOW && Status != STATUS_BUFFER_TOO_SMALL) || Size >= 0x8000000)
            return Status;
        Size *= 2;
    }
}

static NTSTATUS
OpenForNames(
    _In_ PCUNICODE_STRING Name,
    _Out_ PHANDLE File)
{
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK Io;

    InitializeObjectAttributes(&Attributes, (PUNICODE_STRING)Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    return NtOpenFile(File, FILE_READ_ATTRIBUTES | SYNCHRONIZE, &Attributes, &Io, FILE_SHARE_ALL,
                      FILE_SYNCHRONOUS_IO_NONALERT | FILE_OPEN_FOR_BACKUP_INTENT);
}

static VOID
CopyStream(
    _Inout_ PFIND_STATE State,
    _Out_ PWIN32_FIND_STREAM_DATA Data)
{
    PFILE_STREAM_INFORMATION Stream = State->Next;
    ULONG Length = min(Stream->StreamNameLength, sizeof(Data->cStreamName) - sizeof(WCHAR));

    Data->StreamSize = Stream->StreamSize;
    RtlCopyMemory(Data->cStreamName, Stream->StreamName, Length);
    Data->cStreamName[Length / sizeof(WCHAR)] = UNICODE_NULL;
    State->Next = Stream->NextEntryOffset ? (PUCHAR)Stream + Stream->NextEntryOffset : NULL;
}

/*
 * @implemented
 */
HANDLE
WINAPI
FindFirstStreamW(
    _In_ LPCWSTR lpFileName,
    _In_ STREAM_INFO_LEVELS InfoLevel,
    _Out_ LPVOID lpFindStreamData,
    _In_ DWORD dwFlags)
{
    UNICODE_STRING Name;
    PFIND_STATE State;
    ULONG_PTR Length;
    NTSTATUS Status;
    PVOID Streams;
    HANDLE File;

    if (dwFlags != 0 || InfoLevel != FindStreamInfoStandard)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return INVALID_HANDLE_VALUE;
    }
    if (!BasepGetNtPath(lpFileName, &Name, NULL))
        return INVALID_HANDLE_VALUE;

    Status = OpenForNames(&Name, &File);
    RtlFreeUnicodeString(&Name);
    if (NT_SUCCESS(Status))
    {
        Status = QueryVariable(File, FileStreamInformation, FIND_BUFFER_SIZE, &Streams, &Length);
        NtClose(File);
    }
    /* a directory without streams succeeds and returns nothing */
    if (NT_SUCCESS(Status) && Length == 0)
    {
        RtlFreeHeap(RtlGetProcessHeap(), 0, Streams);
        Status = STATUS_END_OF_FILE;
    }
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return INVALID_HANDLE_VALUE;
    }

    State = CreateState(FindKindStreams, Streams);
    if (!State)
    {
        RtlFreeHeap(RtlGetProcessHeap(), 0, Streams);
        return INVALID_HANDLE_VALUE;
    }
    CopyStream(State, lpFindStreamData);
    return State;
}

/*
 * @implemented
 */
BOOL
WINAPI
FindNextStreamW(
    _In_ HANDLE hFindStream,
    _Out_ LPVOID lpFindStreamData)
{
    PFIND_STATE State = LockState(hFindStream, FindKindStreams);
    BOOL Found;

    if (!State)
        return FALSE;
    Found = (State->Next != NULL);
    if (Found)
        CopyStream(State, lpFindStreamData);
    else
        SetLastError(ERROR_HANDLE_EOF);
    RtlLeaveCriticalSection(&State->Lock);
    return Found;
}

/* The name of the directory that holds a link, relative to the volume */
static NTSTATUS
QueryParentName(
    _In_ HANDLE File,
    _In_ LONGLONG ParentId,
    _Outptr_ PFILE_NAME_INFORMATION *Name)
{
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING Id;
    IO_STATUS_BLOCK Io;
    ULONG_PTR Length;
    NTSTATUS Status;
    HANDLE Parent;

    Id.Buffer = (PWSTR)&ParentId;
    Id.Length = sizeof(ParentId);
    Id.MaximumLength = sizeof(ParentId);
    InitializeObjectAttributes(&Attributes, &Id, 0, File, NULL);
    Status = NtOpenFile(&Parent, FILE_READ_ATTRIBUTES | SYNCHRONIZE, &Attributes, &Io, FILE_SHARE_ALL,
                        FILE_OPEN_BY_FILE_ID | FILE_SYNCHRONOUS_IO_NONALERT | FILE_OPEN_FOR_BACKUP_INTENT);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = QueryVariable(Parent, FileNameInformation, FIND_BUFFER_SIZE, (PVOID *)Name, &Length);
    NtClose(Parent);
    return Status;
}

/* Collects the full names of all links as consecutive strings */
static NTSTATUS
CollectLinkNames(
    _In_ HANDLE File,
    _In_ PFILE_LINKS_INFORMATION Links,
    _Outptr_ PWSTR *Names,
    _Outptr_ PWSTR *End)
{
    PFILE_LINK_ENTRY_INFORMATION Link = &Links->Entry;
    PFILE_NAME_INFORMATION Parent;
    SIZE_T Used = 0, ParentLength;
    PWSTR Larger, Next;
    NTSTATUS Status;
    ULONG Index;

    *Names = NULL;
    for (Index = 0; Index < Links->EntriesReturned; Index++)
    {
        Status = QueryParentName(File, Link->ParentFileId, &Parent);
        if (!NT_SUCCESS(Status))
            goto Fail;
        ParentLength = Parent->FileNameLength / sizeof(WCHAR);
        if (ParentLength && Parent->FileName[ParentLength - 1] == L'\\')
            ParentLength--;

        Larger = RtlAllocateHeap(RtlGetProcessHeap(), 0,
                                 (Used + ParentLength + Link->FileNameLength + 2) * sizeof(WCHAR));
        if (!Larger)
        {
            RtlFreeHeap(RtlGetProcessHeap(), 0, Parent);
            Status = STATUS_NO_MEMORY;
            goto Fail;
        }
        if (*Names)
        {
            RtlCopyMemory(Larger, *Names, Used * sizeof(WCHAR));
            RtlFreeHeap(RtlGetProcessHeap(), 0, *Names);
        }
        *Names = Larger;

        Next = Larger + Used;
        RtlCopyMemory(Next, Parent->FileName, ParentLength * sizeof(WCHAR));
        Next += ParentLength;
        *Next++ = L'\\';
        RtlCopyMemory(Next, Link->FileName, Link->FileNameLength * sizeof(WCHAR));
        Next += Link->FileNameLength;
        *Next++ = UNICODE_NULL;
        Used = Next - Larger;
        RtlFreeHeap(RtlGetProcessHeap(), 0, Parent);

        if (Link->NextEntryOffset == 0)
            break;
        Link = (PFILE_LINK_ENTRY_INFORMATION)((PUCHAR)Link + Link->NextEntryOffset);
    }

    if (*Names == NULL)
        return STATUS_END_OF_FILE;
    *End = *Names + Used;
    return STATUS_SUCCESS;

Fail:
    if (*Names)
        RtlFreeHeap(RtlGetProcessHeap(), 0, *Names);
    *Names = NULL;
    return Status;
}

static BOOL
CopyLinkName(
    _Inout_ PFIND_STATE State,
    _Inout_ LPDWORD StringLength,
    _Out_ PWSTR LinkName)
{
    SIZE_T Length = wcslen(State->Next) + 1;
    BOOL Fits = (*StringLength >= Length);

    *StringLength = (DWORD)Length;
    if (!Fits)
    {
        SetLastError(ERROR_MORE_DATA);
        return FALSE;
    }
    RtlCopyMemory(LinkName, State->Next, Length * sizeof(WCHAR));
    State->Next = (PWSTR)State->Next + Length;
    return TRUE;
}

/*
 * @implemented
 */
HANDLE
WINAPI
FindFirstFileNameW(
    _In_ LPCWSTR lpFileName,
    _In_ DWORD dwFlags,
    _Inout_ LPDWORD StringLength,
    _Out_ PWSTR LinkName)
{
    PFILE_LINKS_INFORMATION Links;
    PWSTR Names = NULL, End = NULL;
    UNICODE_STRING Name;
    PFIND_STATE State;
    ULONG_PTR Length;
    NTSTATUS Status;
    HANDLE File;

    if (dwFlags != 0)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return INVALID_HANDLE_VALUE;
    }
    if (!BasepGetNtPath(lpFileName, &Name, NULL))
        return INVALID_HANDLE_VALUE;

    Status = OpenForNames(&Name, &File);
    RtlFreeUnicodeString(&Name);
    if (NT_SUCCESS(Status))
    {
        Status = QueryVariable(File, FileHardLinkInformation, FIND_BUFFER_SIZE, (PVOID *)&Links, &Length);
        if (NT_SUCCESS(Status))
        {
            Status = CollectLinkNames(File, Links, &Names, &End);
            RtlFreeHeap(RtlGetProcessHeap(), 0, Links);
        }
        NtClose(File);
    }
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return INVALID_HANDLE_VALUE;
    }

    State = CreateState(FindKindLinks, Names);
    if (!State)
    {
        RtlFreeHeap(RtlGetProcessHeap(), 0, Names);
        return INVALID_HANDLE_VALUE;
    }
    State->End = End;
    if (CopyLinkName(State, StringLength, LinkName))
        return State;

    State->Kind = FindKindClosed;
    DestroyState(State);
    return INVALID_HANDLE_VALUE;
}

/*
 * @implemented
 */
BOOL
APIENTRY
FindNextFileNameW(
    _In_ HANDLE hFindStream,
    _Inout_ LPDWORD StringLength,
    _Out_ PWSTR LinkName)
{
    PFIND_STATE State = LockState(hFindStream, FindKindLinks);
    BOOL Found = FALSE;

    if (!State)
        return FALSE;
    if (State->Next < State->End)
        Found = CopyLinkName(State, StringLength, LinkName);
    else
        SetLastError(ERROR_HANDLE_EOF);
    RtlLeaveCriticalSection(&State->Lock);
    return Found;
}
