/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Syntax of language tags
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>

static BOOL (WINAPI *pIsWellFormedTag)(LPCWSTR);
static ULONG Seed;

static const struct
{
    LPCWSTR Tag;
    BOOL Valid;
} Tags[] =
{
    { L"", 0 },
    { L"en", 1 },
    { L"EN", 1 },
    { L"en-US", 1 },
    { L"en-us", 1 },
    { L"en-latn-us", 1 },
    { L"zh-Hant-TW", 1 },
    { L"zh-cmn-Hans-CN", 1 },
    { L"cmn-Hans-CN", 1 },
    { L"zh-yue-HK", 1 },
    { L"sr-Latn", 1 },
    { L"sl-rozaj", 1 },
    { L"sl-rozaj-biske", 1 },
    { L"de-CH-1901", 1 },
    { L"sl-IT-nedis", 1 },
    { L"hy-Latn-IT-arevela", 1 },
    { L"es-419", 1 },
    { L"de-CH-x-phonebk", 1 },
    { L"az-Arab-x-AZE-derbend", 1 },
    { L"x-whatever", 1 },
    { L"x-a", 1 },
    { L"x-abcdefgh-abcdefgh-abcdefgh-abcdefgh-abcdefgh-abcdefgh-abcdefgh-abcdefgh-abcdefgh-i", 1 },
    { L"x-abcdefgh-abcdefgh-abcdefgh-abcdefgh-abcdefgh-abcdefgh-abcdefgh-abcdefgh-abcdefgh-ij", 0 },
    { L"x", 0 },
    { L"x-", 0 },
    { L"qaa-Qaaa-QM-x-southern", 1 },
    { L"de-Qaaa", 1 },
    { L"sr-Latn-QM", 1 },
    { L"en-US-u-islamcal", 1 },
    { L"zh-CN-a-myext-x-private", 1 },
    { L"en-a-myext-b-another", 1 },
    { L"de-419-DE", 0 },
    { L"a-DE", 0 },
    { L"ar-a-aaa-b-bbb-a-ccc", 1 },
    { L"i-klingon", 1 },
    { L"i-default", 1 },
    { L"i-enochian", 1 },
    { L"en-GB-oed", 1 },
    { L"zh-min-nan", 1 },
    { L"zh-min", 1 },
    { L"zh-xiang", 1 },
    { L"art-lojban", 1 },
    { L"sgn-BE-FR", 1 },
    { L"cel-gaulish", 1 },
    { L"no-bok", 1 },
    { L"e", 0 },
    { L"abc", 1 },
    { L"abcd", 0 },
    { L"abcde", 0 },
    { L"abcdefgh", 0 },
    { L"abcdefghi", 0 },
    { L"en_US", 0 },
    { L"en-", 0 },
    { L"-en", 0 },
    { L"en--US", 0 },
    { L"en US", 0 },
    { L"en-U", 0 },
    { L"en-USA", 1 },
    { L"en-12", 0 },
    { L"en-123", 1 },
    { L"en-1234", 1 },
    { L"en-1a23", 1 },
    { L"en-1abc", 1 },
    { L"en-abcde", 1 },
    { L"en-abcde-abcde", 1 },
    { L"en-ABCDE-abcde", 1 },
    { L"en-Latn-Latn", 0 },
    { L"en-US-US", 0 },
    { L"zh-cmn-yue-hak-Hans", 0 },
    { L"zh-cmn-yue-hak-aaa", 0 },
    { L"en-aaa-bbb-ccc-Latn", 0 },
    { L"en-a", 0 },
    { L"en-a-b", 0 },
    { L"en-a-bb", 1 },
    { L"en-a-b1-c-d2", 1 },
    { L"en-x", 0 },
    { L"en-x-a", 1 },
    { L"en-x-123456789", 0 },
    { L"en-x-12345678", 1 },
    { L"en-u-co-phonebk", 1 },
    { L"en-t-de", 1 },
    { L"en-0-aa", 1 },
    { L"en-9-aa", 1 },
    { L"qps-ploc", 1 },
    { L"qps-ploca", 1 },
    { L"qps-plocm", 1 },
    { L"qps-Latn-x-sh", 1 },
    { L"ja-ploc-JP", 1 },
    { L"ar-ploc-SA", 1 },
    { L"en-locr-US", 1 },
    { L"ja-ploc", 1 },
    { L"fr-ploc-FR", 1 },
    { L"ca-valencia", 1 },
    { L"ca-ES-valencia", 1 },
    { L"be-tarask", 1 },
    { L"en-valencia", 1 },
    { L"123", 0 },
    { L"12", 0 },
    { L"1", 0 },
    { L"en1", 0 },
    { L"e1", 0 },
    { L"xx", 1 },
    { L"zz-ZZ", 1 },
    { L"en-ZZ", 1 },
    { L"en-Zzzz", 1 },
    { L"und", 1 },
    { L"root", 0 },
    { L"mul", 1 },
    { L"*", 0 },
    { L"en-*", 0 },
    { L"en-US-x-", 0 },
    { L"en-a-aa-", 0 },
    { L"en-a-aaaaaaaaa", 0 },
    { L"en-US-posix", 1 },
    { L"en-US-POSIX", 1 },
    { L"ja-JP_radstr", 0 },
    { L"ja-JP-x-jisjis", 1 },
    { L"hak", 1 },
    { L"iw", 1 },
    { L"in-ID", 1 },
    { L"mo", 1 },
    { L"sh", 1 },
    { L"zh-Hans-x-a", 1 },
    { L"tlh", 1 },
    { L"ii-CN", 1 },
    { L"en-Latn-US-1994-1996-u-ab-x-y", 1 },
    { L"en-abc-yue", FALSE },
    { L"zh-min-abc", FALSE },
    { L"ZH-MIN-NAN", TRUE },
    { L"SGN-be-FR", TRUE },
    { L"sgn-BE-FR-x-a", FALSE },
    { L"I-DEFAULT", TRUE },
    { L"i-default-en", FALSE },
    { L"en-a-bbb-c", TRUE },
    { L"en-a-bbb-c-d", FALSE },
    { L"en-a-bbb-x", FALSE }
};

static ULONG Random(ULONG Range)
{
    Seed = Seed * 1103515245u + 12345u;
    return (Seed >> 16) % Range;
}

static void MakeTag(WCHAR *Tag)
{
    static const char *const Parts[] =
    {
        "en", "zh", "EN", "e", "x", "X", "i", "a", "u", "t", "cmn", "yue", "abc", "USA", "Latn", "hans", "US", "us", "419",
        "12", "1", "12a", "1a23", "1994", "1abc", "abcd1", "rozaj", "BISKE", "abcdefgh", "abcdefghi", "default", "klingon",
        "sgn", "BE", "FR", "NL", "CH", "DE", "GB", "oed", "", "*", "e1", "a_b", "ploc", "min", "nan", "xiang", "0", "9"
    };
    const ULONG Count = 1 + Random(6);
    const char *Part;
    ULONG i;

    for (i = 0; i < Count; i++)
    {
        if (i)
            *Tag++ = '-';
        if (i || Random(4))
            Part = Parts[Random(i ? _countof(Parts) : 14)];
        else
            Part = Parts[0];
        while (*Part)
            *Tag++ = *Part++;
    }
    if (!Random(40))
        *Tag++ = '-';
    *Tag = 0;
}

static ULONG AddToChecksum(ULONG Checksum, BYTE Value)
{
    int Bit;

    Checksum ^= Value;
    for (Bit = 0; Bit < 8; Bit++)
        Checksum = (Checksum >> 1) ^ (0xEDB88320 & (0 - (Checksum & 1)));
    return Checksum;
}

static void TestRandomTags(void)
{
    ULONG Checksum = ~0u, Valid = 0, i;
    WCHAR Tag[128];
    BOOL Result;

    Seed = 1;
    for (i = 0; i < 40000; i++)
    {
        MakeTag(Tag);
        Result = pIsWellFormedTag(Tag);
        Valid += Result != FALSE;
        Checksum = AddToChecksum(Checksum, Result != FALSE);
    }
    ok(Valid == 14012, "%lu of 40000 tags are valid\n", Valid);
    ok(Checksum == 0x15de649b, "the results have the checksum 0x%08lx\n", Checksum);
}

static void TestCharacters(void)
{
    WCHAR Tag[6] = L"en-?S";
    ULONG i, Regions = 0, Languages = 0;

    for (i = 1; i < 0x10000; i++)
    {
        const BOOL Letter = (i >= 'a' && i <= 'z') || (i >= 'A' && i <= 'Z');

        lstrcpyW(Tag, L"en-?S");
        Tag[3] = (WCHAR)i;
        if (!pIsWellFormedTag(Tag) != !Letter)
            Regions++;
        lstrcpyW(Tag, L"?n");
        Tag[0] = (WCHAR)i;
        if (!pIsWellFormedTag(Tag) != !Letter)
            Languages++;
    }
    ok(!Regions && !Languages, "%lu wrong regions, %lu wrong languages\n", Regions, Languages);
}

START_TEST(IsWellFormedTag)
{
    HMODULE Module = LoadLibraryW(L"bcp47mrm.dll");
    ULONG i;

    pIsWellFormedTag = Module ? (void *)GetProcAddress(Module, "IsWellFormedTag") : NULL;
    ok(pIsWellFormedTag != NULL, "IsWellFormedTag is missing\n");
    if (!pIsWellFormedTag)
        return;

    ok_bool_false(pIsWellFormedTag(NULL), "NULL was");
    for (i = 0; i < _countof(Tags); i++)
        ok(pIsWellFormedTag(Tags[i].Tag) == Tags[i].Valid, "\"%S\" is expected to be %d\n", Tags[i].Tag, Tags[i].Valid);
    TestRandomTags();
    TestCharacters();
}
