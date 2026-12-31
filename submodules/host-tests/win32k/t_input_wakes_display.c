/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Input at the console always tells the power manager that a user is there, whatever win32k knows of the display
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/user/ntuser/input.c"
#define DbgDefaultChannel PowerDebugChannel
#include "subsystems/win/win32k/user/ntuser/power.c"
#include <hostrt.h>

static SERVERINFO Server;
PSERVERINFO gpsi = &Server;
BOOLEAN gbConsoleSession;
static ULONG Asked;

ULONGLONG APIENTRY EngGetTickCount(VOID) { return 1000; }
PVOID NTAPI PsGetCurrentProcessWin32Process(VOID) { return NULL; }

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

static VOID Learn(MONITOR_DISPLAY_STATE State)
{
    WIN32_POWEREVENT_PARAMETERS Parameters = { PsW32DisplayState, State };

    IntHandlePowerEventWorker(&Parameters);
}

static VOID CheckInput(PCSTR What, ULONG Expected)
{
    Asked = 0;
    IntLastInputTick(TRUE);
    HOST_CHECK_MSG(Asked == Expected, "%s: input asked %u times for the display", What, (unsigned)Asked);
}

int main(void)
{
    InitializeListHead(&gPowerNotifyList);
    gbConsoleSession = TRUE;
    CheckInput("the display goes off and win32k does not know yet", 1);
    Learn(PowerMonitorOff);
    CheckInput("the display is off", 1);
    CheckInput("the first wake was taken back", 1);
    Learn(PowerMonitorOn);
    CheckInput("the display is on", 1);

    Asked = 0;
    IntLastInputTick(FALSE);
    HOST_CHECK(Asked == 0);

    gbConsoleSession = FALSE;
    CheckInput("a remote session", 0);
    return HOST_CHECK_DONE();
}
