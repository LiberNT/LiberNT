/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the conversion between Unicode and code pages
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <winnls.h>

NTSYSAPI NTSTATUS NTAPI RtlCustomCPToUnicodeN(PCPTABLEINFO, PWCH, ULONG, PULONG, PCHAR, ULONG);
NTSYSAPI NTSTATUS NTAPI RtlUnicodeToCustomCPN(PCPTABLEINFO, PCHAR, ULONG, PULONG, PWCH, ULONG);
NTSYSAPI NTSTATUS NTAPI RtlUpcaseUnicodeToCustomCPN(PCPTABLEINFO, PCHAR, ULONG, PULONG, PWCH, ULONG);
NTSYSAPI NTSTATUS NTAPI RtlConsoleMultiByteToUnicodeN(PWCH, ULONG, PULONG, PCSTR, ULONG, PULONG);

#define HEADER_WORDS 13
#define UNTOUCHED 0x33

static USHORT SingleByteFile[HEADER_WORDS + 1 + 256 + 1 + 1 + 0x8000];
static USHORT DoubleByteFile[HEADER_WORDS + 1 + 256 + 1 + 1 + 256 + 256 + 0x10000];
static USHORT Utf8File[HEADER_WORDS + 4];

/* A code page where 0x80 + n is U+0400 + n, everything else is a question mark */
static PUSHORT BuildSingleByte(void)
{
    PUSHORT Words = SingleByteFile;
    PUCHAR Wide;
    ULONG i;

    Words[0] = HEADER_WORDS;
    Words[1] = 4242;
    Words[2] = 1;
    Words[3] = Words[4] = Words[5] = Words[6] = '?';
    Words[HEADER_WORDS] = 256 + 2;
    for (i = 0; i < 256; i++)
        Words[HEADER_WORDS + 1 + i] = (USHORT)(i < 0x80 ? i : 0x400 + i - 0x80);
    Wide = (PUCHAR)&Words[HEADER_WORDS + 1 + 256 + 2];
    memset(Wide, '?', 0x10000);
    for (i = 0; i < 0x80; i++)
    {
        Wide[i] = (UCHAR)i;
        Wide[0x400 + i] = (UCHAR)(0x80 + i);
    }
    return Words;
}

/* The only lead byte is 0x81, 0x81 n is U+3000 + n */
static PUSHORT BuildDoubleByte(void)
{
    PUSHORT Words = DoubleByteFile;
    PUSHORT Offsets, Wide;
    ULONG i;

    Words[0] = HEADER_WORDS;
    Words[1] = 4343;
    Words[2] = 2;
    Words[3] = Words[4] = Words[5] = Words[6] = '?';
    ((PUCHAR)&Words[7])[0] = 0x81;
    ((PUCHAR)&Words[7])[1] = 0x81;
    Words[HEADER_WORDS] = 256 + 2 + 512;
    for (i = 0; i < 256; i++)
        Words[HEADER_WORDS + 1 + i] = (USHORT)(i == 0x81 ? 0 : i);
    Words[HEADER_WORDS + 1 + 257] = 1;
    Offsets = &Words[HEADER_WORDS + 1 + 258];
    Offsets[0x81] = 256;
    for (i = 0; i < 256; i++)
        Offsets[256 + i] = (USHORT)(0x3000 + i);
    Wide = Offsets + 512;
    for (i = 0; i < 0x10000; i++)
        Wide[i] = (USHORT)(i < 0x100 ? i : (i & 0xff00) == 0x3000 ? 0x8100 | (i & 0xff) : '?');
    return Words;
}

static void TestInit(PCPTABLEINFO Single, PCPTABLEINFO Double, PCPTABLEINFO Utf8)
{
    PUSHORT File = BuildSingleByte();
    CPTABLEINFO Expected;

    memset(Single, 0x77, sizeof(*Single));
    RtlInitCodePageTable(File, Single);
    ok_int(Single->CodePage, 4242);
    ok_int(Single->MaximumCharacterSize, 1);
    ok_int(Single->DBCSCodePage, 0);
    ok_ptr(Single->MultiByteTable, File + HEADER_WORDS + 1);
    ok_ptr(Single->WideCharTable, File + HEADER_WORDS + 1 + 256 + 2);
    ok_ptr(Single->DBCSOffsets, NULL);
    ok_ptr(Single->DBCSRanges, (PVOID)(ULONG_PTR)0x7777777777777777ULL);

    File = BuildDoubleByte();
    memset(Double, 0x77, sizeof(*Double));
    RtlInitCodePageTable(File, Double);
    ok_int(Double->CodePage, 4343);
    ok_int(Double->DBCSCodePage, 1);
    ok_int(Double->LeadByte[0], 0x81);
    ok_int(Double->LeadByte[2], 0);
    ok_ptr(Double->DBCSOffsets, File + HEADER_WORDS + 1 + 258);
    ok_ptr(Double->WideCharTable, File + HEADER_WORDS + 1 + 258 + 512);

    /* Only the number of the code page is taken from the file */
    memset(Utf8File, 0x11, sizeof(Utf8File));
    Utf8File[1] = 65001;
    memset(&Expected, 0, sizeof(Expected));
    Expected.CodePage = 65001;
    Expected.MaximumCharacterSize = 4;
    Expected.DefaultChar = '?';
    Expected.UniDefaultChar = 0xfffd;
    Expected.TransDefaultChar = '?';
    Expected.TransUniDefaultChar = '?';
    memset(Utf8, 0x77, sizeof(*Utf8));
    RtlInitCodePageTable(Utf8File, Utf8);
    ok(!memcmp(Utf8, &Expected, sizeof(Expected)), "Wrong UTF-8 table\n");
    ok_int(Utf8->MaximumCharacterSize, 4);
    ok_int(Utf8->UniDefaultChar, 0xfffd);
    ok_int(Utf8->TransUniDefaultChar, '?');
}

static void CheckDecode(ULONG Line, PCPTABLEINFO Table, PCSTR Source, ULONG Length, ULONG Size, NTSTATUS Expected, PCWSTR Text, ULONG Characters)
{
    WCHAR Buffer[16];
    ULONG Written = 0x99;
    NTSTATUS Status;

    memset(Buffer, UNTOUCHED, sizeof(Buffer));
    Status = RtlCustomCPToUnicodeN(Table, Buffer, Size, &Written, (PCHAR)Source, Length);
    ok(Status == Expected, "Line %lu: Status 0x%08lx, expected 0x%08lx\n", Line, Status, Expected);
    ok(Written == Characters * sizeof(WCHAR), "Line %lu: %lu bytes\n", Line, Written);
    ok(!memcmp(Buffer, Text, Characters * sizeof(WCHAR)), "Line %lu: wrong text\n", Line);
    ok(Buffer[Characters] == 0x3333, "Line %lu: 0x%x behind the text\n", Line, Buffer[Characters]);
}

static void CheckEncode(ULONG Line, PCPTABLEINFO Table, BOOLEAN Upper, PCWSTR Source, ULONG Length, ULONG Size, NTSTATUS Expected, PCSTR Text, ULONG Bytes)
{
    CHAR Buffer[16];
    ULONG Written = 0x99;
    NTSTATUS Status;

    memset(Buffer, UNTOUCHED, sizeof(Buffer));
    if (Upper)
        Status = RtlUpcaseUnicodeToCustomCPN(Table, Buffer, Size, &Written, (PWCHAR)Source, Length);
    else
        Status = RtlUnicodeToCustomCPN(Table, Buffer, Size, &Written, (PWCHAR)Source, Length);
    ok(Status == Expected, "Line %lu: Status 0x%08lx, expected 0x%08lx\n", Line, Status, Expected);
    ok(Written == Bytes, "Line %lu: %lu bytes\n", Line, Written);
    ok(!memcmp(Buffer, Text, Bytes), "Line %lu: wrong text\n", Line);
    ok(Buffer[Bytes] == UNTOUCHED, "Line %lu: 0x%x behind the text\n", Line, Buffer[Bytes]);
}

static void TestCustom(PCPTABLEINFO Single, PCPTABLEINFO Double, PCPTABLEINFO Utf8)
{
    CheckDecode(__LINE__, Single, "a\x81z", 3, 32, STATUS_SUCCESS, L"a\x401z", 3);
    CheckDecode(__LINE__, Single, "a\x81z", 3, 6, STATUS_SUCCESS, L"a\x401z", 3);
    CheckDecode(__LINE__, Single, "a\x81z", 3, 5, STATUS_BUFFER_OVERFLOW, L"a\x401", 2);
    CheckDecode(__LINE__, Single, "a\x81z", 3, 1, STATUS_BUFFER_OVERFLOW, L"", 0);
    CheckDecode(__LINE__, Single, "", 0, 0, STATUS_SUCCESS, L"", 0);
    CheckDecode(__LINE__, Double, "a\x81\x42z", 4, 32, STATUS_SUCCESS, L"a\x3042z", 3);
    CheckDecode(__LINE__, Double, "a\x81\x42z", 4, 4, STATUS_BUFFER_OVERFLOW, L"a\x3042", 2);
    CheckDecode(__LINE__, Double, "a\x81", 2, 32, STATUS_SUCCESS, L"a\0", 2);
    CheckDecode(__LINE__, Utf8, "a\xc3\xa9\xff", 4, 32, STATUS_SUCCESS, L"a\xe9\xfffd", 3);
    CheckDecode(__LINE__, Utf8, "a\xc3\xa9z", 4, 4, STATUS_BUFFER_OVERFLOW, L"a\xe9", 2);

    CheckEncode(__LINE__, Single, FALSE, L"a\x401\x3042", 6, 16, STATUS_SUCCESS, "a\x81?", 3);
    CheckEncode(__LINE__, Single, FALSE, L"a\x401\x3042", 6, 2, STATUS_BUFFER_OVERFLOW, "a\x81", 2);
    CheckEncode(__LINE__, Single, FALSE, L"ab", 3, 16, STATUS_SUCCESS, "a", 1);
    CheckEncode(__LINE__, Double, FALSE, L"a\x3042z", 6, 16, STATUS_SUCCESS, "a\x81\x42z", 4);
    CheckEncode(__LINE__, Double, FALSE, L"a\x3042z", 6, 2, STATUS_BUFFER_OVERFLOW, "a", 1);
    CheckEncode(__LINE__, Double, FALSE, L"a\x3042z", 6, 3, STATUS_BUFFER_OVERFLOW, "a\x81\x42", 3);
    CheckEncode(__LINE__, Utf8, FALSE, L"a\xe9\xd83d", 6, 15, STATUS_SUCCESS, "a\xc3\xa9\xef\xbf\xbd", 6);
    CheckEncode(__LINE__, Utf8, FALSE, L"a\xe9z", 6, 2, STATUS_BUFFER_OVERFLOW, "a", 1);

    CheckEncode(__LINE__, Single, TRUE, L"a\x451\x3042", 6, 16, STATUS_SUCCESS, "A\x81?", 3);
    CheckEncode(__LINE__, Single, TRUE, L"a\x451\x3042", 6, 1, STATUS_BUFFER_OVERFLOW, "A", 1);
    CheckEncode(__LINE__, Double, TRUE, L"a\x3042z", 6, 16, STATUS_SUCCESS, "A\x81\x42Z", 4);
    CheckEncode(__LINE__, Double, TRUE, L"a\x3042z", 6, 2, STATUS_BUFFER_OVERFLOW, "A", 1);
}

static void TestDefault(void)
{
    static const WCHAR Text[] = L"\xe9\xe0\x20ac\x3b1z\x2007\x2012\x201f";
    ULONG Length = sizeof(Text) - sizeof(WCHAR);
    CHAR Bytes[16];
    WCHAR Wide[16];
    UNICODE_STRING String;
    OEM_STRING Oem;
    NTSTATUS Status;
    ULONG Written;
    ULONG Special;
    ULONG i;

    if (GetACP() != 1252 || GetOEMCP() != 437)
    {
        skip("The code pages are %u and %u\n", GetACP(), GetOEMCP());
        return;
    }

    Status = RtlUnicodeToMultiByteN(Bytes, sizeof(Bytes), &Written, Text, Length);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(Written == 8 && !memcmp(Bytes, "\xe9\xe0\x80" "az\xa0-\"", 8), "Wrong ANSI text\n");
    Status = RtlUnicodeToMultiByteN(Bytes, 3, &Written, Text, Length);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok_long(Written, 3);

    Status = RtlUpcaseUnicodeToMultiByteN(Bytes, sizeof(Bytes), &Written, Text, Length);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(Written == 8 && !memcmp(Bytes, "\xc9\xc0\x80" "AZ\xa0-\"", 8), "Wrong upper case ANSI text\n");
    Status = RtlUpcaseUnicodeToMultiByteN(Bytes, 3, &Written, Text, Length);
    ok_ntstatus(Status, STATUS_BUFFER_OVERFLOW);

    /* Plain OEM conversions give ANSI bytes, only the upper case ones use the OEM code page */
    Status = RtlUnicodeToOemN(Bytes, sizeof(Bytes), &Written, Text, Length);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(Written == 8 && !memcmp(Bytes, "\xe9\xe0\x80" "az\xa0-\"", 8), "Wrong OEM text\n");
    Status = RtlUnicodeToOemN(Bytes, 3, &Written, Text, Length);
    ok_ntstatus(Status, STATUS_BUFFER_OVERFLOW);

    Status = RtlUpcaseUnicodeToOemN(Bytes, sizeof(Bytes), &Written, Text, Length);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(Written == 8 && !memcmp(Bytes, "\x90" "A?\xe0Z\xff-\"", 8), "Wrong upper case OEM text\n");
    Status = RtlUpcaseUnicodeToOemN(Bytes, 3, &Written, Text, Length);
    ok_ntstatus(Status, STATUS_BUFFER_OVERFLOW);

    RtlInitUnicodeString(&String, L"\xe9");
    Oem.Buffer = Bytes;
    Oem.Length = 0;
    Oem.MaximumLength = sizeof(Bytes);
    Status = RtlUnicodeStringToOemString(&Oem, &String, FALSE);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok_int((UCHAR)Bytes[0], 0xe9);

    Status = RtlOemToUnicodeN(Wide, sizeof(Wide), &Written, "\x82z", 2);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok_int(Wide[0], 0xe9);
    Status = RtlOemToUnicodeN(Wide, 2, &Written, "\x82z", 2);
    ok_ntstatus(Status, STATUS_BUFFER_OVERFLOW);
    ok_long(Written, 2);
    Status = RtlMultiByteToUnicodeN(Wide, 2, &Written, "\xe9z", 2);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok_long(Written, 2);

    for (i = 0; i < 256; i++)
    {
        CHAR Byte = (CHAR)i;

        Special = 0x99;
        Status = RtlConsoleMultiByteToUnicodeN(Wide, sizeof(Wide), &Written, &Byte, 1, &Special);
        ok(Status == STATUS_SUCCESS && Written == 2, "0x%lx: Status 0x%08lx, %lu bytes\n", i, Status, Written);
        ok(Special == (i < 0x20), "0x%lx: %lu\n", i, Special);
        ok((UCHAR)RtlUpperChar(Byte) == (i >= 'a' && i <= 'z' ? i - 0x20 : i), "0x%lx: %x\n", i, (UCHAR)RtlUpperChar(Byte));
    }
}

static void TestCase(void)
{
    static const struct { WCHAR Lower; WCHAR Upper; BOOLEAN Pair; } Letters[] =
    {
        { 'a', 'A', TRUE }, { 0xe9, 0xc9, TRUE }, { 0xff, 0x178, TRUE }, { 0x3b1, 0x391, TRUE }, { 0x451, 0x401, TRUE },
        { 0x10d0, 0x1c90, FALSE }, { 0xab70, 0x13a0, FALSE }, { 0x2d27, 0x10c7, FALSE }, { 0x525, 0x524, FALSE },
        { 0x252, 0x2c70, FALSE }, { 0xa791, 0xa790, FALSE }, { 0x3f3, 0x37f, FALSE },
    };
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Letters); i++)
    {
        WCHAR Upper = RtlUpcaseUnicodeChar(Letters[i].Lower);
        WCHAR Lower = RtlDowncaseUnicodeChar(Letters[i].Upper);

        ok(Upper == (Letters[i].Pair ? Letters[i].Upper : Letters[i].Lower), "%x: upper case %x\n", Letters[i].Lower, Upper);
        ok(Lower == (Letters[i].Pair ? Letters[i].Lower : Letters[i].Upper), "%x: lower case %x\n", Letters[i].Upper, Lower);

        LCMapStringW(LOCALE_INVARIANT, LCMAP_UPPERCASE, &Letters[i].Lower, 1, &Upper, 1);
        LCMapStringW(LOCALE_INVARIANT, LCMAP_LOWERCASE, &Letters[i].Upper, 1, &Lower, 1);
        ok(Upper == (Letters[i].Pair ? Letters[i].Upper : Letters[i].Lower), "%x: LCMapStringW upper case %x\n", Letters[i].Lower, Upper);
        ok(Lower == (Letters[i].Pair ? Letters[i].Lower : Letters[i].Upper), "%x: LCMapStringW lower case %x\n", Letters[i].Upper, Lower);
    }
}

static void TestLinguisticCase(void)
{
    static const WCHAR Pair[] = { 0xd801, 0xdcd8 };
    static const WCHAR Deseret[] = { 0xd801, 0xdc28 };
    WCHAR Hook = 0x3d2;
    WCHAR Result[2] = { 0 };

    ok_int(LCMapStringW(LOCALE_INVARIANT, LCMAP_LOWERCASE | LCMAP_LINGUISTIC_CASING, &Hook, 1, Result, 1), 1);
    ok_int(Result[0], 0x3c5);
    ok_int(LCMapStringW(LOCALE_INVARIANT, LCMAP_UPPERCASE, Pair, 2, Result, 2), 2);
    ok(Result[0] == Pair[0] && Result[1] == Pair[1], "%x %x\n", Result[0], Result[1]);
    ok_int(LCMapStringW(LOCALE_INVARIANT, LCMAP_UPPERCASE, Deseret, 2, Result, 2), 2);
    ok(Result[0] == 0xd801 && Result[1] == 0xdc00, "%x %x\n", Result[0], Result[1]);
}

static void TestShortNames(void)
{
    static const struct { PCWSTR Long; PCWSTR Short; } Files[] =
    {
        { L"abcdef\x2026tx", L"ABCDEF~1.TX" },
        { L"ab.cd\x2026xy", L"ABCD~1.XY" },
        { L"abc.x\x2026", L"ABCX~1" },
        { L".\x2026" L"abc", L"ABC~1" },
        { L"\xe0\x62\x63.txt", L"\xc0" L"BC~1.TXT" },
    };
    GENERATE_NAME_CONTEXT Context;
    UNICODE_STRING Long, Short;
    WCHAR Buffer[13];
    NTSTATUS Status;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Files); i++)
    {
        memset(&Context, 0, sizeof(Context));
        memset(Buffer, 0, sizeof(Buffer));
        RtlInitUnicodeString(&Long, Files[i].Long);
        RtlInitEmptyUnicodeString(&Short, Buffer, 12 * sizeof(WCHAR));
        Status = RtlGenerate8dot3Name(&Long, TRUE, &Context, &Short);
        ok(Status == STATUS_SUCCESS, "%lu: Status 0x%08lx\n", i, Status);
        ok(!wcscmp(Buffer, Files[i].Short), "%lu: %ls, expected %ls\n", i, Buffer, Files[i].Short);
    }
}

static void TestReplaceTables(void)
{
    NLSTABLEINFO Tables;
    WCHAR Wide = 0;
    ULONG Written;
    ULONG i;

    /* Neither routine does anything in a process */
    memset(&Tables, 0x55, sizeof(Tables));
    RtlInitNlsTables(BuildSingleByte(), BuildSingleByte(), SingleByteFile, &Tables);
    for (i = 0; i < sizeof(Tables); i++)
    {
        if (((PUCHAR)&Tables)[i] != 0x55)
            break;
    }
    ok(i == sizeof(Tables), "Byte %lu was written\n", i);

    memset(&Tables, 0, sizeof(Tables));
    RtlResetRtlTranslations(&Tables);
    RtlMultiByteToUnicodeN(&Wide, sizeof(Wide), &Written, "a", 1);
    ok_int(Wide, 'a');
}

START_TEST(RtlCodePageTables)
{
    CPTABLEINFO Single, Double, Utf8;

    TestInit(&Single, &Double, &Utf8);
    TestCustom(&Single, &Double, &Utf8);
    TestDefault();
    TestCase();
    TestLinguisticCase();
    TestShortNames();
    TestReplaceTables();
}
