/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Counted UTF conversions at malformed and truncated boundaries
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

START_TEST(RtlUtfConversion)
{
    static const struct
    {
        CHAR Input[5];
        ULONG Bytes;
        WCHAR Output[4];
        ULONG Units;
    } Cases[] = {
        { "\xf0\x80\x80", 3, { 0xfffd, 0xfffd }, 2 },
        { "\xf4\x90\x80", 3, { 0xfffd, 0xfffd }, 2 },
        { "\xf0\x80\x80x", 4, { 0xfffd, 0xfffd, 'x' }, 3 },
        { "\xf0\x90\x80x", 4, { 0xfffd, 'x' }, 2 },
        { "\xf4\x8f\x80", 3, { 0xfffd }, 1 },
        { "\xed\xa0\x80", 3, { 0xfffd, 0xfffd }, 2 },
        { "\xe0\x80x", 3, { 0xfffd, 'x' }, 2 },
        { "\xc0\x80", 2, { 0xfffd, 0xfffd }, 2 }
    };
    static const WCHAR Pair[] = { 0xd800, 0xdc00 };
    static const WCHAR Unpaired[] = { 0xd800, 'x' };
    WCHAR Wide[5];
    CHAR Bytes[8];
    ULONG Actual, Index, Required;
    NTSTATUS Status;

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        Required = Cases[Index].Units * sizeof(WCHAR);
        Status = RtlUTF8ToUnicodeN(NULL, 0, &Actual, Cases[Index].Input, Cases[Index].Bytes);
        ok_eq_hex(Status, STATUS_SOME_NOT_MAPPED);
        ok_eq_ulong(Actual, Required);

        RtlFillMemory(Wide, sizeof(Wide), 0x55);
        Status = RtlUTF8ToUnicodeN(Wide, Required - 1, &Actual, Cases[Index].Input, Cases[Index].Bytes);
        ok_eq_hex(Status, STATUS_BUFFER_TOO_SMALL);
        ok_eq_ulong(Actual, Required - sizeof(WCHAR));
        ok_eq_hex(Wide[Cases[Index].Units - 1], 0x5555);

        Status = RtlUTF8ToUnicodeN(Wide, sizeof(Wide), &Actual, Cases[Index].Input, Cases[Index].Bytes);
        ok_eq_hex(Status, STATUS_SOME_NOT_MAPPED);
        ok_eq_ulong(Actual, Required);
        ok(!memcmp(Wide, Cases[Index].Output, Required), "Incorrect replacement sequence %lu\n", Index);
        ok_eq_hex(Wide[Cases[Index].Units], 0x5555);
    }

    /* A short UTF-16 destination can hold a single surrogate. UTF-8 output
     * only includes complete sequences. Neither direction appends a NUL. */
    RtlFillMemory(Wide, sizeof(Wide), 0x55);
    Status = RtlUTF8ToUnicodeN(Wide, 3, &Actual, "\xf0\x90\x80\x80", 4);
    ok_eq_hex(Status, STATUS_BUFFER_TOO_SMALL);
    ok_eq_ulong(Actual, 2);
    ok_eq_hex(Wide[0], Pair[0]);
    ok_eq_hex(Wide[1], 0x5555);

    RtlFillMemory(Bytes, sizeof(Bytes), 0x55);
    Status = RtlUnicodeToUTF8N(Bytes, 3, &Actual, Pair, sizeof(Pair));
    ok_eq_hex(Status, STATUS_BUFFER_TOO_SMALL);
    ok_eq_ulong(Actual, 0);
    ok_eq_hex(Bytes[0], 0x55);
    Status = RtlUnicodeToUTF8N(Bytes, sizeof(Bytes), &Actual, Unpaired, sizeof(Unpaired));
    ok_eq_hex(Status, STATUS_SOME_NOT_MAPPED);
    ok_eq_ulong(Actual, 4);
    ok(!memcmp(Bytes, "\xef\xbf\xbdx", 4), "Unpaired high surrogate swallowed its neighbor\n");
    ok_eq_hex(Bytes[4], 0x55);

    Status = RtlUnicodeToUTF8N(NULL, 0, &Actual, L"ab", 3);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulong(Actual, 1);
    Actual = 0x1234;
    Status = RtlUnicodeToUTF8N(Bytes, sizeof(Bytes), &Actual, L"ab", 3);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER_5);
    ok_eq_ulong(Actual, 0x1234);
}
