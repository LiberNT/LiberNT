/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Current directory, full, long and short path names, system and temporary directories
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>

#define NDEBUG
#include <debug.h>

#define IS_SEPARATOR(Character) ((Character) == L'\\' || (Character) == L'/')
#define MAX_ANSI_COUNT MAXSHORT

static const WCHAR Wow64Suffix[] = L"\\SysWOW64";

static DWORD
BasepReturnAnsi(PCWSTR Path, DWORD Length, LPSTR Buffer, DWORD Size)
{
    ASSERT(Path[Length] == UNICODE_NULL);
    return FilenameW2A_FitOrFail(Buffer, Buffer ? min(Size, MAX_ANSI_COUNT) : 0, Path, Length + 1);
}

DWORD
WINAPI
GetCurrentDirectoryW(DWORD nBufferLength, LPWSTR lpBuffer)
{
    return RtlGetCurrentDirectory_U(min(nBufferLength, UNICODE_STRING_MAX_CHARS) * sizeof(WCHAR), lpBuffer) /
           sizeof(WCHAR);
}

DWORD
WINAPI
GetCurrentDirectoryA(DWORD nBufferLength, LPSTR lpBuffer)
{
    WCHAR Local[MAX_PATH];
    PWSTR Directory = Local;
    DWORD Size = RTL_NUMBER_OF(Local), Length, Result = 0;

    while ((Length = GetCurrentDirectoryW(Size, Directory)) >= Size)
    {
        if (Directory != Local)
            RtlFreeHeap(RtlGetProcessHeap(), 0, Directory);
        Size = Length;
        Directory = RtlAllocateHeap(RtlGetProcessHeap(), 0, Size * sizeof(WCHAR));
        if (!Directory)
        {
            SetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return 0;
        }
    }
    if (Length)
        Result = BasepReturnAnsi(Directory, Length, lpBuffer, nBufferLength);
    if (Directory != Local)
        RtlFreeHeap(RtlGetProcessHeap(), 0, Directory);
    return Result;
}

BOOL
WINAPI
SetCurrentDirectoryW(LPCWSTR lpPathName)
{
    UNICODE_STRING Directory;
    NTSTATUS Status;

    if (!lpPathName)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Status = RtlInitUnicodeStringEx(&Directory, lpPathName);
    if (NT_SUCCESS(Status))
        Status = RtlSetCurrentDirectory_U(&Directory);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }
    return TRUE;
}

BOOL
WINAPI
SetCurrentDirectoryA(LPCSTR lpPathName)
{
    PWSTR Directory;
    BOOL Result;

    if (!lpPathName)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Directory = FilenameA2W(lpPathName);
    Result = Directory && SetCurrentDirectoryW(Directory);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Directory);
    return Result;
}

DWORD
WINAPI
GetFullPathNameW(LPCWSTR lpFileName, DWORD nBufferLength, LPWSTR lpBuffer, LPWSTR *lpFilePart)
{
    PWSTR Part = NULL;
    DWORD Length;

    Length = RtlGetFullPathName_U(lpFileName, min(nBufferLength, UNICODE_STRING_MAX_CHARS) * sizeof(WCHAR), lpBuffer,
                                  &Part) / sizeof(WCHAR);
    if (lpFilePart)
        *lpFilePart = Part;
    if (!Length)
        SetLastError(ERROR_INVALID_NAME);
    return Length;
}

DWORD
WINAPI
GetFullPathNameA(LPCSTR lpFileName, DWORD nBufferLength, LPSTR lpBuffer, LPSTR *lpFilePart)
{
    WCHAR FullName[MAX_PATH];
    PWSTR FileName, Part;
    DWORD Length, Result;

    if (!lpFileName)
    {
        SetLastError(ERROR_INVALID_NAME);
        return 0;
    }
    FileName = FilenameA2W(lpFileName);
    if (!FileName)
        return 0;

    if (wcslen(FileName) >= MAX_PATH)
    {
        RtlFreeHeap(RtlGetProcessHeap(), 0, FileName);
        SetLastError(ERROR_FILENAME_EXCED_RANGE);
        return 0;
    }

    Length = GetFullPathNameW(FileName, RTL_NUMBER_OF(FullName), FullName, &Part);
    if (Length >= RTL_NUMBER_OF(FullName))
    {
        SetLastError(ERROR_FILENAME_EXCED_RANGE);
        Length = 0;
    }
    RtlFreeHeap(RtlGetProcessHeap(), 0, FileName);

    Result = Length ? BasepReturnAnsi(FullName, Length, lpBuffer, nBufferLength) : 0;
    if (Result && lpFilePart)
    {
        *lpFilePart = NULL;
        if (Part && lpBuffer && Result < nBufferLength)
        {
            *Part = UNICODE_NULL;
            *lpFilePart = lpBuffer + BasepReturnAnsi(FullName, (DWORD)(Part - FullName), NULL, 0) - 1;
        }
    }
    return Result;
}

static PCWSTR
BasepSkipComponents(PCWSTR Path, ULONG Count)
{
    while (Count--)
    {
        while (IS_SEPARATOR(*Path))
            Path++;
        while (*Path && !IS_SEPARATOR(*Path))
            Path++;
    }
    return Path;
}

static PCWSTR
BasepSkipRoot(PCWSTR Path)
{
    switch (RtlDetermineDosPathNameType_U(Path))
    {
        case RtlPathTypeUncAbsolute:
            return BasepSkipComponents(Path, 2);
        case RtlPathTypeDriveAbsolute:
        case RtlPathTypeDriveRelative:
            return Path + 2;
        case RtlPathTypeLocalDevice:
            return BasepSkipComponents(Path + 4, _wcsnicmp(Path + 4, L"UNC\\", 4) ? 1 : 3);
        default:
            return Path;
    }
}

static BOOLEAN
BasepIsShortComponent(PCWSTR Name, SIZE_T Length)
{
    UNICODE_STRING Component;
    BOOLEAN Spaces = FALSE;

    if (Length > 12)
        return FALSE;
    Component.Buffer = (PWSTR)Name;
    Component.Length = Component.MaximumLength = (USHORT)(Length * sizeof(WCHAR));
    return RtlIsNameLegalDOS8Dot3(&Component, NULL, &Spaces) && !Spaces;
}

static BOOLEAN
BasepIsDotComponent(PCWSTR Name, SIZE_T Length)
{
    return Name[0] == L'.' && (Length == 1 || (Length == 2 && Name[1] == L'.'));
}

/* Fails unless the whole path exists. A component whose other name cannot be read stays as it is. */
static PWSTR
BasepConvertPathName(PCWSTR Path, BOOLEAN Short, PDWORD ResultLength)
{
    WIN32_FIND_DATAW Data;
    PWSTR Source, Result, Target, Name, End;
    SIZE_T Length, Components = 0, i;
    DWORD Error = GetLastError(), Full, OldMode;
    BOOLEAN Exists;
    HANDLE Find;

    if (!Path)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    Full = GetFullPathNameW(Path, 0, NULL, NULL);
    if (!Full || (Full > MAX_PATH && !NtCurrentPeb()->IsLongPathAwareProcess &&
                  RtlDetermineDosPathNameType_U(Path) != RtlPathTypeLocalDevice))
    {
        SetLastError(ERROR_PATH_NOT_FOUND);
        return NULL;
    }

    RtlSetThreadErrorMode(RTL_SEM_FAILCRITICALERRORS, &OldMode);
    Exists = GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES;
    RtlSetThreadErrorMode(OldMode, NULL);
    if (!Exists)
        return NULL;

    Length = wcslen(Path);
    for (i = 0; i < Length; i++)
        Components += !IS_SEPARATOR(Path[i]) && (i == 0 || IS_SEPARATOR(Path[i - 1]));
    Source = RtlAllocateHeap(RtlGetProcessHeap(), 0,
                             (2 * (Length + 1) + Components * RTL_NUMBER_OF(Data.cFileName)) * sizeof(WCHAR));
    if (!Source)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    RtlCopyMemory(Source, Path, (Length + 1) * sizeof(WCHAR));
    Result = Source + Length + 1;
    Name = Source + (BasepSkipRoot(Path) - Path);
    RtlCopyMemory(Result, Source, (Name - Source) * sizeof(WCHAR));
    Target = Result + (Name - Source);

    RtlSetThreadErrorMode(RTL_SEM_FAILCRITICALERRORS, &OldMode);
    while (*Name)
    {
        PCWSTR Replacement = Name;
        SIZE_T Count;
        WCHAR Separator;

        if (IS_SEPARATOR(*Name))
        {
            *Target++ = *Name++;
            continue;
        }
        for (End = Name; *End && !IS_SEPARATOR(*End); End++);
        Count = End - Name;
        if (!BasepIsDotComponent(Name, Count) && BasepIsShortComponent(Name, Count) != Short)
        {
            Separator = *End;
            *End = UNICODE_NULL;
            Find = FindFirstFileExW(Source, FindExInfoStandard, &Data, FindExSearchNameMatch, NULL, 0);
            *End = Separator;
            if (Find != INVALID_HANDLE_VALUE)
            {
                FindClose(Find);
                Replacement = Short ? Data.cAlternateFileName : Data.cFileName;
                if (*Replacement)
                    Count = wcslen(Replacement);
                else
                    Replacement = Name;
            }
        }
        RtlCopyMemory(Target, Replacement, Count * sizeof(WCHAR));
        Target += Count;
        Name = End;
    }
    RtlSetThreadErrorMode(OldMode, NULL);
    *Target = UNICODE_NULL;
    *ResultLength = (DWORD)(Target - Result);
    RtlMoveMemory(Source, Result, (*ResultLength + 1) * sizeof(WCHAR));
    SetLastError(Error);
    return Source;
}

static DWORD
BasepReturnConvertedW(PCWSTR Path, BOOLEAN Short, PWSTR Buffer, DWORD Size)
{
    DWORD Length;
    PWSTR Name = BasepConvertPathName(Path, Short, &Length);

    if (!Name)
        return 0;
    if (Buffer && Length < Size)
        RtlCopyMemory(Buffer, Name, (Length + 1) * sizeof(WCHAR));
    else
        Length++;
    RtlFreeHeap(RtlGetProcessHeap(), 0, Name);
    return Length;
}

static DWORD
BasepReturnConvertedA(LPCSTR Path, BOOLEAN Short, LPSTR Buffer, DWORD Size)
{
    DWORD Length;
    PWSTR PathW, Name;

    if (!Path)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    PathW = FilenameA2W(Path);
    if (!PathW)
        return 0;
    Name = BasepConvertPathName(PathW, Short, &Length);
    RtlFreeHeap(RtlGetProcessHeap(), 0, PathW);
    if (!Name)
        return 0;
    Length = BasepReturnAnsi(Name, Length, Buffer, Size);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Name);
    return Length;
}

DWORD
WINAPI
GetLongPathNameW(LPCWSTR lpszShortPath, LPWSTR lpszLongPath, DWORD cchBuffer)
{
    return BasepReturnConvertedW(lpszShortPath, FALSE, lpszLongPath, cchBuffer);
}

DWORD
WINAPI
GetLongPathNameA(LPCSTR lpszShortPath, LPSTR lpszLongPath, DWORD cchBuffer)
{
    return BasepReturnConvertedA(lpszShortPath, FALSE, lpszLongPath, cchBuffer);
}

DWORD
WINAPI
GetShortPathNameW(LPCWSTR lpszLongPath, LPWSTR lpszShortPath, DWORD cchBuffer)
{
    return BasepReturnConvertedW(lpszLongPath, TRUE, lpszShortPath, cchBuffer);
}

DWORD
WINAPI
GetShortPathNameA(LPCSTR lpszLongPath, LPSTR lpszShortPath, DWORD cchBuffer)
{
    return BasepReturnConvertedA(lpszLongPath, TRUE, lpszShortPath, cchBuffer);
}

static UINT
BasepReturnDirectoryW(PCUNICODE_STRING Directory, PCWSTR Suffix, LPWSTR Buffer, UINT Size)
{
    UINT Length = Directory->Length / sizeof(WCHAR), SuffixLength = (UINT)wcslen(Suffix);

    ASSERT(Length != 0);
    if (!Buffer || Size <= Length + SuffixLength)
        return Length + SuffixLength + 1;
    RtlCopyMemory(Buffer, Directory->Buffer, Directory->Length);
    RtlCopyMemory(Buffer + Length, Suffix, (SuffixLength + 1) * sizeof(WCHAR));
    return Length + SuffixLength;
}

static UINT
BasepReturnDirectoryA(PCUNICODE_STRING Directory, PCWSTR Suffix, LPSTR Buffer, UINT Size)
{
    WCHAR Path[MAX_PATH];
    UINT Length = BasepReturnDirectoryW(Directory, Suffix, Path, RTL_NUMBER_OF(Path));

    if (Length >= RTL_NUMBER_OF(Path))
    {
        SetLastError(ERROR_FILENAME_EXCED_RANGE);
        return 0;
    }
    return BasepReturnAnsi(Path, Length, Buffer, Size);
}

UINT
WINAPI
GetSystemDirectoryW(LPWSTR lpBuffer, UINT uSize)
{
    return BasepReturnDirectoryW(&BaseWindowsSystemDirectory, L"", lpBuffer, uSize);
}

UINT
WINAPI
GetSystemDirectoryA(LPSTR lpBuffer, UINT uSize)
{
    return BasepReturnDirectoryA(&BaseWindowsSystemDirectory, L"", lpBuffer, uSize);
}

UINT
WINAPI
GetSystemWindowsDirectoryW(LPWSTR lpBuffer, UINT uSize)
{
    return BasepReturnDirectoryW(&BaseWindowsDirectory, L"", lpBuffer, uSize);
}

UINT
WINAPI
GetSystemWindowsDirectoryA(LPSTR lpBuffer, UINT uSize)
{
    return BasepReturnDirectoryA(&BaseWindowsDirectory, L"", lpBuffer, uSize);
}

UINT
WINAPI
GetWindowsDirectoryW(LPWSTR lpBuffer, UINT uSize)
{
    return GetSystemWindowsDirectoryW(lpBuffer, uSize);
}

UINT
WINAPI
GetWindowsDirectoryA(LPSTR lpBuffer, UINT uSize)
{
    return GetSystemWindowsDirectoryA(lpBuffer, uSize);
}

static BOOLEAN
BasepHasWow64Directory(VOID)
{
    BOOL Wow64 = sizeof(PVOID) > sizeof(ULONG);

    if (!Wow64 && !IsWow64Process(NtCurrentProcess(), &Wow64))
        Wow64 = FALSE;
    if (Wow64)
        return TRUE;
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return FALSE;
}

UINT
WINAPI
GetSystemWow64DirectoryW(LPWSTR lpBuffer, UINT uSize)
{
    return BasepHasWow64Directory() ? BasepReturnDirectoryW(&BaseWindowsDirectory, Wow64Suffix, lpBuffer, uSize) : 0;
}

UINT
WINAPI
GetSystemWow64DirectoryA(LPSTR lpBuffer, UINT uSize)
{
    return BasepHasWow64Directory() ? BasepReturnDirectoryA(&BaseWindowsDirectory, Wow64Suffix, lpBuffer, uSize) : 0;
}

static NTSTATUS
BasepReadVariable(PCWSTR Name, PWSTR Buffer, ULONG Size)
{
    UNICODE_STRING NameString, Value;
    NTSTATUS Status;

    RtlInitUnicodeString(&NameString, Name);
    RtlInitEmptyUnicodeString(&Value, Buffer, (USHORT)(Size * sizeof(WCHAR)));
    Status = RtlQueryEnvironmentVariable_U(NULL, &NameString, &Value);
    if (!NT_SUCCESS(Status))
        return Status;
    if (!Value.Length || Value.Length >= Value.MaximumLength)
        return Value.Length ? STATUS_BUFFER_TOO_SMALL : STATUS_VARIABLE_NOT_FOUND;
    Buffer[Value.Length / sizeof(WCHAR)] = UNICODE_NULL;
    return STATUS_SUCCESS;
}

/* The rest of the buffer is cleared, and all of it when the path does not fit */
static DWORD
BasepReturnTempPath(PCWSTR Path, DWORD Length, LPWSTR Buffer, DWORD Size)
{
    ASSERT(Path[Length - 1] == L'\\');
    ASSERT(Path[Length] == UNICODE_NULL);

    if (Size && Buffer)
        RtlZeroMemory(Buffer, min(Size, UNICODE_STRING_MAX_CHARS) * sizeof(WCHAR));
    if (!Buffer || Size <= Length)
        return Length + 1;
    RtlCopyMemory(Buffer, Path, Length * sizeof(WCHAR));
    return Length;
}

DWORD
WINAPI
GetTempPathW(DWORD nBufferLength, LPWSTR lpBuffer)
{
    static const PCWSTR Names[] = { L"TMP", L"TEMP", L"USERPROFILE" };
    WCHAR Value[MAX_PATH], Path[MAX_PATH + 1];
    NTSTATUS Status = STATUS_VARIABLE_NOT_FOUND;
    DWORD Length, i;

    for (i = 0; i < RTL_NUMBER_OF(Names) && Status == STATUS_VARIABLE_NOT_FOUND; i++)
        Status = BasepReadVariable(Names[i], Value, RTL_NUMBER_OF(Value));
    if (Status == STATUS_VARIABLE_NOT_FOUND &&
        GetWindowsDirectoryW(Value, RTL_NUMBER_OF(Value)) < RTL_NUMBER_OF(Value))
    {
        Status = STATUS_SUCCESS;
    }
    if (!NT_SUCCESS(Status))
    {
        SetLastError(ERROR_FILENAME_EXCED_RANGE);
        return 0;
    }

    Length = GetFullPathNameW(Value, MAX_PATH, Path, NULL);
    if (!Length)
        return 0;
    if (Length > MAX_PATH - 2)
    {
        SetLastError(ERROR_FILENAME_EXCED_RANGE);
        return 0;
    }
    if (Path[Length - 1] != L'\\')
    {
        Path[Length++] = L'\\';
        Path[Length] = UNICODE_NULL;
    }
    return BasepReturnTempPath(Path, Length, lpBuffer, nBufferLength);
}

DWORD
WINAPI
GetTempPathA(DWORD nBufferLength, LPSTR lpBuffer)
{
    WCHAR Path[MAX_PATH + 1];
    DWORD Length = GetTempPathW(RTL_NUMBER_OF(Path), Path);

    return Length ? BasepReturnAnsi(Path, Length, lpBuffer, nBufferLength) : 0;
}

static BOOLEAN
BasepIsLocalSystem(VOID)
{
    static SID LocalSystem = { SID_REVISION, 1, { SECURITY_NT_AUTHORITY }, { SECURITY_LOCAL_SYSTEM_RID } };
    union
    {
        TOKEN_USER User;
        UCHAR Space[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    } Token;
    ULONG Length;
    HANDLE Handle;
    NTSTATUS Status;

    if (!NT_SUCCESS(NtOpenProcessToken(NtCurrentProcess(), TOKEN_QUERY, &Handle)))
        return FALSE;
    Status = NtQueryInformationToken(Handle, TokenUser, &Token, sizeof(Token), &Length);
    NtClose(Handle);
    return NT_SUCCESS(Status) && RtlEqualSid(Token.User.User.Sid, &LocalSystem);
}

DWORD
WINAPI
GetTempPath2W(DWORD BufferLength, LPWSTR Buffer)
{
    WCHAR Path[MAX_PATH];
    UINT Length;

    SetLastError(ERROR_SUCCESS);
    if (!BasepIsLocalSystem())
        return GetTempPathW(BufferLength, Buffer);
    Length = BasepReturnDirectoryW(&BaseWindowsDirectory, L"\\SystemTemp\\", Path, RTL_NUMBER_OF(Path));
    if (Length >= RTL_NUMBER_OF(Path))
    {
        SetLastError(ERROR_FILENAME_EXCED_RANGE);
        return 0;
    }
    if (BufferLength <= Length)
        return Length + 1;
    return BasepReturnTempPath(Path, Length, Buffer, BufferLength);
}

DWORD
WINAPI
GetTempPath2A(DWORD BufferLength, LPSTR Buffer)
{
    WCHAR Path[MAX_PATH + 1];
    DWORD Length = GetTempPath2W(RTL_NUMBER_OF(Path), Path);

    return Length ? BasepReturnAnsi(Path, Length, Buffer, BufferLength) : 0;
}
