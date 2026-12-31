/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Letter case and byte text of the boot loader agree with the Windows 11 case table
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <string.h>
#include "rtl.h"

#include "sdk/lib/rtl/boot/loadertext.c"

static unsigned Checks, Failures;

#define CHECK(c) do { Checks++; if (!(c)) { Failures++; fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static void TestCase(void)
{
    static const struct { WCHAR Lower, Upper; } Pairs[] =
    {
        { 'a', 'A' }, { 'z', 'Z' }, { 0xE0, 0xC0 }, { 0xF6, 0xD6 }, { 0xF8, 0xD8 }, { 0xFE, 0xDE }, { 0xFF, 0x178 },
        { 0x101, 0x100 }, { 0x17E, 0x17D }, { 0x1BF, 0x1F7 }, { 0x250, 0x2C6F }, { 0x3AC, 0x386 }, { 0x3C9, 0x3A9 },
        { 0x430, 0x410 }, { 0x45F, 0x40F }, { 0x4CF, 0x4C0 }, { 0x586, 0x556 }, { 0x1D79, 0xA77D }, { 0x1EFF, 0x1EFE },
        { 0x1F00, 0x1F08 }, { 0x1FF3, 0x1FFC }, { 0x24E9, 0x24CF }, { 0x2D25, 0x10C5 }, { 0xA78C, 0xA78B },
        { 0xFF41, 0xFF21 }, { 0xFF5A, 0xFF3A },
    };
    static const WCHAR Alone[] = { 0, '0', '@', '[', '`', '{', 0x7F, 0xB5, 0xD7, 0xDF, 0xF7, 0x131, 0x149, 0x17F, 0x3C2, 0x1C5, 0x10D0, 0xAB70, 0xFFFF };
    unsigned Index, Upper = 0, Lower = 0;

    for (Index = 0; Index < RTL_NUMBER_OF(Pairs); Index++)
    {
        CHECK(RtlUpcaseUnicodeChar(Pairs[Index].Lower) == Pairs[Index].Upper);
        CHECK(RtlDowncaseUnicodeChar(Pairs[Index].Upper) == Pairs[Index].Lower);
        CHECK(RtlUpcaseUnicodeChar(Pairs[Index].Upper) == Pairs[Index].Upper);
        CHECK(RtlDowncaseUnicodeChar(Pairs[Index].Lower) == Pairs[Index].Lower);
    }

    for (Index = 0; Index < RTL_NUMBER_OF(Alone); Index++)
    {
        CHECK(RtlUpcaseUnicodeChar(Alone[Index]) == Alone[Index]);
        CHECK(RtlDowncaseUnicodeChar(Alone[Index]) == Alone[Index]);
    }

    for (Index = 0; Index <= 0xFFFF; Index++)
    {
        Upper += RtlUpcaseUnicodeChar((WCHAR)Index) != Index;
        Lower += RtlDowncaseUnicodeChar((WCHAR)Index) != Index;
    }
    CHECK(Upper == 973);
    CHECK(Lower == 973);

    for (Index = 0; Index < 256; Index++)
        CHECK((UCHAR)RtlUpperChar((CHAR)Index) == (Index >= 'a' && Index <= 'z' ? Index - 32 : Index));
}

static void TestBytes(void)
{
    static const WCHAR Text[] = { 'b', 0xE9, 0x43F, 'Z' };
    WCHAR Wide[8];
    char Bytes[8];
    ULONG Size;

    memset(Wide, 0xAA, sizeof(Wide));
    CHECK(RtlMultiByteToUnicodeN(Wide, sizeof(Wide), &Size, "a\xE9z", 3) == STATUS_SUCCESS);
    CHECK(Size == 6 && Wide[0] == 'a' && Wide[1] == 0xE9 && Wide[2] == 'z' && Wide[3] == 0xAAAA);
    CHECK(RtlMultiByteToUnicodeN(Wide, 5, &Size, "xyz", 3) == STATUS_SUCCESS);
    CHECK(Size == 4 && Wide[1] == 'y' && Wide[2] == 'z');
    CHECK(RtlOemToUnicodeN(Wide, 4, &Size, "xyz", 3) == STATUS_BUFFER_OVERFLOW && Size == 4);
    CHECK(RtlOemToUnicodeN(Wide, 6, NULL, "xyz", 3) == STATUS_SUCCESS);

    memset(Bytes, 0x55, sizeof(Bytes));
    CHECK(RtlUnicodeToMultiByteN(Bytes, sizeof(Bytes), &Size, Text, sizeof(Text)) == STATUS_SUCCESS);
    CHECK(Size == 4 && !memcmp(Bytes, "b\xE9?ZU", 5));
    CHECK(RtlUnicodeToMultiByteN(Bytes, 2, &Size, Text, sizeof(Text)) == STATUS_SUCCESS && Size == 2);
    CHECK(RtlUnicodeToOemN(Bytes, 2, &Size, Text, sizeof(Text)) == STATUS_BUFFER_OVERFLOW && Size == 2);
    CHECK(RtlUpcaseUnicodeToOemN(Bytes, sizeof(Bytes), &Size, Text, sizeof(Text)) == STATUS_SUCCESS);
    CHECK(Size == 4 && !memcmp(Bytes, "B\xC9?ZU", 5));
    CHECK(RtlUpcaseUnicodeToMultiByteN(Bytes, 3, NULL, Text, sizeof(Text)) == STATUS_BUFFER_OVERFLOW);

    CHECK(RtlMultiByteToUnicodeSize(&Size, "abc", 3) == STATUS_SUCCESS && Size == 6);
    CHECK(RtlUnicodeToMultiByteSize(&Size, Text, 7) == STATUS_SUCCESS && Size == 3);
}

int main(void)
{
    TestCase();
    TestBytes();
    printf("loadertext: %u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
