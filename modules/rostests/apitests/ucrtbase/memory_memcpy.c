/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test plain memory copying
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <string.h>
#include "memory_copy_testlib.h"

typedef void *(__cdecl *PFN_MEMCPY)(void *, const void *, size_t);

#define MC_BUFFER_SIZE 2100
#define MC_GUARD_SIZE 32

static unsigned char Source[MC_BUFFER_SIZE];
static unsigned char Destination[MC_BUFFER_SIZE];
static unsigned char Expected[MC_BUFFER_SIZE];

START_TEST(memory_memcpy)
{
    HMODULE Ucrtbase = GetModuleHandleA("ucrtbase.dll");
    PFN_MEMCPY Memcpy;
    static const size_t Counts[] =
    {
        0, 1, 2, 3, 4, 5, 7, 8, 9, 15, 16, 17,
        31, 32, 33, 63, 64, 65, 127, 128, 129,
        255, 256, 257, 511, 512, 513, 1024, 2048
    };
    size_t CountIndex;
    size_t DestinationOffset;
    size_t SourceOffset;

    ok(Ucrtbase != NULL, "ucrtbase.dll is not loaded\n");
    if (Ucrtbase == NULL)
        return;

    Memcpy = (PFN_MEMCPY)GetProcAddress(Ucrtbase, "memcpy");
    ok(Memcpy != NULL, "memcpy is not exported\n");
    if (Memcpy == NULL)
        return;

    for (CountIndex = 0; CountIndex < ARRAY_SIZE(Counts); ++CountIndex)
    {
        size_t Count = Counts[CountIndex];

        for (DestinationOffset = 0; DestinationOffset < 4; ++DestinationOffset)
        {
            for (SourceOffset = 0; SourceOffset < 4; ++SourceOffset)
            {
                void *Result;
                int CopyOk;
                int GuardOk;
                int SourceOk;

                McFillPattern(Source, MC_BUFFER_SIZE, (unsigned int)(CountIndex + 1));
                McFillPattern(Expected, MC_BUFFER_SIZE, (unsigned int)(CountIndex + 1));
                McFillByte(Destination, MC_BUFFER_SIZE, 0xa5);

                Result = Memcpy(Destination + DestinationOffset,
                                Source + SourceOffset,
                                Count);

                CopyOk = McBytesEqual(Destination + DestinationOffset,
                                      Expected + SourceOffset,
                                      Count);
                SourceOk = McBytesEqual(Source + SourceOffset,
                                        Expected + SourceOffset,
                                        Count);
                GuardOk = McRangeIsByte(Destination, DestinationOffset, 0xa5) &&
                          McRangeIsByte(Destination + DestinationOffset + Count,
                                        MC_GUARD_SIZE,
                                        0xa5);

                ok(Result == Destination + DestinationOffset,
                   "Case %Iu/%Iu/%Iu: result %p expected %p\n",
                   CountIndex, DestinationOffset, SourceOffset,
                   Result, Destination + DestinationOffset);
                ok(CopyOk && SourceOk && GuardOk,
                   "Case %Iu/%Iu/%Iu count %Iu: copy %d source %d guard %d\n",
                   CountIndex, DestinationOffset, SourceOffset, Count,
                   CopyOk, SourceOk, GuardOk);
            }
        }
    }
}
