/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Copying, moving and replacing files by 8-bit names
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>

#define NDEBUG
#include <debug.h>

BOOL
WINAPI
CopyFileExA(
    LPCSTR lpExistingFileName,
    LPCSTR lpNewFileName,
    LPPROGRESS_ROUTINE lpProgressRoutine,
    LPVOID lpData,
    LPBOOL pbCancel,
    DWORD dwCopyFlags)
{
    PWSTR Existing = FilenameA2W(lpExistingFileName);
    PWSTR New = Existing ? FilenameA2W(lpNewFileName) : NULL;
    BOOL Result = New && CopyFileExW(Existing, New, lpProgressRoutine, lpData, pbCancel, dwCopyFlags);

    RtlFreeHeap(RtlGetProcessHeap(), 0, New);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Existing);
    return Result;
}

BOOL
WINAPI
CopyFileA(
    LPCSTR lpExistingFileName,
    LPCSTR lpNewFileName,
    BOOL bFailIfExists)
{
    return CopyFileExA(lpExistingFileName, lpNewFileName, NULL, NULL, NULL, bFailIfExists ? COPY_FILE_FAIL_IF_EXISTS : 0);
}

BOOL
WINAPI
CreateDirectoryExA(
    LPCSTR lpTemplateDirectory,
    LPCSTR lpNewDirectory,
    LPSECURITY_ATTRIBUTES lpSecurityAttributes)
{
    PWSTR Template = FilenameA2W(lpTemplateDirectory);
    PWSTR New = Template ? FilenameA2W(lpNewDirectory) : NULL;
    BOOL Result = New && CreateDirectoryExW(Template, New, lpSecurityAttributes);

    RtlFreeHeap(RtlGetProcessHeap(), 0, New);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Template);
    return Result;
}

BOOL
WINAPI
MoveFileWithProgressA(
    LPCSTR lpExistingFileName,
    LPCSTR lpNewFileName,
    LPPROGRESS_ROUTINE lpProgressRoutine,
    LPVOID lpData,
    DWORD dwFlags)
{
    PWSTR Existing = FilenameA2W(lpExistingFileName), New = NULL;
    BOOL Result = FALSE;

    /* Without a new name the file is deleted at the next start */
    if (Existing && (!lpNewFileName || (New = FilenameA2W(lpNewFileName)) != NULL))
        Result = MoveFileWithProgressW(Existing, New, lpProgressRoutine, lpData, dwFlags);
    RtlFreeHeap(RtlGetProcessHeap(), 0, New);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Existing);
    return Result;
}

BOOL
WINAPI
MoveFileExA(
    LPCSTR lpExistingFileName,
    LPCSTR lpNewFileName,
    DWORD dwFlags)
{
    return MoveFileWithProgressA(lpExistingFileName, lpNewFileName, NULL, NULL, dwFlags);
}

BOOL
WINAPI
MoveFileA(
    LPCSTR lpExistingFileName,
    LPCSTR lpNewFileName)
{
    return MoveFileWithProgressA(lpExistingFileName, lpNewFileName, NULL, NULL, MOVEFILE_COPY_ALLOWED);
}

BOOL
WINAPI
ReplaceFileA(
    LPCSTR lpReplacedFileName,
    LPCSTR lpReplacementFileName,
    LPCSTR lpBackupFileName,
    DWORD dwReplaceFlags,
    LPVOID lpExclude,
    LPVOID lpReserved)
{
    PWSTR Replaced = NULL, Replacement = NULL, Backup = NULL;
    BOOL Result = FALSE;

    if (!lpReplacedFileName || !lpReplacementFileName)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Replaced = FilenameA2W(lpReplacedFileName);
    if (Replaced)
        Replacement = FilenameA2W(lpReplacementFileName);
    if (Replacement && (!lpBackupFileName || (Backup = FilenameA2W(lpBackupFileName)) != NULL))
        Result = ReplaceFileW(Replaced, Replacement, Backup, dwReplaceFlags, lpExclude, lpReserved);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Backup);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Replacement);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Replaced);
    return Result;
}
