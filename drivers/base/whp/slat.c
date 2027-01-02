/*
 * PROJECT:     LiberNT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Build Intel EPT and AMD nested page tables from pinned RAM
 */

#include <ntifs.h>
#include "slat.h"

#define WHP_TABLE_TAG 'ThWL'
#define WHP_PTE_ADDRESS 0x000ffffffffff000ULL
#define WHP_NPT_NX (1ULL << 63)
#define WHP_EPT_WRITEBACK (6ULL << 3)

typedef struct
{
    LIST_ENTRY Links;
    ULONG64 *Entries;
    ULONG64 Physical;
} WHP_SLAT_TABLE;

static WHP_SLAT_TABLE *
WhpSlatAllocateTable(WHP_SLAT *Slat)
{
    PHYSICAL_ADDRESS Lowest = {0}, Boundary = {0}, Highest;
    WHP_SLAT_TABLE *Table;

    Highest.QuadPart = WHP_PTE_ADDRESS | (PAGE_SIZE - 1);
    Table = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Table), WHP_TABLE_TAG);
    if (!Table)
        return NULL;

    Table->Entries = MmAllocateContiguousMemorySpecifyCache(PAGE_SIZE, Lowest, Highest,
                                                           Boundary, MmCached);
    if (!Table->Entries)
    {
        ExFreePoolWithTag(Table, WHP_TABLE_TAG);
        return NULL;
    }

    RtlZeroMemory(Table->Entries, PAGE_SIZE);
    Table->Physical = MmGetPhysicalAddress(Table->Entries).QuadPart;
    ASSERT(!(Table->Physical & ~WHP_PTE_ADDRESS));
    InsertTailList(&Slat->Tables, &Table->Links);
    return Table;
}

NTSTATUS
WhpSlatInitialize(WHP_SLAT *Slat)
{
    INT Cpu[4];
    WHP_SLAT_TABLE *Root;

    ASSERT(!Slat->Root);
    __cpuid(Cpu, 0);
    if (Cpu[1] == 0x756e6547 && Cpu[3] == 0x49656e69 && Cpu[2] == 0x6c65746e)
        Slat->Intel = TRUE;
    else if (Cpu[1] == 0x68747541 && Cpu[3] == 0x69746e65 && Cpu[2] == 0x444d4163)
        Slat->Intel = FALSE;
    else
        return STATUS_NOT_SUPPORTED;

    InitializeListHead(&Slat->Tables);
    Root = WhpSlatAllocateTable(Slat);
    if (!Root)
        return STATUS_INSUFFICIENT_RESOURCES;
    Slat->Root = Root->Entries;
    Slat->RootPhysical = Root->Physical;
    return STATUS_SUCCESS;
}

VOID
WhpSlatDestroy(WHP_SLAT *Slat)
{
    if (!Slat->Root)
        return;
    while (!IsListEmpty(&Slat->Tables))
    {
        WHP_SLAT_TABLE *Table = CONTAINING_RECORD(RemoveHeadList(&Slat->Tables),
                                                 WHP_SLAT_TABLE, Links);
        MmFreeContiguousMemory(Table->Entries);
        ExFreePoolWithTag(Table, WHP_TABLE_TAG);
    }
    Slat->Root = NULL;
    Slat->RootPhysical = 0;
}

static ULONG64 *
WhpSlatFindLeaf(WHP_SLAT *Slat, ULONG64 Address, BOOLEAN Allocate)
{
    ULONG64 *Entries = Slat->Root;
    ULONG Shift;

    for (Shift = 39; Shift > PAGE_SHIFT; Shift -= 9)
    {
        ULONG64 *Entry = &Entries[(Address >> Shift) & 511];
        WHP_SLAT_TABLE *Table = NULL;

        if (*Entry)
        {
            PLIST_ENTRY Link;
            for (Link = Slat->Tables.Flink; Link != &Slat->Tables; Link = Link->Flink)
            {
                WHP_SLAT_TABLE *Candidate = CONTAINING_RECORD(Link, WHP_SLAT_TABLE, Links);
                if (Candidate->Physical == (*Entry & WHP_PTE_ADDRESS))
                {
                    Table = Candidate;
                    break;
                }
            }
            ASSERT(Table != NULL);
        }
        else if (Allocate)
        {
            Table = WhpSlatAllocateTable(Slat);
            if (Table)
                *Entry = Table->Physical | 7; /* EPT RWX or NPT present, write, user */
        }
        if (!Table)
            return NULL;
        Entries = Table->Entries;
    }
    return &Entries[(Address >> PAGE_SHIFT) & 511];
}

VOID
WhpSlatUnmap(WHP_SLAT *Slat, ULONG64 Address, ULONG Pages)
{
    ULONG Index;

    for (Index = 0; Index < Pages; Index++)
    {
        ULONG64 *Entry = WhpSlatFindLeaf(Slat, Address + (ULONG64)Index * PAGE_SIZE, FALSE);
        ASSERT(Entry != NULL && *Entry != 0);
        *Entry = 0;
    }
}

NTSTATUS
WhpSlatMap(WHP_SLAT *Slat, ULONG64 Address, PMDL Mdl, ULONG Flags)
{
    const PFN_NUMBER *Frames = MmGetMdlPfnArray(Mdl);
    ULONG Pages = MmGetMdlByteCount(Mdl) >> PAGE_SHIFT;
    ULONG64 Access;
    ULONG Index;
    NTSTATUS Status = STATUS_SUCCESS;

    ASSERT(Slat->Root && (Mdl->MdlFlags & MDL_PAGES_LOCKED));
    if (Slat->Intel)
    {
        Access = Flags | WHP_EPT_WRITEBACK;
    }
    else
    {
        Access = 5 | (Flags & WHP_GPA_WRITE); /* present, user, optional write */
        if (!(Flags & WHP_GPA_EXECUTE))
            Access |= WHP_NPT_NX;
    }

    for (Index = 0; Index < Pages; Index++)
    {
        ULONG64 *Entry;
        if (Frames[Index] > (WHP_PTE_ADDRESS >> PAGE_SHIFT))
        {
            Status = STATUS_INVALID_ADDRESS;
            break;
        }

        Entry = WhpSlatFindLeaf(Slat, Address + (ULONG64)Index * PAGE_SIZE, TRUE);
        if (!Entry || *Entry)
        {
            Status = Entry ? STATUS_CONFLICTING_ADDRESSES : STATUS_INSUFFICIENT_RESOURCES;
            break;
        }
        *Entry = ((ULONG64)Frames[Index] << PAGE_SHIFT) | Access;
    }
    if (!NT_SUCCESS(Status))
        WhpSlatUnmap(Slat, Address, Index);
    return Status;
}
