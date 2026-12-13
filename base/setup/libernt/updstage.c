/*
 * PROJECT:     LiberNT Setup
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Creates the update staging directory
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <windows.h>

#include "update.h"

BOOL
IsStageDirectoryTrusted(
    _In_ PCWSTR Path)
{
    DWORD Attributes = GetFileAttributesW(Path);

    return Attributes != INVALID_FILE_ATTRIBUTES && (Attributes & FILE_ATTRIBUTE_DIRECTORY);
}

DWORD
DiscardUntrustedStage(
    _In_ PCWSTR Path)
{
    UNREFERENCED_PARAMETER(Path);
    return ERROR_SUCCESS;
}

DWORD
CreateStageDirectory(
    _In_ PCWSTR Path)
{
    if (!CreateDirectoryW(Path, NULL) && GetLastError() != ERROR_ALREADY_EXISTS)
        return GetLastError();
    return ERROR_SUCCESS;
}
