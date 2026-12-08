/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test non-overlapping memory moves
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <string.h>
#include "memory_copy_testlib.h"

#define MC_MOVE_SIZE 1152
#define MC_MOVE_GUARD 24

static unsigned char Buffer[MC_MOVE_SIZE];
static unsigned char Original[MC_MOVE_SIZE];
static unsigned char Expected[MC_MOVE_SIZE];

static void
CheckSeparatedMove(size_t Length, size_t Gap, size_t BaseOffset, int DestinationAfterSource)
{
    size_t Source = BaseOffset;
    size_t Destination = BaseOffset + Length + Gap;
    size_t UsedLength = Destination + Length + MC_MOVE_GUARD;
    void *Result;
    int MoveOk;

    if (!DestinationAfterSource)
    {
        size_t Swap = Source;
        Source = Destination;
        Destination = Swap;
    }

    McFillPattern(Buffer, MC_MOVE_SIZE, (unsigned int)(Length + Gap + 3));
    McCopyBytes(Original, Buffer, MC_MOVE_SIZE);
    McMoveExpected(Expected, Original, UsedLength, Source, Destination, Length);

    Result = memmove(Buffer + Destination, Buffer + Source, Length);
    MoveOk = McBytesEqual(Buffer, Expected, UsedLength);

    ok(Result == Buffer + Destination,
       "Length %Iu gap %Iu base %Iu direction %d: result %p expected %p\n",
       Length, Gap, BaseOffset, DestinationAfterSource, Result, Buffer + Destination);
    ok(MoveOk,
       "Length %Iu gap %Iu base %Iu direction %d: move %d\n",
       Length, Gap, BaseOffset, DestinationAfterSource, MoveOk);
}

START_TEST(memory_memmove)
{
    static const size_t Lengths[] =
    {
        0, 1, 2, 3, 4, 5, 7, 8, 9, 15, 16, 17,
        31, 32, 33, 63, 64, 65, 127, 128, 129, 255, 256, 257, 511
    };
    static const size_t Gaps[] = { 0, 1, 3, 16, 64 };
    size_t LengthIndex;
    size_t GapIndex;
    size_t BaseOffset;

    for (LengthIndex = 0; LengthIndex < ARRAY_SIZE(Lengths); ++LengthIndex)
    {
        for (GapIndex = 0; GapIndex < ARRAY_SIZE(Gaps); ++GapIndex)
        {
            for (BaseOffset = 0; BaseOffset < 4; ++BaseOffset)
            {
                CheckSeparatedMove(Lengths[LengthIndex], Gaps[GapIndex], BaseOffset, 1);
                CheckSeparatedMove(Lengths[LengthIndex], Gaps[GapIndex], BaseOffset, 0);
            }
        }
    }
}
