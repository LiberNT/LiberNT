/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Rejected MDL protections leave both system PTEs read-only
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntmappingshim.h"
#include "ntprotectshim.h"

#define MI_IS_SYSTEM_VA(Address) ((ULONG_PTR)(Address) >= MiSystem.SystemSpace.LowestVa)
#include "protectmdl.inc"

VOID
CheckMdlProtection(PMDL Mdl)
{
    static const ULONG Rejected[] =
    {
        PAGE_READWRITE | PAGE_NOCACHE,
        PAGE_READWRITE | PAGE_WRITECOMBINE,
        PAGE_READWRITE | PAGE_GUARD,
        PAGE_WRITECOPY,
        PAGE_EXECUTE_WRITECOPY
    };
    ULONG Index, Page;
    ULONG64 Physical;
    MI_PTE Leaf;
    KIRQL OldIrql;
    ULONG_PTR Base = (ULONG_PTR)PAGE_ALIGN(Mdl->MappedSystemVa);

    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    for (Index = 0; Index < RTL_NUMBER_OF(Rejected); Index++)
    {
        CHECK(MmProtectMdlSystemAddress(Mdl, PAGE_READONLY) == STATUS_SUCCESS);
        CHECK(MmProtectMdlSystemAddress(Mdl, Rejected[Index]) == STATUS_INVALID_PAGE_PROTECTION);
        CHECK(KeGetCurrentIrql() == DISPATCH_LEVEL);
        for (Page = 0; Page < 2; Page++)
        {
            CHECK(MiPtTranslate(&MiSystem.SystemSpace, Base + Page * PAGE_SIZE, &Physical, &Leaf));
            CHECK(!MiArchPteIsWritable(Leaf));
            CHECK((Physical >> PAGE_SHIFT) == MmGetMdlPfnArray(Mdl)[Page]);
        }
    }
    CHECK(MmProtectMdlSystemAddress(Mdl, PAGE_READWRITE) == STATUS_SUCCESS);
    KeLowerIrql(OldIrql);
}
