/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Turning the kernel debugger off and on again with NtSystemDebugControl
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static void Control(SYSDBG_COMMAND Command, PVOID Output, ULONG Length, NTSTATUS Expected)
{
    NTSTATUS Status = NtSystemDebugControl(Command, NULL, 0, Output, Length, NULL);
    ok(Status == Expected, "Request %u returned 0x%08lx, expected 0x%08lx\n", Command, Status, Expected);
}

static BOOLEAN Enabled(VOID)
{
    return (SharedUserData->KdDebuggerEnabled & 1) != 0;
}

START_TEST(KernelDebuggerSwitch)
{
    NTSTATUS Unprivileged = Enabled() ? STATUS_ACCESS_DENIED : STATUS_DEBUGGER_INACTIVE;
    BOOLEAN Privilege, Flag;
    DECLSPEC_ALIGN(4) BOOLEAN AutoEnable;
    NTSTATUS Status;

    RtlAdjustPrivilege(SE_DEBUG_PRIVILEGE, FALSE, FALSE, &Privilege);
    Control(SysDbgDisableKernelDebugger, NULL, 0, Unprivileged);
    Control(SysDbgEnableKernelDebugger, NULL, 0, Unprivileged);
    Status = RtlAdjustPrivilege(SE_DEBUG_PRIVILEGE, TRUE, FALSE, &Flag);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        skip("The debug privilege is not held\n");
        return;
    }

    if (!Enabled())
    {
        trace("The system started without a debugger\n");
        Control(SysDbgEnableKernelDebugger, NULL, 0, STATUS_DEBUGGER_INACTIVE);
        Control(SysDbgDisableKernelDebugger, NULL, 0, STATUS_DEBUGGER_INACTIVE);
        Control(SysDbgBreakPoint, NULL, 0, STATUS_DEBUGGER_INACTIVE);
        Control(SysDbgGetAutoKdEnable, &AutoEnable, sizeof(AutoEnable), STATUS_DEBUGGER_INACTIVE);
        RtlAdjustPrivilege(SE_DEBUG_PRIVILEGE, Privilege, FALSE, &Flag);
        return;
    }

    Control(SysDbgEnableKernelDebugger, NULL, 0, STATUS_INVALID_PARAMETER);

    Control(SysDbgDisableKernelDebugger, NULL, 0, STATUS_SUCCESS);
    ok_int(Enabled(), FALSE);
    Control(SysDbgBreakPoint, NULL, 0, STATUS_UNSUCCESSFUL);
    Control(SysDbgGetAutoKdEnable, &AutoEnable, sizeof(AutoEnable), STATUS_SUCCESS);
    Control(SysDbgDisableKernelDebugger, NULL, 0, STATUS_SUCCESS);
    ok_int(Enabled(), FALSE);

    Control(SysDbgEnableKernelDebugger, NULL, 0, STATUS_SUCCESS);
    ok_int(Enabled(), FALSE);
    Control(SysDbgEnableKernelDebugger, NULL, 0, STATUS_SUCCESS);
    ok_int(Enabled(), TRUE);
    Control(SysDbgEnableKernelDebugger, NULL, 0, STATUS_INVALID_PARAMETER);
    RtlAdjustPrivilege(SE_DEBUG_PRIVILEGE, Privilege, FALSE, &Flag);
}
