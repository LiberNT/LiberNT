/*
 * PROJECT:     LiberNT package reader
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Memory of the package reader
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "appxpackage_p.h"

#define POOL_CHUNK_SIZE (64 * 1024 - 64)
#define POOL_HEADER_SIZE ((sizeof(APPX_POOL_CHUNK) + 15) & ~(SIZE_T)15)

PVOID
AppxAllocate(
    _In_ SIZE_T Size)
{
    return HeapAlloc(GetProcessHeap(), 0, Size);
}

VOID
AppxFree(
    _In_opt_ PVOID Memory)
{
    if (Memory)
        HeapFree(GetProcessHeap(), 0, Memory);
}

PVOID
AppxPoolAllocate(
    _Inout_ PAPPX_POOL Pool,
    _In_ SIZE_T Size)
{
    PAPPX_POOL_CHUNK Chunk = Pool->Chunks;
    SIZE_T ChunkSize;

    if (Size > MAXLONG)
        return NULL;
    Size = (Size + 15) & ~(SIZE_T)15;
    if (!Chunk || Chunk->Size - Chunk->Used < Size)
    {
        ChunkSize = max(POOL_CHUNK_SIZE, POOL_HEADER_SIZE + Size);
        Chunk = AppxAllocate(ChunkSize);
        if (!Chunk)
            return NULL;
        Chunk->Next = Pool->Chunks;
        Chunk->Used = POOL_HEADER_SIZE;
        Chunk->Size = ChunkSize;
        Pool->Chunks = Chunk;
    }
    Chunk->Used += Size;
    assert(Chunk->Used <= Chunk->Size);
    return (PBYTE)Chunk + Chunk->Used - Size;
}

PVOID
AppxPoolCopy(
    _Inout_ PAPPX_POOL Pool,
    _In_reads_bytes_(Size) const VOID *Data,
    _In_ SIZE_T Size)
{
    PVOID Copy = AppxPoolAllocate(Pool, Size);

    if (Copy && Size)
        CopyMemory(Copy, Data, Size);
    return Copy;
}

PWSTR
AppxPoolString(
    _Inout_ PAPPX_POOL Pool,
    _In_reads_(Length) PCWSTR Text,
    _In_ SIZE_T Length)
{
    PWSTR Copy = AppxPoolAllocate(Pool, (Length + 1) * sizeof(WCHAR));

    if (Copy)
    {
        CopyMemory(Copy, Text, Length * sizeof(WCHAR));
        Copy[Length] = UNICODE_NULL;
    }
    return Copy;
}

VOID
AppxPoolFree(
    _Inout_ PAPPX_POOL Pool)
{
    PAPPX_POOL_CHUNK Chunk;

    while ((Chunk = Pool->Chunks) != NULL)
    {
        Pool->Chunks = Chunk->Next;
        AppxFree(Chunk);
    }
}

PVOID
AppxArrayAdd(
    _Inout_ PAPPX_ARRAY Array,
    _In_ SIZE_T ItemSize)
{
    ULONG Capacity;
    PVOID Data, Item;

    if (Array->Count == Array->Capacity)
    {
        Capacity = Array->Capacity ? Array->Capacity * 2 : 16;
        if (Capacity > MAXLONG / ItemSize)
            return NULL;
        Data = Array->Data ? HeapReAlloc(GetProcessHeap(), 0, Array->Data, Capacity * ItemSize) : AppxAllocate(Capacity * ItemSize);
        if (!Data)
            return NULL;
        Array->Data = Data;
        Array->Capacity = Capacity;
    }
    assert(Array->Count < Array->Capacity);
    Item = (PBYTE)Array->Data + Array->Count++ * ItemSize;
    ZeroMemory(Item, ItemSize);
    return Item;
}

static
VOID
SwapItems(
    _Inout_updates_bytes_(Size) PBYTE First,
    _Inout_updates_bytes_(Size) PBYTE Second,
    _In_ SIZE_T Size)
{
    BYTE Byte;

    while (Size--)
    {
        Byte = First[Size];
        First[Size] = Second[Size];
        Second[Size] = Byte;
    }
}

static
VOID
SiftDown(
    _Inout_ PBYTE Data,
    _In_ SIZE_T Root,
    _In_ SIZE_T Count,
    _In_ SIZE_T Size,
    _In_ PAPPX_COMPARE Compare)
{
    SIZE_T Child;

    while ((Child = Root * 2 + 1) < Count)
    {
        if (Child + 1 < Count && Compare(Data + Child * Size, Data + (Child + 1) * Size) < 0)
            Child++;
        if (Compare(Data + Root * Size, Data + Child * Size) >= 0)
            return;
        SwapItems(Data + Root * Size, Data + Child * Size, Size);
        Root = Child;
    }
}

/* A heap sort, since a hostile file can give qsort the order that makes it quadratic */
VOID
AppxSort(
    _Inout_ PVOID Data,
    _In_ SIZE_T Count,
    _In_ SIZE_T Size,
    _In_ PAPPX_COMPARE Compare)
{
    SIZE_T Index;

    for (Index = Count / 2; Index-- > 0;)
        SiftDown(Data, Index, Count, Size, Compare);
    for (Index = Count; Index-- > 1;)
    {
        SwapItems(Data, (PBYTE)Data + Index * Size, Size);
        SiftDown(Data, 0, Index, Size, Compare);
    }
}

VOID
AppxArrayFree(
    _Inout_ PAPPX_ARRAY Array)
{
    AppxFree(Array->Data);
    ZeroMemory(Array, sizeof(*Array));
}
