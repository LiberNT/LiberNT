/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tells UTF-16 text from 8-bit text
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>

#define ITU_ANALYSED_CHARS 256
#define ITU_SHORT_TEXT_CHARS 40
#define ITU_STATISTICS_WEIGHT 3
#define ITU_ASCII16_SPREAD 127
#define ITU_BUFFER_TOO_SMALL (IS_TEXT_UNICODE_ASCII16 | IS_TEXT_UNICODE_CONTROLS)
#define ITU_END_OF_FILE 0x1A

extern BOOLEAN NlsMbCodePageTag;
extern PUSHORT NlsLeadByteInfo;

static const WCHAR RtlpTextControls[] = { L'\t', L'\n', L'\r', L' ', 0x3000 };
static const WCHAR RtlpReversedControls[] = { 0x0900, 0x0A00, 0x0D00, 0x2000 };

static BOOLEAN
RtlpIsOneOf(
    _In_ WCHAR Char,
    _In_reads_(Count) const WCHAR *Set,
    _In_ ULONG Count)
{
    ULONG Index;

    for (Index = 0; Index < Count; ++Index)
    {
        if (Set[Index] == Char)
            return TRUE;
    }
    return FALSE;
}

static BOOLEAN
RtlpIsCrLfPair(
    _In_ UCHAR First,
    _In_ UCHAR Second)
{
    return (First == '\r' && Second == '\n') || (First == '\n' && Second == '\r');
}

static INT
RtlpTestIllegalChars(
    _In_reads_(Count) const WCHAR *Text,
    _In_ ULONG Count,
    _In_ BOOLEAN ShortText)
{
    ULONG Index;

    ASSERT(Count != 0);
    ASSERT(Count <= ITU_ANALYSED_CHARS);

    for (Index = 0; Index < Count; ++Index)
    {
        if (Text[Index] == UNICODE_NULL || Text[Index] == 0x0A0D || Text[Index] == 0xFFFE || Text[Index] == 0xFFFF)
            return IS_TEXT_UNICODE_ILLEGAL_CHARS;
    }

    /* Below 40 characters, misaligned line breaks and an ending that only 8-bit text has also rule UTF-16 out */
    if (!ShortText)
        return 0;
    for (Index = 0; Index + 1 < Count; ++Index)
    {
        if (RtlpIsCrLfPair(HIBYTE(Text[Index]), LOBYTE(Text[Index + 1])))
            return IS_TEXT_UNICODE_ILLEGAL_CHARS;
    }
    if (HIBYTE(Text[Count - 1]) == ITU_END_OF_FILE || Text[Count - 1] == 0x0D0A)
        return IS_TEXT_UNICODE_ILLEGAL_CHARS;
    return 0;
}

static INT
RtlpTestStatistics(
    _In_reads_(Count) const WCHAR *Text,
    _In_ ULONG Count,
    _In_ ULONG Weight)
{
    ULONG Index, LowSpread = 0, HighSpread = 0;
    UCHAR LastLow = 0, LastHigh = 0;
    INT Flags = 0;

    ASSERT(Count <= ITU_ANALYSED_CHARS);
    ASSERT(Weight >= 1 && Weight <= ITU_STATISTICS_WEIGHT);

    for (Index = 0; Index < Count; ++Index)
    {
        UCHAR Low = LOBYTE(Text[Index]);
        UCHAR High = HIBYTE(Text[Index]);

        LowSpread += Low > LastLow ? Low - LastLow : LastLow - Low;
        HighSpread += High > LastHigh ? High - LastHigh : LastHigh - High;
        LastLow = Low;
        LastHigh = High;
    }

    ASSERT(LowSpread <= Count * MAXUCHAR);
    ASSERT(HighSpread <= Count * MAXUCHAR);

    if (!HighSpread && LowSpread < ITU_ASCII16_SPREAD)
        Flags |= IS_TEXT_UNICODE_ASCII16;
    if (!LowSpread && HighSpread)
        Flags |= IS_TEXT_UNICODE_REVERSE_ASCII16;
    if (Weight * HighSpread < LowSpread)
        Flags |= IS_TEXT_UNICODE_STATISTICS;
    if (Weight * LowSpread < HighSpread)
        Flags |= IS_TEXT_UNICODE_REVERSE_STATISTICS;
    return Flags;
}

static INT
RtlpTestControls(
    _In_reads_(Count) const WCHAR *Text,
    _In_ ULONG Count)
{
    ULONG Index;
    INT Flags = 0;

    for (Index = 0; Index < Count; ++Index)
    {
        if (RtlpIsOneOf(Text[Index], RtlpTextControls, RTL_NUMBER_OF(RtlpTextControls)))
            Flags |= IS_TEXT_UNICODE_CONTROLS;
        if (RtlpIsOneOf(Text[Index], RtlpReversedControls, RTL_NUMBER_OF(RtlpReversedControls)))
            Flags |= IS_TEXT_UNICODE_REVERSE_CONTROLS;
    }
    return Flags;
}

/* The last analysed byte does not count: it may be the terminator of 8-bit text */
static INT
RtlpTestNullBytes(
    _In_reads_bytes_(Size) const UCHAR *Bytes,
    _In_ ULONG Size)
{
    ULONG Index;

    ASSERT(Size >= sizeof(WCHAR));

    for (Index = 0; Index + 1 < Size; ++Index)
    {
        if (!Bytes[Index])
            return IS_TEXT_UNICODE_NULL_BYTES;
    }
    return 0;
}

static INT
RtlpTestLeadBytes(
    _In_reads_bytes_(Size) const UCHAR *Bytes,
    _In_ ULONG Size,
    _Inout_ PULONG Weight)
{
    ULONG Index, Leads = 0, Groups;

    ASSERT(Size <= ITU_ANALYSED_CHARS * sizeof(WCHAR));
    if (!NlsMbCodePageTag || !NlsLeadByteInfo)
        return 0;
    for (Index = 0; Index < Size; ++Index)
    {
        if (NlsLeadByteInfo[Bytes[Index]])
        {
            ++Leads;
            ++Index;
        }
    }
    if (!Leads)
        return 0;

    /* Windows 11 CP932 changes the weight at thirds of the four-byte groups after the first. */
    Groups = Size / 4;
    if (Groups)
    {
        --Groups;
        if (Leads >= (2 * Groups) / 3)
            *Weight = 1;
        else if (Leads >= Groups / 3)
            *Weight = 2;
    }
    return IS_TEXT_UNICODE_DBCS_LEADBYTE;
}

static BOOLEAN
RtlpIsUnicodeVerdict(
    _In_ INT Flags)
{
    /* A UTF-16 signature outweighs heuristic results, but not malformed input. */
    if (Flags & IS_TEXT_UNICODE_SIGNATURE)
        return (Flags & (IS_TEXT_UNICODE_ILLEGAL_CHARS | IS_TEXT_UNICODE_ODD_LENGTH)) == 0;
    if (Flags & (IS_TEXT_UNICODE_REVERSE_MASK | IS_TEXT_UNICODE_NOT_UNICODE_MASK))
        return FALSE;
    if (Flags & IS_TEXT_UNICODE_NOT_ASCII_MASK)
        return TRUE;
    return (Flags & IS_TEXT_UNICODE_UNICODE_MASK) != 0;
}

/*
 * @implemented
 */
BOOLEAN
NTAPI
RtlIsTextUnicode(
    _In_ CONST VOID *Buffer,
    _In_ INT Size,
    _Inout_opt_ INT *Flags)
{
    const UCHAR *Bytes = Buffer;
    const WCHAR *Text = Buffer;
    INT Tests = Flags ? *Flags : ~IS_TEXT_UNICODE_DBCS_LEADBYTE;
    INT Result = 0;
    ULONG Weight = ITU_STATISTICS_WEIGHT;
    ULONG Length, Count;

    ASSERT(Size < 1 || Buffer != NULL);

    if (Size < (INT)sizeof(WCHAR) || (Size == sizeof(WCHAR) && Bytes[0] && !Bytes[1]))
    {
        if (Flags)
            *Flags = ITU_BUFFER_TOO_SMALL;
        return FALSE;
    }

    Length = (ULONG)Size;
    if (Length & 1)
        Result |= IS_TEXT_UNICODE_ODD_LENGTH;

    /* A trailing zero byte is the terminator of 8-bit text, unless it completes the only character */
    if (Length > sizeof(WCHAR) && !Bytes[Length - 1])
        --Length;

    Count = min(Length / sizeof(WCHAR), ITU_ANALYSED_CHARS);
    ASSERT(Count != 0);

    if (Text[0] == 0xFEFF)
        Result |= IS_TEXT_UNICODE_SIGNATURE;
    else if (Text[0] == 0xFFFE)
        Result |= IS_TEXT_UNICODE_REVERSE_SIGNATURE;

    if (Tests & IS_TEXT_UNICODE_DBCS_LEADBYTE)
        Result |= RtlpTestLeadBytes(Bytes, min((ULONG)Size, ITU_ANALYSED_CHARS * sizeof(WCHAR)), &Weight);
    if (Tests & (IS_TEXT_UNICODE_ASCII16 | IS_TEXT_UNICODE_REVERSE_ASCII16 | IS_TEXT_UNICODE_STATISTICS |
                 IS_TEXT_UNICODE_REVERSE_STATISTICS))
    {
        Result |= RtlpTestStatistics(Text, Count, Weight);
    }
    if (Tests & (IS_TEXT_UNICODE_CONTROLS | IS_TEXT_UNICODE_REVERSE_CONTROLS))
        Result |= RtlpTestControls(Text, Count);
    if (Tests & IS_TEXT_UNICODE_ILLEGAL_CHARS)
        Result |= RtlpTestIllegalChars(Text, Count, (ULONG)Size / sizeof(WCHAR) < ITU_SHORT_TEXT_CHARS);
    if (Tests & IS_TEXT_UNICODE_NULL_BYTES)
        Result |= RtlpTestNullBytes(Bytes, Count * sizeof(WCHAR));

    Result &= Tests;
    if (Flags)
        *Flags = Result;
    return RtlpIsUnicodeVerdict(Result);
}
