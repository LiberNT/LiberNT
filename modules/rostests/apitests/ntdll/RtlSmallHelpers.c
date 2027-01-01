/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Access masks, LUIDs and string obfuscation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#undef RtlEqualLuid
BOOLEAN NTAPI RtlEqualLuid(PLUID First, PLUID Second);

START_TEST(RtlAccessMask)
{
    static const GENERIC_MAPPING Mapping = { 0x1, 0x20, 0x300, 0x40004000 };
    static const struct
    {
        ACCESS_MASK Access;
        ACCESS_MASK Mapped;
    } Cases[] =
    {
        { 0, 0 },
        { 0x00120089, 0x00120089 },
        { GENERIC_READ, 0x1 },
        { GENERIC_WRITE, 0x20 },
        { GENERIC_EXECUTE, 0x300 },
        { GENERIC_ALL, 0x4000 },
        { GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE, 0x00100021 },
        { MAXIMUM_ALLOWED | GENERIC_EXECUTE, MAXIMUM_ALLOWED | 0x300 },
    };
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Cases); ++Index)
    {
        ACCESS_MASK Access = Cases[Index].Access;

        RtlMapGenericMask(&Access, (PGENERIC_MAPPING)&Mapping);
        ok(Access == Cases[Index].Mapped, "0x%lx was mapped to 0x%lx, expected 0x%lx\n",
           Cases[Index].Access, Access, Cases[Index].Mapped);
    }

    ok_int(RtlAreAllAccessesGranted(0, 0), TRUE);
    ok_int(RtlAreAllAccessesGranted(3, 1), TRUE);
    ok_int(RtlAreAllAccessesGranted(3, 3), TRUE);
    ok_int(RtlAreAllAccessesGranted(3, 7), FALSE);
    ok_int(RtlAreAllAccessesGranted(0x80000000, 0x80000000), TRUE);
    ok_int(RtlAreAnyAccessesGranted(3, 0), FALSE);
    ok_int(RtlAreAnyAccessesGranted(3, 6), TRUE);
    ok_int(RtlAreAnyAccessesGranted(3, 4), FALSE);
    ok_int(RtlAreAnyAccessesGranted(0x80000000, 0xC0000000), TRUE);
}

START_TEST(RtlLuid)
{
    LUID Low = { 1, 2 }, High = { 1, 3 }, Copy = { 9, 9 };
    LUID_AND_ATTRIBUTES Source[2] = { { { 1, 2 }, 3 }, { { 4, -5 }, 6 } }, Target[3];

    ok_int(RtlEqualLuid(&Low, &High), FALSE);
    ok_int(RtlEqualLuid(&Low, &Low), TRUE);
    RtlCopyLuid(&Copy, &High);
    ok_int(RtlEqualLuid(&Copy, &High), TRUE);
    Copy.LowPart = 7;
    ok_int(RtlEqualLuid(&Copy, &High), FALSE);

    FillMemory(Target, sizeof(Target), 0xcc);
    RtlCopyLuidAndAttributesArray(0, Source, Target);
    ok_hex(Target[0].Attributes, 0xcccccccc);
    RtlCopyLuidAndAttributesArray(2, Source, Target);
    ok(!memcmp(Source, Target, sizeof(Source)), "The array was not copied\n");
    ok_hex(Target[2].Attributes, 0xcccccccc);
}

START_TEST(RtlRunEncodeUnicodeString)
{
    static const UCHAR Plain[] = { 'a', 0, 'b', 0, 0xff, 0xd8 };
    static const UCHAR Seeds[] = { 1, 0x43, 0x80, 0xff };
    UCHAR Buffer[8], Expected[6], Seed;
    UNICODE_STRING String;
    ULONG Index, Byte;

    String.Buffer = (PWSTR)Buffer;
    String.Length = sizeof(Plain);
    String.MaximumLength = sizeof(Buffer);
    for (Index = 0; Index < RTL_NUMBER_OF(Seeds); ++Index)
    {
        FillMemory(Buffer, sizeof(Buffer), 0xcc);
        CopyMemory(Buffer, Plain, sizeof(Plain));
        Expected[0] = Plain[0] ^ (Seeds[Index] | 0x43);
        for (Byte = 1; Byte < sizeof(Plain); ++Byte)
            Expected[Byte] = Plain[Byte] ^ Expected[Byte - 1] ^ Seeds[Index];

        Seed = Seeds[Index];
        RtlRunEncodeUnicodeString(&Seed, &String);
        ok_hex(Seed, Seeds[Index]);
        ok(!memcmp(Buffer, Expected, sizeof(Expected)), "Seed 0x%x gave another text\n", Seed);
        ok_hex(Buffer[sizeof(Plain)], 0xcc);
        RtlRunDecodeUnicodeString(Seed, &String);
        ok(!memcmp(Buffer, Plain, sizeof(Plain)), "Seed 0x%x did not decode\n", Seed);
        ok_hex(Buffer[sizeof(Plain)], 0xcc);
    }

    Seed = 0;
    RtlRunEncodeUnicodeString(&Seed, &String);
    ok(Seed != 0, "No seed was chosen\n");
    RtlRunDecodeUnicodeString(Seed, &String);
    ok(!memcmp(Buffer, Plain, sizeof(Plain)), "The chosen seed 0x%x did not decode\n", Seed);

    String.Length = 0;
    Seed = 5;
    RtlRunEncodeUnicodeString(&Seed, &String);
    ok(!memcmp(Buffer, Plain, sizeof(Plain)), "Encoding an empty string wrote data\n");
    RtlRunDecodeUnicodeString(Seed, &String);
    ok(!memcmp(Buffer, Plain, sizeof(Plain)), "Decoding an empty string wrote data\n");
}
