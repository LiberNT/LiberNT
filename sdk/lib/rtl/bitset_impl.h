/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Bitmap operations instantiated for each RTL word width
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WORD_BITS ((ULONG)(sizeof(BIT_WORD) * 8))
#define ALL_BITS (~(BIT_WORD)0)

C_ASSERT(sizeof(BIT_WORD) == sizeof(((BIT_MAP *)0)->SizeOfBitMap));
C_ASSERT(sizeof(BIT_WORD) == sizeof(*((BIT_MAP *)0)->Buffer));
C_ASSERT(sizeof(BIT_WORD) == sizeof(((BIT_RUN *)0)->StartingIndex));

static BIT_WORD
RtlpLowMask(ULONG Count)
{
    ASSERT(Count <= WORD_BITS);
    return Count ? ALL_BITS >> (WORD_BITS - Count) : 0;
}

static ULONG
RtlpCountWord(BIT_WORD Bits)
{
    Bits -= (Bits >> 1) & (ALL_BITS / 3);
    Bits = (Bits & (ALL_BITS / 5)) + ((Bits >> 2) & (ALL_BITS / 5));
    Bits = (Bits + (Bits >> 4)) & (ALL_BITS / 17);
    return (ULONG)((Bits * (ALL_BITS / 255)) >> (WORD_BITS - 8));
}

VOID
NTAPI
BIT_API(RtlInitializeBitMap)(BIT_MAP *Map, BIT_WORD *Buffer, BIT_WORD Size)
{
    Map->SizeOfBitMap = Size;
    Map->Buffer = Buffer;
}

BOOLEAN
NTAPI
BIT_API(RtlTestBit)(BIT_MAP *Map, BIT_WORD Index)
{
    return (BOOLEAN)((Map->Buffer[Index / WORD_BITS] >> (Index % WORD_BITS)) & 1);
}

VOID
NTAPI
BIT_API(RtlSetBit)(BIT_MAP *Map, BIT_WORD Index)
{
    Map->Buffer[Index / WORD_BITS] |= (BIT_WORD)1 << (Index % WORD_BITS);
}

VOID
NTAPI
BIT_API(RtlClearBit)(BIT_MAP *Map, BIT_WORD Index)
{
    Map->Buffer[Index / WORD_BITS] &= ~((BIT_WORD)1 << (Index % WORD_BITS));
}

static VOID
RtlpFillBitmap(BIT_MAP *Map, UCHAR Value)
{
    BIT_WORD Words = Map->SizeOfBitMap / WORD_BITS + (Map->SizeOfBitMap % WORD_BITS != 0);

    if (Words != 0)
        RtlFillMemory(Map->Buffer, Words * sizeof(BIT_WORD), Value);
}

VOID
NTAPI
BIT_API(RtlClearAllBits)(BIT_MAP *Map)
{
    RtlpFillBitmap(Map, 0);
}

VOID
NTAPI
BIT_API(RtlSetAllBits)(BIT_MAP *Map)
{
    RtlpFillBitmap(Map, 0xff);
}

static VOID
RtlpWriteRange(BIT_MAP *Map, BIT_WORD First, BIT_WORD Count, BIT_WORD Value)
{
    BIT_WORD *Word;
    ULONG Offset = First % WORD_BITS;
    ULONG Part;
    BIT_WORD Mask;

    if (!Count)
        return;

    ASSERT(Value == 0 || Value == ALL_BITS);
    Word = Map->Buffer + First / WORD_BITS;
    if (Offset)
    {
        Part = (ULONG)min(Count, WORD_BITS - Offset);
        Mask = RtlpLowMask(Part) << Offset;
        *Word = (*Word & ~Mask) | (Value & Mask);
        ++Word;
        Count -= Part;
    }

    if (Count >= WORD_BITS)
    {
        BIT_WORD Words = Count / WORD_BITS;
        RtlFillMemory(Word, Words * sizeof(BIT_WORD), (UCHAR)Value);
        Word += Words;
        Count %= WORD_BITS;
    }
    if (Count)
    {
        Mask = RtlpLowMask((ULONG)Count);
        *Word = (*Word & ~Mask) | (Value & Mask);
    }
}

VOID
NTAPI
BIT_API(RtlSetBits)(BIT_MAP *Map, BIT_WORD First, BIT_WORD Count)
{
    RtlpWriteRange(Map, First, Count, ALL_BITS);
}

VOID
NTAPI
BIT_API(RtlClearBits)(BIT_MAP *Map, BIT_WORD First, BIT_WORD Count)
{
    RtlpWriteRange(Map, First, Count, 0);
}

static BIT_WORD
RtlpCountRange(BIT_MAP *Map, BIT_WORD First, BIT_WORD Count)
{
    BIT_WORD Total = 0;
    ULONG Offset = First % WORD_BITS;
    BIT_WORD Word = First / WORD_BITS;

    while (Count)
    {
        ULONG Part = (ULONG)min(Count, WORD_BITS - Offset);
        Total += RtlpCountWord((Map->Buffer[Word] >> Offset) & RtlpLowMask(Part));
        Count -= Part;
        ++Word;
        Offset = 0;
    }
    return Total;
}

BIT_WORD
NTAPI
BIT_API(RtlNumberOfSetBits)(BIT_MAP *Map)
{
    return RtlpCountRange(Map, 0, Map->SizeOfBitMap);
}

BIT_WORD
NTAPI
BIT_API(RtlNumberOfClearBits)(BIT_MAP *Map)
{
    return Map->SizeOfBitMap - BIT_API(RtlNumberOfSetBits)(Map);
}

static BOOLEAN
RtlpValidBitRange(BIT_MAP *Map, BIT_WORD First, BIT_WORD Count)
{
    return Count && First < Map->SizeOfBitMap && Count <= Map->SizeOfBitMap - First;
}

BIT_WORD
NTAPI
BIT_API(RtlNumberOfSetBitsInRange)(BIT_MAP *Map, BIT_WORD First, BIT_WORD Count)
{
    if (!RtlpValidBitRange(Map, First, Count))
        return ALL_BITS;
    return RtlpCountRange(Map, First, Count);
}

/* Both scans use half-open ranges. The reverse scan returns the end, not the last bit. */
static BIT_WORD
RtlpNextBit(BIT_MAP *Map, BIT_WORD First, BIT_WORD End, BOOLEAN Set)
{
    BIT_WORD Base, Bits, Found;
    BIT_WORD Mask = ALL_BITS << (First % WORD_BITS);
    BIT_WORD Invert = Set ? 0 : ALL_BITS;

    ASSERT(First <= End);
    ASSERT(End <= Map->SizeOfBitMap);
    if (First == End)
        return End;

    Base = First - First % WORD_BITS;
    for (;;)
    {
        Bits = (Map->Buffer[Base / WORD_BITS] ^ Invert) & Mask;
        if (Bits)
        {
            Found = Base + RtlFindLeastSignificantBit(Bits);
            return min(Found, End);
        }
        if (End - Base <= WORD_BITS)
            return End;

        Base += WORD_BITS;
        Mask = ALL_BITS;
    }
}

static BIT_WORD
RtlpPreviousEnd(BIT_MAP *Map, BIT_WORD End, BOOLEAN Set)
{
    BIT_WORD Invert = Set ? 0 : ALL_BITS;

    ASSERT(End <= Map->SizeOfBitMap);
    while (End)
    {
        ULONG Part = (ULONG)((End - 1) % WORD_BITS) + 1;
        BIT_WORD Base = End - Part;
        BIT_WORD Bits = (Map->Buffer[Base / WORD_BITS] ^ Invert) & RtlpLowMask(Part);
        if (Bits)
            return Base + RtlFindMostSignificantBit(Bits) + 1;
        End = Base;
    }
    return 0;
}

BOOLEAN
NTAPI
BIT_API(RtlAreBitsClear)(BIT_MAP *Map, BIT_WORD First, BIT_WORD Count)
{
    return RtlpValidBitRange(Map, First, Count) &&
           RtlpNextBit(Map, First, First + Count, TRUE) == First + Count;
}

BOOLEAN
NTAPI
BIT_API(RtlAreBitsSet)(BIT_MAP *Map, BIT_WORD First, BIT_WORD Count)
{
    return RtlpValidBitRange(Map, First, Count) &&
           RtlpNextBit(Map, First, First + Count, FALSE) == First + Count;
}

static BIT_WORD
RtlpFindRange(BIT_MAP *Map, BIT_WORD Count, BIT_WORD Hint, BOOLEAN Set)
{
    BIT_WORD Size = Map->SizeOfBitMap;
    BIT_WORD From, End, Opposite;

    if (Count > Size)
        return ALL_BITS;
    if (Hint >= Size)
        Hint = 0;
    if (Count == 0)
        return Hint & ~(BIT_WORD)7;

    From = Hint;
    End = Size;
    for (;;)
    {
        while (End - From >= Count)
        {
            From = RtlpNextBit(Map, From, End, Set);
            if (End - From < Count)
                break;
            Opposite = RtlpNextBit(Map, From, From + Count, !Set);
            if (Opposite == From + Count)
                return From;
            From = Opposite + 1;
        }
        if (!Hint)
            return ALL_BITS;

        /* The second pass can start before the hint and finish beyond it. */
        End = Hint + min(Size - Hint, Count - 1);
        From = 0;
        Hint = 0;
    }
}

BIT_WORD
NTAPI
BIT_API(RtlFindClearBits)(BIT_MAP *Map, BIT_WORD Count, BIT_WORD Hint)
{
    return RtlpFindRange(Map, Count, Hint, FALSE);
}

BIT_WORD
NTAPI
BIT_API(RtlFindSetBits)(BIT_MAP *Map, BIT_WORD Count, BIT_WORD Hint)
{
    return RtlpFindRange(Map, Count, Hint, TRUE);
}

BIT_WORD
NTAPI
BIT_API(RtlFindClearBitsAndSet)(BIT_MAP *Map, BIT_WORD Count, BIT_WORD Hint)
{
    BIT_WORD First = RtlpFindRange(Map, Count, Hint, FALSE);
    if (First != ALL_BITS)
        BIT_API(RtlSetBits)(Map, First, Count);
    return First;
}

BIT_WORD
NTAPI
BIT_API(RtlFindSetBitsAndClear)(BIT_MAP *Map, BIT_WORD Count, BIT_WORD Hint)
{
    BIT_WORD First = RtlpFindRange(Map, Count, Hint, TRUE);
    if (First != ALL_BITS)
        BIT_API(RtlClearBits)(Map, First, Count);
    return First;
}

static BIT_WORD
RtlpNextRun(BIT_MAP *Map, BIT_WORD From, BIT_WORD *Start, BOOLEAN Set)
{
    BIT_WORD Size = Map->SizeOfBitMap;

    if (From >= Size)
    {
        *Start = From;
        return 0;
    }
    *Start = RtlpNextBit(Map, From, Size, Set);
    return RtlpNextBit(Map, *Start, Size, !Set) - *Start;
}

BIT_WORD
NTAPI
BIT_API(RtlFindNextForwardRunClear)(BIT_MAP *Map, BIT_WORD From, BIT_WORD *Start)
{
    return RtlpNextRun(Map, From, Start, FALSE);
}

BIT_WORD
NTAPI
BIT_API(RtlFindNextForwardRunSet)(BIT_MAP *Map, BIT_WORD From, BIT_WORD *Start)
{
    return RtlpNextRun(Map, From, Start, TRUE);
}

BIT_WORD
NTAPI
BIT_API(RtlFindFirstRunClear)(BIT_MAP *Map, BIT_WORD *Start)
{
    return RtlpNextRun(Map, 0, Start, FALSE);
}

BIT_WORD
NTAPI
BIT_API(RtlFindLastBackwardRunClear)(BIT_MAP *Map, BIT_WORD From, BIT_WORD *Start)
{
    BIT_WORD End;

    if (From >= Map->SizeOfBitMap)
    {
        *Start = From;
        return 0;
    }

    End = RtlpPreviousEnd(Map, From + 1, FALSE);
    *Start = RtlpPreviousEnd(Map, End, TRUE);
    return End - *Start;
}

static BIT_WORD
RtlpLongestRun(BIT_MAP *Map, BIT_WORD *Start, BOOLEAN Set)
{
    BIT_WORD From = 0, Longest = 0;
    BIT_WORD First, Length;

    *Start = 0;
    while ((Length = RtlpNextRun(Map, From, &First, Set)) != 0)
    {
        if (Length > Longest)
        {
            *Start = First;
            Longest = Length;
        }
        From = First + Length;
        if (Map->SizeOfBitMap - From <= Longest)
            break;
    }
    return Longest;
}

BIT_WORD
NTAPI
BIT_API(RtlFindLongestRunClear)(BIT_MAP *Map, BIT_WORD *Start)
{
    return RtlpLongestRun(Map, Start, FALSE);
}

BIT_WORD
NTAPI
BIT_API(RtlFindLongestRunSet)(BIT_MAP *Map, BIT_WORD *Start)
{
    return RtlpLongestRun(Map, Start, TRUE);
}

static BOOLEAN
RtlpRunPrecedes(const BIT_RUN *Previous, BIT_WORD First, BIT_WORD Length, BOOLEAN Longest)
{
    if (Length <= Previous->NumberOfBits)
        return FALSE;
    if (Longest)
        return TRUE;

    /* Windows also ranks runs strictly inside one byte when returning the first runs. */
    return Previous->StartingIndex % 8 != 0 && Previous->StartingIndex / 8 == (First + Length) / 8;
}

BIT_WORD
NTAPI
BIT_API(RtlFindClearRuns)(BIT_MAP *Map, BIT_RUN *Runs, BIT_WORD Capacity, BOOLEAN Longest)
{
    BIT_WORD From = 0, Used = 0;
    BIT_WORD First, Length, Slot;
    BIT_MAP Search;

    if (!Capacity)
        return 0;

    Search = *Map;
    while ((Length = RtlpNextRun(&Search, From, &First, FALSE)) != 0)
    {
        From = First + Length;
        Slot = Used;
        if (Slot == Capacity)
        {
            --Slot;
            if (!RtlpRunPrecedes(&Runs[Slot], First, Length, Longest))
                continue;
        }
        else
        {
            ++Used;
        }

        while (Slot && RtlpRunPrecedes(&Runs[Slot - 1], First, Length, Longest))
        {
            Runs[Slot] = Runs[Slot - 1];
            --Slot;
        }
        ASSERT(Slot < Used);
        ASSERT(Used <= Capacity);
        Runs[Slot].StartingIndex = First;
        Runs[Slot].NumberOfBits = Length;

        if (!Longest && Used == Capacity)
        {
            BIT_WORD Left = 8 - From % 8;
            if (First % 8 == 0 || First / 8 != From / 8)
                break;
            Search.SizeOfBitMap = From + min(Left, Search.SizeOfBitMap - From);
        }
    }
    return Used;
}

VOID
NTAPI
BIT_API(RtlCopyBitMap)(BIT_MAP *Source, BIT_MAP *Destination, BIT_WORD Target)
{
    BIT_WORD Count, Remaining, Index, *Output;
    ULONG Shift;
    BOOLEAN Backward;

    if (Target >= Destination->SizeOfBitMap)
        return;

    Count = min(Source->SizeOfBitMap, Destination->SizeOfBitMap - Target);
    if (!Count)
        return;

    Output = Destination->Buffer + Target / WORD_BITS;
    Shift = Target % WORD_BITS;
    Backward = (ULONG_PTR)Output >= (ULONG_PTR)Source->Buffer;
    Remaining = (Count - 1) / WORD_BITS + 1;
    Index = Backward ? Remaining : 0;
    while (Remaining--)
    {
        BIT_WORD Value, Mask, Available;
        ULONG Part, Low;

        if (Backward)
            --Index;
        Available = Count - Index * WORD_BITS;
        Part = (ULONG)min(Available, WORD_BITS);
        Low = min(Part, WORD_BITS - Shift);
        Value = Source->Buffer[Index];
        Mask = RtlpLowMask(Low) << Shift;
        Output[Index] = (Output[Index] & ~Mask) | ((Value << Shift) & Mask);
        if (Part > Low)
        {
            Mask = RtlpLowMask(Part - Low);
            Output[Index + 1] = (Output[Index + 1] & ~Mask) | ((Value >> Low) & Mask);
        }
        if (!Backward)
            ++Index;
    }
}

VOID
NTAPI
BIT_API(RtlIntersectBitMaps)(BIT_MAP *Destination, BIT_MAP *Source)
{
    BIT_WORD Count = min(Destination->SizeOfBitMap, Source->SizeOfBitMap);
    BIT_WORD Index;

    for (Index = 0; Index < Count / WORD_BITS; ++Index)
        Destination->Buffer[Index] &= Source->Buffer[Index];

    if (Count % WORD_BITS)
        Destination->Buffer[Index] &= Source->Buffer[Index] | ~RtlpLowMask(Count % WORD_BITS);
}

#undef ALL_BITS
#undef WORD_BITS
#undef BIT_API
