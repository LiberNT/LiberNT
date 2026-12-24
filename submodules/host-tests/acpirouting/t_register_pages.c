/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Registers of the firmware that share a page are mapped once, and only so many pages stay mapped
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/bus/regmap.c"
#include <hostrt.h>

static struct { ULONGLONG Address; BOOLEAN Mapped; } Pages[256];
static ULONG Maps, Open;
static BOOLEAN Fail;

BOOLEAN LbpAmlOwned(VOID) { return TRUE; }

PVOID NTAPI
MmMapIoSpace(PHYSICAL_ADDRESS Address, SIZE_T Size, MEMORY_CACHING_TYPE Type)
{
    HOST_CHECK(Size == PAGE_SIZE && Type == MmNonCached && !(Address.LowPart & (PAGE_SIZE - 1)));
    if (Fail)
        return NULL;
    Pages[Maps].Address = Address.QuadPart;
    Pages[Maps].Mapped = TRUE;
    Open++;
    return (PVOID)((ULONG_PTR)(++Maps) << 20);
}

VOID NTAPI
MmUnmapIoSpace(PVOID Memory, SIZE_T Size)
{
    ULONG Index = (ULONG)((ULONG_PTR)Memory >> 20) - 1;

    HOST_CHECK(Size == PAGE_SIZE && Index < Maps && Pages[Index].Mapped);
    Pages[Index].Mapped = FALSE;
    Open--;
}

/* The register is behind the address that comes back, and its page is still mapped */
static BOOLEAN
Reaches(ULONGLONG Address, ULONG Width)
{
    PHYSICAL_ADDRESS Physical = {.QuadPart = (LONGLONG)Address};
    ULONG_PTR Memory = (ULONG_PTR)LbpMapRegister(Physical, Width);
    ULONG Index = (ULONG)(Memory >> 20) - 1;

    return Memory && Index < Maps && Pages[Index].Mapped && Pages[Index].Address + (Memory & 0xFFFFF) == Address;
}

int main(void)
{
    ULONG I;

    for (I = 0; I < 1000; I++)
        HOST_CHECK(Reaches(0xFED40000 + (I & 0x3FF) * 4, 4));
    HOST_CHECK(Maps == 1 && Open == 1);
    HOST_CHECK(Reaches(0xFED40FFF, 1) && Maps == 1);
    HOST_CHECK(Reaches(0xFED41000, 8) && Maps == 2);
    /* The same low half further up is another page */
    HOST_CHECK(Reaches(0x4FED40010, 4) && Maps == 3);
    HOST_CHECK(Reaches(0, 1) && Maps == 4);

    for (I = 4; I < REGISTER_PAGES; I++)
        HOST_CHECK(Reaches(0x100000 + I * PAGE_SIZE, 4));
    HOST_CHECK(Maps == REGISTER_PAGES && Open == REGISTER_PAGES);
    /* A page more takes the place of the one unused for the longest time */
    HOST_CHECK(Reaches(0xFED40000, 4) && Maps == REGISTER_PAGES);
    HOST_CHECK(Reaches(0x900000, 4) && Maps == REGISTER_PAGES + 1 && Open == REGISTER_PAGES);
    HOST_CHECK(Reaches(0xFED40000, 4) && Maps == REGISTER_PAGES + 1);
    HOST_CHECK(!Pages[1].Mapped);
    /* Without a mapping the pages at hand stay */
    Fail = TRUE;
    HOST_CHECK(!Reaches(0xA00000, 4) && Open == REGISTER_PAGES);
    HOST_CHECK(Reaches(0x900000, 4) && Reaches(0x4FED40010, 4));
    Fail = FALSE;
    HOST_CHECK(Reaches(0xA00000, 4) && Open == REGISTER_PAGES && Maps == REGISTER_PAGES + 2);
    for (I = 0; I < 100; I++)
        HOST_CHECK(Reaches(0x2000000 + (I % 40) * PAGE_SIZE, 2) && Open == REGISTER_PAGES);
    return HOST_CHECK_DONE();
}
