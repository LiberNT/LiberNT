/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Allocation tracking for the reg.exe query ownership test
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * The tracker shadows every malloc/calloc/realloc/free the production reg
 * sources perform while they are compiled into this test binary.  The
 * underlying calls forward to the real CRT functions, so pairing stays
 * correct no matter which side of the interposition boundary releases the
 * memory; the ledger only observes.
 */

#include "regalloc.h"

#include <stdlib.h>
#include <string.h>

#define REGTRACK_RECORDS 1024

typedef struct _REGTRACK_RECORD
{
    void *Pointer;
    SIZE_T Size;
    BOOL Active;
} REGTRACK_RECORD;

static REGTRACK_RECORD Records[REGTRACK_RECORDS];
static UINT RecordCount;
static UINT AllocationCount;
static UINT FreeCount;
static UINT ActiveCount;
static UINT InvalidFrees;
static UINT DoubleFrees;
static UINT Overflows;

static REGTRACK_RECORD *FindRecord(const void *Pointer)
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
    REGTRACK_RECORD *Record;

    if (Pointer == NULL)
        return;

    Record = FindRecord(Pointer);
    if (Record == NULL)
    {
        if (RecordCount == REGTRACK_RECORDS)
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
    REGTRACK_RECORD *Record;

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

void *RegTrackMalloc(SIZE_T Size)
{
    void *Pointer = malloc(Size);
    TrackAllocation(Pointer, Size);
    return Pointer;
}

void *RegTrackCalloc(SIZE_T Count, SIZE_T Size)
{
    void *Pointer = calloc(Count, Size);
    TrackAllocation(Pointer, Count * Size);
    return Pointer;
}

void *RegTrackRealloc(void *Memory, SIZE_T Size)
{
    void *Pointer;

    if (Memory == NULL)
    {
        Pointer = realloc(NULL, Size);
        TrackAllocation(Pointer, Size);
        return Pointer;
    }

    Pointer = realloc(Memory, Size);
    if (Pointer == NULL)
    {
        /* The original block stays allocated and owned by the caller. */
        return NULL;
    }

    if (Pointer == Memory)
    {
        REGTRACK_RECORD *Record = FindRecord(Pointer);
        if (Record != NULL && Record->Active)
            Record->Size = Size;
        return Pointer;
    }

    /* The block moved: the old address is released by realloc itself. */
    TrackFree(Memory);
    TrackAllocation(Pointer, Size);
    return Pointer;
}

void RegTrackFree(void *Memory)
{
    if (TrackFree(Memory))
        free(Memory);
}

void RegTrackReset(void)
{
    memset(Records, 0, sizeof(Records));
    RecordCount = 0;
    AllocationCount = 0;
    FreeCount = 0;
    ActiveCount = 0;
    InvalidFrees = 0;
    DoubleFrees = 0;
    Overflows = 0;
}

UINT RegTrackCount(void)
{
    return AllocationCount;
}

UINT RegTrackFreeCount(void)
{
    return FreeCount;
}

UINT RegTrackActiveCount(void)
{
    return ActiveCount;
}

UINT RegTrackInvalidFrees(void)
{
    return InvalidFrees;
}

UINT RegTrackDoubleFrees(void)
{
    return DoubleFrees;
}

UINT RegTrackOverflows(void)
{
    return Overflows;
}
