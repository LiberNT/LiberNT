/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin that ARMv7 retires deferred procedure calls on the DPC stack of the processor, never on the stack it is on
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hostasmsource.h>
#include "ntos/ke/arm/irql.c"
#include <hostasmsourceend.h>
#include <hostrt.h>

static UCHAR Stack[KERNEL_STACK_SIZE];
static ULONG Calls, Retired;

VOID FASTCALL KiRetireDpcList(PKPRCB Prcb) { HOST_CHECK(Prcb == KeGetCurrentPrcb()); Retired++; }

/* trap.S has this one, which ke.arm_call_on_stack runs on an emulated processor */
VOID NTAPI KiArmCallOnStack(PVOID Argument0, PVOID Argument1, PVOID Routine, PVOID StackTop)
{
    HOST_CHECK(Argument0 == KeGetCurrentPrcb() && Argument1 == NULL);
    HOST_CHECK(Routine == (PVOID)KiRetireDpcList && StackTop == Stack + sizeof(Stack));
    Calls++;
    ((VOID (FASTCALL *)(PKPRCB))Routine)(Argument0);
}

int main(void)
{
    KiRetireDpcListInDpcStack(KeGetCurrentPrcb(), Stack + sizeof(Stack));
    HOST_CHECK(Calls == 1 && Retired == 1);
    return HOST_CHECK_DONE();
}
