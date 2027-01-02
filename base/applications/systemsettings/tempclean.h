/*
 * PROJECT:     LiberNT Settings
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Measure and empty the folders for temporary files
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Returns the size of the files that are left. Links to other places are neither followed nor removed. */
ULONGLONG
CleanTempFolder(
    _In_ PCWSTR Folder,
    _In_ BOOL Remove);

#ifdef __cplusplus
}
#endif
