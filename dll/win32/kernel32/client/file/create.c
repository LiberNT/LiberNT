/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Opening and creating files
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

/*
 * COPYRIGHT:       See COPYING in the top level directory
 * PROJECT:         ReactOS system libraries
 * FILE:            dll/win32/kernel32/client/file/create.c
 * PURPOSE:         Directory functions
 * PROGRAMMER:      Ariadne ( ariadne@xs4all.nl)
 * UPDATE HISTORY:
 *                  Created 01/11/98
 *                  Removed use of SearchPath (not used by Windows)
 *                  18/08/2002: CreateFileW mess cleaned up (KJK::Hyperion)
 *                  24/08/2002: removed superfluous DPRINTs (KJK::Hyperion)
 */

#include <k32.h>

#define NDEBUG
#include <debug.h>

typedef struct _FILE_FLAG_OPTION
{
    DWORD Flag;
    ULONG Option;
} FILE_FLAG_OPTION;

static const FILE_FLAG_OPTION FileFlagOptions[] =
{
    { FILE_FLAG_WRITE_THROUGH, FILE_WRITE_THROUGH },
    { FILE_FLAG_NO_BUFFERING, FILE_NO_INTERMEDIATE_BUFFERING },
    { FILE_FLAG_RANDOM_ACCESS, FILE_RANDOM_ACCESS },
    { FILE_FLAG_SEQUENTIAL_SCAN, FILE_SEQUENTIAL_ONLY },
    { FILE_FLAG_DELETE_ON_CLOSE, FILE_DELETE_ON_CLOSE },
    { FILE_FLAG_BACKUP_SEMANTICS, FILE_OPEN_FOR_BACKUP_INTENT },
    { FILE_FLAG_OPEN_REPARSE_POINT, FILE_OPEN_REPARSE_POINT },
    { FILE_FLAG_OPEN_NO_RECALL, FILE_OPEN_NO_RECALL },
};

C_ASSERT(CREATE_NEW == 1 && CREATE_ALWAYS == 2 && OPEN_EXISTING == 3 && OPEN_ALWAYS == 4 && TRUNCATE_EXISTING == 5);

static const ULONG FileDispositions[TRUNCATE_EXISTING + 1] =
{
    0, FILE_CREATE, FILE_OVERWRITE_IF, FILE_OPEN, FILE_OPEN_IF, FILE_OPEN
};

static ULONG
FileOpenOptions(
    _In_ DWORD Flags)
{
    ULONG Options = (Flags & FILE_FLAG_OVERLAPPED) ? 0 : FILE_SYNCHRONOUS_IO_NONALERT;
    SIZE_T Index;

    for (Index = 0; Index < ARRAYSIZE(FileFlagOptions); Index++)
    {
        if (Flags & FileFlagOptions[Index].Flag)
            Options |= FileFlagOptions[Index].Option;
    }
    /* TODO: FILE_FLAG_SESSION_AWARE is not passed on as FILE_SESSION_AWARE */
    return Options;
}

static VOID
SetQualityOfService(
    _Inout_ POBJECT_ATTRIBUTES Attributes,
    _Out_ PSECURITY_QUALITY_OF_SERVICE Qos,
    _In_ DWORD Flags)
{
    if (!(Flags & SECURITY_SQOS_PRESENT))
        return;
    switch (Flags & SECURITY_DELEGATION)
    {
        case SECURITY_ANONYMOUS:
            Qos->ImpersonationLevel = SecurityAnonymous;
            break;
        case SECURITY_IDENTIFICATION:
            Qos->ImpersonationLevel = SecurityIdentification;
            break;
        case SECURITY_IMPERSONATION:
            Qos->ImpersonationLevel = SecurityImpersonation;
            break;
        default:
            Qos->ImpersonationLevel = SecurityDelegation;
            break;
    }
    Qos->Length = sizeof(*Qos);
    Qos->ContextTrackingMode = SECURITY_STATIC_TRACKING;
    if (Flags & SECURITY_CONTEXT_TRACKING)
        Qos->ContextTrackingMode = SECURITY_DYNAMIC_TRACKING;
    Qos->EffectiveOnly = (Flags & SECURITY_EFFECTIVE_ONLY) ? TRUE : FALSE;
    Attributes->SecurityQualityOfService = Qos;
}

static BOOL
ReadTemplateEa(
    _In_ HANDLE Template,
    _Outptr_result_maybenull_ PVOID *Ea,
    _Out_ PULONG Length)
{
    FILE_EA_INFORMATION Information;
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;
    PVOID Buffer;

    *Ea = NULL;
    *Length = 0;
    for (;;)
    {
        Status = NtQueryInformationFile(Template, &Io, &Information, sizeof(Information), FileEaInformation);
        if (!NT_SUCCESS(Status) || !Information.EaSize)
            return TRUE;
        Buffer = RtlAllocateHeap(RtlGetProcessHeap(), 0, Information.EaSize);
        if (!Buffer)
        {
            SetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return FALSE;
        }
        Status = NtQueryEaFile(Template, &Io, Buffer, Information.EaSize, FALSE, NULL, 0, NULL, TRUE);
        if (NT_SUCCESS(Status))
        {
            *Ea = Buffer;
            *Length = Information.EaSize;
            return TRUE;
        }
        RtlFreeHeap(RtlGetProcessHeap(), 0, Buffer);
        if (Status != STATUS_BUFFER_TOO_SMALL && Status != STATUS_BUFFER_OVERFLOW)
            return TRUE;
    }
}

static NTSTATUS
TruncateFile(
    _In_ HANDLE Handle)
{
    FILE_END_OF_FILE_INFORMATION EndOfFile;
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;

    EndOfFile.EndOfFile.QuadPart = 0;
    Status = NtSetInformationFile(Handle, &Io, &EndOfFile, sizeof(EndOfFile), FileEndOfFileInformation);
    if (Status == STATUS_PENDING)
    {
        Status = NtWaitForSingleObject(Handle, FALSE, NULL);
        if (NT_SUCCESS(Status))
            Status = Io.Status;
    }
    return Status;
}

HANDLE
WINAPI
CreateFileW(
    _In_ LPCWSTR lpFileName,
    _In_ DWORD dwDesiredAccess,
    _In_ DWORD dwShareMode,
    _In_opt_ LPSECURITY_ATTRIBUTES lpSecurityAttributes,
    _In_ DWORD dwCreationDisposition,
    _In_ DWORD dwFlagsAndAttributes,
    _In_opt_ HANDLE hTemplateFile)
{
    SECURITY_QUALITY_OF_SERVICE Qos;
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK Io;
    UNICODE_STRING Name;
    HANDLE Handle;
    NTSTATUS Status;
    ULONG Disposition, Options, FileAttributes, EaLength = 0;
    PVOID Ea = NULL;
    BOOLEAN TrailingSlash;

    if (!lpFileName || !lpFileName[0])
    {
        SetLastError(ERROR_PATH_NOT_FOUND);
        return INVALID_HANDLE_VALUE;
    }
    if (dwCreationDisposition < CREATE_NEW || dwCreationDisposition > TRUNCATE_EXISTING ||
        (dwCreationDisposition == TRUNCATE_EXISTING && !(dwDesiredAccess & GENERIC_WRITE)))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return INVALID_HANDLE_VALUE;
    }
    Disposition = FileDispositions[dwCreationDisposition];

    Options = FileOpenOptions(dwFlagsAndAttributes);
    if (!(dwFlagsAndAttributes & FILE_FLAG_BACKUP_SEMANTICS))
        Options |= FILE_NON_DIRECTORY_FILE;
    else if (Disposition == FILE_CREATE && (dwFlagsAndAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
             (dwFlagsAndAttributes & FILE_FLAG_POSIX_SEMANTICS))
        Options |= FILE_DIRECTORY_FILE;
    if (dwFlagsAndAttributes & FILE_FLAG_DELETE_ON_CLOSE)
        dwDesiredAccess |= DELETE;
    dwDesiredAccess |= SYNCHRONIZE | FILE_READ_ATTRIBUTES;

    FileAttributes = dwFlagsAndAttributes & (FILE_ATTRIBUTE_VALID_FLAGS & ~FILE_ATTRIBUTE_DIRECTORY);
    if (Options & FILE_DIRECTORY_FILE)
        FileAttributes |= FILE_ATTRIBUTE_DIRECTORY;

    Status = RtlDosPathNameToNtPathName_U_WithStatus(lpFileName, &Name, NULL, NULL);
    if (!NT_SUCCESS(Status))
    {
        SetLastError(Status == STATUS_OBJECT_NAME_INVALID ? ERROR_PATH_NOT_FOUND : RtlNtStatusToDosError(Status));
        return INVALID_HANDLE_VALUE;
    }
    ASSERT(!(Name.Length & 1));
    ASSERT(Name.Length <= Name.MaximumLength);
    TrailingSlash = Name.Length >= sizeof(WCHAR) && Name.Buffer[Name.Length / sizeof(WCHAR) - 1] == L'\\';

    /* TODO: take the file attributes of a new file from the template file too */
    if (hTemplateFile && Disposition != FILE_OPEN && !ReadTemplateEa(hTemplateFile, &Ea, &EaLength))
    {
        RtlFreeUnicodeString(&Name);
        return INVALID_HANDLE_VALUE;
    }

    InitializeObjectAttributes(&Attributes, &Name, 0, NULL, NULL);
    if (!(dwFlagsAndAttributes & FILE_FLAG_POSIX_SEMANTICS))
        Attributes.Attributes |= OBJ_CASE_INSENSITIVE;
    if (lpSecurityAttributes)
    {
        if (lpSecurityAttributes->bInheritHandle)
            Attributes.Attributes |= OBJ_INHERIT;
        Attributes.SecurityDescriptor = lpSecurityAttributes->lpSecurityDescriptor;
    }
    SetQualityOfService(&Attributes, &Qos, dwFlagsAndAttributes);

    Status = NtCreateFile(&Handle, dwDesiredAccess, &Attributes, &Io, NULL, FileAttributes, dwShareMode, Disposition,
                          Options, Ea, EaLength);
    RtlFreeUnicodeString(&Name);
    if (Ea)
        RtlFreeHeap(RtlGetProcessHeap(), 0, Ea);
    if (!NT_SUCCESS(Status))
    {
        if (Status == STATUS_OBJECT_NAME_COLLISION && Disposition == FILE_CREATE)
            SetLastError(ERROR_FILE_EXISTS);
        else if (Status == STATUS_FILE_IS_A_DIRECTORY && TrailingSlash)
            SetLastError(ERROR_PATH_NOT_FOUND);
        else
            BaseSetLastNTError(Status);
        return INVALID_HANDLE_VALUE;
    }

    if (dwCreationDisposition == TRUNCATE_EXISTING)
    {
        Status = TruncateFile(Handle);
        if (!NT_SUCCESS(Status))
        {
            NtClose(Handle);
            BaseSetLastNTError(Status);
            return INVALID_HANDLE_VALUE;
        }
    }

    if ((Disposition == FILE_OPEN_IF && Io.Information == FILE_OPENED) ||
        (Disposition == FILE_OVERWRITE_IF && Io.Information == FILE_OVERWRITTEN))
        SetLastError(ERROR_ALREADY_EXISTS);
    else
        SetLastError(ERROR_SUCCESS);
    return Handle;
}

HANDLE
WINAPI
CreateFileA(
    _In_ LPCSTR lpFileName,
    _In_ DWORD dwDesiredAccess,
    _In_ DWORD dwShareMode,
    _In_opt_ LPSECURITY_ATTRIBUTES lpSecurityAttributes,
    _In_ DWORD dwCreationDisposition,
    _In_ DWORD dwFlagsAndAttributes,
    _In_opt_ HANDLE hTemplateFile)
{
    PWCHAR Name = NULL;

    if (lpFileName)
    {
        Name = FilenameA2W(lpFileName, FALSE);
        if (!Name)
            return INVALID_HANDLE_VALUE;
    }
    return CreateFileW(Name, dwDesiredAccess, dwShareMode, lpSecurityAttributes, dwCreationDisposition,
                       dwFlagsAndAttributes, hTemplateFile);
}

static DWORD
OpenFileAccess(
    _In_ UINT Style)
{
    if (Style & OF_CREATE)
        return GENERIC_READ | GENERIC_WRITE;
    switch (Style & (OF_WRITE | OF_READWRITE))
    {
        case OF_WRITE:
            return GENERIC_WRITE;
        case OF_READWRITE:
            return GENERIC_READ | GENERIC_WRITE;
        default:
            return GENERIC_READ;
    }
}

static DWORD
OpenFileSharing(
    _In_ UINT Style)
{
    switch (Style & (OF_SHARE_EXCLUSIVE | OF_SHARE_DENY_WRITE | OF_SHARE_DENY_READ | OF_SHARE_DENY_NONE))
    {
        case OF_SHARE_EXCLUSIVE:
            return 0;
        case OF_SHARE_DENY_WRITE:
            return FILE_SHARE_READ;
        case OF_SHARE_DENY_READ:
            return FILE_SHARE_WRITE;
        default:
            return FILE_SHARE_READ | FILE_SHARE_WRITE;
    }
}

static BYTE
OpenFileFixedDisk(
    _In_ LPCSTR Path)
{
    CHAR Root[4];

    if (!Path[0] || Path[1] != ':')
        return FALSE;
    Root[0] = Path[0];
    Root[1] = ':';
    Root[2] = '\\';
    Root[3] = ANSI_NULL;
    return GetDriveTypeA(Root) == DRIVE_FIXED;
}

static HFILE
OpenFileFailed(
    _Inout_ LPOFSTRUCT Open,
    _In_ DWORD Error)
{
    Open->nErrCode = (WORD)Error;
    SetLastError(Error);
    return HFILE_ERROR;
}

static VOID
OpenFileSucceeded(
    _Inout_ LPOFSTRUCT Open,
    _In_ DWORD Error)
{
    Open->cBytes = sizeof(*Open);
    Open->nErrCode = (WORD)Error;
    SetLastError(Error);
}

static VOID
OpenFileSetPath(
    _Inout_ LPOFSTRUCT Open,
    _In_ LPCSTR Path)
{
    SIZE_T Length = strlen(Path);

    ASSERT(Length < sizeof(Open->szPathName));
    RtlCopyMemory(Open->szPathName, Path, Length + 1);
}

static BOOL
OpenFileVerified(
    _In_ const OFSTRUCT *Open,
    _In_ LPCSTR Previous,
    _In_ LPCSTR Found)
{
    WIN32_FILE_ATTRIBUTE_DATA Data;
    WORD Date, Time;

    if (lstrcmpiA(Found, Previous))
        return FALSE;
    if (!GetFileAttributesExA(Found, GetFileExInfoStandard, &Data) ||
        !FileTimeToDosDateTime(&Data.ftLastWriteTime, &Date, &Time))
        return FALSE;
    return Date == Open->Reserved1 && Time == Open->Reserved2;
}

static VOID
OpenFileStamp(
    _Inout_ LPOFSTRUCT Open,
    _In_ HANDLE Handle)
{
    FILETIME Write;

    if (GetFileTime(Handle, NULL, NULL, &Write))
        FileTimeToDosDateTime(&Write, &Open->Reserved1, &Open->Reserved2);
}

HFILE
WINAPI
OpenFile(
    _In_ LPCSTR lpFileName,
    _Inout_ LPOFSTRUCT lpReOpenBuff,
    _In_ UINT uStyle)
{
    CHAR Previous[OFS_MAXPATHNAME];
    CHAR Full[OFS_MAXPATHNAME];
    CHAR Found[OFS_MAXPATHNAME];
    LPCSTR Name = lpFileName;
    HANDLE Handle;
    DWORD Length, Error;

    if (!lpReOpenBuff)
        return HFILE_ERROR;
    C_ASSERT(sizeof(Previous) == sizeof(lpReOpenBuff->szPathName));
    RtlCopyMemory(Previous, lpReOpenBuff->szPathName, sizeof(Previous));
    Previous[ARRAYSIZE(Previous) - 1] = ANSI_NULL;
    if (uStyle & OF_REOPEN)
        Name = Previous;
    if (!Name)
        return HFILE_ERROR;

    Length = GetFullPathNameA(Name, ARRAYSIZE(Full), Full, NULL);
    if (!Length)
        return OpenFileFailed(lpReOpenBuff, GetLastError());
    if (Length >= ARRAYSIZE(Full))
        return OpenFileFailed(lpReOpenBuff, ERROR_INVALID_DATA);

    if (uStyle & OF_PARSE)
    {
        OpenFileSetPath(lpReOpenBuff, Full);
        lpReOpenBuff->Reserved1 = 0;
        lpReOpenBuff->Reserved2 = 0;
        lpReOpenBuff->fFixedDisk = OpenFileFixedDisk(Full);
        OpenFileSucceeded(lpReOpenBuff, ERROR_SUCCESS);
        return 0;
    }

    if (uStyle & OF_CREATE)
    {
        OpenFileSetPath(lpReOpenBuff, Full);
        Handle = CreateFileA(Full, OpenFileAccess(uStyle), OpenFileSharing(uStyle), NULL, CREATE_ALWAYS,
                             FILE_ATTRIBUTE_NORMAL, NULL);
    }
    else
    {
        Length = SearchPathA(NULL, Name, NULL, ARRAYSIZE(Found), Found, NULL);
        if (!Length || Length >= ARRAYSIZE(Found))
        {
            /* TODO: OF_PROMPT does not show the dialog that lets the user retry a missing file */
            Error = Length ? ERROR_INVALID_DATA : GetLastError();
            OpenFileSetPath(lpReOpenBuff, Full);
            return OpenFileFailed(lpReOpenBuff, Error);
        }
        if ((uStyle & OF_VERIFY) && !OpenFileVerified(lpReOpenBuff, Previous, Found))
            return OpenFileFailed(lpReOpenBuff, ERROR_SUCCESS);
        OpenFileSetPath(lpReOpenBuff, Found);
        if (uStyle & OF_DELETE)
        {
            if (!DeleteFileA(Found))
                return OpenFileFailed(lpReOpenBuff, GetLastError());
            OpenFileSucceeded(lpReOpenBuff, ERROR_SUCCESS);
            return TRUE;
        }
        Handle = CreateFileA(Found, OpenFileAccess(uStyle), OpenFileSharing(uStyle), NULL, OPEN_EXISTING,
                             FILE_ATTRIBUTE_NORMAL, NULL);
    }
    if (Handle == INVALID_HANDLE_VALUE)
        return OpenFileFailed(lpReOpenBuff, GetLastError());

    Error = GetLastError();
    if (uStyle & OF_EXIST)
    {
        CloseHandle(Handle);
        OpenFileSucceeded(lpReOpenBuff, Error);
        return TRUE;
    }
    OpenFileStamp(lpReOpenBuff, Handle);
    lpReOpenBuff->fFixedDisk = OpenFileFixedDisk(lpReOpenBuff->szPathName);
    OpenFileSucceeded(lpReOpenBuff, Error);
    return (HFILE)HandleToLong(Handle);
}

HANDLE
WINAPI
ReOpenFile(
    _In_ HANDLE hOriginalFile,
    _In_ DWORD dwDesiredAccess,
    _In_ DWORD dwShareMode,
    _In_ DWORD dwFlagsAndAttributes)
{
    SECURITY_QUALITY_OF_SERVICE Qos;
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING Name = { 0, 0, NULL };
    IO_STATUS_BLOCK Io;
    HANDLE Handle;
    NTSTATUS Status;

    if (dwFlagsAndAttributes & 0x7FFFF)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return INVALID_HANDLE_VALUE;
    }
    if (dwFlagsAndAttributes & FILE_FLAG_DELETE_ON_CLOSE)
        dwDesiredAccess |= DELETE;

    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, hOriginalFile, NULL);
    SetQualityOfService(&Attributes, &Qos, dwFlagsAndAttributes);
    /* TODO: FILE_FLAG_OPEN_NO_RECALL is not passed on as FILE_OPEN_NO_RECALL */
    Status = NtCreateFile(&Handle, dwDesiredAccess | SYNCHRONIZE | FILE_READ_ATTRIBUTES, &Attributes, &Io, NULL, 0,
                          dwShareMode, FILE_OPEN,
                          FILE_NON_DIRECTORY_FILE | FileOpenOptions(dwFlagsAndAttributes & ~FILE_FLAG_OPEN_NO_RECALL),
                          NULL, 0);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return INVALID_HANDLE_VALUE;
    }
    return Handle;
}
