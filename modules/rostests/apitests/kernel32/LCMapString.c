/*
 * PROJECT:     ReactOS api tests
 * LICENSE:     LGPL-2.0-or-later (https://spdx.org/licenses/LGPL-2.0-or-later)
 * PURPOSE:     Tests for LCMapString
 * COPYRIGHT:   Copyright 2024 Katayama Hirofumi MZ (katayama.hirofumi.mz@gmail.com)
 */

#include "precomp.h"

#undef ok_wstr_

static void
ok_wstr_(const char *file, int line, LPCWSTR x, LPCWSTR y)
{
    char buf1[100], buf2[100];
    lstrcpynA(buf1, wine_dbgstr_w(x), _countof(buf1));
    lstrcpynA(buf2, wine_dbgstr_w(y), _countof(buf2));
    ok_(file, line)(wcscmp(x, y) == 0, "Wrong string. Expected %s, got %s\n", buf2, buf1);
}

#undef ok_wstr
#define ok_wstr(x, y)     ok_wstr_(__FILE__, __LINE__, x, y)

// "ABab12ＡＢａｂ１２あアばバﾊﾟ万萬" in UTF-16
static const WCHAR c_target[] =
    L"ABab12\xff21\xff22\xff41\xff42\xff11\xff12\x3042\x30a2\x3070\x30d0\xff8a\xff9f\x4e07\x842c";

static void TEST_LCMapStringW(void)
{
    WCHAR results[100];

    LCMapStringW(0, LCMAP_FULLWIDTH, c_target, -1, results, _countof(results));
    ok_wstr(results, L"\xff21\xff22\xff41\xff42\xff11\xff12\xff21\xff22\xff41\xff42\xff11\xff12\x3042\x30a2\x3070\x30d0\x30d1\x4e07\x842c");

    LCMapStringW(0, LCMAP_HALFWIDTH, c_target, -1, results, _countof(results));
    ok_wstr(results, L"ABab12ABab12\x3042\xff71\x3070\xff8a\xff9e\xff8a\xff9f\x4e07\x842c");

    LCMapStringW(0, LCMAP_HIRAGANA, c_target, -1, results, _countof(results));
    ok_wstr(results, L"ABab12\xff21\xff22\xff41\xff42\xff11\xff12\x3042\x3042\x3070\x3070\xff8a\xff9f\x4e07\x842c");

    LCMapStringW(0, LCMAP_KATAKANA, c_target, -1, results, _countof(results));
    ok_wstr(results, L"ABab12\xff21\xff22\xff41\xff42\xff11\xff12\x30a2\x30a2\x30d0\x30d0\xff8a\xff9f\x4e07\x842c");

    LCMapStringW(0, LCMAP_LOWERCASE, c_target, -1, results, _countof(results));
    ok_wstr(results, L"abab12\xff41\xff42\xff41\xff42\xff11\xff12\x3042\x30a2\x3070\x30d0\xff8a\xff9f\x4e07\x842c");

    LCMapStringW(0, LCMAP_UPPERCASE, c_target, -1, results, _countof(results));
    ok_wstr(results, L"ABAB12\xff21\xff22\xff21\xff22\xff11\xff12\x3042\x30a2\x3070\x30d0\xff8a\xff9f\x4e07\x842c");

    LCMapStringW(0, LCMAP_SIMPLIFIED_CHINESE, c_target, -1, results, _countof(results));
    ok_wstr(results, L"ABab12\xff21\xff22\xff41\xff42\xff11\xff12\x3042\x30a2\x3070\x30d0\xff8a\xff9f\x4e07\x4e07");

    LCMapStringW(0, LCMAP_TRADITIONAL_CHINESE, c_target, -1, results, _countof(results));
    ok_wstr(results, L"ABab12\xff21\xff22\xff41\xff42\xff11\xff12\x3042\x30a2\x3070\x30d0\xff8a\xff9f\x842c\x842c");

    // Test broken reactos behavior
    LCMapStringW(LOCALE_INVARIANT, LCMAP_LOWERCASE, L"\x0104", -1, results, _countof(results));
    ok_wstr(results,L"\x0105");
}

/* Both Chinese maps over all characters: the number of changed characters and a CRC-32 of the results */
static void CheckChineseMap(DWORD Flag, UINT Changed, DWORD Checksum)
{
    DWORD Value = ~0u, Character;
    UINT Different = 0, Failed = 0;

    for (Character = 1; Character < 0x10000; Character++)
    {
        const WCHAR Source = (WCHAR)Character;
        WCHAR Result = 0;
        int Bit;

        if (Character >= 0xd800 && Character < 0xe000)
            continue;
        if (LCMapStringEx(L"zh-CN", Flag, &Source, 1, &Result, 1, NULL, NULL, 0) != 1)
            Failed++;
        Different += Result != Source;
        Value ^= Result;
        for (Bit = 0; Bit < 16; Bit++)
            Value = (Value >> 1) ^ (0xEDB88320 & (0 - (Value & 1)));
    }
    ok(!Failed, "0x%lx fails for %u characters\n", Flag, Failed);
    ok(Different == Changed, "0x%lx changes %u characters, not %u\n", Flag, Different, Changed);
    ok(Value == Checksum, "0x%lx has the checksum 0x%08lx\n", Flag, Value);
}

START_TEST(LCMapString)
{
    TEST_LCMapStringW();
    CheckChineseMap(LCMAP_TRADITIONAL_CHINESE, 2191, 0xfdfed435);
    CheckChineseMap(LCMAP_SIMPLIFIED_CHINESE, 2619, 0x6ea9dc3e);
}
