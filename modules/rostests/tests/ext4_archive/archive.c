/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Verify archive changes across reopen, empty writes and data writes
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#include <windows.h>
#include <stdio.h>

static BOOL
CheckAttributes(PCWSTR Path, DWORD Expected)
{
    WIN32_FIND_DATAW Data;
    DWORD Attributes = GetFileAttributesW(Path);
    HANDLE Search = FindFirstFileW(Path, &Data);

    if (Search == INVALID_HANDLE_VALUE)
        return FALSE;
    FindClose(Search);
    printf("expected %#lx, query %#lx, enumeration %#lx\n",
           Expected, Attributes, Data.dwFileAttributes);
    return Attributes == Expected && Data.dwFileAttributes == Expected;
}

static BOOL
WriteBytes(PCWSTR Path, DWORD Length)
{
    DWORD Written;
    BOOL Result;
    HANDLE File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);

    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Result = WriteFile(File, "x", Length, &Written, NULL);
    return CloseHandle(File) && Result && Written == Length;
}

int main(void)
{
    WCHAR Path[MAX_PATH];
    BOOL Passed;

    if (!GetTempFileNameW(L".", L"arc", 0, Path))
        return 2;
    Passed = SetFileAttributesW(Path, FILE_ATTRIBUTE_NORMAL) &&
             CheckAttributes(Path, FILE_ATTRIBUTE_NORMAL) &&
             WriteBytes(Path, 0) &&
             CheckAttributes(Path, FILE_ATTRIBUTE_NORMAL) &&
             WriteBytes(Path, 1) &&
             CheckAttributes(Path, FILE_ATTRIBUTE_ARCHIVE) &&
             SetFileAttributesW(Path, FILE_ATTRIBUTE_NORMAL) &&
             SetFileAttributesW(Path, FILE_ATTRIBUTE_ARCHIVE) &&
             CheckAttributes(Path, FILE_ATTRIBUTE_ARCHIVE);
    if (!DeleteFileW(Path))
        Passed = FALSE;
    puts(Passed ? "PASS" : "FAIL");
    return Passed ? 0 : 1;
}
