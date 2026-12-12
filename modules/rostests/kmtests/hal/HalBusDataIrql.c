/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that PCI configuration space is read above DISPATCH_LEVEL without a failed assertion
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

#define NDEBUG
#include <debug.h>

/* Configuration space is read at any IRQL, such as by a storage miniport while it holds its interrupt lock */
START_TEST(HalBusDataIrql)
{
    SYSTEM_FLAGS_INFORMATION Original, Changed;
    ULONG Passive = 0, Raised = 0, Result = 0;
    NTSTATUS Status, Raise = STATUS_SUCCESS;
    BOOLEAN Disabled = FALSE;
    KIRQL OldIrql;

    if (skip(KmtIsCheckedBuild, "Only a checked build stops at a failed assertion\n"))
        return;
    ok_eq_ulong(HalGetBusDataByOffset(PCIConfiguration, 0, 0, &Passive, 0, sizeof(Passive)), (ULONG)sizeof(Passive));
    Status = ZwQuerySystemInformation(SystemFlagsInformation, &Original, sizeof(Original), NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (skip(NT_SUCCESS(Status), "The global flags cannot be read\n"))
        return;
    if (KD_DEBUGGER_ENABLED)
    {
        Status = KdDisableDebugger();
        if (skip(NT_SUCCESS(Status), "The kernel debugger cannot be disabled (0x%08lx)\n", Status))
            return;
        Disabled = TRUE;
    }
    Changed.Flags = Original.Flags | FLG_DISABLE_DEBUG_PROMPTS;
    Status = ZwSetSystemInformation(SystemFlagsInformation, &Changed, sizeof(Changed));
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        KeRaiseIrql(DISPATCH_LEVEL + 1, &OldIrql);
        _SEH2_TRY
        {
            Result = HalGetBusDataByOffset(PCIConfiguration, 0, 0, &Raised, 0, sizeof(Raised));
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Raise = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
        KeLowerIrql(OldIrql);
        ok_eq_hex(Raise, STATUS_SUCCESS);
        ok_eq_ulong(Result, (ULONG)sizeof(Raised));
        ok(Raised == Passive, "0:0.0 reads 0x%08lx above DISPATCH_LEVEL and 0x%08lx at PASSIVE_LEVEL\n", Raised, Passive);
    }
    ok_eq_hex(ZwSetSystemInformation(SystemFlagsInformation, &Original, sizeof(Original)), STATUS_SUCCESS);
    if (Disabled)
        ok_eq_hex(KdEnableDebugger(), STATUS_SUCCESS);
}
