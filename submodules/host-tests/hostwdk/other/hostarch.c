/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Weak default processor routines for a source of an architecture no host has
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include <ndk/ketypes.h>
#include <hostrt.h>

#define WEAK __attribute__((weak))

VOID HostArchInitializeProcessorBlock(PUCHAR Pcr, PVOID Thread)
{
    PKIPCR Block = (PKIPCR)Pcr;

#ifdef _M_ARM
    Block->Self = (PVOID)Pcr;
    Block->CurrentPrcb = &Block->Prcb;
#endif
    Block->Prcb.CurrentThread = Thread;
}
PUCHAR HostCurrentIrql(VOID) { return HostProcessorBlock(FIELD_OFFSET(KIPCR, CurrentIrql)); }

#undef KeGetCurrentThread
#undef KeGetCurrentIrql
#undef KeGetCurrentProcessorNumber
WEAK PKTHREAD NTAPI KeGetCurrentThread(VOID) { return ((PKIPCR)HostProcessorBlock(0))->Prcb.CurrentThread; }
WEAK ULONG NTAPI KeGetCurrentProcessorNumber(VOID) { return ((PKIPCR)HostProcessorBlock(0))->Prcb.Number; }
WEAK KIRQL NTAPI KeGetCurrentIrql(VOID) { return *HostCurrentIrql(); }
WEAK KIRQL FASTCALL KfRaiseIrql(KIRQL NewIrql)
{
    KIRQL Old = *HostCurrentIrql();
    if (NewIrql < Old)
        HostFail("IRQL raised from %u to %u", Old, NewIrql);
    *HostCurrentIrql() = NewIrql;
    return Old;
}
WEAK VOID FASTCALL KfLowerIrql(KIRQL NewIrql)
{
    if (NewIrql > *HostCurrentIrql())
        HostFail("IRQL lowered from %u to %u", *HostCurrentIrql(), NewIrql);
    *HostCurrentIrql() = NewIrql;
}
WEAK KIRQL NTAPI HostRaiseIrqlToDpcLevel(VOID) HOST_SYMBOL("KeRaiseIrqlToDpcLevel");
WEAK KIRQL NTAPI HostRaiseIrqlToDpcLevel(VOID) { return KfRaiseIrql(DISPATCH_LEVEL); }
WEAK KIRQL NTAPI HostRaiseIrqlToSynchLevel(VOID) HOST_SYMBOL("KeRaiseIrqlToSynchLevel");
WEAK KIRQL NTAPI HostRaiseIrqlToSynchLevel(VOID) { return KfRaiseIrql(12); }

WEAK LONG _InterlockedAdd(LONG volatile *a, LONG v) { return __atomic_add_fetch(a, v, __ATOMIC_SEQ_CST); }
WEAK LONG64 _InterlockedAdd64(LONG64 volatile *a, LONG64 v) { return __atomic_add_fetch(a, v, __ATOMIC_SEQ_CST); }

/* A test sees here whether the source left the interrupts masked */
_Thread_local BOOLEAN HostInterruptsMasked;
WEAK VOID _disable(VOID) { HostInterruptsMasked = TRUE; }
WEAK VOID _enable(VOID) { HostInterruptsMasked = FALSE; }

/* Barriers and pauses do nothing here, cps masks interrupts, and any other instruction is for the test */
WEAK VOID HostInstruction(const char *Text)
{
    static const char *const Harmless[] = { "nop", "fence", "dmb", "dsb", "isb", "sync", "isync", "eieio" };
    ULONG i;

    while (*Text == '"' || *Text == ' ')
        Text++;
    for (i = 0; i < RTL_NUMBER_OF(Harmless); i++)
        if (!strncmp(Text, Harmless[i], strlen(Harmless[i])))
            return;
    if (!strncmp(Text, "cpsid ", 6) || !strncmp(Text, "cpsie ", 6))
    {
        if (strchr(Text + 6, 'i') != NULL)
            Text[4] == 'd' ? _disable() : _enable();
        return;
    }
    HostFail("instruction %s", Text);
}

WEAK ULONG64 HostReadInstruction(const char *Text)
{
    ULONG64 Old = HostInterruptsMasked;

    /* The registers that hold the processor block */
    if (!strcmp(Text, "mv %0, gp") || !strcmp(Text, "mfsprg %0, 0"))
        return (ULONG64)(ULONG_PTR)HostProcessorBlock(0);
    /* Interrupts off, and whether they were on */
    if (!strcmp(Text, "csrrci %0, sstatus, 2"))
    {
        _disable();
        return Old ? 0 : 2;
    }
    if (!strcmp(Text, "mrs %0, cpsr\n\tcpsid i"))
    {
        _disable();
        return Old ? 0x80 : 0;
    }
    if (!strcmp(Text, "mrs %0, cpsr"))
        return (Old ? 0x80 : 0) | 0x13;
    if (!strcmp(Text, "mfmsr %0"))
        return Old ? 0 : 0x8000;
    HostFail("instruction %s", Text);
    return 0;
}

#ifdef _M_ARM
WEAK VOID __dmb(unsigned int Type) { (void)Type; __atomic_thread_fence(__ATOMIC_SEQ_CST); }
WEAK VOID __dsb(unsigned int Type) { (void)Type; __atomic_thread_fence(__ATOMIC_SEQ_CST); }
WEAK VOID __isb(unsigned int Type) { (void)Type; __atomic_thread_fence(__ATOMIC_SEQ_CST); }
WEAK VOID __yield(VOID) { __atomic_signal_fence(__ATOMIC_SEQ_CST); }
WEAK VOID __emit(unsigned int Instruction) { HostFail("instruction %#x", Instruction); }
WEAK ULONG64 _MoveFromCoprocessor(unsigned int Coprocessor, unsigned int Op1, unsigned int Crn, unsigned int Crm, unsigned int Op2)
{
    PUCHAR Block = HostProcessorBlock(0);

    if (Coprocessor != 15)
        HostFail("mrc p%u, %u, c%u, c%u, %u", Coprocessor, Op1, Crn, Crm, Op2);
    if (Op1 != 0 || Crn != 13 || Crm != 0 || (Op2 != 3 && Op2 != 4))
        return HostReadCp15(Crn, Op1, Crm, Op2);
    if (Op2 == 3)
        return (ULONG64)(ULONG_PTR)KeGetCurrentThread();
    if ((ULONG_PTR)Block & (PAGE_SIZE - 1))
        HostFail("the ARMv7 processor block starts a page: bind one with HostUseProcessorBlock");
    return (ULONG64)(ULONG_PTR)Block;
}
WEAK VOID _MoveToCoprocessor(unsigned int Value, unsigned int Coprocessor, unsigned int Op1, unsigned int Crn, unsigned int Crm, unsigned int Op2)
{
    if (Coprocessor != 15)
        HostFail("mcr p%u, %u, c%u, c%u, %u", Coprocessor, Op1, Crn, Crm, Op2);
    HostWriteCp15(Crn, Op1, Crm, Op2, Value);
}
WEAK ULONG HostReadCp15(ULONG Crn, ULONG Op1, ULONG Crm, ULONG Op2) { HostFail("mrc p15, %u, c%u, c%u, %u", Op1, Crn, Crm, Op2); return 0; }
WEAK VOID HostWriteCp15(ULONG Crn, ULONG Op1, ULONG Crm, ULONG Op2, ULONG64 Value) { (void)Value; HostFail("mcr p15, %u, c%u, c%u, %u", Op1, Crn, Crm, Op2); }
#endif
