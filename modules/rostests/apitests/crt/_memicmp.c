/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for _memicmp
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

typedef int (CDECL *PFN_memicmp)(const void *, const void *, size_t);

static void probe(PFN_memicmp fn, const char *name, unsigned char c1, unsigned char c2, int expected)
{
    unsigned char s1[2] = { c1, 0 };
    unsigned char s2[2] = { c2, 0 };
    int ret = fn(s1, s2, 1);
    ok(ret == expected, "%s: got %d, expected %d\n", name, ret, expected);
}

static void probe_len(PFN_memicmp fn, const char *name, const void *s1, const void *s2, size_t len, int expected)
{
    int ret = fn(s1, s2, len);
    ok(ret == expected, "%s: got %d, expected %d\n", name, ret, expected);
}

START_TEST(_memicmp)
{
    static const char abc[] = "abc";
    static const char aBd[] = "aBd";
    HMODULE dll = LoadLibraryA(TEST_DLL_NAME);
    PFN_memicmp pmemicmp;

    ok(dll != NULL, "LoadLibraryA(%s) failed\n", TEST_DLL_NAME);
    if (!dll)
        return;

    pmemicmp = (PFN_memicmp)GetProcAddress(dll, "_memicmp");
    ok(pmemicmp != NULL, "GetProcAddress(%s, _memicmp) failed\n", TEST_DLL_NAME);
    if (!pmemicmp)
        return;

    probe_len(pmemicmp, "len0-null", NULL, NULL, 0, 0);
    probe_len(pmemicmp, "abc-aBd-2", abc, aBd, 2, 0);
    probe_len(pmemicmp, "abc-aBd-3", abc, aBd, 3, -1);
    probe(pmemicmp, "a-Z", 'a', 'Z', -25);
    probe(pmemicmp, "Z-a", 'Z', 'a', 25);
    probe(pmemicmp, "c-d", 'c', 'd', -1);
    probe(pmemicmp, "A-a", 'A', 'a', 0);
    probe(pmemicmp, "a-z", 'a', 'z', -25);
    probe(pmemicmp, "80-81", 0x80, 0x81, -1);
    probe(pmemicmp, "81-80", 0x81, 0x80, 1);
    probe(pmemicmp, "80-A", 0x80, 'A', 31);
    probe(pmemicmp, "A-80", 'A', 0x80, -31);
    probe(pmemicmp, "ff-fe", 0xff, 0xfe, 1);
    probe(pmemicmp, "fe-ff", 0xfe, 0xff, -1);
    probe(pmemicmp, "ff-A", 0xff, 'A', 158);
    probe(pmemicmp, "A-ff", 'A', 0xff, -158);
    probe(pmemicmp, "bf-a", 0xbf, 'a', 94);
    probe(pmemicmp, "a-bf", 'a', 0xbf, -94);
    probe(pmemicmp, "c0-e0", 0xc0, 0xe0, -32);
    probe(pmemicmp, "e0-c0", 0xe0, 0xc0, 32);
    probe(pmemicmp, "df-ff", 0xdf, 0xff, -32);
    probe(pmemicmp, "ff-df", 0xff, 0xdf, 32);
    probe(pmemicmp, "8a-9a", 0x8a, 0x9a, -16);
    probe(pmemicmp, "9a-8a", 0x9a, 0x8a, 16);
}
