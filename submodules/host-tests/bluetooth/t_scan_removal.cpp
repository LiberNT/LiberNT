/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A device scan closes its radio before the radio is removed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <climits>
#include <algorithm>
#include <string>
#include <vector>
#include "base/applications/systemsettings/page_devices.cpp"
#include <hostcheck.h>

static ULONG Closed, Cancelled, Stopped;
static BOOL Held;

VOID WINAPI AcquireSRWLockExclusive(PSRWLOCK Lock) { HOST_CHECK(Lock == &DiscoveredLock && !Held); Held = TRUE; }
VOID WINAPI ReleaseSRWLockExclusive(PSRWLOCK Lock) { HOST_CHECK(Lock == &DiscoveredLock && Held); Held = FALSE; }

BOOL WINAPI
DeviceIoControl(HANDLE Device, DWORD Code, LPVOID In, DWORD InSize, LPVOID Out, DWORD OutSize, LPDWORD Returned,
                LPOVERLAPPED Overlapped)
{
    HOST_CHECK(Held && Device == (HANDLE)1 && Code == IOCTL_WINEBTH_RADIO_STOP_DISCOVERY && !Closed);
    Stopped++;
    return TRUE;
}

BOOL WINAPI CloseHandle(HANDLE Handle) { HOST_CHECK(Held && Handle == (HANDLE)1); Closed++; return TRUE; }
BOOL WINAPI SetEvent(HANDLE Event) { HOST_CHECK(Held && Event == (HANDLE)2); Cancelled++; return TRUE; }

int
main(void)
{
    DiscoveryRadio = (HANDLE)1;
    ScanCancelled = (HANDLE)2;
    DeviceInRange(NULL, NULL, CM_NOTIFY_ACTION_DEVICEQUERYREMOVE, NULL, 0);
    HOST_CHECK(!Held && !DiscoveryRadio && Stopped == 1 && Closed == 1 && Cancelled == 1);
    DeviceInRange(NULL, NULL, CM_NOTIFY_ACTION_DEVICEREMOVECOMPLETE, NULL, 0);
    HOST_CHECK(!Held && Stopped == 1 && Closed == 1 && Cancelled == 1);
    return HOST_CHECK_DONE();
}
