/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A shutdown that may ask first is carried out while a window manager callout is registered
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/po/posystem.c"
#include <internal/psw32.h>
#include <hostrt.h>

const LUID SeShutdownPrivilege = { SE_SHUTDOWN_PRIVILEGE, 0 };

static ULONG CalloutCalls;
static ULONG ShutdownCalls;
static ULONG SleepCalls;
static POWER_ACTION ShutdownAction;

BOOLEAN
NTAPI
PsWin32CalloutsEstablished(VOID)
{
    return TRUE;
}

NTSTATUS
NTAPI
PsInvokeWin32Callout(
    _In_ W32_CALLOUT_OPERATION Operation,
    _Inout_ PVOID Parameters)
{
    UNREFERENCED_PARAMETER(Operation);
    UNREFERENCED_PARAMETER(Parameters);
    CalloutCalls++;
    return STATUS_SUCCESS;
}

ULONG
NTAPI
RtlGetActiveConsoleId(VOID)
{
    return 1;
}

ULONG
NTAPI
PsGetProcessSessionIdEx(
    _In_ PEPROCESS Process)
{
    UNREFERENCED_PARAMETER(Process);
    return 1;
}

ULONG
NTAPI
MmGetSessionIdEx(
    _In_ PEPROCESS Process)
{
    UNREFERENCED_PARAMETER(Process);
    return 1;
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
    _In_ ULONG Flags)
{
    CalloutCalls = 0;
    ShutdownCalls = 0;
    SleepCalls = 0;
    ShutdownAction = PowerActionNone;

    HOST_CHECK(NtInitiatePowerAction(Action, PowerSystemShutdown, Flags, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(ShutdownCalls == 1);
    HOST_CHECK(ShutdownAction == Action);
    HOST_CHECK(SleepCalls == 0);
    HOST_CHECK(CalloutCalls == 0);
}

int main(void)
{
    CheckShutdown(PowerActionShutdown, POWER_ACTION_QUERY_ALLOWED);
    CheckShutdown(PowerActionShutdownReset, POWER_ACTION_QUERY_ALLOWED);
    CheckShutdown(PowerActionShutdownOff, POWER_ACTION_QUERY_ALLOWED);
    CheckShutdown(PowerActionShutdown, POWER_ACTION_QUERY_ALLOWED | POWER_ACTION_OVERRIDE_APPS);
    CheckShutdown(PowerActionShutdownReset, 0);
    return HOST_CHECK_DONE();
}
