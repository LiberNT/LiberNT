/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Weak default ARM64 processor routines for host tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include <hostrt.h>

#define WEAK __attribute__((weak))

#include <libernt/arm64/sysreg.h>

/* KIPCR: CurrentIrql, the embedded processor control block and its CurrentThread */
#define HOST_PCR_SELF 0x18
#define HOST_PCR_CURRENT_PRCB 0x20
#define HOST_PCR_CURRENT_IRQL 0x38
#define HOST_PRCB_OFFSET 0x980
VOID HostArchInitializeProcessorBlock(PUCHAR Pcr, PVOID Thread)
{
    *(ULONG64 *)(Pcr + HOST_PCR_SELF) = (ULONG64)(ULONG_PTR)Pcr;
    *(ULONG64 *)(Pcr + HOST_PCR_CURRENT_PRCB) = (ULONG64)(ULONG_PTR)(Pcr + HOST_PRCB_OFFSET);
    *(ULONG64 *)(Pcr + HOST_PRCB_OFFSET + 8) = (ULONG64)(ULONG_PTR)Thread;
}
PUCHAR HostCurrentIrql(VOID) { return HostProcessorBlock(HOST_PCR_CURRENT_IRQL); }
WEAK UCHAR __readx18byte(ULONG Offset) { return *HostProcessorBlock(Offset); }
WEAK USHORT __readx18word(ULONG Offset) { return *(USHORT *)HostProcessorBlock(Offset); }
WEAK ULONG __readx18dword(ULONG Offset) { return *(ULONG *)HostProcessorBlock(Offset); }
WEAK ULONG64 __readx18qword(ULONG Offset) { return *(ULONG64 *)HostProcessorBlock(Offset); }
WEAK VOID __writex18byte(ULONG Offset, UCHAR Data) { *HostProcessorBlock(Offset) = Data; }
WEAK VOID __writex18word(ULONG Offset, USHORT Data) { *(USHORT *)HostProcessorBlock(Offset) = Data; }
WEAK VOID __writex18dword(ULONG Offset, ULONG Data) { *(ULONG *)HostProcessorBlock(Offset) = Data; }
WEAK VOID __writex18qword(ULONG Offset, ULONG64 Data) { *(ULONG64 *)HostProcessorBlock(Offset) = Data; }
WEAK ULONG64 __getReg(int Register)
{
    if (Register != 18)
        HostFail("read of x%d", Register);
    return (ULONG64)(ULONG_PTR)HostProcessorBlock(0);
}

/* The processor block names the current thread; the headers import the routine that reads it */
WEAK PKTHREAD NTAPI KeGetCurrentThread(VOID) { return *(PKTHREAD *)HostProcessorBlock(HOST_PRCB_OFFSET + 8); }

/* The IRQL routines wdm.h imports on ARM64 */
#undef KeGetCurrentIrql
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

/* The kernel imports what the driver headers read from the shared page or raise inline */
WEAK KIRQL NTAPI HostRaiseIrqlToDpcLevel(VOID) HOST_SYMBOL("KeRaiseIrqlToDpcLevel");
WEAK KIRQL NTAPI HostRaiseIrqlToDpcLevel(VOID) { return KfRaiseIrql(DISPATCH_LEVEL); }
WEAK KIRQL NTAPI HostRaiseIrqlToSynchLevel(VOID) HOST_SYMBOL("KeRaiseIrqlToSynchLevel");
WEAK KIRQL NTAPI HostRaiseIrqlToSynchLevel(VOID) { return KfRaiseIrql(12); }
WEAK ULONGLONG NTAPI HostQueryInterruptTime(VOID) HOST_SYMBOL("KeQueryInterruptTime");
WEAK ULONGLONG NTAPI HostQueryInterruptTime(VOID) { return KeQueryInterruptTime(); }
WEAK VOID NTAPI HostQuerySystemTime(PLARGE_INTEGER Time) HOST_SYMBOL("KeQuerySystemTime");
WEAK VOID NTAPI HostQuerySystemTime(PLARGE_INTEGER Time) { KeQuerySystemTime(Time); }
WEAK volatile LONG64 HostTickCount[2] HOST_SYMBOL("KeTickCount");
WEAK volatile LONG64 HostTickCount[2] = { 0 };

/* Nothing is known of the processor: its cache lines are read from CTR_EL0 */
WEAK ULONG64 HostCpuFeatures[64] HOST_SYMBOL("Arm64CpuFeatures");
WEAK ULONG64 HostCpuFeatures[64] = { 0 };

/* System registers: the interrupt masks are kept, the caches have lines of 64 bytes, any other register is for the test */
static _Thread_local ULONG64 HostDaif;
WEAK LONG64 _ReadStatusReg(int Register)
{
    if (Register == ARM64_SR_CTR_EL0)
        return 0x8444C004;
    if (Register != ARM64_SR_DAIF)
        HostFail("mrs %#x", Register);
    return (LONG64)HostDaif;
}
WEAK VOID _WriteStatusReg(int Register, LONG64 Value)
{
    if (Register != ARM64_SR_DAIF)
        HostFail("msr %#x", Register);
    HostDaif = (ULONG64)Value;
}
WEAK VOID __emit(unsigned int Instruction)
{
    ULONG64 Mask = ((Instruction >> 8) & 15) << 6;

    if ((Instruction & ~0xF00U) == ARM64_OP_MSR_DAIFSET(0))
        HostDaif |= Mask;
    else if ((Instruction & ~0xF00U) == ARM64_OP_MSR_DAIFCLR(0))
        HostDaif &= ~Mask;
    else if (Instruction == ARM64_OP_SYS_XZR(ARM64_SI_IC_IALLUIS) || Instruction == ARM64_OP_SYS_XZR(ARM64_SI_IC_IALLU))
        return;
    else
        HostFail("instruction %#x", Instruction);
}
WEAK VOID _disable(VOID) { HostDaif |= 0xC0; }
WEAK VOID _enable(VOID) { HostDaif &= ~0xC0ULL; }
/* Cache maintenance changes nothing here; a translation is for the test to give */
WEAK unsigned int __sys(int Operation, LONG64 Value)
{
    (void)Value;
    switch (Operation)
    {
        case ARM64_SI_IC_IVAU:
        case ARM64_SI_DC_IVAC:
        case ARM64_SI_DC_CVAC:
        case ARM64_SI_DC_CVAU:
        case ARM64_SI_DC_CIVAC:
            return 0;
    }
    HostFail("sys %#x", Operation);
    return 0;
}
WEAK VOID __dmb(unsigned int Type) { (void)Type; __atomic_thread_fence(__ATOMIC_SEQ_CST); }
WEAK VOID __dsb(unsigned int Type) { (void)Type; __atomic_thread_fence(__ATOMIC_SEQ_CST); }
WEAK VOID __isb(unsigned int Type) { (void)Type; __atomic_thread_fence(__ATOMIC_SEQ_CST); }
WEAK VOID __yield(VOID) { __atomic_signal_fence(__ATOMIC_SEQ_CST); }
WEAK VOID __wfi(VOID) { HostFail("wfi"); }
WEAK VOID __wfe(VOID) { HostFail("wfe"); }
WEAK VOID __sev(VOID) { }
WEAK VOID __break(int Code) { HostFail(Code == 0xf001 ? "assertion failure raised" : "break %#x", Code); }
WEAK VOID __prefetch(const void *Address) { (void)Address; }
WEAK VOID __prefetch2(const void *Address, UCHAR Operation) { (void)Address; (void)Operation; }

/* Interlocked operations with a weaker order */
WEAK CHAR _InterlockedAnd8_nf(CHAR volatile *d, CHAR v) { return __atomic_fetch_and(d, v, __ATOMIC_RELAXED); }
WEAK CHAR _InterlockedAnd8_acq(CHAR volatile *d, CHAR v) { return __atomic_fetch_and(d, v, __ATOMIC_ACQUIRE); }
WEAK CHAR _InterlockedAnd8_rel(CHAR volatile *d, CHAR v) { return __atomic_fetch_and(d, v, __ATOMIC_RELEASE); }
WEAK SHORT _InterlockedAnd16_nf(SHORT volatile *d, SHORT v) { return __atomic_fetch_and(d, v, __ATOMIC_RELAXED); }
WEAK SHORT _InterlockedAnd16_acq(SHORT volatile *d, SHORT v) { return __atomic_fetch_and(d, v, __ATOMIC_ACQUIRE); }
WEAK SHORT _InterlockedAnd16_rel(SHORT volatile *d, SHORT v) { return __atomic_fetch_and(d, v, __ATOMIC_RELEASE); }
WEAK LONG _InterlockedAnd_nf(LONG volatile *d, LONG v) { return __atomic_fetch_and(d, v, __ATOMIC_RELAXED); }
WEAK LONG _InterlockedAnd_acq(LONG volatile *d, LONG v) { return __atomic_fetch_and(d, v, __ATOMIC_ACQUIRE); }
WEAK LONG _InterlockedAnd_rel(LONG volatile *d, LONG v) { return __atomic_fetch_and(d, v, __ATOMIC_RELEASE); }
WEAK LONG64 _InterlockedAnd64_nf(LONG64 volatile *d, LONG64 v) { return __atomic_fetch_and(d, v, __ATOMIC_RELAXED); }
WEAK LONG64 _InterlockedAnd64_acq(LONG64 volatile *d, LONG64 v) { return __atomic_fetch_and(d, v, __ATOMIC_ACQUIRE); }
WEAK LONG64 _InterlockedAnd64_rel(LONG64 volatile *d, LONG64 v) { return __atomic_fetch_and(d, v, __ATOMIC_RELEASE); }
WEAK CHAR _InterlockedOr8_nf(CHAR volatile *d, CHAR v) { return __atomic_fetch_or(d, v, __ATOMIC_RELAXED); }
WEAK CHAR _InterlockedOr8_acq(CHAR volatile *d, CHAR v) { return __atomic_fetch_or(d, v, __ATOMIC_ACQUIRE); }
WEAK CHAR _InterlockedOr8_rel(CHAR volatile *d, CHAR v) { return __atomic_fetch_or(d, v, __ATOMIC_RELEASE); }
WEAK SHORT _InterlockedOr16_nf(SHORT volatile *d, SHORT v) { return __atomic_fetch_or(d, v, __ATOMIC_RELAXED); }
WEAK SHORT _InterlockedOr16_acq(SHORT volatile *d, SHORT v) { return __atomic_fetch_or(d, v, __ATOMIC_ACQUIRE); }
WEAK SHORT _InterlockedOr16_rel(SHORT volatile *d, SHORT v) { return __atomic_fetch_or(d, v, __ATOMIC_RELEASE); }
WEAK LONG _InterlockedOr_nf(LONG volatile *d, LONG v) { return __atomic_fetch_or(d, v, __ATOMIC_RELAXED); }
WEAK LONG _InterlockedOr_acq(LONG volatile *d, LONG v) { return __atomic_fetch_or(d, v, __ATOMIC_ACQUIRE); }
WEAK LONG _InterlockedOr_rel(LONG volatile *d, LONG v) { return __atomic_fetch_or(d, v, __ATOMIC_RELEASE); }
WEAK LONG64 _InterlockedOr64_nf(LONG64 volatile *d, LONG64 v) { return __atomic_fetch_or(d, v, __ATOMIC_RELAXED); }
WEAK LONG64 _InterlockedOr64_acq(LONG64 volatile *d, LONG64 v) { return __atomic_fetch_or(d, v, __ATOMIC_ACQUIRE); }
WEAK LONG64 _InterlockedOr64_rel(LONG64 volatile *d, LONG64 v) { return __atomic_fetch_or(d, v, __ATOMIC_RELEASE); }
WEAK CHAR _InterlockedXor8_nf(CHAR volatile *d, CHAR v) { return __atomic_fetch_xor(d, v, __ATOMIC_RELAXED); }
WEAK CHAR _InterlockedXor8_acq(CHAR volatile *d, CHAR v) { return __atomic_fetch_xor(d, v, __ATOMIC_ACQUIRE); }
WEAK CHAR _InterlockedXor8_rel(CHAR volatile *d, CHAR v) { return __atomic_fetch_xor(d, v, __ATOMIC_RELEASE); }
WEAK SHORT _InterlockedXor16_nf(SHORT volatile *d, SHORT v) { return __atomic_fetch_xor(d, v, __ATOMIC_RELAXED); }
WEAK SHORT _InterlockedXor16_acq(SHORT volatile *d, SHORT v) { return __atomic_fetch_xor(d, v, __ATOMIC_ACQUIRE); }
WEAK SHORT _InterlockedXor16_rel(SHORT volatile *d, SHORT v) { return __atomic_fetch_xor(d, v, __ATOMIC_RELEASE); }
WEAK LONG _InterlockedXor_nf(LONG volatile *d, LONG v) { return __atomic_fetch_xor(d, v, __ATOMIC_RELAXED); }
WEAK LONG _InterlockedXor_acq(LONG volatile *d, LONG v) { return __atomic_fetch_xor(d, v, __ATOMIC_ACQUIRE); }
WEAK LONG _InterlockedXor_rel(LONG volatile *d, LONG v) { return __atomic_fetch_xor(d, v, __ATOMIC_RELEASE); }
WEAK LONG64 _InterlockedXor64_nf(LONG64 volatile *d, LONG64 v) { return __atomic_fetch_xor(d, v, __ATOMIC_RELAXED); }
WEAK LONG64 _InterlockedXor64_acq(LONG64 volatile *d, LONG64 v) { return __atomic_fetch_xor(d, v, __ATOMIC_ACQUIRE); }
WEAK LONG64 _InterlockedXor64_rel(LONG64 volatile *d, LONG64 v) { return __atomic_fetch_xor(d, v, __ATOMIC_RELEASE); }
WEAK CHAR _InterlockedExchangeAdd8_nf(CHAR volatile *d, CHAR v) { return __atomic_fetch_add(d, v, __ATOMIC_RELAXED); }
WEAK CHAR _InterlockedExchangeAdd8_acq(CHAR volatile *d, CHAR v) { return __atomic_fetch_add(d, v, __ATOMIC_ACQUIRE); }
WEAK CHAR _InterlockedExchangeAdd8_rel(CHAR volatile *d, CHAR v) { return __atomic_fetch_add(d, v, __ATOMIC_RELEASE); }
WEAK SHORT _InterlockedExchangeAdd16_nf(SHORT volatile *d, SHORT v) { return __atomic_fetch_add(d, v, __ATOMIC_RELAXED); }
WEAK SHORT _InterlockedExchangeAdd16_acq(SHORT volatile *d, SHORT v) { return __atomic_fetch_add(d, v, __ATOMIC_ACQUIRE); }
WEAK SHORT _InterlockedExchangeAdd16_rel(SHORT volatile *d, SHORT v) { return __atomic_fetch_add(d, v, __ATOMIC_RELEASE); }
WEAK LONG _InterlockedExchangeAdd_nf(LONG volatile *d, LONG v) { return __atomic_fetch_add(d, v, __ATOMIC_RELAXED); }
WEAK LONG _InterlockedExchangeAdd_acq(LONG volatile *d, LONG v) { return __atomic_fetch_add(d, v, __ATOMIC_ACQUIRE); }
WEAK LONG _InterlockedExchangeAdd_rel(LONG volatile *d, LONG v) { return __atomic_fetch_add(d, v, __ATOMIC_RELEASE); }
WEAK LONG64 _InterlockedExchangeAdd64_nf(LONG64 volatile *d, LONG64 v) { return __atomic_fetch_add(d, v, __ATOMIC_RELAXED); }
WEAK LONG64 _InterlockedExchangeAdd64_acq(LONG64 volatile *d, LONG64 v) { return __atomic_fetch_add(d, v, __ATOMIC_ACQUIRE); }
WEAK LONG64 _InterlockedExchangeAdd64_rel(LONG64 volatile *d, LONG64 v) { return __atomic_fetch_add(d, v, __ATOMIC_RELEASE); }
WEAK CHAR _InterlockedExchange8_nf(CHAR volatile *t, CHAR v) { return __atomic_exchange_n(t, v, __ATOMIC_RELAXED); }
WEAK CHAR _InterlockedCompareExchange8_nf(CHAR volatile *d, CHAR e, CHAR c) { __atomic_compare_exchange_n(d, &c, e, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED); return c; }
WEAK CHAR _InterlockedExchange8_acq(CHAR volatile *t, CHAR v) { return __atomic_exchange_n(t, v, __ATOMIC_ACQUIRE); }
WEAK CHAR _InterlockedCompareExchange8_acq(CHAR volatile *d, CHAR e, CHAR c) { __atomic_compare_exchange_n(d, &c, e, 0, __ATOMIC_ACQUIRE, __ATOMIC_ACQUIRE); return c; }
WEAK CHAR _InterlockedExchange8_rel(CHAR volatile *t, CHAR v) { return __atomic_exchange_n(t, v, __ATOMIC_RELEASE); }
WEAK CHAR _InterlockedCompareExchange8_rel(CHAR volatile *d, CHAR e, CHAR c) { __atomic_compare_exchange_n(d, &c, e, 0, __ATOMIC_RELEASE, __ATOMIC_RELAXED); return c; }
WEAK SHORT _InterlockedExchange16_nf(SHORT volatile *t, SHORT v) { return __atomic_exchange_n(t, v, __ATOMIC_RELAXED); }
WEAK SHORT _InterlockedCompareExchange16_nf(SHORT volatile *d, SHORT e, SHORT c) { __atomic_compare_exchange_n(d, &c, e, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED); return c; }
WEAK SHORT _InterlockedIncrement16_nf(SHORT volatile *a) { return __atomic_add_fetch(a, 1, __ATOMIC_RELAXED); }
WEAK SHORT _InterlockedDecrement16_nf(SHORT volatile *a) { return __atomic_sub_fetch(a, 1, __ATOMIC_RELAXED); }
WEAK SHORT _InterlockedExchange16_acq(SHORT volatile *t, SHORT v) { return __atomic_exchange_n(t, v, __ATOMIC_ACQUIRE); }
WEAK SHORT _InterlockedCompareExchange16_acq(SHORT volatile *d, SHORT e, SHORT c) { __atomic_compare_exchange_n(d, &c, e, 0, __ATOMIC_ACQUIRE, __ATOMIC_ACQUIRE); return c; }
WEAK SHORT _InterlockedIncrement16_acq(SHORT volatile *a) { return __atomic_add_fetch(a, 1, __ATOMIC_ACQUIRE); }
WEAK SHORT _InterlockedDecrement16_acq(SHORT volatile *a) { return __atomic_sub_fetch(a, 1, __ATOMIC_ACQUIRE); }
WEAK SHORT _InterlockedExchange16_rel(SHORT volatile *t, SHORT v) { return __atomic_exchange_n(t, v, __ATOMIC_RELEASE); }
WEAK SHORT _InterlockedCompareExchange16_rel(SHORT volatile *d, SHORT e, SHORT c) { __atomic_compare_exchange_n(d, &c, e, 0, __ATOMIC_RELEASE, __ATOMIC_RELAXED); return c; }
WEAK SHORT _InterlockedIncrement16_rel(SHORT volatile *a) { return __atomic_add_fetch(a, 1, __ATOMIC_RELEASE); }
WEAK SHORT _InterlockedDecrement16_rel(SHORT volatile *a) { return __atomic_sub_fetch(a, 1, __ATOMIC_RELEASE); }
WEAK LONG _InterlockedExchange_nf(LONG volatile *t, LONG v) { return __atomic_exchange_n(t, v, __ATOMIC_RELAXED); }
WEAK LONG _InterlockedCompareExchange_nf(LONG volatile *d, LONG e, LONG c) { __atomic_compare_exchange_n(d, &c, e, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED); return c; }
WEAK LONG _InterlockedIncrement_nf(LONG volatile *a) { return __atomic_add_fetch(a, 1, __ATOMIC_RELAXED); }
WEAK LONG _InterlockedDecrement_nf(LONG volatile *a) { return __atomic_sub_fetch(a, 1, __ATOMIC_RELAXED); }
WEAK LONG _InterlockedExchange_acq(LONG volatile *t, LONG v) { return __atomic_exchange_n(t, v, __ATOMIC_ACQUIRE); }
WEAK LONG _InterlockedCompareExchange_acq(LONG volatile *d, LONG e, LONG c) { __atomic_compare_exchange_n(d, &c, e, 0, __ATOMIC_ACQUIRE, __ATOMIC_ACQUIRE); return c; }
WEAK LONG _InterlockedIncrement_acq(LONG volatile *a) { return __atomic_add_fetch(a, 1, __ATOMIC_ACQUIRE); }
WEAK LONG _InterlockedDecrement_acq(LONG volatile *a) { return __atomic_sub_fetch(a, 1, __ATOMIC_ACQUIRE); }
WEAK LONG _InterlockedExchange_rel(LONG volatile *t, LONG v) { return __atomic_exchange_n(t, v, __ATOMIC_RELEASE); }
WEAK LONG _InterlockedCompareExchange_rel(LONG volatile *d, LONG e, LONG c) { __atomic_compare_exchange_n(d, &c, e, 0, __ATOMIC_RELEASE, __ATOMIC_RELAXED); return c; }
WEAK LONG _InterlockedIncrement_rel(LONG volatile *a) { return __atomic_add_fetch(a, 1, __ATOMIC_RELEASE); }
WEAK LONG _InterlockedDecrement_rel(LONG volatile *a) { return __atomic_sub_fetch(a, 1, __ATOMIC_RELEASE); }
WEAK LONG64 _InterlockedExchange64_nf(LONG64 volatile *t, LONG64 v) { return __atomic_exchange_n(t, v, __ATOMIC_RELAXED); }
WEAK LONG64 _InterlockedCompareExchange64_nf(LONG64 volatile *d, LONG64 e, LONG64 c) { __atomic_compare_exchange_n(d, &c, e, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED); return c; }
WEAK LONG64 _InterlockedIncrement64_nf(LONG64 volatile *a) { return __atomic_add_fetch(a, 1, __ATOMIC_RELAXED); }
WEAK LONG64 _InterlockedDecrement64_nf(LONG64 volatile *a) { return __atomic_sub_fetch(a, 1, __ATOMIC_RELAXED); }
WEAK LONG64 _InterlockedExchange64_acq(LONG64 volatile *t, LONG64 v) { return __atomic_exchange_n(t, v, __ATOMIC_ACQUIRE); }
WEAK LONG64 _InterlockedCompareExchange64_acq(LONG64 volatile *d, LONG64 e, LONG64 c) { __atomic_compare_exchange_n(d, &c, e, 0, __ATOMIC_ACQUIRE, __ATOMIC_ACQUIRE); return c; }
WEAK LONG64 _InterlockedIncrement64_acq(LONG64 volatile *a) { return __atomic_add_fetch(a, 1, __ATOMIC_ACQUIRE); }
WEAK LONG64 _InterlockedDecrement64_acq(LONG64 volatile *a) { return __atomic_sub_fetch(a, 1, __ATOMIC_ACQUIRE); }
WEAK LONG64 _InterlockedExchange64_rel(LONG64 volatile *t, LONG64 v) { return __atomic_exchange_n(t, v, __ATOMIC_RELEASE); }
WEAK LONG64 _InterlockedCompareExchange64_rel(LONG64 volatile *d, LONG64 e, LONG64 c) { __atomic_compare_exchange_n(d, &c, e, 0, __ATOMIC_RELEASE, __ATOMIC_RELAXED); return c; }
WEAK LONG64 _InterlockedIncrement64_rel(LONG64 volatile *a) { return __atomic_add_fetch(a, 1, __ATOMIC_RELEASE); }
WEAK LONG64 _InterlockedDecrement64_rel(LONG64 volatile *a) { return __atomic_sub_fetch(a, 1, __ATOMIC_RELEASE); }
WEAK LONG _InterlockedAdd(LONG volatile *a, LONG v) { return __atomic_add_fetch(a, v, __ATOMIC_SEQ_CST); }
WEAK LONG _InterlockedAdd_nf(LONG volatile *a, LONG v) { return __atomic_add_fetch(a, v, __ATOMIC_RELAXED); }
WEAK LONG _InterlockedAdd_acq(LONG volatile *a, LONG v) { return __atomic_add_fetch(a, v, __ATOMIC_ACQUIRE); }
WEAK LONG _InterlockedAdd_rel(LONG volatile *a, LONG v) { return __atomic_add_fetch(a, v, __ATOMIC_RELEASE); }
WEAK LONG64 _InterlockedAdd64(LONG64 volatile *a, LONG64 v) { return __atomic_add_fetch(a, v, __ATOMIC_SEQ_CST); }
WEAK LONG64 _InterlockedAdd64_nf(LONG64 volatile *a, LONG64 v) { return __atomic_add_fetch(a, v, __ATOMIC_RELAXED); }
WEAK LONG64 _InterlockedAdd64_acq(LONG64 volatile *a, LONG64 v) { return __atomic_add_fetch(a, v, __ATOMIC_ACQUIRE); }
WEAK LONG64 _InterlockedAdd64_rel(LONG64 volatile *a, LONG64 v) { return __atomic_add_fetch(a, v, __ATOMIC_RELEASE); }
WEAK PVOID _InterlockedExchangePointer_nf(PVOID volatile *t, PVOID v) { return __atomic_exchange_n(t, v, __ATOMIC_RELAXED); }
WEAK PVOID _InterlockedCompareExchangePointer_nf(PVOID volatile *d, PVOID e, PVOID c) { __atomic_compare_exchange_n(d, &c, e, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED); return c; }
WEAK UCHAR _InterlockedCompareExchange128_nf(LONG64 volatile *d, LONG64 h, LONG64 l, LONG64 *c) { return _InterlockedCompareExchange128(d, h, l, c); }
WEAK PVOID _InterlockedExchangePointer_acq(PVOID volatile *t, PVOID v) { return __atomic_exchange_n(t, v, __ATOMIC_ACQUIRE); }
WEAK PVOID _InterlockedCompareExchangePointer_acq(PVOID volatile *d, PVOID e, PVOID c) { __atomic_compare_exchange_n(d, &c, e, 0, __ATOMIC_ACQUIRE, __ATOMIC_ACQUIRE); return c; }
WEAK UCHAR _InterlockedCompareExchange128_acq(LONG64 volatile *d, LONG64 h, LONG64 l, LONG64 *c) { return _InterlockedCompareExchange128(d, h, l, c); }
WEAK PVOID _InterlockedExchangePointer_rel(PVOID volatile *t, PVOID v) { return __atomic_exchange_n(t, v, __ATOMIC_RELEASE); }
WEAK PVOID _InterlockedCompareExchangePointer_rel(PVOID volatile *d, PVOID e, PVOID c) { __atomic_compare_exchange_n(d, &c, e, 0, __ATOMIC_RELEASE, __ATOMIC_RELAXED); return c; }
WEAK UCHAR _InterlockedCompareExchange128_rel(LONG64 volatile *d, LONG64 h, LONG64 l, LONG64 *c) { return _InterlockedCompareExchange128(d, h, l, c); }
WEAK UCHAR _interlockedbittestandset_nf(LONG volatile *b, LONG n) { return _interlockedbittestandset(b, n); }
WEAK UCHAR _interlockedbittestandset_acq(LONG volatile *b, LONG n) { return _interlockedbittestandset(b, n); }
WEAK UCHAR _interlockedbittestandset_rel(LONG volatile *b, LONG n) { return _interlockedbittestandset(b, n); }
WEAK UCHAR _interlockedbittestandreset_nf(LONG volatile *b, LONG n) { return _interlockedbittestandreset(b, n); }
WEAK UCHAR _interlockedbittestandreset_acq(LONG volatile *b, LONG n) { return _interlockedbittestandreset(b, n); }
WEAK UCHAR _interlockedbittestandreset_rel(LONG volatile *b, LONG n) { return _interlockedbittestandreset(b, n); }
WEAK UCHAR _interlockedbittestandset64_nf(LONG64 volatile *b, LONG64 n) { return _interlockedbittestandset64(b, n); }
WEAK UCHAR _interlockedbittestandset64_acq(LONG64 volatile *b, LONG64 n) { return _interlockedbittestandset64(b, n); }
WEAK UCHAR _interlockedbittestandset64_rel(LONG64 volatile *b, LONG64 n) { return _interlockedbittestandset64(b, n); }
WEAK UCHAR _interlockedbittestandreset64_nf(LONG64 volatile *b, LONG64 n) { return _interlockedbittestandreset64(b, n); }
WEAK UCHAR _interlockedbittestandreset64_acq(LONG64 volatile *b, LONG64 n) { return _interlockedbittestandreset64(b, n); }
WEAK UCHAR _interlockedbittestandreset64_rel(LONG64 volatile *b, LONG64 n) { return _interlockedbittestandreset64(b, n); }
