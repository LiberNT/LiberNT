/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Conversion of file and object names between 8-bit text and UTF-16
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>

#define NDEBUG
#include <debug.h>

/* A name comes in the code page that SetFileApisToOEM chose, NULL counts as an empty one */
BOOLEAN
WINAPI
Basep8BitStringToDynamicUnicodeString(
    _Out_ PUNICODE_STRING Name,
    _In_opt_ LPCSTR Text)
{
    ANSI_STRING String;
    NTSTATUS Status = RtlInitAnsiStringEx(&String, Text);

    if (NT_SUCCESS(Status))
    {
        Status = AreFileApisANSI() ? RtlAnsiStringToUnicodeString(Name, &String, TRUE)
                                   : RtlOemStringToUnicodeString(Name, &String, TRUE);
    }
    if (NT_SUCCESS(Status))
        return TRUE;
    BaseSetLastNTError(Status);
    return FALSE;
}

/* The caller frees the name with RtlFreeHeap */
PWSTR
FilenameA2W(
    _In_opt_ LPCSTR NameA)
{
    UNICODE_STRING Name;

    return Basep8BitStringToDynamicUnicodeString(&Name, NameA) ? Name.Buffer : NULL;
}

/*
 * Returns the length without the terminator, or the size it takes when Target is too small.
 * The result is ANSI even after SetFileApisToOEM.
 */
DWORD
FilenameW2A_FitOrFail(
    _Out_writes_(TargetSize) LPSTR Target,
    _In_ INT TargetSize,
    _In_ LPCWSTR Source,
    _In_ INT SourceSize)
{
    UNICODE_STRING Name;
    ANSI_STRING Result;
    ULONG Needed;

    ASSERT(SourceSize > 0);
    ASSERT(Source[SourceSize - 1] == UNICODE_NULL);

    Name.Buffer = (PWSTR)Source;
    Name.Length = (USHORT)((SourceSize - 1) * sizeof(WCHAR));
    Name.MaximumLength = Name.Length + sizeof(WCHAR);
    Needed = RtlUnicodeStringToAnsiSize(&Name);
    if (TargetSize < 0 || (ULONG)TargetSize < Needed)
        return Needed;

    RtlInitEmptyAnsiString(&Result, Target, (USHORT)min(TargetSize, UNICODE_STRING_MAX_CHARS));
    if (!NT_SUCCESS(RtlUnicodeStringToAnsiString(&Result, &Name, FALSE)))
        return 0;
    return Result.Length;
}
