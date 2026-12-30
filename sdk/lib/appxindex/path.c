/*
 * PROJECT:     LiberNT package index
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Resolves the path of a package folder
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <assert.h>
#include <appxindex.h>

/* The path of an open file has the real names of its folders and no link in it */
DWORD
AppxFinalPath(
    _In_ HANDLE File,
    _Out_writes_(APPX_PATH_SIZE) PWSTR Path)
{
    DWORD Count, Error;

    assert(File != NULL);
    assert(File != INVALID_HANDLE_VALUE);

    Count = GetFinalPathNameByHandleW(File, Path, APPX_PATH_SIZE, VOLUME_NAME_DOS);
    if (!Count)
    {
        Error = GetLastError();
        return Error ? Error : ERROR_INVALID_FUNCTION;
    }
    if (Count >= APPX_PATH_SIZE)
        return ERROR_FILENAME_EXCED_RANGE;
    assert(Path[Count] == UNICODE_NULL);

    if (!wcsncmp(Path, L"\\\\?\\UNC\\", 8))
        MoveMemory(Path + 1, Path + 7, (wcslen(Path + 7) + 1) * sizeof(WCHAR));
    else if (!wcsncmp(Path, L"\\\\?\\", 4))
        MoveMemory(Path, Path + 4, (wcslen(Path + 4) + 1) * sizeof(WCHAR));
    return ERROR_SUCCESS;
}
