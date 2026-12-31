/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Reserved mapping failure, reuse and ownership of the MDL fields
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

#define MAPPING_TAG 'rMmK'

VOID KmtCheckReservedMapping(VOID);

VOID
KmtCheckReservedMapping(VOID)
{
    PHYSICAL_ADDRESS Zero = {0}, High;
    PMDL Mdl;
    PVOID Small, Large, Address, Previous;
    KIRQL OldIrql;
    ULONG Round;
    SHORT Flags;

    High.QuadPart = -1;
    Mdl = MmAllocatePagesForMdlEx(Zero, High, Zero, 2 * PAGE_SIZE, MmCached, MM_ALLOCATE_FULLY_REQUIRED);
    if (!ok(Mdl != NULL, "No locked pages\n"))
        return;

    KeRaiseIrql(APC_LEVEL, &OldIrql);
    Small = MmAllocateMappingAddress(PAGE_SIZE, MAPPING_TAG);
    Large = MmAllocateMappingAddress(PAGE_SIZE + 1, MAPPING_TAG);
    ok_irql(APC_LEVEL);
    KeLowerIrql(OldIrql);
    if (ok(Small && Large, "No system PTEs\n"))
    {
        ok_eq_ulongptr(BYTE_OFFSET(Small), 0);
        ok_eq_ulongptr(BYTE_OFFSET(Large), 0);
        Flags = Mdl->MdlFlags;
        Previous = Mdl->MappedSystemVa;
        for (Round = 0; Round < 2; Round++)
        {
            OldIrql = KeRaiseIrqlToDpcLevel();
            Address = MmMapLockedPagesWithReservedMapping(Small, MAPPING_TAG, Mdl, MmCached);
            ok_irql(DISPATCH_LEVEL);
            ok_eq_pointer(Address, NULL);
            if (Address)
                MmUnmapReservedMapping(Address, MAPPING_TAG, Mdl);
            ok_eq_uint(Mdl->MdlFlags, Flags);
            ok_eq_pointer(Mdl->MappedSystemVa, Previous);
            ok_eq_bool(MmIsAddressValid(Small), FALSE);
            ok_eq_bool(MmIsAddressValid(Large), FALSE);

            Address = MmMapLockedPagesWithReservedMapping(Large, MAPPING_TAG, Mdl, MmCached);
            ok_eq_pointer(Address, Large);
            if (Address)
            {
                ok_eq_uint(Mdl->MdlFlags, Flags | MDL_MAPPED_TO_SYSTEM_VA);
                ok_eq_pointer(Mdl->MappedSystemVa, Large);
                ok_eq_ulonglong(MmGetPhysicalAddress(Address).QuadPart >> PAGE_SHIFT, MmGetMdlPfnArray(Mdl)[0]);
                ok_eq_ulonglong(MmGetPhysicalAddress((PUCHAR)Address + PAGE_SIZE).QuadPart >> PAGE_SHIFT, MmGetMdlPfnArray(Mdl)[1]);
                if (!Round)
                    *((volatile UCHAR *)Address + PAGE_SIZE) = 0xa5;
                else
                    ok_eq_uint(*((volatile UCHAR *)Address + PAGE_SIZE), 0xa5);
                MmUnmapReservedMapping(Address, MAPPING_TAG, Mdl);
                ok_irql(DISPATCH_LEVEL);
                Previous = Address;
                ok_eq_uint(Mdl->MdlFlags, Flags);
                ok_eq_pointer(Mdl->MappedSystemVa, Previous);
                ok_eq_bool(MmIsAddressValid(Address), FALSE);
                ok_eq_bool(MmIsAddressValid((PUCHAR)Address + PAGE_SIZE), FALSE);
            }
            KeLowerIrql(OldIrql);
        }
    }

    KeRaiseIrql(APC_LEVEL, &OldIrql);
    if (Large)
        MmFreeMappingAddress(Large, MAPPING_TAG);
    if (Small)
        MmFreeMappingAddress(Small, MAPPING_TAG);
    ok_irql(APC_LEVEL);
    KeLowerIrql(OldIrql);
    MmFreePagesFromMdl(Mdl);
    ExFreePool(Mdl);
}
