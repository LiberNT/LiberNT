/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check pending radio I/O at the query-remove boundary
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/bluetoothapis/main.c"
#include <hostcheck.h>
#include <hostwine.h>

static struct radio_auth_request Auth;
static ULONG Cancels, Closes, Drains;
static BOOL Held;

BOOL WINAPI CancelIoEx(HANDLE Handle, LPOVERLAPPED Io)
{
    if (Held && Handle == Auth.radio && Io == &Auth.ovl)
        Cancels++;
    return TRUE;
}

BOOL WINAPI CloseHandle(HANDLE Handle)
{
    if (Held && Handle == (HANDLE)1)
        Closes++;
    return TRUE;
}

DWORD WINAPI WaitForSingleObject(HANDLE Event, DWORD Timeout)
{
    if (!Held && Closes && Cancels && Event == Auth.ovl.hEvent && Timeout == INFINITE)
        Drains++;
    return WAIT_OBJECT_0;
}

VOID WINAPI
AcquireSRWLockExclusive(PSRWLOCK Lock)
{
    HOST_CHECK(Lock == &Auth.lock && !Held);
    Held = TRUE;
}

VOID WINAPI
ReleaseSRWLockExclusive(PSRWLOCK Lock)
{
    HOST_CHECK(Lock == &Auth.lock && Held);
    Held = FALSE;
}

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
