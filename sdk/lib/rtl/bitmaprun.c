/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Interlocked bitmap runs
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <rtl.h>

#define NDEBUG
#include <debug.h>

/* The runs are changed one 32-bit word at a time, whatever the bitmap's own word size */
static
ULONG
RtlpRunMask(
    _In_ ULONG Shift,
    _In_ ULONG Bits)
{
    ASSERT(Bits != 0 && Shift + Bits <= 32);
    return ((Bits == 32) ? MAXULONG : (((ULONG)1 << Bits) - 1)) << Shift;
}

static
VOID
RtlpInterlockedChangeRun(
    _In_ PULONG Buffer,
    _In_ ULONG64 StartingIndex,
    _In_ ULONG64 NumberOfBits,
    _In_ BOOLEAN Set)
{
    PULONG Word = Buffer + (StartingIndex / 32);
    ULONG Shift = (ULONG)(StartingIndex % 32);
    ULONG Bits;
    ULONG Mask;

    while (NumberOfBits != 0)
    {
        Bits = (ULONG)min((ULONG64)(32 - Shift), NumberOfBits);
        Mask = RtlpRunMask(Shift, Bits);
        if (Set)
            InterlockedOr((PLONG)Word, (LONG)Mask);
        else
            InterlockedAnd((PLONG)Word, (LONG)~Mask);
        NumberOfBits -= Bits;
        Shift = 0;
        Word++;
    }
}

VOID
NTAPI
RtlInterlockedSetBitRun(
    _In_ PRTL_BITMAP BitMapHeader,
    _In_ ULONG StartingIndex,
    _In_ ULONG NumberToSet)
{
    ASSERT((ULONG64)StartingIndex + NumberToSet <= BitMapHeader->SizeOfBitMap);
    RtlpInterlockedChangeRun(BitMapHeader->Buffer, StartingIndex, NumberToSet, TRUE);
}

VOID
NTAPI
RtlInterlockedClearBitRun(
    _In_ PRTL_BITMAP BitMapHeader,
    _In_ ULONG StartingIndex,
    _In_ ULONG NumberToClear)
{
    ASSERT((ULONG64)StartingIndex + NumberToClear <= BitMapHeader->SizeOfBitMap);
    RtlpInterlockedChangeRun(BitMapHeader->Buffer, StartingIndex, NumberToClear, FALSE);
}

VOID
NTAPI
RtlInterlockedSetBitRunEx(
    _In_ PRTL_BITMAP64 BitMapHeader,
    _In_ ULONG64 StartingIndex,
    _In_ ULONG64 NumberToSet)
{
    ASSERT(StartingIndex + NumberToSet <= BitMapHeader->SizeOfBitMap);
    RtlpInterlockedChangeRun((PULONG)BitMapHeader->Buffer, StartingIndex, NumberToSet, TRUE);
}

VOID
NTAPI
RtlInterlockedClearBitRunEx(
    _In_ PRTL_BITMAP64 BitMapHeader,
    _In_ ULONG64 StartingIndex,
    _In_ ULONG64 NumberToClear)
{
    ASSERT(StartingIndex + NumberToClear <= BitMapHeader->SizeOfBitMap);
    RtlpInterlockedChangeRun((PULONG)BitMapHeader->Buffer, StartingIndex, NumberToClear, FALSE);
}

BOOLEAN
NTAPI
RtlInterlockedSetClearRun(
    _In_ PRTL_BITMAP BitMapHeader,
    _In_ ULONG StartingIndex,
    _In_ ULONG NumberToSet)
{
    PULONG Word = BitMapHeader->Buffer + (StartingIndex / 32);
    ULONG Shift = StartingIndex % 32;
    ULONG Remaining = NumberToSet;
    ULONG Bits, Mask, Old, Previous;

    ASSERT((ULONG64)StartingIndex + NumberToSet <= BitMapHeader->SizeOfBitMap);

    while (Remaining != 0)
    {
        Bits = min(32 - Shift, Remaining);
        Mask = RtlpRunMask(Shift, Bits);
        Old = ReadULongNoFence((volatile ULONG *)Word);
        for (;;)
        {
            if (Old & Mask)
            {
                /* Somebody owns a bit of the run: give back what was taken so far */
                RtlpInterlockedChangeRun(BitMapHeader->Buffer, StartingIndex, NumberToSet - Remaining, FALSE);
                return FALSE;
            }
            Previous = (ULONG)InterlockedCompareExchange((PLONG)Word, (LONG)(Old | Mask), (LONG)Old);
            if (Previous == Old)
                break;
            Old = Previous;
        }
        Remaining -= Bits;
        Shift = 0;
        Word++;
    }

    return TRUE;
}
