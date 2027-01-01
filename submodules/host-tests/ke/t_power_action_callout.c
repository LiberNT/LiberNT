/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A shutdown that may ask first goes to the console session and is carried out when that does not take it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/po/posystem.c"
#include <internal/psw32.h>
#include <hostrt.h>

const LUID SeShutdownPrivilege = { SE_SHUTDOWN_PRIVILEGE, 0 };

static ULONG CalloutCalls;
static BOOLEAN CalloutTaken;
static ULONG_PTR CalloutCode;
static ULONG ShutdownCalls;
static ULONG SleepCalls;
static POWER_ACTION ShutdownAction;

BOOLEAN
PopTellConsoleSession(
    _In_ ULONG Event,
    _In_ ULONG_PTR Code,
    _In_ ULONG_PTR Argument)
{
    HOST_CHECK(Event == W32_POWER_EVENT);
    HOST_CHECK(Argument == W32_POWER_EVENT_SHUTDOWN);
    HOST_CHECK(ShutdownCalls == 0);
    CalloutCalls++;
    CalloutCode = Code;
    return CalloutTaken;
}

BOOLEAN
NTAPI
SeSinglePrivilegeCheck(
    _In_ LUID PrivilegeValue,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    UNREFERENCED_PARAMETER(PrivilegeValue);
    UNREFERENCED_PARAMETER(PreviousMode);
    return TRUE;
}

#undef ExGetPreviousMode
KPROCESSOR_MODE
NTAPI
ExGetPreviousMode(VOID)
{
    return KernelMode;
}

NTSTATUS
NTAPI
PopShutdownSystem(
    _In_ POWER_ACTION SystemAction)
{
    ShutdownCalls++;
    ShutdownAction = SystemAction;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
PopSleepSystem(
    _In_ POWER_ACTION SystemAction,
    _In_ SYSTEM_POWER_STATE LightestSystemState,
    _In_ ULONG Flags)
{
    UNREFERENCED_PARAMETER(SystemAction);
    UNREFERENCED_PARAMETER(LightestSystemState);
    UNREFERENCED_PARAMETER(Flags);
    SleepCalls++;
    return STATUS_SUCCESS;
}

static
VOID
CheckShutdown(
    _In_ POWER_ACTION Action,
    _In_ ULONG Flags,
    _In_ BOOLEAN Taken,
    _In_ ULONG_PTR Code)
{
    BOOLEAN Asks = (Flags & POWER_ACTION_QUERY_ALLOWED) != 0;

    CalloutCalls = 0;
    CalloutTaken = Taken;
    CalloutCode = MAXULONG_PTR;
    ShutdownCalls = 0;
    SleepCalls = 0;
    ShutdownAction = PowerActionNone;

    HOST_CHECK(NtInitiatePowerAction(Action, PowerSystemShutdown, Flags, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(CalloutCalls == (Asks ? 1 : 0));
    HOST_CHECK(CalloutCode == (Asks ? Code : MAXULONG_PTR));
    HOST_CHECK(ShutdownCalls == (Asks && Taken ? 0 : 1));
    HOST_CHECK(ShutdownAction == (Asks && Taken ? PowerActionNone : Action));
    HOST_CHECK(SleepCalls == 0);
}

int main(void)
{
    BOOLEAN Taken;

    for (Taken = FALSE; Taken <= TRUE; Taken++)
    {
        CheckShutdown(PowerActionShutdown, POWER_ACTION_QUERY_ALLOWED, Taken, 0);
        CheckShutdown(PowerActionShutdownReset, POWER_ACTION_QUERY_ALLOWED, Taken, W32_POWER_SHUTDOWN_RESTART);
        CheckShutdown(PowerActionShutdownOff, POWER_ACTION_QUERY_ALLOWED, Taken, 0);
        CheckShutdown(PowerActionShutdown, POWER_ACTION_QUERY_ALLOWED | POWER_ACTION_OVERRIDE_APPS, Taken,
                      W32_POWER_SHUTDOWN_FORCE);
        CheckShutdown(PowerActionShutdownReset, 0, Taken, 0);
    }
    return HOST_CHECK_DONE();
}
