/*
 * PROJECT:     LiberNT NT Virtual Memory Subsystem
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     ARMv7 short-descriptor memory manager processor operations
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <mm/nt/mint.h>
#include <mm/include/miarch.h>
#include <mm/include/mienv.h>
#include <mm/include/mipte.h>
#include "hardware.h"

VOID
NTAPI
MiInitializeKernelVaLayout(
    _In_ const LOADER_PARAMETER_BLOCK *LoaderBlock)
{
    if (MiArmDirectFirstFrame == 0)
        MiArmSetDirectFirstFrame((ULONG)(LoaderBlock->u.Arm.Kseg0PhysicalBase >> PAGE_SHIFT));
}

VOID
MiArchSyncInstructionCache(
    _In_ PVOID BaseAddress,
    _In_ SIZE_T Length)
{
    KeSweepICache(BaseAddress, Length);
}

NTSTATUS
MiArchSetFrameCache(ULONG Frame, ULONG Count, ULONG Flags)
{
    return MiSetDirectFrameCache(Frame, Count, Flags);
}

PVOID
MiArchMapFrame(
    _In_ ULONG64 Frame)
{
    /* Only frames in the KSEG0 window have a permanent kernel mapping. */
    if ((Frame < MiArmDirectFirstFrame) || (Frame - MiArmDirectFirstFrame >= MI_ARM_DIRECT_PAGES))
        return NULL;
    return (PVOID)(ULONG_PTR)(MI_ARM_DIRECT_BASE + ((ULONG)(Frame - MiArmDirectFirstFrame) << PAGE_SHIFT));
}

VOID
MiArchUnmapFrame(
    _In_ PVOID Mapping)
{
    UNREFERENCED_PARAMETER(Mapping);
}

ULONG64
MiArchBootFrameAlias(ULONG Frame)
{
    return (ULONG64)(ULONG_PTR)MiArchMapFrame(Frame);
}

PVOID
MiArchDebugMapFrame(_In_ ULONG64 Frame)
{
    return MiArchMapFrame(Frame);
}

MI_PTE
MiArchPteRead(
    _In_ PMI_PTE Slot)
{
    return __atomic_load_n((volatile ULONG *)Slot, __ATOMIC_ACQUIRE);
}

/* A root slot is four first-level entries, one per 1 KB second-level table of the leaf page. */
static
VOID
MiArmWriteRootSlot(
    _Inout_ PMI_PTE Slot,
    _In_ MI_PTE Value)
{
    ULONG Index;

    MI_ASSERT(((ULONG_PTR)Slot & (MI_ARCH_L1_SLOT_PTES * sizeof(MI_PTE) - 1)) == 0);
    MI_ASSERT(Value == 0 || (Value & ~MI_ARM_PTE_FRAME) == MI_ARM_PDE_TABLE);
    for (Index = MI_ARCH_L1_SLOT_PTES; Index-- != 0;)
    {
        __atomic_store_n((volatile ULONG *)&Slot[Index], Value ? Value + Index * MI_ARM_L2_TABLE_BYTES : 0,
                         __ATOMIC_RELEASE);
    }
}

VOID
MiArchPteWrite(
    _Inout_ PMI_PTE Slot,
    _In_ MI_PTE Value)
{
    MI_PTE Old = __atomic_load_n((volatile ULONG *)Slot, __ATOMIC_RELAXED);

    if (((Value & MI_ARM_PDE_TYPE_MASK) == MI_ARM_PDE_TABLE) || ((Old & MI_ARM_PDE_TYPE_MASK) == MI_ARM_PDE_TABLE))
    {
        if (Value != 0 && Old != 0 && Value != Old)
        {
            MiArmWriteRootSlot(Slot, 0);
            MiArchInvalidateTlbAll(MiTlbAllProcessors);
        }
        MiArmWriteRootSlot(Slot, Value);
        __asm__ __volatile__("dsb ishst\n\tisb" ::: "memory");
        return;
    }

    if (!MiArchPteIsValid(Value))
    {
        __atomic_store_n((volatile ULONG *)Slot, Value, __ATOMIC_RELEASE);
        return;
    }

    /* Break before make (ARM ARM B3.10.1) when the output or attributes change. */
    if (MiArchPteIsValid(Old) && MiArchPteNeedsBreak(Old, Value))
    {
        __atomic_store_n((volatile ULONG *)Slot, 0, __ATOMIC_RELEASE);
        MiArchInvalidateTlbAll(MiTlbAllProcessors);
    }
    __atomic_store_n((volatile ULONG *)Slot, Value, __ATOMIC_RELEASE);
    __asm__ __volatile__("dsb ishst\n\tisb" ::: "memory");
}

/* The old and new tables agree wherever the old one maps, so the swap needs no break. */
VOID
MiArchPteReplaceTable(
    _Inout_ PMI_PTE Slot,
    _In_ MI_PTE Value)
{
    MI_ASSERT((Value & MI_ARM_PDE_TYPE_MASK) == MI_ARM_PDE_TABLE);
    MI_ASSERT((MiArchPteRead(Slot) & MI_ARM_PDE_TYPE_MASK) == MI_ARM_PDE_TABLE);
    MiArmWriteRootSlot(Slot, Value);
    __asm__ __volatile__("dsb ishst\n\tisb" ::: "memory");
    MiArchInvalidateTlbAll(MiTlbAllProcessors);
}

BOOLEAN
MiArchPteCompareExchange(
    _Inout_ PMI_PTE Slot,
    _In_ MI_PTE Expected,
    _In_ MI_PTE Value)
{
    BOOLEAN Swapped;

    MI_ASSERT((Expected & MI_ARM_PDE_TYPE_MASK) != MI_ARM_PDE_TABLE);
    MI_ASSERT((Value & MI_ARM_PDE_TYPE_MASK) != MI_ARM_PDE_TABLE);
    Swapped = (BOOLEAN)__atomic_compare_exchange_n((volatile ULONG *)Slot, &Expected, Value, 0,
                                                   __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
    if (Swapped && MiArchPteIsValid(Value))
        __asm__ __volatile__("dsb ishst\n\tisb" ::: "memory");
    return Swapped;
}

VOID
MiArchWriteBootPte(PMI_PTE Slot, MI_PTE Value)
{
    KIRQL OldIrql;

    KeRaiseIrql(HIGH_LEVEL, &OldIrql);
    MiArchPteWrite(Slot, Value);
    MiArchTlbInvalidateAll(FALSE);
    KeLowerIrql(OldIrql);
}

/* TTBCR.N = 0: TTBR0 translates the whole 32-bit address space. */
ULONG64
MiArchBootRootFrame(VOID)
{
    return (KiArmReadCp15(2, 0, 0, 0) & MI_ARM_ROOT_FRAME_MASK) >> PAGE_SHIFT;
}

ULONG64
MiArchDebugRootFrame(_In_ ULONG64 VirtualAddress)
{
    UNREFERENCED_PARAMETER(VirtualAddress);
    return MiArchBootRootFrame();
}

VOID
MiArchBootClearUserHalf(
    _In_ ULONG64 RootFrame)
{
    PMI_PTE Root = MiArchMapFrame(RootFrame);
    ULONG Word;

    MI_ASSERT(Root != NULL);
    for (Word = 0; Word < MI_ARM_ROOT_KERNEL_INDEX * MI_ARCH_L1_SLOT_PTES; Word++)
        __atomic_store_n((volatile ULONG *)&Root[Word], 0, __ATOMIC_RELEASE);
    __asm__ __volatile__("dsb ishst" ::: "memory");
    MiArchInvalidateTlbAll(MiTlbAllProcessors);
}
