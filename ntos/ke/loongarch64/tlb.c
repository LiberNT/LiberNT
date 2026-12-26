/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF
 * PURPOSE:     LoongArch64 translation-cache invalidation
 *
 * The INVTLB operation is a 5-bit immediate and takes operands in $rj/$rk
 * ([V1-4.2.4.7] Table 13, transcribed in internal/loongarch64/ke.h):
 *
 *   0x0  every entry, any ASID              KiLa64InvalidateAllTlb
 *   0x4  G=0 and ASID == $rj                KiLa64FlushCurrentAsidTlb
 *   0x6  G=1 or (ASID == $rj and VA == $rk) KeInvalidateTlbEntry
 *
 * Provenance: structural port of ntos/ke/riscv64/tlb.c; INVTLB opcode facts
 * only from the LoongArch Vol1 manual; no code copied.
 */

#include <ntoskrnl.h>
#include "la64ke.h"

VOID
NTAPI
KeFlushCurrentTb(VOID)
{
    /* Every entry of this core: all ASIDs, global mappings included (op 0x0).
     * This does not change PGDL/PGDH and does not synchronize another core. */
    KiLa64InvalidateAllTlb();
}

typedef struct _KI_LA64_TLB_SHOOTDOWN
{
    PVOID Address;
    ULONG Pages;
} KI_LA64_TLB_SHOOTDOWN, *PKI_LA64_TLB_SHOOTDOWN;

static
ULONG_PTR
NTAPI
KiLa64TlbFlushWorker(
    _In_ ULONG_PTR Argument)
{
    PKI_LA64_TLB_SHOOTDOWN Flush = (PKI_LA64_TLB_SHOOTDOWN)Argument;
    ULONG Index;
    ULONG_PTR Start = (ULONG_PTR)Flush->Address & ~(ULONG_PTR)(2 * PAGE_SIZE - 1);
    ULONG Pairs;

    if ((Flush->Pages == 0) || (Flush->Pages > FLUSH_MULTIPLE_MAXIMUM))
    {
        /* No range given, or too many single-page invalidations to be worth
         * it: drop everything on this core (op 0x0). */
        KiLa64InvalidateAllTlb();
    }
    else
    {
        Pairs = (Flush->Pages + (((ULONG_PTR)Flush->Address & PAGE_SIZE) != 0) + 1) / 2;
        for (Index = 0; Index < Pairs; Index++)
        {
            KeInvalidateTlbEntry((PVOID)(Start + (SIZE_T)Index * (2 * PAGE_SIZE)));
        }
    }
    return 0;
}

VOID
NTAPI
KiIpiSendTbFlush(
    KAFFINITY Targets,
    PVOID Address,
    ULONG Pages)
{
    KI_LA64_TLB_SHOOTDOWN Flush = {Address, Pages};

    KiLa64IpiCall(KiLa64TlbFlushWorker, (ULONG_PTR)&Flush, Targets, FALSE);
}

VOID NTAPI
KeFlushProcessTb(VOID)
{
    /* One ASID owns the process address space, and every context switch
     * enters a root through PGDL, so the whole machine must drop its
     * translation of it. Broadcast covers a core that is switching into the
     * process right now. */
    KiIpiSendTbFlush(KeActiveProcessors.Bitmap[0], NULL, 0);
}

VOID NTAPI
KeFlushEntireTb(
    _In_ BOOLEAN Invalid,
    _In_ BOOLEAN AllProcessors)
{
    UNREFERENCED_PARAMETER(Invalid);

    if (AllProcessors)
        KiIpiSendTbFlush(KeActiveProcessors.Bitmap[0], NULL, 0);
    else
        KeFlushCurrentTb();
}
