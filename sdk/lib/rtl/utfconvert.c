/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Counted UTF-8 and UTF-16 conversions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl_native.h>
#include <debug.h>

#define REPLACEMENT_CHARACTER 0xfffd

/* Consume one scalar or one malformed subsequence. A non-continuation
 * always starts the next character, even after an incomplete sequence. */
static ULONG
RtlpReadUtf8(const UCHAR *Text, ULONG Length, PULONG Position, PNTSTATUS Status)
{
    ULONG Scalar, Needed;
    UCHAR First, Next;

    ASSERT(*Position < Length);
    First = Text[(*Position)++];
    if (First < 0x80)
        return First;

    if (First < 0xc2 || First > 0xf4)
        goto Invalid;

    Needed = First < 0xe0 ? 1 : First < 0xf0 ? 2 : 3;
    Scalar = First & (0x3f >> Needed);
    while (Needed)
    {
        if (*Position == Length)
            goto Invalid;
        Next = Text[*Position];
        if ((Next & 0xc0) != 0x80)
            goto Invalid;

        ++*Position;
        /* Windows consumes an out-of-range second byte with the lead,
         * leaving subsequent continuation bytes to be handled separately. */
        if ((First == 0xe0 && Next < 0xa0) || (First == 0xed && Next >= 0xa0) ||
            (First == 0xf0 && Next < 0x90) || (First == 0xf4 && Next >= 0x90))
            goto Invalid;

        First = Next;
        Scalar = (Scalar << 6) | (Next & 0x3f);
        --Needed;
    }

    ASSERT(Scalar <= 0x10ffff);
    ASSERT(Scalar < 0xd800 || Scalar > 0xdfff);
    return Scalar;

Invalid:
    *Status = STATUS_SOME_NOT_MAPPED;
    return REPLACEMENT_CHARACTER;
}

NTSTATUS
NTAPI
RtlUTF8ToUnicodeN(PWSTR Destination, ULONG Capacity, PULONG Written, PCCH Source, ULONG Length)
{
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Position = 0, Units = 0, Limit;
    ULONG Scalar;

    if (!Source)
        return STATUS_INVALID_PARAMETER_4;
    if (!Destination && !Written)
        return STATUS_INVALID_PARAMETER;

    Limit = (Destination ? Capacity : MAXULONG) / sizeof(WCHAR);
    while (Position < Length)
    {
        if (Units == Limit)
        {
            Status = STATUS_BUFFER_TOO_SMALL;
            break;
        }

        Scalar = RtlpReadUtf8((const UCHAR *)Source, Length, &Position, &Status);
        if (Scalar > 0xffff)
        {
            Scalar -= 0x10000;
            if (Destination)
                Destination[Units] = (WCHAR)(0xd800 + (Scalar >> 10));
            ++Units;

            /* A remaining single WCHAR receives the high surrogate. */
            if (Units == Limit)
            {
                Status = STATUS_BUFFER_TOO_SMALL;
                break;
            }
            Scalar = 0xdc00 + (Scalar & 0x3ff);
        }

        if (Destination)
            Destination[Units] = (WCHAR)Scalar;
        ++Units;
    }

    ASSERT(Units <= Limit);
    if (Written)
        *Written = Units * sizeof(WCHAR);
    return Status;
}

static ULONG
RtlpReadUtf16(PCWCH Text, ULONG Units, PULONG Position, PNTSTATUS Status)
{
    WCHAR First, Second;

    ASSERT(*Position < Units);
    First = Text[(*Position)++];
    if (First < 0xd800 || First > 0xdfff)
        return First;

    if (First < 0xdc00 && *Position < Units)
    {
        Second = Text[*Position];
        if (Second >= 0xdc00 && Second <= 0xdfff)
        {
            ++*Position;
            return 0x10000 + ((First - 0xd800) << 10) + (Second - 0xdc00);
        }
    }

    *Status = STATUS_SOME_NOT_MAPPED;
    return REPLACEMENT_CHARACTER;
}

NTSTATUS
NTAPI
RtlUnicodeToUTF8N(PCHAR Destination, ULONG Capacity, PULONG Written, PCWCH Source, ULONG Length)
{
    static const UCHAR Leads[] = { 0, 0, 0xc0, 0xe0, 0xf0 };
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Position = 0, Bytes = 0, Units = Length / sizeof(WCHAR);
    ULONG Scalar, Width, Index;

    if (!Source)
        return STATUS_INVALID_PARAMETER_4;
    if (!Written)
        return STATUS_INVALID_PARAMETER;
    if (!Destination)
        Capacity = MAXULONG;
    else if (Length % sizeof(WCHAR))
        return STATUS_INVALID_PARAMETER_5;

    while (Position < Units)
    {
        Scalar = RtlpReadUtf16(Source, Units, &Position, &Status);
        ASSERT(Scalar <= 0x10ffff);
        Width = Scalar < 0x80 ? 1 : Scalar < 0x800 ? 2 : Scalar < 0x10000 ? 3 : 4;
        ASSERT(Bytes <= Capacity);
        if (Width > Capacity - Bytes)
        {
            Status = STATUS_BUFFER_TOO_SMALL;
            break;
        }

        /* UTF-8 writes are all-or-nothing for each scalar. */
        if (Destination)
        {
            for (Index = Width - 1; Index; --Index)
            {
                Destination[Bytes + Index] = (CHAR)(0x80 | (Scalar & 0x3f));
                Scalar >>= 6;
            }
            Destination[Bytes] = (CHAR)(Leads[Width] | Scalar);
        }
        Bytes += Width;
    }

    ASSERT(Bytes <= Capacity);
    *Written = Bytes;
    return Status;
}
