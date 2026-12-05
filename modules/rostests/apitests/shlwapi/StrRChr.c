/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the end bound of StrRChrA, StrRChrW, StrRChrIA and StrRChrIW
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <shlwapi.h>

static void
TestStrRChrA(void)
{
    static const char source[] = "aAaA";
    const char *ret;

    ret = StrRChrA(source, source + 2, 'a');
    ok(ret == source, "Bounded search returned %p, expected %p\n", ret, source);
    ret = StrRChrA(source, source + 1, 'A');
    ok(!ret, "Found the excluded end character at %p\n", ret);
    ret = StrRChrA(source, source, 'a');
    ok(!ret, "Found a character in an empty range at %p\n", ret);
}

static void
TestStrRChrW(void)
{
    static const WCHAR source[] = L"aAaA";
    const WCHAR *ret;

    ret = StrRChrW(source, source + 2, L'a');
    ok(ret == source, "Bounded search returned %p, expected %p\n", ret, source);
    ret = StrRChrW(source, source + 1, L'A');
    ok(!ret, "Found the excluded end character at %p\n", ret);
    ret = StrRChrW(source, source, L'a');
    ok(!ret, "Found a character in an empty range at %p\n", ret);
}

static void
TestStrRChrIA(void)
{
    static const char source[] = "aAaA";
    const char *ret;

    ret = StrRChrIA(source, NULL, 'a');
    ok(ret == source + 3, "Unbounded search returned %p, expected %p\n", ret, source + 3);
    ret = StrRChrIA(source, source + 2, 'a');
    ok(ret == source + 1, "Bounded search returned %p, expected %p\n", ret, source + 1);
    ret = StrRChrIA(source, source, 'a');
    ok(!ret, "Found a character in an empty range at %p\n", ret);
    ret = StrRChrIA(source, NULL, 'z');
    ok(!ret, "Found a character absent from the string at %p\n", ret);
}

static void
TestStrRChrIW(void)
{
    static const WCHAR source[] = L"aAaA";
    const WCHAR *ret = StrRChrIW(source, source, L'A');

    ok(!ret, "Found a character in an empty range at %p\n", ret);
}

START_TEST(StrRChr)
{
    TestStrRChrA();
    TestStrRChrW();
    TestStrRChrIA();
    TestStrRChrIW();
}
