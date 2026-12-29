/*
 * PROJECT:     LiberNT NT Virtual Memory Subsystem
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Construct the LoongArch64 kernel root before enabling its translations
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define MI_LA_VA_BITS 48
#define MI_LA_BOOT_SHARED_DATA 0xFFFFF78000000000ULL
#define MI_LA_KERNEL_BASE (~0ULL << (MI_LA_VA_BITS - 1))
#define MI_LA_PAGE_LIMIT (1ULL << (MI_LA_VA_BITS - 1 - PAGE_SHIFT))
#define MI_LA_TABLE_BITS (PAGE_SHIFT - 3)
#define MI_LA_INDEX_MASK ((1ULL << MI_LA_TABLE_BITS) - 1)
#define MI_LA_LEVEL_SHIFT(Level) (PAGE_SHIFT + (Level) * MI_LA_TABLE_BITS)
#define MI_LA_PWCL_FIELD(Level) ((MI_LA_LEVEL_SHIFT(Level) | (MI_LA_TABLE_BITS << 5)) << (10 * (Level)))
#define MI_LA_PWCL (MI_LA_PWCL_FIELD(0) | MI_LA_PWCL_FIELD(1) | MI_LA_PWCL_FIELD(2))
#define MI_LA_PWCH (MI_LA_LEVEL_SHIFT(3) | (MI_LA_TABLE_BITS << 6))

#define MI_LA_VALID  (1ULL << 0)
#define MI_LA_DIRTY  (1ULL << 1)
#define MI_LA_CACHED (1ULL << 4)
#define MI_LA_NX     (1ULL << 62)

C_ASSERT(PAGE_SHIFT == 12);
C_ASSERT(MI_LA_LEVEL_SHIFT(4) == MI_LA_VA_BITS);

typedef struct _MI_LA_BOOT_MAP
{
    ULONG64 *Root;
    SIZE_T Used;
    SIZE_T Capacity;
} MI_LA_BOOT_MAP;

static inline BOOLEAN
MiLaBootInitialize(MI_LA_BOOT_MAP *Map, PVOID Root, SIZE_T Capacity)
{
    ASSERT(Map != NULL);
    if (!Root || ((ULONG_PTR)Root & (PAGE_SIZE - 1)) || !Capacity ||
        Capacity > ((~(ULONG_PTR)0 - (ULONG_PTR)Root) >> PAGE_SHIFT))
    {
        return FALSE;
    }

    memset(Root, 0, PAGE_SIZE);
    Map->Root = Root;
    Map->Used = 1;
    Map->Capacity = Capacity;
    return TRUE;
}

static inline ULONG64 *
MiLaBootWalk(MI_LA_BOOT_MAP *Map, ULONG64 Page, BOOLEAN Create)
{
    ULONG64 Address, *Table, *Entry;
    ULONG Level;

    ASSERT(Map != NULL);
    ASSERT(Map->Root != NULL);
    ASSERT(Map->Used <= Map->Capacity);
    if (Page >= MI_LA_PAGE_LIMIT)
        return NULL;

    Address = MI_LA_KERNEL_BASE | (Page << PAGE_SHIFT);
    Table = Map->Root;
    for (Level = 3; Level; --Level)
    {
        Entry = &Table[(Address >> MI_LA_LEVEL_SHIFT(Level)) & MI_LA_INDEX_MASK];
        if (!*Entry)
        {
            if (!Create || Level > Map->Capacity - Map->Used)
                return NULL;

            Table = Map->Root + Map->Used * (PAGE_SIZE / sizeof(*Table));
            ++Map->Used;
            memset(Table, 0, PAGE_SIZE);
            *Entry = (ULONG_PTR)Table;
        }
        else
        {
            ASSERT(!(*Entry & (PAGE_SIZE - 1)));
            ASSERT(*Entry > (ULONG_PTR)Map->Root);
            ASSERT(((*Entry - (ULONG_PTR)Map->Root) >> PAGE_SHIFT) < Map->Used);
            Table = (ULONG64 *)(ULONG_PTR)*Entry;
        }
    }

    return &Table[Page & MI_LA_INDEX_MASK];
}

static inline ULONG64 *
MiLaBootSlot(MI_LA_BOOT_MAP *Map, ULONG64 Page)
{
    return MiLaBootWalk(Map, Page, FALSE);
}

static inline BOOLEAN
MiLaBootMapAlias(MI_LA_BOOT_MAP *Map, ULONG64 Page, ULONG64 Frame, ULONG64 Flags)
{
    ULONG64 *Slot, Value;

    if (Frame >= MI_LA_PAGE_LIMIT || !(Flags & MI_LA_VALID) ||
        (Flags & ~(MI_LA_VALID | MI_LA_CACHED | MI_LA_DIRTY | MI_LA_NX)))
        return FALSE;

    Slot = MiLaBootWalk(Map, Page, TRUE);
    if (!Slot)
        return FALSE;

    Value = (Frame << PAGE_SHIFT) | Flags;
    if (*Slot && *Slot != Value)
        return FALSE;
    *Slot = Value;
    return TRUE;
}

static inline BOOLEAN
MiLaBootMapPage(MI_LA_BOOT_MAP *Map, ULONG64 Page, ULONG64 Flags)
{
    return MiLaBootMapAlias(Map, Page, Page, Flags);
}

typedef struct _MI_LA_MEMORY_PLAN
{
    ULONG First;
    ULONG End;
    ULONG FreePages;
    ULONG LargestBase;
    ULONG LargestCount;
} MI_LA_MEMORY_PLAN;

static inline BOOLEAN
MiLaIncludeRun(MI_LA_MEMORY_PLAN *Plan, ULONG64 Base, ULONG64 Count, BOOLEAN Free)
{
    ASSERT(Plan != NULL);
    if (!Count || Base < Plan->End || Base >= MAXULONG || Count > MAXULONG - Base)
        return FALSE;

    if (!Plan->End)
        Plan->First = (ULONG)Base;
    Plan->End = (ULONG)(Base + Count);
    if (Free)
    {
        if (!Base)
        {
            ++Base;
            --Count;
        }
        Plan->FreePages += (ULONG)Count;
        if (Count > Plan->LargestCount)
        {
            Plan->LargestCount = (ULONG)Count;
            Plan->LargestBase = (ULONG)Base;
        }
    }

    ASSERT(Plan->FreePages >= Plan->LargestCount);
    ASSERT(Plan->FreePages <= Plan->End - Plan->First);
    return TRUE;
}

static inline BOOLEAN
MiLaPlanStorage(const MI_LA_MEMORY_PLAN *Plan,
                ULONG EntryBytes,
                PULONG First,
                PULONG Pages,
                PULONG BitmapPages)
{
    ULONG64 Frames, Storage, Bitmap;

    ASSERT(Plan != NULL);
    ASSERT(First != NULL);
    ASSERT(Pages != NULL);
    ASSERT(BitmapPages != NULL);
    ASSERT(Plan->End >= Plan->First);
    ASSERT(EntryBytes != 0);

    Frames = Plan->End - Plan->First;
    Storage = (Frames * EntryBytes + PAGE_SIZE - 1) >> PAGE_SHIFT;
    Bitmap = (Frames + PAGE_SIZE * 8 - 1) >> (PAGE_SHIFT + 3);
    if (Storage + Bitmap > Plan->LargestCount || Storage + Bitmap >= Plan->FreePages)
        return FALSE;

    *Pages = (ULONG)Storage;
    *BitmapPages = (ULONG)Bitmap;
    *First = Plan->LargestBase + Plan->LargestCount - *Pages - *BitmapPages;
    ASSERT(*First >= Plan->LargestBase);
    ASSERT(*First + *Pages + *BitmapPages <= Plan->End);
    return TRUE;
}
