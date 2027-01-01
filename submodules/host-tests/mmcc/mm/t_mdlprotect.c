/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a rejected MDL protection leaves every system page read-only
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/mm/nt/ntglobal.c"
#include "ntos/mm/nt/ntmdl.c"
#include "ntos/mm/nt/ntprotect.c"
#include "ntos/mm/sys/sysregion.c"
#ifdef _M_ARM64
#include "ntos/mm/arch/arm64/pte.c"
#else
#include "ntos/mm/arch/amd64/pte.c"
#endif
#include <hostrt.h>

#define PAGES 2
#define FIRST_FRAME 0x1230

static MI_PTE Ptes[PAGES + 1];
static ULONG64 SystemVa;
static ULONG Invalidations;

MI_PTE MiArchPteRead(PMI_PTE Slot) { return *Slot; }

PMI_PTE MiPtLookup(PMI_ADDRESS_SPACE Space, ULONG64 VirtualAddress, PULONG TableFrame)
{
    ULONG64 Page = (VirtualAddress - SystemVa) >> PAGE_SHIFT;

    HOST_CHECK(Space == &MiSystem.SystemSpace && (VirtualAddress & (PAGE_SIZE - 1)) == 0 && Page < PAGES);
    if (TableFrame)
        *TableFrame = 1;
    return &Ptes[Page];
}

VOID MiPtWrite(PMI_ADDRESS_SPACE Space, ULONG64 VirtualAddress, PMI_PTE Slot, ULONG TableFrame, MI_PTE Value)
{
    HOST_CHECK(Space == &MiSystem.SystemSpace && Slot == &Ptes[(VirtualAddress - SystemVa) >> PAGE_SHIFT]);
    HOST_CHECK(TableFrame == 1);
    *Slot = Value;
}

VOID MiArchTlbInvalidate(ULONG64 VirtualAddress, ULONG64 Count, BOOLEAN Global)
{
    HOST_CHECK(VirtualAddress == SystemVa && Count == PAGES && Global);
    Invalidations++;
}

static VOID CheckPages(BOOLEAN Writable)
{
    ULONG Page;

    for (Page = 0; Page < PAGES; Page++)
    {
        HOST_CHECK(MiArchPteIsValid(Ptes[Page]) && MiArchPteFrame(Ptes[Page]) == FIRST_FRAME + Page);
        HOST_CHECK(!!MiArchPteIsWritable(Ptes[Page]) == Writable);
    }
    HOST_CHECK(Ptes[PAGES] == 0);
}

int main(void)
{
    static const ULONG Rejected[] =
    {
        PAGE_READWRITE | PAGE_NOCACHE,
        PAGE_READWRITE | PAGE_WRITECOMBINE,
        PAGE_READWRITE | PAGE_GUARD,
        PAGE_WRITECOPY,
        PAGE_EXECUTE_WRITECOPY,
        0
    };
    static LONG ExecClean[1];
    ULONG Index, Page, Before;
    KIRQL OldIrql;
    MDL Mdl;

    MiSystem.Pfn.FirstFrame = FIRST_FRAME;
    MiSystem.Pfn.FrameCount = FIRST_FRAME + 8;
    MiSystem.Pfn.ExecClean = ExecClean;
    SystemVa = ROUND_TO_PAGES((ULONG_PTR)MmSystemRangeStart) + 16 * PAGE_SIZE;
    for (Page = 0; Page < PAGES; Page++)
        Ptes[Page] = MiArchPteMakeLeaf(FIRST_FRAME + Page, MI_PROT_READWRITE, MI_LEAF_GLOBAL | MI_LEAF_DIRTY);
    MmInitializeMdl(&Mdl, (PVOID)(ULONG_PTR)31, PAGE_SIZE);
    Mdl.MappedSystemVa = (PVOID)(ULONG_PTR)(SystemVa + 31);

    HOST_CHECK(MmProtectMdlSystemAddress(&Mdl, PAGE_READONLY) == STATUS_NOT_MAPPED_VIEW);
    CheckPages(TRUE);
    Mdl.MdlFlags |= MDL_MAPPED_TO_SYSTEM_VA;
    Mdl.MappedSystemVa = (PVOID)(ULONG_PTR)(0x10000 + 31);
    HOST_CHECK(MmProtectMdlSystemAddress(&Mdl, PAGE_READONLY) == STATUS_NOT_MAPPED_VIEW);
    Mdl.MappedSystemVa = (PVOID)(ULONG_PTR)(SystemVa + 31);

    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    for (Index = 0; Index < RTL_NUMBER_OF(Rejected); Index++)
    {
        HOST_CHECK(MmProtectMdlSystemAddress(&Mdl, PAGE_READONLY) == STATUS_SUCCESS);
        CheckPages(FALSE);
        Before = Invalidations;
        HOST_CHECK(MmProtectMdlSystemAddress(&Mdl, Rejected[Index]) == STATUS_INVALID_PAGE_PROTECTION);
        HOST_CHECK(KeGetCurrentIrql() == DISPATCH_LEVEL && Invalidations == Before);
        CheckPages(FALSE);
    }
    ExecClean[0] = 7;
    HOST_CHECK(MmProtectMdlSystemAddress(&Mdl, PAGE_READONLY) == STATUS_SUCCESS && ExecClean[0] == 7);
    HOST_CHECK(MmProtectMdlSystemAddress(&Mdl, PAGE_READWRITE) == STATUS_SUCCESS && ExecClean[0] == 4);
    CheckPages(TRUE);
    KeLowerIrql(OldIrql);
    return HOST_CHECK_DONE();
}
