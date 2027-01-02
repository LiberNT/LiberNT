/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Input at the console always tells the power manager that a user is there, whatever win32k knows of the display
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kbase/input.c"
#include "subsystems/win/win32k/win32kbase/power.c"
#include <hostrt.h>
#include "session.h"

static const PCW32K_SESSION_PART HostBaseParts[] = { &W32kInputSessionPart };

W32K_FULL_CALLBACKS W32kFullCallbacks;
static W32K_SESSION Session;
static ULONG SessionId;
static ULONG Asked;

PW32K_SESSION W32kCurrentSession(VOID) { return &Session; }
BOOLEAN NTAPI W32kIsUserLocked(VOID) { return TRUE; }
BOOLEAN NTAPI W32kIsUserLockedExclusive(VOID) { return TRUE; }
ULONG NTAPI PsGetCurrentProcessSessionId(VOID) { return SessionId; }
ULONG NTAPI RtlGetActiveConsoleId(VOID) { return 1; }
NTSTATUS NTAPI RtlSetSystemGlobalData(RTL_SYSTEM_GLOBAL_DATA_ID DataId, PVOID Buffer, ULONG Size) { return STATUS_SUCCESS; }

VOID NTAPI PoSetSystemState(EXECUTION_STATE Flags)
{
    HOST_CHECK(Flags == ES_USER_PRESENT);
    Asked++;
}

NTSTATUS NTAPI ZwPowerInformation(POWER_INFORMATION_LEVEL Level, PVOID Input, ULONG InputLength, PVOID Output, ULONG OutputLength)
{
    HOST_CHECK(Level == SessionDisplayState && *(PULONG)Input == PowerMonitorOn);
    Asked++;
    return STATUS_SUCCESS;
}

static VOID CheckInput(PCSTR What, ULONG Expected)
{
    Asked = 0;
    W32kUpdateLastInputTime(FALSE);
    HOST_CHECK_MSG(Asked == Expected, "%s: input asked %u times for the display", What, (unsigned)Asked);
}

int main(void)
{
    HostSessionState.UserState = HOST_SESSION_AREA(HostBaseParts);
    SessionId = 1;
    W32kSetConsoleDisplayState(PowerMonitorOn);
    CheckInput("the display goes off and win32k does not know yet", 1);
    W32kSetConsoleDisplayState(PowerMonitorOff);
    CheckInput("the display is off", 1);
    CheckInput("the first wake was taken back", 1);
    W32kSetConsoleDisplayState(PowerMonitorOn);
    CheckInput("the display is on", 1);

    SessionId = 2;
    CheckInput("a remote session", 0);
    return HOST_CHECK_DONE();
}
