/*
 * PROJECT:     LiberNT NT Virtual Memory Subsystem
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     ARM64 kernel address space shadow: non-global kernel mappings and the trampoline-only root
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <mm/nt/mint.h>
#include <mm/include/mienv.h>
#include <archdef.h>

#define A64_VALID          (1ULL << 0)
#define A64_TYPE_PAGE      (1ULL << 1)
#define A64_AP_USER        (1ULL << 6)
#define A64_NG             (1ULL << 11)
#define A64_PXN            (1ULL << 53)
#define A64_FRAME_MASK     0x0000FFFFFFFFF000ULL

extern BOOLEAN MiArm64KernelNonGlobal;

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
