/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     LoongArch64 processor-local boot state and spin locks
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>

#define KI_LA_CRMD_IE 4UL
#define KI_LA_TEXT(Value) #Value
#define KI_LA_VALUE(Value) KI_LA_TEXT(Value)

C_ASSERT(FIELD_OFFSET(KPCR, Self) == LA64_KPCR_SELF);
C_ASSERT(FIELD_OFFSET(KPCR, CurrentPrcb) == LA64_KPCR_CURRENT_PRCB);
C_ASSERT(FIELD_OFFSET(KPCR, CurrentIrql) == LA64_KPCR_CURRENT_IRQL);
C_ASSERT(FIELD_OFFSET(KPCR, InitialStack) == LA64_KPCR_INITIAL_STACK);
C_ASSERT(FIELD_OFFSET(KPCR, TrapScratch) == LA64_KPCR_TRAP_SCRATCH);
C_ASSERT(FIELD_OFFSET(KPCR, Prcb) == LA64_KPCR_PRCB);
C_ASSERT(FIELD_OFFSET(KPRCB, Number) == 0);
C_ASSERT(sizeof(((KPCR *)0)->CurrentIrql) == 1);
C_ASSERT(sizeof(((KPRCB *)0)->Number) == 2);
C_ASSERT(__alignof__(KPCR) == LA64_KPCR_ALIGNMENT);

static KPCR KiBootPcr;

static inline ULONG_PTR
KiDisableInterrupts(VOID)
{
    ULONG_PTR Mode = 0;

    __asm__ volatile ("csrxchg %0, %1, 0x0" : "+&r"(Mode) : "r"(KI_LA_CRMD_IE) : "memory");
    return Mode & KI_LA_CRMD_IE;
}

static inline VOID
KiRestoreInterrupts(ULONG_PTR Enabled)
{
    __asm__ volatile ("csrxchg %0, %1, 0x0" : "+&r"(Enabled) : "r"(KI_LA_CRMD_IE) : "memory");
}

BOOLEAN
KiInitializeBootProcessor(ULONG Number)
{
    PKPCR Pcr = &KiBootPcr;
    ULONG64 Config, Value;

    __asm__ volatile ("csrrd %0, 0x21" : "=r"(Config));
    if ((Config & 15) < LA64_SAVE_REGISTERS || Number)
        return FALSE;

    RtlZeroMemory(Pcr, sizeof(*Pcr));
    Pcr->Self = Pcr;
    Pcr->CurrentPrcb = &Pcr->Prcb;
    Pcr->CurrentIrql = PASSIVE_LEVEL;
    Pcr->Prcb.Number = (USHORT)Number;
    Value = (ULONG64)Pcr;
    __asm__ volatile ("csrwr %0, " KI_LA_VALUE(LA64_CSR_PCR) "\n\t"
                      "move $r21, %1"
                      : "+&r"(Value) : "r"(Pcr) : "memory");
    return KeGetPcr() == Pcr && KeGetCurrentPrcb() == &Pcr->Prcb &&
           KeGetCurrentIrql() == PASSIVE_LEVEL && KeGetCurrentProcessorNumber() == Number;
}

ULONG64
KiQueryProcessorBlock(VOID)
{
    ULONG64 Value;

    __asm__ volatile ("csrrd %0, " KI_LA_VALUE(LA64_CSR_PCR) : "=r"(Value) : : "memory");
    return Value;
}

ULONG
NTAPI
KeGetCurrentProcessorNumber(VOID)
{
    ULONG64 Value;

    __asm__ volatile ("ld.hu %0, $r21, " KI_LA_VALUE(LA64_KPCR_PRCB) : "=r"(Value) : : "memory");
    return (ULONG)Value;
}

KIRQL
NTAPI
KeGetCurrentIrql(VOID)
{
    ULONG64 Value;

    __asm__ volatile ("ld.bu %0, $r21, " KI_LA_VALUE(LA64_KPCR_CURRENT_IRQL) : "=r"(Value) : : "memory");
    return (KIRQL)Value;
}

KIRQL
FASTCALL
KfRaiseIrql(KIRQL NewIrql)
{
    ULONG_PTR Enabled = KiDisableInterrupts();
    PKPCR Pcr = KeGetPcr();
    KIRQL OldIrql = Pcr->CurrentIrql;

    ASSERT(NewIrql <= DISPATCH_LEVEL);
    ASSERT(OldIrql <= NewIrql);
    Pcr->CurrentIrql = NewIrql;
    KiRestoreInterrupts(Enabled);
    return OldIrql;
}

VOID
FASTCALL
KfLowerIrql(KIRQL NewIrql)
{
    ULONG_PTR Enabled = KiDisableInterrupts();
    PKPCR Pcr = KeGetPcr();

    ASSERT(Pcr->CurrentIrql >= NewIrql);
    Pcr->CurrentIrql = NewIrql;
    KiRestoreInterrupts(Enabled);
}

BOOLEAN
FASTCALL
KeTryToAcquireSpinLockAtDpcLevel(PKSPIN_LOCK SpinLock)
{
    ULONG_PTR Owner, Previous = 0;
    BOOLEAN Acquired;

    ASSERT(SpinLock != NULL);
    ASSERT(!((ULONG_PTR)SpinLock & (sizeof(*SpinLock) - 1)));
    ASSERT(KeGetCurrentIrql() >= DISPATCH_LEVEL);
    Owner = (ULONG_PTR)KeGetCurrentProcessorNumber() + 1;
    Acquired = __atomic_compare_exchange_n(SpinLock, &Previous, Owner, FALSE, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED);
    ASSERT(Previous != Owner);
    return Acquired;
}

KIRQL
NTAPI
KeAcquireSpinLockRaiseToDpc(PKSPIN_LOCK SpinLock)
{
    KIRQL OldIrql;

    ASSERT(SpinLock != NULL);
    ASSERT(!((ULONG_PTR)SpinLock & (sizeof(*SpinLock) - 1)));
    OldIrql = KfRaiseIrql(DISPATCH_LEVEL);
    while (!KeTryToAcquireSpinLockAtDpcLevel(SpinLock))
    {
        while (__atomic_load_n(SpinLock, __ATOMIC_RELAXED))
            YieldProcessor();
    }

    return OldIrql;
}

VOID
NTAPI
KeReleaseSpinLock(PKSPIN_LOCK SpinLock, KIRQL NewIrql)
{
    ASSERT(SpinLock != NULL);
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(NewIrql <= DISPATCH_LEVEL);
    ASSERT(__atomic_load_n(SpinLock, __ATOMIC_RELAXED) == (ULONG_PTR)KeGetCurrentProcessorNumber() + 1);
    __atomic_store_n(SpinLock, 0, __ATOMIC_RELEASE);
    KfLowerIrql(NewIrql);
}

VOID
FASTCALL
KeZeroPages(PVOID Address, ULONG Size)
{
    ASSERT(Address != NULL);
    ASSERT(!((ULONG_PTR)Address & (PAGE_SIZE - 1)));
    ASSERT(!(Size & (PAGE_SIZE - 1)));
    RtlZeroMemory(Address, Size);
}
