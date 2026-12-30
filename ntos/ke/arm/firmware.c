/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ARMv7 firmware calls that return to the caller when the firmware aborts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>
#include "kiarm.h"
#define NDEBUG
#include <debug.h>

C_ASSERT(FIELD_OFFSET(KI_ARM_FIRMWARE_CALL, RecoveryStack) == KI_FC_STACK);
C_ASSERT(FIELD_OFFSET(KI_ARM_FIRMWARE_CALL, Function) == KI_FC_FUNCTION);
C_ASSERT(FIELD_OFFSET(KI_ARM_FIRMWARE_CALL, Arguments) == KI_FC_ARGUMENTS);
C_ASSERT(FIELD_OFFSET(KI_ARM_FIRMWARE_CALL, Result) == KI_FC_RESULT);
C_ASSERT(KI_FC_RESULT - KI_FC_ARGUMENTS == KI_ARM_FIRMWARE_ARGUMENTS * sizeof(ULONG_PTR));

#define KI_ARM_FIRMWARE_CALL_SLOTS 8

static PKTHREAD KiArmFirmwareCallOwners[KI_ARM_FIRMWARE_CALL_SLOTS];
static PKI_ARM_FIRMWARE_CALL KiArmFirmwareCalls[KI_ARM_FIRMWARE_CALL_SLOTS];

BOOLEAN
NTAPI
KiArmRecoverFirmwareFault(
    _Inout_ PKTRAP_FRAME TrapFrame)
{
    PKTHREAD Thread = KeGetCurrentThread();
    KIRQL Irql = KeGetCurrentIrql();
    PKI_ARM_FIRMWARE_CALL Call;
    ULONG Slot;

    ASSERT(!KiIsUserModeTrap(TrapFrame));

    for (Slot = 0; Slot < KI_ARM_FIRMWARE_CALL_SLOTS; Slot++)
    {
        if (ReadPointerAcquire((PVOID *)&KiArmFirmwareCallOwners[Slot]) != Thread)
            continue;

        Call = KiArmFirmwareCalls[Slot];
        if (!Call)
            continue;
        ASSERT(Call->Thread == Thread);
        if (Call->Irql != Irql || !Call->RecoveryStack)
            continue;

        TrapFrame->R0 = (ULONG_PTR)Call;
        TrapFrame->Pc = (ULONG_PTR)KiArmFirmwareRecover & ~(ULONG_PTR)1;
        TrapFrame->Cpsr = (TrapFrame->Cpsr & ~CPSR_IT_MASK) | CPSR_THUMB;
        return TRUE;
    }

    return FALSE;
}

BOOLEAN
NTAPI
KiArmCallFirmware(
    _In_ PVOID Function,
    _In_reads_(KI_ARM_FIRMWARE_ARGUMENTS) const ULONG_PTR *Arguments,
    _Out_ PULONG_PTR Result)
{
    KI_ARM_FIRMWARE_CALL Call;
    PKTHREAD Owner;
    BOOLEAN Returned;
    ULONG Slot;

    ASSERT(Function != NULL);
    ASSERT(Arguments != NULL);
    ASSERT(Result != NULL);

    RtlZeroMemory(&Call, sizeof(Call));
    Call.Function = Function;
    RtlCopyMemory(Call.Arguments, Arguments, sizeof(Call.Arguments));
    Call.Thread = KeGetCurrentThread();
    Call.Irql = KeGetCurrentIrql();

    for (Slot = 0; Slot < KI_ARM_FIRMWARE_CALL_SLOTS; Slot++)
    {
        if (InterlockedCompareExchangePointer((PVOID *)&KiArmFirmwareCallOwners[Slot], Call.Thread, NULL) == NULL)
            break;
    }
    ASSERT(Slot < KI_ARM_FIRMWARE_CALL_SLOTS);
    if (Slot == KI_ARM_FIRMWARE_CALL_SLOTS)
        return FALSE;

    ASSERT(KiArmFirmwareCalls[Slot] == NULL);
    KiArmFirmwareCalls[Slot] = &Call;

    Returned = KiArmCallFirmwareThunk(&Call);

    ASSERT(KiArmFirmwareCalls[Slot] == &Call);
    KiArmFirmwareCalls[Slot] = NULL;
    Owner = InterlockedExchangePointer((PVOID *)&KiArmFirmwareCallOwners[Slot], NULL);
    ASSERT(Owner == Call.Thread);
    ASSERT(Call.RecoveryStack == 0);
    ASSERT(Call.Irql == KeGetCurrentIrql());

    if (Returned)
        *Result = Call.Result;
    return Returned;
}
