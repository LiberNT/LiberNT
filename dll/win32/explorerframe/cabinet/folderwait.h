/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What a tab shows while a slow folder is being opened
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

#ifdef __cplusplus
extern "C" {
#endif

typedef enum _FOLDER_WAIT_STATE
{
    FolderWaitIdle,
    FolderWaitQuiet,
    FolderWaitSpinner,
    FolderWaitFailed,
    FolderWaitStopped
} FOLDER_WAIT_STATE;

typedef enum _FOLDER_WAIT_RESULT
{
    FolderWaitIgnore,
    FolderWaitBrowse,
    FolderWaitShowError
} FOLDER_WAIT_RESULT;

/* used by the thread of the window only: a worker has nothing but its ticket */
typedef struct _FOLDER_WAIT
{
    FOLDER_WAIT_STATE State;
    ULONG Ticket;
    DWORD Error;
} FOLDER_WAIT, *PFOLDER_WAIT;

ULONG FolderWaitBegin(_Inout_ PFOLDER_WAIT Wait);
BOOL FolderWaitCurrent(_In_ const FOLDER_WAIT *Wait, _In_ ULONG Ticket);
BOOL FolderWaitDelayPassed(_Inout_ PFOLDER_WAIT Wait, _In_ ULONG Ticket);
FOLDER_WAIT_RESULT FolderWaitAnswer(_Inout_ PFOLDER_WAIT Wait, _In_ ULONG Ticket, _In_ DWORD Error);
BOOL FolderWaitStop(_Inout_ PFOLDER_WAIT Wait);
BOOL FolderWaitLeave(_Inout_ PFOLDER_WAIT Wait);

#ifdef __cplusplus
}
#endif
