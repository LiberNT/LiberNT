/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Search paths for files, programs and DLLs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>

#define NDEBUG
#include <debug.h>

#define SEARCH_APPLY_REDIRECTION 0x00000001

UNICODE_STRING BaseWindowsDirectory, BaseWindowsSystemDirectory;

static PWSTR
BasepReadPathVariable(PVOID Environment)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"PATH"), Value;
    USHORT Needed;
    NTSTATUS Status;

    RtlInitEmptyUnicodeString(&Value, NULL, 0);
    while ((Status = RtlQueryEnvironmentVariable_U(Environment, &Name, &Value)) == STATUS_BUFFER_TOO_SMALL ||
           (NT_SUCCESS(Status) && Value.Length >= Value.MaximumLength))
    {
        if (Value.Length > UNICODE_STRING_MAX_BYTES - sizeof(WCHAR))
            break;
        Needed = Value.Length + sizeof(WCHAR);
        if (Value.Buffer)
            RtlFreeHeap(RtlGetProcessHeap(), 0, Value.Buffer);
        RtlInitEmptyUnicodeString(&Value, RtlAllocateHeap(RtlGetProcessHeap(), 0, Needed), Needed);
        if (!Value.Buffer)
            return NULL;
    }
    if (NT_SUCCESS(Status) && Value.Length < Value.MaximumLength)
    {
        Value.Buffer[Value.Length / sizeof(WCHAR)] = UNICODE_NULL;
        return Value.Buffer;
    }
    if (Value.Buffer)
        RtlFreeHeap(RtlGetProcessHeap(), 0, Value.Buffer);
    return NULL;
}

/* A search path ends with the PATH variable: put the one of Environment in its place */
static PWSTR
BasepReplacePathVariable(PWSTR SearchPath, PVOID Environment)
{
    PWSTR Own = BasepReadPathVariable(NULL), Other = BasepReadPathVariable(Environment), Result;
    SIZE_T Length = wcslen(SearchPath), OwnLength = Own ? wcslen(Own) : 0, OtherLength = Other ? wcslen(Other) : 0;

    if (OwnLength && Length >= OwnLength && !wcscmp(SearchPath + Length - OwnLength, Own))
        Length -= OwnLength;
    Result = RtlAllocateHeap(RtlGetProcessHeap(), 0, (Length + 1 + OtherLength + 1) * sizeof(WCHAR));
    if (Result)
    {
        RtlCopyMemory(Result, SearchPath, Length * sizeof(WCHAR));
        if (Length && Result[Length - 1] != L';')
            Result[Length++] = L';';
        RtlCopyMemory(Result + Length, Other, OtherLength * sizeof(WCHAR));
        Result[Length + OtherLength] = UNICODE_NULL;
    }
    if (Own)
        RtlFreeHeap(RtlGetProcessHeap(), 0, Own);
    if (Other)
        RtlFreeHeap(RtlGetProcessHeap(), 0, Other);
    RtlReleasePath(SearchPath);
    return Result;
}

/* TODO: give a new process only the DLL directory, once its loader builds the rest of the path itself */
LPWSTR
WINAPI
BaseComputeProcessDllPath(LPWSTR FullPath, PVOID Environment)
{
    PWSTR Path, Unknown;

    if (!NT_SUCCESS(LdrGetDllPath(FullPath, FullPath ? LOAD_WITH_ALTERED_SEARCH_PATH : 0, &Path, &Unknown)))
        return NULL;
    return Environment ? BasepReplacePathVariable(Path, Environment) : Path;
}

static BOOLEAN
BasepTakePathEntry(PUNICODE_STRING Path, PUNICODE_STRING Entry)
{
    USHORT Count = Path->Length / sizeof(WCHAR), i;

    for (i = 0; i < Count && Path->Buffer[i] != L';'; i++);
    Entry->Buffer = Path->Buffer;
    Entry->Length = Entry->MaximumLength = i * sizeof(WCHAR);
    if (i < Count)
        i++;
    Path->Buffer += i;
    Path->Length -= i * sizeof(WCHAR);
    return Entry->Length != 0;
}

/* The parent puts its DLL directory between the directory of the program and the system directory */
VOID
BasepInheritDllDirectory(VOID)
{
    UNICODE_STRING Path = NtCurrentPeb()->ProcessParameters->DllPath, Program, Directory, System;

    if (!Path.Buffer || !BasepTakePathEntry(&Path, &Program))
        return;
    if (RtlEqualUnicodeString(&Program, &BaseWindowsSystemDirectory, TRUE))
        BasepTakePathEntry(&Path, &Program);
    if (BasepTakePathEntry(&Path, &Directory) &&
        !RtlEqualUnicodeString(&Directory, &BaseWindowsSystemDirectory, TRUE) &&
        BasepTakePathEntry(&Path, &System) && RtlEqualUnicodeString(&System, &BaseWindowsSystemDirectory, TRUE))
    {
        LdrSetDllDirectory(&Directory);
    }
}

LPWSTR
WINAPI
BaseComputeProcessExePath(LPWSTR FullPath)
{
    PWSTR Path;

    return NT_SUCCESS(RtlGetExePath(FullPath, &Path)) ? Path : NULL;
}

static NTSTATUS
BasepQueryDllDirectory(PUNICODE_STRING Directory)
{
    NTSTATUS Status;

    RtlInitEmptyUnicodeString(Directory, NULL, 0);
    while ((Status = LdrGetDllDirectory(Directory)) == STATUS_BUFFER_TOO_SMALL)
    {
        USHORT Needed = Directory->Length;

        ASSERT(Needed > Directory->MaximumLength);
        if (Directory->Buffer)
            RtlFreeHeap(RtlGetProcessHeap(), 0, Directory->Buffer);
        Directory->Buffer = RtlAllocateHeap(RtlGetProcessHeap(), 0, Needed);
        if (!Directory->Buffer)
            return STATUS_NO_MEMORY;
        Directory->Length = 0;
        Directory->MaximumLength = Needed;
    }
    return Status;
}

DWORD
WINAPI
GetDllDirectoryW(DWORD nBufferLength, LPWSTR lpBuffer)
{
    UNICODE_STRING Directory;

    RtlInitEmptyUnicodeString(&Directory, lpBuffer,
                              (USHORT)(min(nBufferLength, UNICODE_STRING_MAX_CHARS) * sizeof(WCHAR)));
    LdrGetDllDirectory(&Directory);
    SetLastError(ERROR_SUCCESS);
    return Directory.Length / sizeof(WCHAR);
}

DWORD
WINAPI
GetDllDirectoryA(DWORD nBufferLength, LPSTR lpBuffer)
{
    UNICODE_STRING Directory;
    NTSTATUS Status = BasepQueryDllDirectory(&Directory);
    DWORD Length = 0;

    if (NT_SUCCESS(Status))
    {
        Length = FilenameW2A_FitOrFail(lpBuffer, min(nBufferLength, MAXSHORT), Directory.Buffer ? Directory.Buffer : L"",
                                       Directory.Length / sizeof(WCHAR) + 1);
        if (!Length)
            SetLastError(ERROR_SUCCESS);
    }
    else
    {
        BaseSetLastNTError(Status);
    }
    if (lpBuffer && nBufferLength && (!Length || Length > nBufferLength))
        *lpBuffer = ANSI_NULL;
    if (Directory.Buffer)
        RtlFreeHeap(RtlGetProcessHeap(), 0, Directory.Buffer);
    return Length;
}

BOOL
WINAPI
SetDllDirectoryW(LPCWSTR lpPathName)
{
    UNICODE_STRING Directory;
    NTSTATUS Status = STATUS_INVALID_PARAMETER;

    if (!lpPathName || !wcschr(lpPathName, L';'))
    {
        Status = RtlInitUnicodeStringEx(&Directory, lpPathName);
        if (NT_SUCCESS(Status))
            Status = LdrSetDllDirectory(&Directory);
    }
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }
    return TRUE;
}

BOOL
WINAPI
SetDllDirectoryA(LPCSTR lpPathName)
{
    PWSTR Directory = NULL;
    BOOL Result;

    if (lpPathName && !(Directory = FilenameA2W(lpPathName)))
        return FALSE;
    Result = SetDllDirectoryW(Directory);
    if (Directory)
        RtlFreeHeap(RtlGetProcessHeap(), 0, Directory);
    return Result;
}

BOOL
WINAPI
SetSearchPathMode(DWORD Flags)
{
    NTSTATUS Status = RtlSetSearchPathMode(Flags);

    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }
    return TRUE;
}

BOOL
WINAPI
NeedCurrentDirectoryForExePathW(LPCWSTR ExeName)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"NoDefaultCurrentDirectoryInExePath"), Value;

    if (wcschr(ExeName, L'\\'))
        return TRUE;
    RtlInitEmptyUnicodeString(&Value, NULL, 0);
    return RtlQueryEnvironmentVariable_U(NULL, &Name, &Value) == STATUS_VARIABLE_NOT_FOUND;
}

BOOL
WINAPI
NeedCurrentDirectoryForExePathA(LPCSTR ExeName)
{
    PWSTR Name = FilenameA2W(ExeName);
    BOOL Result = !Name || NeedCurrentDirectoryForExePathW(Name);

    RtlFreeHeap(RtlGetProcessHeap(), 0, Name);
    return Result;
}

DWORD
WINAPI
SearchPathW(LPCWSTR lpPath, LPCWSTR lpFileName, LPCWSTR lpExtension, DWORD nBufferLength, LPWSTR lpBuffer,
            LPWSTR *lpFilePart)
{
    WCHAR Local[MAX_PATH];
    UNICODE_STRING Path, FileName, Extension, Static, Dynamic;
    PUNICODE_STRING FullName = NULL;
    PWSTR DefaultPath = NULL;
    NTSTATUS Status;
    DWORD Length = 0;

    if (!lpFileName || !*lpFileName)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }

    RtlInitEmptyUnicodeString(&Static, Local, sizeof(Local));
    RtlInitEmptyUnicodeString(&Dynamic, NULL, 0);
    RtlInitUnicodeString(&Extension, NULL);
    Status = lpPath ? STATUS_SUCCESS : RtlGetSearchPath(&DefaultPath);
    if (NT_SUCCESS(Status))
        Status = RtlInitUnicodeStringEx(&Path, lpPath ? lpPath : DefaultPath);
    if (NT_SUCCESS(Status))
        Status = RtlInitUnicodeStringEx(&FileName, lpFileName);
    if (NT_SUCCESS(Status) && lpExtension)
        Status = RtlInitUnicodeStringEx(&Extension, lpExtension);
    if (NT_SUCCESS(Status))
    {
        Status = RtlDosSearchPath_Ustr(lpPath ? 0 : SEARCH_APPLY_REDIRECTION, &Path, &FileName,
                                       lpExtension ? &Extension : NULL, &Static, &Dynamic, &FullName, NULL, NULL);
    }

    if (NT_SUCCESS(Status))
    {
        ASSERT(FullName != NULL);
        ASSERT(FullName->Length != 0);

        Length = FullName->Length / sizeof(WCHAR);
        if (lpBuffer && Length < nBufferLength)
        {
            RtlCopyMemory(lpBuffer, FullName->Buffer, FullName->Length);
            lpBuffer[Length] = UNICODE_NULL;
            if (lpFilePart)
            {
                PWSTR Separator = wcsrchr(lpBuffer, L'\\');

                *lpFilePart = Separator ? Separator + 1 : lpBuffer;
            }
        }
        else
        {
            Length++;
        }
    }
    else
    {
        BaseSetLastNTError(Status == STATUS_NAME_TOO_LONG ? STATUS_NO_SUCH_FILE : Status);
    }

    RtlFreeUnicodeString(&Dynamic);
    if (DefaultPath)
        RtlReleasePath(DefaultPath);
    return Length;
}

DWORD
WINAPI
SearchPathA(LPCSTR lpPath, LPCSTR lpFileName, LPCSTR lpExtension, DWORD nBufferLength, LPSTR lpBuffer,
            LPSTR *lpFilePart)
{
    PWSTR Path = NULL, FileName = NULL, Extension = NULL, FullName = NULL, Part = NULL;
    DWORD Size, Length = 0;

    if (!lpFileName)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    if ((lpPath && !(Path = FilenameA2W(lpPath))) || !(FileName = FilenameA2W(lpFileName)) ||
        (lpExtension && !(Extension = FilenameA2W(lpExtension))))
    {
        goto Exit;
    }

    Size = SearchPathW(Path, FileName, Extension, 0, NULL, NULL);
    if (!Size)
        goto Exit;
    FullName = RtlAllocateHeap(RtlGetProcessHeap(), 0, Size * sizeof(WCHAR));
    if (!FullName)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        goto Exit;
    }
    Length = SearchPathW(Path, FileName, Extension, Size, FullName, &Part);
    if (Length >= Size)
    {
        SetLastError(ERROR_FILE_NOT_FOUND);
        Length = 0;
    }
    if (Length)
    {
        Length = FilenameW2A_FitOrFail(lpBuffer, min(nBufferLength, MAXSHORT), FullName, Length + 1);
        if (Length && Length < nBufferLength && lpFilePart && Part)
        {
            *Part = UNICODE_NULL;
            *lpFilePart = lpBuffer + FilenameW2A_FitOrFail(NULL, 0, FullName, (INT)(Part - FullName) + 1) - 1;
        }
    }

Exit:
    if (Path)
        RtlFreeHeap(RtlGetProcessHeap(), 0, Path);
    if (FileName)
        RtlFreeHeap(RtlGetProcessHeap(), 0, FileName);
    if (Extension)
        RtlFreeHeap(RtlGetProcessHeap(), 0, Extension);
    if (FullName)
        RtlFreeHeap(RtlGetProcessHeap(), 0, FullName);
    return Length;
}
