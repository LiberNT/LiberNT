/*
 * PROJECT:     LiberNT NT Virtual Memory Subsystem
 * FILE:        ntoskrnl/nvs/arch/arm64/pte.c
 * PURPOSE:     VMSA long-descriptor page-table entry operations (ARM64, ARMv7 LPAE)
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include <mm/nt/mint.h>
#include <mm/include/mienv.h>
#include <archdef.h>

#define A64_VALID          (1ULL << 0)
#define A64_TYPE_PAGE      (1ULL << 1)
#define A64_ATTR_SHIFT     2
#define A64_ATTR_NORMAL    (4ULL << A64_ATTR_SHIFT)
#define A64_ATTR_DEVICE    (1ULL << A64_ATTR_SHIFT)
#define A64_ATTR_NOCACHE   (2ULL << A64_ATTR_SHIFT)
#define A64_ATTR_WC        (3ULL << A64_ATTR_SHIFT)
#define A64_AP_USER        (1ULL << 6)
#define A64_AP_READONLY    (1ULL << 7)
#define A64_SH_INNER       (3ULL << 8)
#define A64_AF             (1ULL << 10)
#define A64_NG             (1ULL << 11)
#define A64_DBM            (1ULL << 51)
#define A64_PXN            (1ULL << 53)
#define A64_UXN            (1ULL << 54)
#define A64_SW_WRITE       (1ULL << 55)
#define A64_SW_COPY        (1ULL << 56)
#define A64_FRAME_MASK     0x0000FFFFFFFFF000ULL
#define A64_TABLE_ATTRIBUTES (A64_VALID | A64_TYPE_PAGE | A64_SH_INNER | A64_AF | A64_NG | A64_PXN | A64_UXN | \
                              A64_SW_WRITE)

C_ASSERT(A64_TABLE_ATTRIBUTES == 0x00E0000000000F03ULL);

static BOOLEAN MiArm64KernelNonGlobal;

VOID
NTAPI
MiArm64ForceKernelNonGlobal(VOID)
{
    MiArm64KernelNonGlobal = TRUE;
}

MI_PTE
MiArchPteMakeLeaf(
    _In_ ULONG64 Frame,
    _In_ ULONG Protection,
    _In_ ULONG Flags)
{
    MI_PTE Pte = A64_VALID | A64_TYPE_PAGE | A64_AF | ((Frame << 12) & A64_FRAME_MASK);

    Flags |= MI_PROT_LEAF_CACHE(Protection);
    if (Flags & MI_LEAF_DEVICE)
        Pte |= A64_ATTR_DEVICE;
    else if (Flags & MI_LEAF_NOCACHE)
        Pte |= A64_ATTR_NOCACHE | A64_SH_INNER;
    else if (Flags & MI_LEAF_WRITECOMBINE)
        Pte |= A64_ATTR_WC | A64_SH_INNER;
    else
        Pte |= A64_ATTR_NORMAL | A64_SH_INNER;

    if (Flags & MI_LEAF_USER)
        Pte |= A64_AP_USER | A64_NG;
    else if (!(Flags & MI_LEAF_GLOBAL) || MiArm64KernelNonGlobal)
        Pte |= A64_NG;

    if (MI_PROT_IS_EXECUTE(Protection))
        Pte |= (Flags & MI_LEAF_USER) ? A64_PXN : MI_ARCH_LEAF_KERNEL_EXECUTE_NEVER;
    else
        Pte |= A64_PXN | A64_UXN;

    if (MI_PROT_IS_WRITABLE(Protection))
    {
        Pte |= A64_SW_WRITE;
        if (Flags & MI_LEAF_HARDWARE_DIRTY)
            Pte |= A64_DBM;
        if (!(Flags & MI_LEAF_DIRTY))
            Pte |= A64_AP_READONLY;
    }
    else
    {
        Pte |= A64_AP_READONLY;
        if (MI_PROT_IS_COPY(Protection))
            Pte |= A64_SW_COPY;
    }

    return Pte;
}

MI_PTE
MiArchPteMakeTable(
    _In_ ULONG64 Frame,
    _In_ ULONG Flags)
{
    UNREFERENCED_PARAMETER(Flags);
    return A64_TABLE_ATTRIBUTES | ((Frame << 12) & A64_FRAME_MASK);
}

BOOLEAN
MiArchPteIsBlock(_In_ MI_PTE Pte, _In_ ULONG Level)
{
    return Level != 0 && (Pte & (A64_VALID | A64_TYPE_PAGE)) == A64_VALID;
}

MI_PTE
MiArchPteMakeBlock(_In_ ULONG64 Frame, _In_ ULONG Protection, _In_ ULONG Flags)
{
    return MiArchPteMakeLeaf(Frame, Protection, Flags) & ~A64_TYPE_PAGE;
}

static
ULONG64
MiArm64SetTableNonGlobal(
    _In_ volatile ULONG64 *Table,
    _In_ ULONG Count,
    _In_ ULONG Level,
    _In_ ULONG64 RootFrame)
{
    ULONG64 Changed = 0;
    ULONG Index;

    ASSERT(Level <= 3);
    for (Index = 0; Index < Count; Index++)
    {
        ULONG64 Entry = Table[Index];
        ULONG64 Frame = (Entry & A64_FRAME_MASK) >> PAGE_SHIFT;

        if (!(Entry & A64_VALID))
            continue;
        if ((Entry & A64_TYPE_PAGE) && Level < 3)
        {
            if (Frame == RootFrame)
                continue;
            ASSERT(Frame < MiSystem.Pfn.DirectFrames);
            if (Frame < MiSystem.Pfn.DirectFrames)
                Changed += MiArm64SetTableNonGlobal((volatile ULONG64 *)MI_ARM64_PFN_TO_VA(Frame), 512, Level + 1, RootFrame);
            continue;
        }
        ASSERT(Level != 0);
        if ((Level == 3 && !(Entry & A64_TYPE_PAGE)) || (Entry & A64_NG))
            continue;
        InterlockedOr64((volatile LONG64 *)&Table[Index], (LONG64)A64_NG);
        Changed++;
    }
    return Changed;
}

ULONG64
NTAPI
MiArm64MakeKernelMappingsNonGlobal(VOID)
{
    ULONG64 Ttbr1 = ARM64_READ_SYSREG(TTBR1_EL1);
    ULONG64 Frame = (Ttbr1 & A64_FRAME_MASK) >> PAGE_SHIFT;
    ULONG64 Changed;

    ASSERT(MiArm64KernelNonGlobal);
    ASSERT((Ttbr1 & 0x800) != 0 && Frame < MiSystem.Pfn.DirectFrames);
    Changed = MiArm64SetTableNonGlobal((volatile ULONG64 *)((ULONG_PTR)MI_ARM64_PFN_TO_VA(Frame) + 0x800), 256, 0, Frame);
    ARM64_DSB(ISHST);
    MiArchInvalidateTlbAll(MiTlbAllProcessors);
    return Changed;
}

ULONG64
NTAPI
MiArm64BuildKvaShadow(
    _In_reads_(4) PVOID *Tables,
    _In_reads_(4) const ULONG64 *TablesPhysical,
    _In_ ULONG_PTR TrampolineVa)
{
    static const ULONG Shift[4] = { 39, 30, 21, 12 };
    ULONG64 Ttbr1 = ARM64_READ_SYSREG(TTBR1_EL1);
    volatile ULONG64 *Table;
    ULONG Index[4];
    ULONG Level;
    MI_PTE Leaf = 0;

    ASSERT(MiArm64KernelNonGlobal);
    ASSERT((TrampolineVa & (PAGE_SIZE - 1)) == 0);
    for (Level = 0; Level < 4; Level++)
    {
        ASSERT(((ULONG_PTR)Tables[Level] & (PAGE_SIZE - 1)) == 0 && (TablesPhysical[Level] & (PAGE_SIZE - 1)) == 0);
        Index[Level] = (ULONG)((TrampolineVa >> Shift[Level]) & (Level == 0 ? 0xFF : 0x1FF));
    }

    Table = (volatile ULONG64 *)((ULONG_PTR)MI_ARM64_PFN_TO_VA((Ttbr1 & A64_FRAME_MASK) >> PAGE_SHIFT) + 0x800);
    for (Level = 0; Level < 4; Level++)
    {
        ULONG64 Entry = Table[Index[Level]];

        ASSERT(Entry & A64_VALID);
        if (!(Entry & A64_VALID))
            return 0;
        if (Level < 3 && (Entry & A64_TYPE_PAGE))
        {
            Table = (volatile ULONG64 *)MI_ARM64_PFN_TO_VA((Entry & A64_FRAME_MASK) >> PAGE_SHIFT);
            continue;
        }
        ASSERT(Level != 0);
        if (Level == 3)
            Leaf = Entry;
        else
            Leaf = MiArchPteBlockToPage(Entry, ((Entry & A64_FRAME_MASK) +
                                                (TrampolineVa & ((1ULL << Shift[Level]) - 1))) >> PAGE_SHIFT);
        break;
    }

    ASSERT((Leaf & A64_VALID) && (Leaf & A64_TYPE_PAGE) && (Leaf & A64_NG));
    ASSERT(!(Leaf & (A64_AP_USER | A64_PXN)));
    if (!(Leaf & A64_VALID) || !(Leaf & A64_NG) || (Leaf & (A64_AP_USER | A64_PXN)))
        return 0;

    ((PMI_PTE)Tables[0])[256 + Index[0]] = MiArchPteMakeTable(TablesPhysical[1] >> PAGE_SHIFT, 0);
    ((PMI_PTE)Tables[1])[Index[1]] = MiArchPteMakeTable(TablesPhysical[2] >> PAGE_SHIFT, 0);
    ((PMI_PTE)Tables[2])[Index[2]] = MiArchPteMakeTable(TablesPhysical[3] >> PAGE_SHIFT, 0);
    ((PMI_PTE)Tables[3])[Index[3]] = Leaf;
    ARM64_DSB(ISHST);
    return TablesPhysical[0] + 0x800;
}

BOOLEAN
MiArchPteIsValid(_In_ MI_PTE Pte)
{
    return (Pte & A64_VALID) != 0;
}

MI_PTE
MiArchPteBlockToPage(MI_PTE Pte, ULONG64 Frame)
{
    return (Pte & ~A64_FRAME_MASK) | ((Frame << PAGE_SHIFT) & A64_FRAME_MASK) | A64_TYPE_PAGE;
}

MI_PTE
MiArchPteWithCache(MI_PTE Pte, ULONG Flags)
{
    MI_PTE Attributes = MiArchPteMakeLeaf(0, MI_PROT_READWRITE, Flags);

    return (Pte & ~(7ULL << A64_ATTR_SHIFT)) | (Attributes & (7ULL << A64_ATTR_SHIFT));
}

ULONG64
MiArchPteFrame(_In_ MI_PTE Pte)
{
    return (Pte & A64_FRAME_MASK) >> 12;
}

BOOLEAN
MiArchPteIsWritable(_In_ MI_PTE Pte)
{
    return (Pte & A64_SW_WRITE) != 0;
}

BOOLEAN
MiArchPteIsCopyOnWrite(_In_ MI_PTE Pte)
{
    return (Pte & A64_SW_COPY) != 0;
}

BOOLEAN
MiArchPteIsHardwareWritable(_In_ MI_PTE Pte)
{
    return (Pte & (A64_VALID | A64_AP_READONLY)) == A64_VALID;
}

ULONG
MiArchPteLeafFlags(_In_ MI_PTE Pte)
{
    switch (Pte & (7ULL << A64_ATTR_SHIFT))
    {
        case A64_ATTR_DEVICE:
            return MI_LEAF_DEVICE;
        case A64_ATTR_NOCACHE:
            return MI_LEAF_NOCACHE;
        case A64_ATTR_WC:
            return MI_LEAF_WRITECOMBINE;
        default:
            return 0;
    }
}

BOOLEAN
MiArchPteIsDirty(_In_ MI_PTE Pte)
{
    return (Pte & A64_SW_WRITE) != 0 && (Pte & A64_AP_READONLY) == 0;
}

BOOLEAN
MiArchPteIsAccessed(_In_ MI_PTE Pte)
{
    return (Pte & A64_AF) != 0;
}

BOOLEAN
MiArchPteIsLeafDescriptor(_In_ MI_PTE Pte)
{
    return (Pte & (A64_VALID | A64_TYPE_PAGE)) == (A64_VALID | A64_TYPE_PAGE);
}

BOOLEAN
MiArchPteIsUser(_In_ MI_PTE Pte)
{
    return (Pte & A64_AP_USER) != 0;
}

BOOLEAN
MiArchPteIsExecutable(_In_ MI_PTE Pte, _In_ BOOLEAN UserMode)
{
    return (Pte & (UserMode ? A64_UXN : MI_ARCH_LEAF_PRIVILEGED_EXECUTE_NEVER)) == 0;
}

MI_PTE
MiArchPteGrantUserExecute(_In_ MI_PTE Pte)
{
    return (Pte & A64_UXN) ? 0 : Pte;
}

MI_PTE
MiArchPteRevokeUserExecute(_In_ MI_PTE Pte)
{
    return Pte;
}

MI_PTE
MiArchPteSetDirty(_In_ MI_PTE Pte, _In_ BOOLEAN Dirty)
{
    if (!(Pte & A64_SW_WRITE))
        return Pte;

    return Dirty ? (Pte & ~A64_AP_READONLY) : (Pte | A64_AP_READONLY);
}

MI_PTE
MiArchPteSetAccessed(_In_ MI_PTE Pte, _In_ BOOLEAN Accessed)
{
    return Accessed ? (Pte | A64_AF) : (Pte & ~A64_AF);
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
    const MI_PTE Sensitive = A64_FRAME_MASK | (7ULL << A64_ATTR_SHIFT) | A64_SH_INNER | A64_NG | A64_TYPE_PAGE;

    if (!(Old & A64_VALID) || !(New & A64_VALID))
        return FALSE;

    return ((Old ^ New) & Sensitive) != 0;
}
