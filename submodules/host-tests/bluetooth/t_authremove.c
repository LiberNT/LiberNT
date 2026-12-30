/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check pending radio I/O at the query-remove boundary
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cfgmgr32.h>
#include <hostcheck.h>

struct radio_auth_request
{
    SRWLOCK lock;
    HANDLE radio;
    OVERLAPPED ovl;
    BOOL pending;
};

static struct radio_auth_request Auth;
static ULONG Cancels, Closes, Drains;
static BOOL Held;

static BOOL Cancel(HANDLE Handle, OVERLAPPED *Io)
{
    if (Held && Handle == Auth.radio && Io == &Auth.ovl)
        Cancels++;
    return TRUE;
}

static BOOL Close(HANDLE Handle)
{
    if (Held && Handle == (HANDLE)1)
        Closes++;
    return TRUE;
}

static DWORD Complete(HANDLE Event, DWORD Timeout)
{
    if (!Held && Closes && Cancels && Event == Auth.ovl.hEvent && Timeout == INFINITE)
        Drains++;
    return WAIT_OBJECT_0;
}

#define AcquireSRWLockExclusive(lock) (Held = TRUE)
#define ReleaseSRWLockExclusive(lock) (Held = FALSE)
#define CancelIoEx Cancel
#define CloseHandle Close
#define WaitForSingleObject Complete
#include "authremove.h"

int main(void)
{
    Auth.radio = (HANDLE)1;
    Auth.ovl.hEvent = (HANDLE)2;
    Auth.pending = TRUE;
    HOST_CHECK(radio_auth_event(NULL, &Auth, CM_NOTIFY_ACTION_DEVICEQUERYREMOVE, NULL, 0) == ERROR_SUCCESS);
    HOST_CHECK(!Held && Auth.radio == INVALID_HANDLE_VALUE);
    HOST_CHECK(Closes == 1 && Cancels == 1 && Drains == 1);
    radio_auth_event(NULL, &Auth, CM_NOTIFY_ACTION_DEVICEREMOVECOMPLETE, NULL, 0);
    HOST_CHECK(Closes == 1 && Cancels == 1);
    Auth.radio = (HANDLE)1;
    Auth.pending = FALSE;
    Cancels = Drains = 0;
    radio_auth_event(NULL, &Auth, CM_NOTIFY_ACTION_DEVICEQUERYREMOVE, NULL, 0);
    HOST_CHECK(!Held && Closes == 2 && !Cancels && !Drains);
    return HOST_CHECK_DONE();
}
