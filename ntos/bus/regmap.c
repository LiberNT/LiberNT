/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Mapped pages behind the memory operation regions of the firmware
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "bus.h"

#define REGISTER_PAGES 32

typedef struct _REGISTER_PAGE
{
    ULONGLONG Address, Used;
    PUCHAR Memory;
} REGISTER_PAGE;

static REGISTER_PAGE LbpRegisterPages[REGISTER_PAGES];
static ULONGLONG LbpRegisterUse;

/* Firmware reads the same few registers again and again, so the pages it used last stay mapped */
PUCHAR
LbpMapRegister(PHYSICAL_ADDRESS Address, ULONG Width)
{
    ULONG Offset = BYTE_OFFSET(Address.LowPart), I;
    REGISTER_PAGE *Page, *Oldest = LbpRegisterPages;
    PUCHAR Memory;

    PAGED_CODE();
    ASSERT(LbpAmlOwned());
    ASSERT(Width != 0);
    ASSERT(Width <= PAGE_SIZE - Offset);
    Address.QuadPart -= Offset;
    for (I = 0; I < REGISTER_PAGES; ++I)
    {
        Page = &LbpRegisterPages[I];
        if (Page->Memory && Page->Address == (ULONGLONG)Address.QuadPart)
        {
            Page->Used = ++LbpRegisterUse;
            return Page->Memory + Offset;
        }
        if (Page->Used < Oldest->Used)
            Oldest = Page;
    }
    Memory = MmMapIoSpace(Address, PAGE_SIZE, MmNonCached);
    if (!Memory)
        return NULL;
    if (Oldest->Memory)
        MmUnmapIoSpace(Oldest->Memory, PAGE_SIZE);
    Oldest->Memory = Memory;
    Oldest->Address = Address.QuadPart;
    Oldest->Used = ++LbpRegisterUse;
    return Memory + Offset;
}
