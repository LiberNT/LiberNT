/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The bucket locks of two registry keys are given back in the reverse of the order they were taken in
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>

#define TAKE 0x100
static ULONG Steps[8], StepCount;

static VOID Note(ULONG Step)
{
    if (StepCount < RTL_NUMBER_OF(Steps))
        Steps[StepCount] = Step;
    StepCount++;
}

/* The real helpers, with each bucket noted as it is taken or given back */
#define CmpAcquireKcbLockExclusiveByIndex(Index) (Note(TAKE | (Index)), CmpAcquireKcbLockExclusiveByIndex(Index))
#define CmpReleaseKcbLockByIndex(Index) (Note(Index), CmpReleaseKcbLockByIndex(Index))

#include "ntos/config/cmkeycache.c"
#include <hostrt.h>

#define BUCKETS 8
ULONG CmpHashTableSize = BUCKETS;
static CM_KEY_HASH_TABLE_ENTRY Table[BUCKETS];

static ULONG KeyOfBucket(ULONG Bucket, ULONG After)
{
    ULONG Key = After + 1;

    while (GET_HASH_INDEX(Key) != Bucket)
        Key++;
    return Key;
}

static VOID CheckPair(ULONG First, ULONG Second)
{
    ULONG A = GET_HASH_INDEX(First), B = GET_HASH_INDEX(Second);
    ULONG Low = A < B ? A : B, High = A < B ? B : A, Index;

    StepCount = 0;
    CmpAcquireTwoKcbLocksExclusiveByKey(First, Second);
    CmpReleaseTwoKcbLockByKey(First, Second);
    if (A == B)
    {
        HOST_CHECK(StepCount == 2 && Steps[0] == (TAKE | A) && Steps[1] == A);
    }
    else
    {
        HOST_CHECK(StepCount == 4 && Steps[0] == (TAKE | Low) && Steps[1] == (TAKE | High) && Steps[2] == High &&
                   Steps[3] == Low);
    }
    for (Index = 0; Index < BUCKETS; Index++)
        HOST_CHECK(Table[Index].Lock.Value == 0 && Table[Index].Owner == NULL);
}

int main(void)
{
    ULONG Low, High, Other;

    CmpCacheTable = Table;
    Low = KeyOfBucket(2, 0);
    High = KeyOfBucket(5, 0);
    Other = KeyOfBucket(2, Low);

    CheckPair(Low, High);
    CheckPair(High, Low);
    CheckPair(Low, Low);
    CheckPair(Low, Other);
    return HOST_CHECK_DONE();
}
