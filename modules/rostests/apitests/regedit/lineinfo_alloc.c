/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Allocation tracking for the regedit LINE_INFO lifetime test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "lineinfo_alloc.h"

#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define LINEINFO_TRACK_RECORDS 512

typedef struct _LINEINFO_TRACK_RECORD
{
    void *Pointer;
    SIZE_T Size;
    BOOL Active;
    BOOL Name;
} LINEINFO_TRACK_RECORD;

static LINEINFO_TRACK_RECORD Records[LINEINFO_TRACK_RECORDS];
static UINT RecordCount;
static UINT AllocationCounts[2];
static UINT FreeCounts[2];
static UINT ActiveCounts[2];
static UINT InvalidFrees;
static UINT DoubleFrees;
static UINT WrongAllocatorFrees;
static UINT Overflows;

static LINEINFO_TRACK_RECORD *FindRecord(const void *Pointer)
{
    UINT i;

    for (i = 0; i < RecordCount; i++)
    {
        if (Records[i].Pointer == Pointer)
            return &Records[i];
    }

    return NULL;
}

static void TrackAllocation(void *Pointer, SIZE_T Size, BOOL Name)
{
    LINEINFO_TRACK_RECORD *Record;

    if (Pointer == NULL)
        return;

    Record = FindRecord(Pointer);
    if (Record == NULL)
    {
        if (RecordCount == LINEINFO_TRACK_RECORDS)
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
    Record->Name = Name;
    AllocationCounts[Name != FALSE]++;
    ActiveCounts[Name != FALSE]++;
}

static BOOL TrackFree(void *Pointer, BOOL Name)
{
    LINEINFO_TRACK_RECORD *Record;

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
    ActiveCounts[Record->Name != FALSE]--;

    if (Record->Name != Name)
    {
        WrongAllocatorFrees++;
        return FALSE;
    }

    FreeCounts[Name != FALSE]++;
    return TRUE;
}

LPVOID WINAPI LineinfoAllocHeapAlloc(HANDLE hHeap, DWORD dwFlags, SIZE_T dwBytes)
{
    LPVOID Pointer;

    Pointer = HeapAlloc(hHeap, dwFlags, dwBytes);
    TrackAllocation(Pointer, dwBytes, FALSE);
    return Pointer;
}

BOOL WINAPI LineinfoAllocHeapFree(HANDLE hHeap, DWORD dwFlags, LPVOID lpMem)
{
    if (!TrackFree(lpMem, FALSE))
        return TRUE;

    return HeapFree(hHeap, dwFlags, lpMem);
}

LPWSTR LineinfoAllocWcsdup(const WCHAR *String)
{
    SIZE_T Size;
    LPWSTR Copy;

    if (String == NULL)
        return NULL;

    Size = (wcslen(String) + 1) * sizeof(WCHAR);
    Copy = malloc(Size);
    if (Copy == NULL)
        return NULL;

    memcpy(Copy, String, Size);
    TrackAllocation(Copy, Size, TRUE);
    return Copy;
}

void LineinfoAllocFree(void *Memory)
{
    if (TrackFree(Memory, TRUE))
        free(Memory);
}

void LineinfoAllocReset(void)
{
    memset(Records, 0, sizeof(Records));
    RecordCount = 0;
    memset(AllocationCounts, 0, sizeof(AllocationCounts));
    memset(FreeCounts, 0, sizeof(FreeCounts));
    memset(ActiveCounts, 0, sizeof(ActiveCounts));
    InvalidFrees = 0;
    DoubleFrees = 0;
    WrongAllocatorFrees = 0;
    Overflows = 0;
}

UINT LineinfoAllocCount(BOOL Names)
{
    return AllocationCounts[Names != FALSE];
}

UINT LineinfoAllocFreeCount(BOOL Names)
{
    return FreeCounts[Names != FALSE];
}

UINT LineinfoAllocActiveCount(BOOL Names)
{
    return ActiveCounts[Names != FALSE];
}

UINT LineinfoAllocInvalidFrees(void)
{
    return InvalidFrees;
}

UINT LineinfoAllocDoubleFrees(void)
{
    return DoubleFrees;
}

UINT LineinfoAllocWrongAllocatorFrees(void)
{
    return WrongAllocatorFrees;
}

UINT LineinfoAllocOverflows(void)
{
    return Overflows;
}
