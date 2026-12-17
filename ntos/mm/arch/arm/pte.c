/*
 * PROJECT:     LiberNT NT Virtual Memory Subsystem
 * FILE:        ntoskrnl/nvs/arch/arm/pte.c
 * PURPOSE:     ARMv7 short-descriptor page table entries and address-space root
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include <mm/include/mienv.h>
#include "hardware.h"

MI_PTE
MiArchPteMakeLeaf(
    _In_ ULONG64 Frame,
    _In_ ULONG Protection,
    _In_ ULONG Flags)
{
    MI_PTE Pte;

    if (Frame > (MI_ARM_PTE_FRAME >> PAGE_SHIFT))
        return 0;

    Pte = MI_ARM_PTE_SMALL | MI_ARM_PTE_AF | MI_ARM_PTE_S | ((MI_PTE)Frame << PAGE_SHIFT);
    Flags |= MI_PROT_LEAF_CACHE(Protection);
    if (Flags & MI_LEAF_DEVICE)
        Pte |= MI_ARM_TYPE_DEVICE;
    else if (Flags & MI_LEAF_NOCACHE)
        Pte |= MI_ARM_TYPE_NOCACHE;
    else if (Flags & MI_LEAF_WRITECOMBINE)
        Pte |= MI_ARM_TYPE_WRITECOMBINE;
    else
        Pte |= MI_ARM_TYPE_NORMAL;

    if (Flags & MI_LEAF_USER)
        Pte |= MI_ARM_PTE_USER | MI_ARM_PTE_NG;
    else if (!(Flags & MI_LEAF_GLOBAL))
        Pte |= MI_ARM_PTE_NG;

    if (!MI_PROT_IS_EXECUTE(Protection))
        Pte |= MI_ARM_PTE_XN;

    if (MI_PROT_IS_WRITABLE(Protection))
    {
        Pte |= MI_ARM_PTE_SW_WRITE;
        if (!(Flags & MI_LEAF_DIRTY))
            Pte |= MI_ARM_PTE_READONLY;
    }
    else
    {
        Pte |= MI_ARM_PTE_READONLY;
        if (MI_PROT_IS_COPY(Protection))
            Pte |= MI_ARM_PTE_SW_COPY;
    }

    MI_ASSERT((Pte & MI_ARM_PDE_TYPE_MASK) != MI_ARM_PDE_TABLE);
    return Pte;
}

MI_PTE
MiArchPteMakeTable(
    _In_ ULONG64 Frame,
    _In_ ULONG Flags)
{
    UNREFERENCED_PARAMETER(Flags);

    if (Frame > (MI_ARM_PTE_FRAME >> PAGE_SHIFT))
        return 0;
    return ((MI_PTE)Frame << PAGE_SHIFT) | MI_ARM_PDE_TABLE;
}

/* TODO: large pages as four 1 MB sections */
BOOLEAN
MiArchPteIsBlock(_In_ MI_PTE Pte, _In_ ULONG Level)
{
    UNREFERENCED_PARAMETER(Pte);
    UNREFERENCED_PARAMETER(Level);
    return FALSE;
}

MI_PTE
MiArchPteMakeBlock(_In_ ULONG64 Frame, _In_ ULONG Protection, _In_ ULONG Flags)
{
    UNREFERENCED_PARAMETER(Frame);
    UNREFERENCED_PARAMETER(Protection);
    UNREFERENCED_PARAMETER(Flags);
    return 0;
}

BOOLEAN
MiArchPteIsValid(_In_ MI_PTE Pte)
{
    return (Pte & MI_ARM_PDE_TYPE_MASK) != 0;
}

MI_PTE
MiArchPteBlockToPage(MI_PTE Pte, ULONG64 Frame)
{
    UNREFERENCED_PARAMETER(Pte);
    UNREFERENCED_PARAMETER(Frame);
    MI_ASSERT(FALSE);
    return 0;
}

MI_PTE
MiArchPteWithCache(MI_PTE Pte, ULONG Flags)
{
    MI_PTE Attributes = MiArchPteMakeLeaf(0, MI_PROT_READWRITE, Flags);

    MI_ASSERT(Pte & MI_ARM_PTE_SMALL);
    return (Pte & ~MI_ARM_PTE_TYPE_MASK) | (Attributes & MI_ARM_PTE_TYPE_MASK);
}

ULONG64
MiArchPteFrame(_In_ MI_PTE Pte)
{
    return (Pte & MI_ARM_PTE_FRAME) >> PAGE_SHIFT;
}

BOOLEAN
MiArchPteIsWritable(_In_ MI_PTE Pte)
{
    return (Pte & MI_ARM_PTE_SW_WRITE) != 0;
}

BOOLEAN
MiArchPteIsCopyOnWrite(_In_ MI_PTE Pte)
{
    return (Pte & MI_ARM_PTE_SW_COPY) != 0;
}

BOOLEAN
MiArchPteIsHardwareWritable(_In_ MI_PTE Pte)
{
    return (Pte & (MI_ARM_PTE_SMALL | MI_ARM_PTE_READONLY)) == MI_ARM_PTE_SMALL;
}

ULONG
MiArchPteLeafFlags(_In_ MI_PTE Pte)
{
    switch (Pte & MI_ARM_PTE_TYPE_MASK)
    {
        case MI_ARM_TYPE_DEVICE:
            return MI_LEAF_DEVICE;
        case MI_ARM_TYPE_NOCACHE:
            return MI_LEAF_NOCACHE;
        case MI_ARM_TYPE_WRITECOMBINE:
            return MI_LEAF_WRITECOMBINE;
        default:
            return 0;
    }
}

BOOLEAN
MiArchPteIsDirty(_In_ MI_PTE Pte)
{
    return (Pte & (MI_ARM_PTE_SW_WRITE | MI_ARM_PTE_READONLY)) == MI_ARM_PTE_SW_WRITE;
}

BOOLEAN
MiArchPteIsAccessed(_In_ MI_PTE Pte)
{
    return (Pte & MI_ARM_PTE_AF) != 0;
}

BOOLEAN
MiArchPteIsLeafDescriptor(_In_ MI_PTE Pte)
{
    return (Pte & MI_ARM_PTE_SMALL) != 0;
}

BOOLEAN
MiArchPteIsUser(_In_ MI_PTE Pte)
{
    return (Pte & MI_ARM_PTE_USER) != 0;
}

BOOLEAN
MiArchPteIsExecutable(_In_ MI_PTE Pte, _In_ BOOLEAN UserMode)
{
    if (Pte & MI_ARM_PTE_XN)
        return FALSE;
    return UserMode || !(Pte & MI_ARM_PTE_USER);
}

MI_PTE
MiArchPteGrantUserExecute(_In_ MI_PTE Pte)
{
    return (Pte & MI_ARM_PTE_XN) ? 0 : Pte;
}

MI_PTE
MiArchPteRevokeUserExecute(_In_ MI_PTE Pte)
{
    return Pte;
}

MI_PTE
MiArchPteSetDirty(_In_ MI_PTE Pte, _In_ BOOLEAN Dirty)
{
    if (!(Pte & MI_ARM_PTE_SW_WRITE))
        return Pte;

    return Dirty ? (Pte & ~MI_ARM_PTE_READONLY) : (Pte | MI_ARM_PTE_READONLY);
}

MI_PTE
MiArchPteSetAccessed(_In_ MI_PTE Pte, _In_ BOOLEAN Accessed)
{
    return Accessed ? (Pte | MI_ARM_PTE_AF) : (Pte & ~MI_ARM_PTE_AF);
}

BOOLEAN
MiArchPteMayBeCached(_In_ MI_PTE Pte)
{
    UNREFERENCED_PARAMETER(Pte);
    return TRUE;
}

BOOLEAN
MiArchPteNeedsBreak(_In_ MI_PTE Old, _In_ MI_PTE New)
{
    const MI_PTE Sensitive = MI_ARM_PTE_FRAME | MI_ARM_PTE_TYPE_MASK | MI_ARM_PTE_S | MI_ARM_PTE_NG |
                             MI_ARM_PDE_TYPE_MASK;

    if (!MiArchPteIsValid(Old) || !MiArchPteIsValid(New))
        return FALSE;

    return ((Old ^ New) & Sensitive) != 0;
}

BOOLEAN
MiArchIsSelfMapAddress(_In_ ULONG64 VirtualAddress)
{
    UNREFERENCED_PARAMETER(VirtualAddress);
    return FALSE;
}

BOOLEAN
MiArchTranslateWindow(
    _In_ ULONG64 VirtualAddress,
    _Out_ PULONG64 PhysicalAddress,
    _Out_opt_ PMI_PTE LeafPte)
{
    UNREFERENCED_PARAMETER(VirtualAddress);
    UNREFERENCED_PARAMETER(PhysicalAddress);
    UNREFERENCED_PARAMETER(LeafPte);
    return FALSE;
}

VOID
MiArchInitializeProcessRoot(_In_ ULONG64 SystemRootFrame, _In_ ULONG64 ProcessRootFrame)
{
    PMI_PTE System = MiArchMapFrame(SystemRootFrame);
    PMI_PTE Process = MiArchMapFrame(ProcessRootFrame);
    ULONG Word;

    MI_ASSERT(SystemRootFrame != ProcessRootFrame);
    MI_ASSERT(System != NULL && Process != NULL);
    MI_ASSERT((SystemRootFrame & ((MI_ARM_ROOT_WORDS * sizeof(MI_PTE) >> PAGE_SHIFT) - 1)) == 0);
    MI_ASSERT((ProcessRootFrame & ((MI_ARM_ROOT_WORDS * sizeof(MI_PTE) >> PAGE_SHIFT) - 1)) == 0);
    for (Word = 0; Word < MI_ARM_ROOT_KERNEL_INDEX * MI_ARCH_L1_SLOT_PTES; Word++)
        MI_ASSERT(Process[Word] == 0);
    for (Word = MI_ARM_ROOT_KERNEL_INDEX * MI_ARCH_L1_SLOT_PTES; Word < MI_ARM_ROOT_WORDS; Word++)
    {
        MI_PTE Entry = MiArchPteRead(&System[Word]);

        MI_ASSERT(Entry == 0 || (Entry & MI_ARM_PDE_TYPE_MASK) == MI_ARM_PDE_TABLE);
        Process[Word] = Entry;
    }

    MiArchUnmapFrame(Process);
    MiArchUnmapFrame(System);
}
