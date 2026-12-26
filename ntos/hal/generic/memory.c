/*
 * PROJECT:     LiberNT HAL
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Reserve boot processor memory in the loader map before NVS takes ownership
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <mm/env/km/mikm.h>

extern BOOLEAN MiPoolReady;

CODE_SEG("INIT")
ULONG64
NTAPI
HalpAllocPhysicalMemory(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock,
    _In_ ULONG64 MaxAddress,
    _In_ PFN_NUMBER PageCount,
    _In_ BOOLEAN Aligned)
{
    PLIST_ENTRY Head, Link;
    ULONG64 Last = MaxAddress >> PAGE_SHIFT;
    PFN_NUMBER Mask = Aligned ? (MM_ALLOCATION_GRANULARITY - 1) >> PAGE_SHIFT : 0;

    ASSERT(LoaderBlock != NULL);
    ASSERT(!MiPoolReady);
    if (!PageCount || MiPoolReady || MaxAddress < PAGE_SIZE - 1)
        return 0;
    if ((MaxAddress & (PAGE_SIZE - 1)) != PAGE_SIZE - 1)
        --Last;

    Head = &LoaderBlock->MemoryDescriptorListHead;
    for (Link = Head->Flink; Link != Head; Link = Link->Flink)
    {
        PMEMORY_ALLOCATION_DESCRIPTOR Free, Reserved, Tail;
        PFN_NUMBER First, Prefix, Suffix;
        ULONG Extra;

        Free = CONTAINING_RECORD(Link, MEMORY_ALLOCATION_DESCRIPTOR, ListEntry);
        if (Free->MemoryType != LoaderFree || Free->PageCount < PageCount ||
            Free->BasePage > (PFN_NUMBER)-1 - Free->PageCount)
            continue;

        First = max(Free->BasePage, 1);
        if (First > (PFN_NUMBER)-1 - Mask)
            continue;
        First = (First + Mask) & ~Mask;
        Prefix = First - Free->BasePage;
        if (Prefix > Free->PageCount - PageCount || First > Last || PageCount - 1 > Last - First)
            continue;

        Suffix = Free->PageCount - Prefix - PageCount;
        Extra = (Prefix != 0) + (Suffix != 0);
        Reserved = Extra ? MiKmAllocate(Extra * sizeof(*Reserved)) : Free;
        if (!Reserved)
            return 0;

        if (Prefix)
        {
            Free->PageCount = Prefix;
            InsertHeadList(&Free->ListEntry, &Reserved->ListEntry);
        }
        else if (Suffix)
        {
            Free->BasePage = First + PageCount;
            Free->PageCount = Suffix;
            InsertTailList(&Free->ListEntry, &Reserved->ListEntry);
        }
        Reserved->BasePage = First;
        Reserved->PageCount = PageCount;
        Reserved->MemoryType = LoaderMemoryData;
        if (Prefix && Suffix)
        {
            Tail = Reserved + 1;
            Tail->BasePage = First + PageCount;
            Tail->PageCount = Suffix;
            Tail->MemoryType = LoaderFree;
            InsertHeadList(&Reserved->ListEntry, &Tail->ListEntry);
        }
        ASSERT(Reserved->ListEntry.Blink->Flink == &Reserved->ListEntry);
        ASSERT(Reserved->ListEntry.Flink->Blink == &Reserved->ListEntry);
        ASSERT((First & Mask) == 0);
        return (ULONG64)First << PAGE_SHIFT;
    }
    return 0;
}
