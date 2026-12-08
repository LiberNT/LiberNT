/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test overlapping memory moves
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <string.h>
#include "memory_copy_testlib.h"

#define MC_OVERLAP_SIZE 640
#define MC_OVERLAP_GUARD 24

static unsigned char Buffer[MC_OVERLAP_SIZE];
static unsigned char Original[MC_OVERLAP_SIZE];
static unsigned char Expected[MC_OVERLAP_SIZE];

static void
CheckOverlap(size_t Length, size_t Shift, size_t BaseOffset, int DestinationAfterSource)
{
    size_t Source = BaseOffset;
    size_t Destination = BaseOffset + Shift;
    size_t End = BaseOffset + Length + Shift;
    size_t UsedLength = End + MC_OVERLAP_GUARD;
    void *Result;
    int MoveOk;

    if (!DestinationAfterSource)
    {
        size_t Swap = Source;
        Source = Destination;
        Destination = Swap;
    }

    McFillPattern(Buffer, MC_OVERLAP_SIZE, (unsigned int)(Length + Shift + 7));
    McCopyBytes(Original, Buffer, MC_OVERLAP_SIZE);
    McMoveExpected(Expected, Original, UsedLength, Source, Destination, Length);

    Result = memmove(Buffer + Destination, Buffer + Source, Length);
    MoveOk = McBytesEqual(Buffer, Expected, UsedLength);

    ok(Result == Buffer +Destination,
       "Length %Iu shift %Iu base %Iu direction %d: result %p expected %p\n",
       Length, Shift, BaseOffset, DestinationAfterSource, Result, Buffer + Destination);
    ok(MoveOk,
       "Length %Iu shift %Iu base %Iu direction %d: move %d\n",
       Length, Shift, BaseOffset, DestinationAfterSource, MoveOk);
}

static void
CheckSameAddress(size_t Length, size_t BaseOffset)
{
    size_t UsedLength = BaseOffset + Length + MC_OVERLAP_GUARD;
    void *Result;
    int MoveOk;

    McFillPattern(Buffer, MC_OVERLAP_SIZE, (unsigned int)(Length + 19));
    McCopyBytes(Original, Buffer, MC_OVERLAP_SIZE);

    Result = memmove(Buffer + BaseOffset, Buffer + BaseOffset, Length);
    MoveOk = McBytesEqual(Buffer, Original, UsedLength);

    ok(Result == Buffer + BaseOffset,
       "Same length %Iu base %Iu: result %p expected %p\n",
       Length, BaseOffset, Result, Buffer + BaseOffset);
    ok(MoveOk, "Same length %Iu base %Iu: move %d\n", Length, BaseOffset, MoveOk);
}

START_TEST(memory_memmove_overlap)
{
    static const size_t Lengths[] =
    {
        1, 2, 3, 4, 5, 7, 8, 9, 15, 16, 17,
        31, 32, 33, 63, 64, 65, 127, 128, 129, 255, 256, 257, 511
    };
    static const size_t Shifts[] = { 1, 2, 3, 4, 7, 8, 15, 16, 31, 32, 63, 64 };
    static const size_t SameLengths[] = { 0, 1, 2, 7, 8, 16, 17, 64, 65, 256, 511 };
    size_t LengthIndex;
    size_t ShiftIndex;
    size_t BaseOffset;

    for (LengthIndex = 0; LengthIndex < ARRAY_SIZE(Lengths); ++LengthIndex)
    {
        for (ShiftIndex = 0; ShiftIndex < ARRAY_SIZE(Shifts); ++ShiftIndex)
        {
            if (Shifts[ShiftIndex] >= Lengths[LengthIndex])
                continue;

            for (BaseOffset = 0; BaseOffset < 4; ++BaseOffset)
            {
                CheckOverlap(Lengths[LengthIndex], Shifts[ShiftIndex], BaseOffset, 1);
                CheckOverlap(Lengths[LengthIndex], Shifts[ShiftIndex], BaseOffset, 0);
            }
        }
    }

    for (LengthIndex = 0; LengthIndex < ARRAY_SIZE(SameLengths); ++LengthIndex)
    {
        for (BaseOffset = 0; BaseOffset < 4; ++BaseOffset)
            CheckSameAddress(SameLengths[LengthIndex], BaseOffset);
    }
}
