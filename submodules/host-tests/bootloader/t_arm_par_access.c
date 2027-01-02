/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The ARMv7 loader reads the PAR with an access every VMSAv7 core has (ARM ARM B3.15)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "bootloader/arch/arm/stubs.c"
#include <hostcheck.h>

#define PAGE_AT(n) (0x40000000UL + (n) * MM_PAGE_SIZE)

static ULONG Translated, Synchronized, Translations, WritablePages;

/* CP15 of a Cortex-A9 (Tegra 3), which has no Large Physical Address Extension: any other access is UNDEFINED there.
 * The PAR holds the result of the last ATS1CPW once an ISB follows it (ARM ARM B3.12.4). */
VOID HostWriteCp15(ULONG Crn, ULONG Op1, ULONG Crm, ULONG Op2, ULONG64 Value)
{
    HOST_CHECK_MSG(Crn == 7 && Op1 == 0 && Crm == 8 && Op2 == 1, "write of c%u, %u, c%u, %u", Crn, Op1, Crm, Op2);
    Translated = (ULONG)Value;
    Synchronized = 0;
    Translations++;
}

VOID __isb(unsigned int Type)
{
    HOST_CHECK(Type == _ARM_BARRIER_SY);
    Synchronized = Translations;
}

ULONG HostReadCp15(ULONG Crn, ULONG Op1, ULONG Crm, ULONG Op2)
{
    ULONG Page = (Translated - PAGE_AT(0)) / MM_PAGE_SIZE;

    HOST_CHECK_MSG(Crn == 7 && Op1 == 0 && Crm == 4 && Op2 == 0, "read of c%u, %u, c%u, %u", Crn, Op1, Crm, Op2);
    HOST_CHECK_MSG(Translations != 0 && Synchronized == Translations, "the PAR is read before the translation that fills it");
    return Page < 32 && (WritablePages & (1u << Page)) ? (Translated & ~(MM_PAGE_SIZE - 1)) | 0x400 : 0x0B;
}

int main(void)
{
    WritablePages = 0x6;
    HOST_CHECK(FwArmWritable(PAGE_AT(1)) && FwArmWritable(PAGE_AT(2) + 0xFFF));
    HOST_CHECK(!FwArmWritable(PAGE_AT(0)) && !FwArmWritable(PAGE_AT(3)));
    HOST_CHECK(Translations == 4);

    HOST_CHECK(FwArchMemoryUsable(PAGE_AT(1), 2 * MM_PAGE_SIZE));
    HOST_CHECK(!FwArchMemoryUsable(PAGE_AT(1), 2 * MM_PAGE_SIZE + 1));
    HOST_CHECK(!FwArchMemoryUsable(PAGE_AT(1) - 1, 2));
    Translations = 0;
    HOST_CHECK(!FwArchMemoryUsable(0xFFFFF000ULL, MM_PAGE_SIZE + 1) && Translations == 0);
    return HOST_CHECK_DONE();
}
