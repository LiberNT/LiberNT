/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What a tab shows while a slow folder is being opened
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <windows.h>
#include "folderwait.h"

static BOOL
FolderWaitRunning(const FOLDER_WAIT *Wait)
{
    return Wait->State == FolderWaitQuiet || Wait->State == FolderWaitSpinner;
}

ULONG
FolderWaitBegin(PFOLDER_WAIT Wait)
{
    if (++Wait->Ticket == 0)
        Wait->Ticket = 1;
    Wait->State = FolderWaitQuiet;
    Wait->Error = NO_ERROR;
    return Wait->Ticket;
}

BOOL
FolderWaitCurrent(const FOLDER_WAIT *Wait, ULONG Ticket)
{
    return FolderWaitRunning(Wait) && Wait->Ticket == Ticket;
}

BOOL
FolderWaitDelayPassed(PFOLDER_WAIT Wait, ULONG Ticket)
{
    if (Wait->State != FolderWaitQuiet || Wait->Ticket != Ticket)
        return FALSE;
    Wait->State = FolderWaitSpinner;
    return TRUE;
}

FOLDER_WAIT_RESULT
FolderWaitAnswer(PFOLDER_WAIT Wait, ULONG Ticket, DWORD Error)
{
    if (!FolderWaitCurrent(Wait, Ticket))
        return FolderWaitIgnore;
    if (Error == NO_ERROR)
    {
        Wait->State = FolderWaitIdle;
        return FolderWaitBrowse;
    }
    Wait->State = Error == ERROR_CANCELLED ? FolderWaitStopped : FolderWaitFailed;
    Wait->Error = Error;
    return FolderWaitShowError;
}

/* the page stays, to be tried again: TRUE where a worker has to be told */
BOOL
FolderWaitStop(PFOLDER_WAIT Wait)
{
    if (!FolderWaitRunning(Wait))
        return FALSE;
    Wait->State = FolderWaitStopped;
    Wait->Error = ERROR_CANCELLED;
    return TRUE;
}

/* the tab goes elsewhere or closes: TRUE where a worker has to be told */
BOOL
FolderWaitLeave(PFOLDER_WAIT Wait)
{
    BOOL Running = FolderWaitRunning(Wait);

    Wait->State = FolderWaitIdle;
    Wait->Error = NO_ERROR;
    return Running;
}
