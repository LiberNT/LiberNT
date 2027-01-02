/*
 * PROJECT:     LiberNT RDP console server
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Ask the local session manager for the user of a session
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#include "sessionstate.h"
#include <remoteconsole.h>

BOOL SessionStateUserSid(DWORD session, BYTE *sid)
{
    return SessionStateUserSidAndFlags(session, sid, NULL);
}

/* Take the SID and connection state from the same session manager reply. */
BOOL SessionStateUserSidAndFlags(DWORD session, BYTE *sid, ULONG *flags)
{
    SESSION_STATE_MESSAGE message;
    DWORD bytes, mode = PIPE_READMODE_MESSAGE;
    ULONG server = MAXDWORD;
    HANDLE pipe;
    DWORD status;
    BOOL done;

    RtlZeroMemory(&message, sizeof(message));
    message.Code = SESSION_STATE_QUERY;
    message.Session = session;
    pipe = CreateFileW(SESSION_STATE_PIPE, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
                       SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, NULL);
    if (pipe == INVALID_HANDLE_VALUE && GetLastError() == ERROR_PIPE_BUSY && WaitNamedPipeW(SESSION_STATE_PIPE, 5000))
        pipe = CreateFileW(SESSION_STATE_PIPE, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
                           SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, NULL);
    if (pipe == INVALID_HANDLE_VALUE)
        return FALSE;
    done = GetNamedPipeServerSessionId(pipe, &server) && server == 0 &&
           SetNamedPipeHandleState(pipe, &mode, NULL, NULL) &&
           WriteFile(pipe, &message, sizeof(message), &bytes, NULL) &&
           ReadFile(pipe, &message, sizeof(message), &bytes, NULL) && bytes == sizeof(message);
    CloseHandle(pipe);
    if (!done)
        status = ERROR_BAD_PIPE;
    else if (message.Status != ERROR_SUCCESS)
        status = message.Status;
    else if (!(message.Flags & SESSION_STATE_HAS_USER))
        status = ERROR_NO_SUCH_LOGON_SESSION;
    else if (!IsValidSid((PSID)message.Sid))
        status = ERROR_INVALID_SID;
    else if (CopySid(SECURITY_MAX_SID_SIZE, sid, (PSID)message.Sid))
    {
        if (flags) *flags = message.Flags;
        return TRUE;
    }
    else
        status = GetLastError();
    SetLastError(status);
    return FALSE;
}
