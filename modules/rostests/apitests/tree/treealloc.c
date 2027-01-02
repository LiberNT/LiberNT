/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Allocation tracking for the tree.com ownership test
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * The tracker shadows every HeapAlloc/HeapFree the production tree.c performs
 * while it is compiled into this test binary.  The underlying calls forward to
 * the real heap functions, so pairing stays correct no matter which side of
 * the interposition boundary frees the memory; the ledger only observes.
 */

#include "treealloc.h"

#include <string.h>

#define TREETRACK_RECORDS 1024

typedef struct _TREETRACK_RECORD
{
    void *Pointer;
    SIZE_T Size;
    BOOL Active;
} TREETRACK_RECORD;

static TREETRACK_RECORD Records[TREETRACK_RECORDS];
static UINT RecordCount;
static UINT AllocationCount;
static UINT AllocationCalls;
static UINT FailOrdinal;
static UINT FreeCount;
static UINT ActiveCount;
static UINT InvalidFrees;
static UINT DoubleFrees;
static UINT Overflows;

static TREETRACK_RECORD *FindRecord(const void *Pointer)
{
    UINT i;

    for (i = 0; i < RecordCount; i++)
    {
        if (Records[i].Pointer == Pointer)
            return &Records[i];
    }

    return NULL;
}

static void TrackAllocation(void *Pointer, SIZE_T Size)
{
    TREETRACK_RECORD *Record;

    if (Pointer == NULL)
        return;

    Record = FindRecord(Pointer);
    if (Record == NULL)
    {
        if (RecordCount == TREETRACK_RECORDS)
        {
            Overflows++;
            return;
        }

        Record = &Records[RecordCount++];
    }
    else if (Record->Active)
    {
        InvalidFrees++;
    }

    Record->Pointer = Pointer;
    Record->Size = Size;
    Record->Active = TRUE;
    AllocationCount++;
    ActiveCount++;
}

static BOOL TrackFree(void *Pointer)
{
    TREETRACK_RECORD *Record;

    if (Pointer == NULL)
        return TRUE;

    Record = FindRecord(Pointer);
    if (Record == NULL)
    {
        InvalidFrees++;
        return FALSE;
    }

    if (!Record->Active)
    {
        DoubleFrees++;
        return FALSE;
    }

    Record->Active = FALSE;
    ActiveCount--;
    FreeCount++;
    return TRUE;
}

LPVOID WINAPI TreeTrackHeapAlloc(HANDLE hHeap, DWORD dwFlags, SIZE_T dwBytes)
{
    LPVOID Pointer;

    /* Count every attempt, not only the successful ones, so the failure
       ordinal aims at the same allocation no matter what ran before it. */
    AllocationCalls++;
    if (FailOrdinal != 0 && AllocationCalls == FailOrdinal)
        return NULL;

    Pointer = HeapAlloc(hHeap, dwFlags, dwBytes);
    TrackAllocation(Pointer, dwBytes);
    return Pointer;
}

BOOL WINAPI TreeTrackHeapFree(HANDLE hHeap, DWORD dwFlags, LPVOID lpMem)
{
    if (!TrackFree(lpMem))
        return TRUE;

    return HeapFree(hHeap, dwFlags, lpMem);
}

void TreeTrackReset(void)
{
    memset(Records, 0, sizeof(Records));
    RecordCount = 0;
    AllocationCount = 0;
    AllocationCalls = 0;
    FailOrdinal = 0;
    FreeCount = 0;
    ActiveCount = 0;
    InvalidFrees = 0;
    DoubleFrees = 0;
    Overflows = 0;
}

void TreeTrackFailAllocation(UINT Ordinal)
{
    FailOrdinal = Ordinal;
}

UINT TreeTrackCount(void)
{
    return AllocationCount;
}

UINT TreeTrackFreeCount(void)
{
    return FreeCount;
}

UINT TreeTrackActiveCount(void)
{
    return ActiveCount;
}

UINT TreeTrackInvalidFrees(void)
{
    return InvalidFrees;
}

UINT TreeTrackDoubleFrees(void)
{
    return DoubleFrees;
}

UINT TreeTrackOverflows(void)
{
    return Overflows;
}
