/*
 * PROJECT:     LiberNT Windows Storage
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The size and file system of a drive, without waiting for a server
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

#ifdef __cplusplus
extern "C" {
#endif

typedef struct _DRIVE_STATE
{
    ULONGLONG TotalBytes;
    ULONGLONG FreeBytes;
    WCHAR FileSystem[32];
} DRIVE_STATE, *PDRIVE_STATE;

/* FALSE where the volume does not answer, and for a network drive while its server is being asked: views are told with
 * SHCNE_FREESPACE once there is an answer */
BOOL ShellGetDriveState(_In_ PCWSTR Drive, _Out_ PDRIVE_STATE State);

#ifdef __cplusplus
}
#endif
