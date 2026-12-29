/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     LoongArch64 IRQL through ECFG.LIE and the software interrupt bits
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>

C_ASSERT(FIELD_OFFSET(KPCR, CurrentIrql) == LA64_KPCR_CURRENT_IRQL);
C_ASSERT(FIELD_OFFSET(KPCR, MaskIrql) == LA64_KPCR_CURRENT_IRQL + 1);

static
VOID
KiLaUpdateInterruptMask(_In_ PKPCR Pcr)
{
    ULONG_PTR Mask = Pcr->InterruptEnable | KI_LA_INT_SWI0 | KI_LA_INT_SWI1;
    ULONG_PTR Previous;
    KIRQL Irql = Pcr->CurrentIrql;

    if (Irql >= APC_LEVEL) Mask &= ~KI_LA_INT_SWI0;
    if (Irql >= DISPATCH_LEVEL) Mask &= ~KI_LA_INT_SWI1;
    if (Irql >= SYNCH_LEVEL) Mask &= ~KI_LA_INT_HWI;
    if (Irql >= CLOCK_LEVEL) Mask &= ~KI_LA_INT_TI;
    if (Irql >= IPI_LEVEL) Mask &= ~KI_LA_INT_IPI;
    if (Irql >= PROFILE_LEVEL) Mask &= ~KI_LA_INT_PMI;

    Pcr->MaskIrql = Irql;
    Previous = Mask;
    __asm__ __volatile__("csrxchg %0, %1, 0x4"
                         : "+r"(Previous)
                         : "r"(KI_LA_INT_MASK)
                         : "memory");
}

VOID
NTAPI
KiLaSynchronizeInterruptMask(VOID)
{
    KiLaUpdateInterruptMask(KeGetPcr());
}

FORCEINLINE
KIRQL
KiLaGetCurrentIrql(VOID)
{
    ULONG_PTR Irql;

    __asm__ __volatile__("ld.bu %0, $r21, %1"
                         : "=r"(Irql)
                         : "i"(LA64_KPCR_CURRENT_IRQL)
                         : "memory");
    return (KIRQL)Irql;
}

FORCEINLINE
VOID
KiLaSetCurrentIrql(_In_ KIRQL Irql)
{
    __asm__ __volatile__("st.b %0, $r21, %1"
                         :
                         : "r"((ULONG_PTR)Irql), "i"(LA64_KPCR_CURRENT_IRQL)
                         : "memory");
}

FORCEINLINE
KIRQL
KiLaGetMaskIrql(VOID)
{
    ULONG_PTR Irql;

    __asm__ __volatile__("ld.bu %0, $r21, %1"
                         : "=r"(Irql)
                         : "i"(LA64_KPCR_CURRENT_IRQL + 1)
                         : "memory");
    return (KIRQL)Irql;
}

static
DECLSPEC_NOINLINE
VOID
KiLaChangeIrqlMasked(_In_ KIRQL NewIrql)
{
    BOOLEAN Interrupts = KeDisableInterrupts();
    PKPCR Pcr = KeGetPcr();

    Pcr->CurrentIrql = NewIrql;
    KiLaUpdateInterruptMask(Pcr);
    KeRestoreInterrupts(Interrupts);
}

KIRQL
NTAPI
KeGetCurrentIrql(VOID)
{
    return KiLaGetCurrentIrql();
}

KIRQL
FASTCALL
KfRaiseIrql(_In_ KIRQL NewIrql)
{
    KIRQL OldIrql = KiLaGetCurrentIrql();

    if ((NewIrql < OldIrql) || (NewIrql > HIGH_LEVEL))
        KeBugCheckEx(IRQL_NOT_GREATER_OR_EQUAL, NewIrql, OldIrql, (ULONG_PTR)_ReturnAddress(), 0);

    KiLaSetCurrentIrql(NewIrql);
    return OldIrql;
}

VOID
FASTCALL
KfLowerIrql(_In_ KIRQL NewIrql)
{
    KIRQL OldIrql = KiLaGetCurrentIrql();

    if (NewIrql > OldIrql)
        KeBugCheckEx(IRQL_NOT_LESS_OR_EQUAL, NewIrql, OldIrql, (ULONG_PTR)_ReturnAddress(), 0);

    KiLaSetCurrentIrql(NewIrql);
    if (KiLaGetMaskIrql() > NewIrql)
        KiLaChangeIrqlMasked(NewIrql);
}

KIRQL
NTAPI
KeRaiseIrqlToDpcLevel(VOID)
{
    return KfRaiseIrql(DISPATCH_LEVEL);
}

KIRQL
NTAPI
KeRaiseIrqlToSynchLevel(VOID)
{
    return KfRaiseIrql(SYNCH_LEVEL);
}

NTKERNELAPI
VOID
KxLowerIrql(_In_ KIRQL NewIrql)
{
    KfLowerIrql(NewIrql);
}

NTKERNELAPI
KIRQL
KxRaiseIrql(_In_ KIRQL NewIrql)
{
    return KfRaiseIrql(NewIrql);
}

NTKERNELAPI
KIRQL
KxRaiseIrqlToDpcLevel(VOID)
{
    return KeRaiseIrqlToDpcLevel();
}

KIRQL
NTAPI
KeGetEffectiveIrql(VOID)
{
    ULONG_PTR Crmd;

    __asm__ __volatile__("csrrd %0, 0x0" : "=r"(Crmd));
    if (!(Crmd & KI_LA_CRMD_IE))
        return HIGH_LEVEL;

    return KeGetCurrentIrql();
}

VOID
NTAPI
KiLaSetInterruptEnabled(_In_ ULONG Mask, _In_ BOOLEAN Enable)
{
    BOOLEAN Interrupts = KeDisableInterrupts();
    PKPCR Pcr = KeGetPcr();

    if (Mask & ~(KI_LA_INT_HWI | KI_LA_INT_PMI | KI_LA_INT_TI | KI_LA_INT_IPI))
        KeBugCheckEx(HAL_INITIALIZATION_FAILED, Mask, Enable, 0, 0);

    if (Enable)
        Pcr->InterruptEnable |= (USHORT)Mask;
    else
        Pcr->InterruptEnable &= (USHORT)~Mask;

    KiLaUpdateInterruptMask(Pcr);
    KeRestoreInterrupts(Interrupts);
}

VOID
NTAPI
KiLaRequestSoftwareInterrupt(_In_ KIRQL Irql)
{
    ULONG_PTR Bit;

    if (Irql == APC_LEVEL)
        Bit = KI_LA_INT_SWI0;
    else if (Irql == DISPATCH_LEVEL)
        Bit = KI_LA_INT_SWI1;
    else
        KeBugCheckEx(IRQL_NOT_GREATER_OR_EQUAL, Irql, KeGetCurrentIrql(), 0, 0);

    __asm__ __volatile__("csrxchg %0, %0, 0x5" : "+r"(Bit) :: "memory");
}

VOID
NTAPI
KiLaClearSoftwareInterrupt(_In_ KIRQL Irql)
{
    ULONG_PTR Bit, Value = 0;

    if (Irql == APC_LEVEL)
        Bit = KI_LA_INT_SWI0;
    else if (Irql == DISPATCH_LEVEL)
        Bit = KI_LA_INT_SWI1;
    else
        KeBugCheckEx(IRQL_NOT_GREATER_OR_EQUAL, Irql, KeGetCurrentIrql(), 0, 0);

    __asm__ __volatile__("csrxchg %0, %1, 0x5" : "+r"(Value) : "r"(Bit) : "memory");
}

#undef KeRaiseIrql
VOID
NTAPI
KeRaiseIrql(_In_ KIRQL NewIrql, _Out_ PKIRQL OldIrql)
{
    *OldIrql = KfRaiseIrql(NewIrql);
}
