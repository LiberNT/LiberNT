/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DOS short names and temporary file creation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>
#include <debug.h>

BOOL
WINAPI
CheckNameLegalDOS8Dot3W(LPCWSTR Name, LPSTR OemName, DWORD Capacity, PBOOL HasSpaces, PBOOL Legal)
{
    CHAR Bytes[sizeof("12345678.123")];
    OEM_STRING Converted = { 0, sizeof(Bytes), Bytes };
    UNICODE_STRING Input;
    BOOLEAN Spaces = FALSE;
    NTSTATUS Status;

    if (!Name || !Legal || (!OemName && Capacity) || Capacity > MAXUSHORT)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    Status = RtlInitUnicodeStringEx(&Input, Name);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }

    /* A rejected name is a successful query. Publish the OEM spelling
     * only once the entire string including the terminator fits. */
    if (!RtlIsNameLegalDOS8Dot3(&Input, &Converted, &Spaces))
    {
        *Legal = FALSE;
        return TRUE;
    }
    ASSERT(Converted.Length < sizeof(Bytes));
    if (OemName)
    {
        if (Capacity <= Converted.Length)
        {
            SetLastError(ERROR_INSUFFICIENT_BUFFER);
            return FALSE;
        }
        RtlCopyMemory(OemName, Bytes, Converted.Length);
        OemName[Converted.Length] = 0;
    }
    if (HasSpaces)
        *HasSpaces = Spaces;
    *Legal = TRUE;
    return TRUE;
}

BOOL
WINAPI
CheckNameLegalDOS8Dot3A(LPCSTR Name, LPSTR OemName, DWORD Capacity, PBOOL HasSpaces, PBOOL Legal)
{
    UNICODE_STRING Input;
    BOOL Result;

    if (!Name)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!Basep8BitStringToDynamicUnicodeString(&Input, Name))
        return FALSE;
    Result = CheckNameLegalDOS8Dot3W(Input.Buffer, OemName, Capacity, HasSpaces, Legal);
    RtlFreeUnicodeString(&Input);
    return Result;
}

BOOL
WINAPI
SetFileShortNameW(HANDLE File, LPCWSTR Name)
{
    UNICODE_STRING Input;
    IO_STATUS_BLOCK IoStatus;
    PFILE_NAME_INFORMATION Info;
    NTSTATUS Status;
    ULONG Size;

    Status = RtlInitUnicodeStringEx(&Input, Name);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }

    /* MS-FSCC FileShortNameInformation. A zero byte count removes the alias. */
    Size = sizeof(*Info) + Input.Length;
    Info = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, Size);
    if (!Info)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    Info->FileNameLength = Input.Length;
    if (Input.Length)
        RtlCopyMemory(Info->FileName, Input.Buffer, Input.Length);
    Status = NtSetInformationFile(File, &IoStatus, Info, Size, FileShortNameInformation);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Info);
    if (!NT_SUCCESS(Status))
        BaseSetLastNTError(Status);
    return NT_SUCCESS(Status);
}

BOOL
WINAPI
SetFileShortNameA(HANDLE File, LPCSTR Name)
{
    UNICODE_STRING Input;
    BOOL Result;

    if (!Basep8BitStringToDynamicUnicodeString(&Input, Name))
        return FALSE;
    Result = SetFileShortNameW(File, Input.Buffer);
    RtlFreeUnicodeString(&Input);
    return Result;
}

static VOID
BasepFormatTempId(PWSTR Tail, USHORT Id)
{
    static const WCHAR Hex[] = L"0123456789ABCDEF";
    ULONG Shift = 12;

    ASSERT(Id != 0);
    while (!(Id >> Shift))
        Shift -= 4;
    for (;;)
    {
        *Tail++ = Hex[(Id >> Shift) & 15];
        if (!Shift)
            break;
        Shift -= 4;
    }
    RtlCopyMemory(Tail, L".tmp", sizeof(L".tmp"));
}

static BOOL
BasepTempCandidate(PCWSTR Path, BOOL Create, PSTR AnsiOutput)
{
    CHAR Bytes[MAX_PATH];
    ANSI_STRING Converted = { 0, sizeof(Bytes), Bytes };
    UNICODE_STRING Name;
    NTSTATUS Status;
    HANDLE File;

    /* Finish the conversion before creating anything. The ANSI path may
     * need more than one byte per character on the current code page. */
    if (AnsiOutput)
    {
        RtlInitUnicodeString(&Name, Path);
        Status = RtlUnicodeStringToAnsiString(&Converted, &Name, FALSE);
        if (!NT_SUCCESS(Status))
        {
            BaseSetLastNTError(Status);
            return FALSE;
        }
    }

    if (Create)
    {
        File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        if (File == INVALID_HANDLE_VALUE)
            return FALSE;
        CloseHandle(File);
    }
    if (AnsiOutput)
    {
        ASSERT(Converted.Length < sizeof(Bytes));
        RtlCopyMemory(AnsiOutput, Bytes, Converted.Length);
        AnsiOutput[Converted.Length] = 0;
    }
    return TRUE;
}

static BOOL
BasepIsNameFree(PCWSTR Path)
{
    return GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND;
}

static UINT
BasepTempFileName(PCWSTR Directory, PCWSTR Prefix, UINT Unique, PWSTR Output, PSTR AnsiOutput)
{
    static LONG UsedIds;
    USHORT Id = (USHORT)Unique;
    ULONG Length = 0, Index, Attributes, Attempt;
    DWORD Error;

    /* Allow a separator, three prefix characters, four hex digits,
     * the extension and the terminating NUL. */
    if (Directory)
    {
        while (Directory[Length])
        {
            if (++Length > MAX_PATH - 13)
            {
                SetLastError(ERROR_BUFFER_OVERFLOW);
                return 0;
            }
        }
        if (Length && Directory[Length - 1] == L'\\')
            --Length;
        RtlMoveMemory(Output, Directory, Length * sizeof(WCHAR));
    }
    Output[Length] = 0;
    Attributes = GetFileAttributesW(Output);
    if (Length && (Attributes == INVALID_FILE_ATTRIBUTES || !(Attributes & FILE_ATTRIBUTE_DIRECTORY)))
    {
        SetLastError(ERROR_DIRECTORY);
        return 0;
    }

    Output[Length++] = L'\\';
    for (Index = 0; Prefix && Index < 3 && Prefix[Index]; ++Index)
        Output[Length++] = Prefix[Index];
    ASSERT(Length + 4 + ARRAYSIZE(L".tmp") <= MAX_PATH);

    if (Id)
    {
        BasepFormatTempId(Output + Length, Id);
        return BasepTempCandidate(Output, FALSE, AnsiOutput) ? Id : 0;
    }

    for (Attempt = 0; Attempt <= MAXUSHORT; ++Attempt)
    {
        Id = (USHORT)(GetTickCount() + InterlockedIncrement(&UsedIds) - 1);
        if (!Id)
            continue;
        BasepFormatTempId(Output + Length, Id);
        if (BasepTempCandidate(Output, TRUE, AnsiOutput))
            return Id;
        Error = GetLastError();
        if (Error == ERROR_ACCESS_DENIED && BasepIsNameFree(Output))
        {
            /* A file that was being deleted may have gone away since; otherwise no other name will do */
            if (BasepTempCandidate(Output, TRUE, AnsiOutput))
                return Id;
            Error = GetLastError();
            if (Error == ERROR_ACCESS_DENIED && BasepIsNameFree(Output))
            {
                SetLastError(Error);
                return 0;
            }
        }
        if (Error != ERROR_FILE_EXISTS && Error != ERROR_ALREADY_EXISTS && Error != ERROR_ACCESS_DENIED)
        {
            SetLastError(Error);
            return 0;
        }
    }
    SetLastError(ERROR_FILE_EXISTS);
    return 0;
}

UINT
WINAPI
GetTempFileNameW(LPCWSTR Directory, LPCWSTR Prefix, UINT Unique, LPWSTR Output)
{
    return BasepTempFileName(Directory, Prefix, Unique, Output, NULL);
}

UINT
WINAPI
GetTempFileNameA(LPCSTR Directory, LPCSTR Prefix, UINT Unique, LPSTR Output)
{
    WCHAR Buffer[MAX_PATH];
    UNICODE_STRING Path = {0}, Stem = {0};
    UINT Id = 0;

    if (Directory && !Basep8BitStringToDynamicUnicodeString(&Path, Directory))
        return 0;
    if (!Prefix || Basep8BitStringToDynamicUnicodeString(&Stem, Prefix))
    {
        Id = BasepTempFileName(Path.Buffer, Stem.Buffer, Unique, Buffer, Output);
        RtlFreeUnicodeString(&Stem);
    }
    RtlFreeUnicodeString(&Path);
    return Id;
}
