/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Length-delimited text comparisons and character operations
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>
#include <debug.h>

static LONG
RtlpByteDifference(const STRING *Left, const STRING *Right, BOOLEAN Fold)
{
    USHORT Index, Count = min(Left->Length, Right->Length);

    for (Index = 0; Index < Count; ++Index)
    {
        UCHAR A = Left->Buffer[Index], B = Right->Buffer[Index];

        if (A == B)
            continue;
        if (Fold)
        {
            A = RtlUpperChar(A);
            B = RtlUpperChar(B);
        }
        if (A != B)
            return A - B;
    }
    return 0;
}

LONG
NTAPI
RtlCompareString(const STRING *Left, const STRING *Right, BOOLEAN Fold)
{
    LONG Order = RtlpByteDifference(Left, Right, Fold);

    return Order ? Order : Left->Length - Right->Length;
}

BOOLEAN
NTAPI
RtlPrefixString(const STRING *Prefix, const STRING *Text, BOOLEAN Fold)
{
    return Prefix->Length <= Text->Length && !RtlpByteDifference(Prefix, Text, Fold);
}

BOOLEAN
NTAPI
RtlEqualString(const STRING *Left, const STRING *Right, BOOLEAN Fold)
{
    return Left->Length == Right->Length && !RtlpByteDifference(Left, Right, Fold);
}

LONG
NTAPI
RtlCompareUnicodeStrings(PCWCH Left, SIZE_T LeftCount, PCWCH Right, SIZE_T RightCount, BOOLEAN Fold)
{
    SIZE_T Index, Count = min(LeftCount, RightCount);

    for (Index = 0; Index < Count; ++Index)
    {
        WCHAR A = Left[Index], B = Right[Index];

        if (A == B)
            continue;
        if (Fold)
        {
            A = RtlUpcaseUnicodeChar(A);
            B = RtlUpcaseUnicodeChar(B);
        }
        if (A != B)
            return A - B;
    }
    return (LONG)(LeftCount - RightCount);
}

LONG
NTAPI
RtlCompareUnicodeString(PCUNICODE_STRING Left, PCUNICODE_STRING Right, BOOLEAN Fold)
{
    return RtlCompareUnicodeStrings(Left->Buffer,
                                    Left->Length / sizeof(WCHAR),
                                    Right->Buffer,
                                    Right->Length / sizeof(WCHAR),
                                    Fold);
}

BOOLEAN
NTAPI
RtlEqualUnicodeString(PCUNICODE_STRING Left, PCUNICODE_STRING Right, BOOLEAN Fold)
{
    return Left->Length == Right->Length && !RtlCompareUnicodeString(Left, Right, Fold);
}

BOOLEAN
NTAPI
RtlPrefixUnicodeString(PCUNICODE_STRING Prefix, PCUNICODE_STRING Text, BOOLEAN Fold)
{
    SIZE_T Count = Prefix->Length / sizeof(WCHAR);

    return Prefix->Length <= Text->Length &&
           !RtlCompareUnicodeStrings(Prefix->Buffer, Count, Text->Buffer, Count, Fold);
}

BOOLEAN
NTAPI
RtlSuffixUnicodeString(PCUNICODE_STRING Suffix, PCUNICODE_STRING Text, BOOLEAN Fold)
{
    SIZE_T Count = Suffix->Length / sizeof(WCHAR);
    PCWSTR Tail;

    if (!Count)
        return TRUE;
    if (Suffix->Length > Text->Length)
        return FALSE;
    Tail = Text->Buffer + (Text->Length - Suffix->Length) / sizeof(WCHAR);
    return !RtlCompareUnicodeStrings(Suffix->Buffer, Count, Tail, Count, Fold);
}

NTSTATUS
NTAPI
RtlHashUnicodeString(PCUNICODE_STRING String, BOOLEAN Fold, ULONG Algorithm, PULONG Hash)
{
    ULONG Index, Value = 0;

    if (!Hash || !String)
        return STATUS_INVALID_PARAMETER;
    *Hash = 0;
    if (Algorithm != HASH_STRING_ALGORITHM_DEFAULT && Algorithm != HASH_STRING_ALGORITHM_X65599)
        return STATUS_INVALID_PARAMETER;
    for (Index = 0; Index < String->Length / sizeof(WCHAR); ++Index)
    {
        WCHAR Ch = String->Buffer[Index];

        Value = Value * 65599 + (Fold ? RtlUpcaseUnicodeChar(Ch) : Ch);
    }
    *Hash = Value;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlFindCharInUnicodeString(ULONG Flags, PCUNICODE_STRING Text, PCUNICODE_STRING Set, PUSHORT Position)
{
    BOOLEAN Reverse = !!(Flags & RTL_FIND_CHAR_IN_UNICODE_STRING_START_AT_END);
    BOOLEAN Invert = !!(Flags & RTL_FIND_CHAR_IN_UNICODE_STRING_COMPLEMENT_CHAR_SET);
    BOOLEAN Fold = !!(Flags & RTL_FIND_CHAR_IN_UNICODE_STRING_CASE_INSENSITIVE);
    ULONG Index, Count, SetCount;

    if (!Position)
        return STATUS_INVALID_PARAMETER;
    *Position = 0;
    if ((Flags & ~7UL) || !Text || !Set)
        return STATUS_INVALID_PARAMETER;

    Count = Text->Length / sizeof(WCHAR);
    SetCount = Set->Length / sizeof(WCHAR);
    for (Index = 0; Index < Count; ++Index)
    {
        ULONG At = Reverse ? Count - Index - 1 : Index;
        WCHAR Ch = Text->Buffer[At];
        ULONG Member;

        if (Fold)
            Ch = RtlUpcaseUnicodeChar(Ch);
        for (Member = 0; Member < SetCount; ++Member)
        {
            WCHAR Candidate = Set->Buffer[Member];

            if (Ch == (Fold ? RtlUpcaseUnicodeChar(Candidate) : Candidate))
                break;
        }
        if ((Member < SetCount) != Invert)
        {
            *Position = (USHORT)((At + !Reverse) * sizeof(WCHAR));
            return STATUS_SUCCESS;
        }
    }
    return STATUS_NOT_FOUND;
}

VOID
NTAPI
RtlUpperString(PSTRING Destination, const STRING *Source)
{
    USHORT Index, Count = min(Source->Length, Destination->MaximumLength);

    for (Index = 0; Index < Count; ++Index)
        Destination->Buffer[Index] = RtlUpperChar(Source->Buffer[Index]);
    Destination->Length = Count;
}

static NTSTATUS
RtlpMapUnicodeCase(PUNICODE_STRING Destination, PCUNICODE_STRING Source, BOOLEAN Allocate, BOOLEAN Upper)
{
    SIZE_T Index;
    USHORT Length = Source->Length;
    PCWSTR Input = Source->Buffer;
    PWSTR Output;

    if (Allocate)
    {
        Output = RtlpAllocateStringMemory(Length, TAG_USTR);
        if (!Output)
            return STATUS_NO_MEMORY;
        Destination->Buffer = Output;
        Destination->MaximumLength = Length;
    }
    else
    {
        if (Length > Destination->MaximumLength)
            return STATUS_BUFFER_OVERFLOW;
        Output = Destination->Buffer;
    }
    for (Index = 0; Index < Length / sizeof(WCHAR); ++Index)
        Output[Index] = Upper ? RtlUpcaseUnicodeChar(Input[Index]) : RtlDowncaseUnicodeChar(Input[Index]);
    Destination->Length = Length;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlUpcaseUnicodeString(PUNICODE_STRING Destination, PCUNICODE_STRING Source, BOOLEAN Allocate)
{
    return RtlpMapUnicodeCase(Destination, Source, Allocate, TRUE);
}

NTSTATUS
NTAPI
RtlDowncaseUnicodeString(PUNICODE_STRING Destination, PCUNICODE_STRING Source, BOOLEAN Allocate)
{
    return RtlpMapUnicodeCase(Destination, Source, Allocate, FALSE);
}
