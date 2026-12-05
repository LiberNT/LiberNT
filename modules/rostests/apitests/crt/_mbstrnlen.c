/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for _mbstrnlen
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */
#include <apitest.h>
#include <locale.h>

typedef size_t (CDECL *PFN_mbstrnlen)(const char *, size_t);
typedef int (CDECL *PFN_setmbcp)(int);

static PFN_mbstrnlen pfn;

static void probe(const char *name, const char *str, size_t maxsize, size_t expected_ret, int expected_errno)
{
    size_t ret;

    *_errno() = 0;
    ret = pfn(str, maxsize);
    ok(ret == expected_ret, "%s: got ret %lld, expected %lld\n",
       name, (long long)ret, (long long)expected_ret);
    ok(*_errno() == expected_errno, "%s: got errno %d, expected %d\n",
       name, *_errno(), expected_errno);
}

START_TEST(_mbstrnlen)
{
    static const char abc[] = "abc";
    static const char empty[] = "";
    static const char high[] = { 'A', 0x80, 0xff, 'Z', 0 };
    static const char cp932two[] = { 0x82, 0xa0, 0x82, 0xa2, 0 };
    static const char cp932badtrail[] = { 0x82, 'A', 0 };
    static const char cp932leadend[] = { 0x82, 0 };
    static const char cp932nullbad[] = { 0x82, 0xa0, 0, 0x82, 'A', 0 };
    static const char asciinullbad[] = { 'a', 0, 0x82, 'A', 0 };
    static const char cp932nullzeros[] = { 0x82, 0xa0, 0, 0, 0 };
    static const char asciinullzeros[] = { 'a', 0, 0, 0 };
    HMODULE dll = LoadLibraryA(TEST_DLL_NAME);
    PFN_setmbcp pfn_setmbcp;
    char *loc;

    ok(dll != NULL, "LoadLibraryA(%s) failed\n", TEST_DLL_NAME);
    if (!dll)
        return;
    pfn = (PFN_mbstrnlen)GetProcAddress(dll, "_mbstrnlen");
    ok(pfn != NULL, "missing _mbstrnlen\n");
    if (!pfn)
        return;
    pfn_setmbcp = (PFN_setmbcp)GetProcAddress(dll, "_setmbcp");

    probe("null-0", NULL, 0, (size_t)-1, 22);
    probe("null-1", NULL, 1, (size_t)-1, 22);
    probe("abc-0", abc, 0, 0, 0);
    probe("abc-1", abc, 1, 1, 0);
    probe("abc-2", abc, 2, 2, 0);
    probe("abc-3", abc, 3, 3, 0);
    probe("abc-4", abc, 4, 3, 0);
    probe("abc-100", abc, 100, 3, 0);
    probe("empty-0", empty, 0, 0, 0);
    probe("empty-1", empty, 1, 0, 0);
    probe("high-4", high, 4, 4, 0);
    probe("high-5", high, 5, 4, 0);
    probe("abc-intmax", abc, 2147483647u, 3, 0);
    probe("abc-intmax1", abc, 2147483648u, (size_t)-1, 22);
    probe("abc-sizemax", abc, (size_t)-1, (size_t)-1, 22);

    if (pfn_setmbcp)
        pfn_setmbcp(932);
    probe("setmbcp-two-4", cp932two, 4, 4, 0);
    probe("setmbcp-two-3", cp932two, 3, 3, 0);
    probe("setmbcp-badtrail-2", cp932badtrail, 2, 2, 0);

    loc = setlocale(LC_ALL, "Japanese_Japan.932");
    ok(loc != NULL, "setlocale Japanese_Japan.932 failed\n");
    if (loc)
    {
        probe("loc932-two-4", cp932two, 4, 4, 0);
        probe("loc932-two-5", cp932two, 5, 2, 0);
        probe("loc932-nullbad-5", cp932nullbad, 5, (size_t)-1, 42);
        probe("loc932-nullbad-6", cp932nullbad, 6, (size_t)-1, 42);
        probe("loc932-asciinullbad-4", asciinullbad, 4, (size_t)-1, 42);
        probe("loc932-nullzeros-5", cp932nullzeros, 5, 1, 0);
        probe("loc932-asciinullzeros-4", asciinullzeros, 4, 1, 0);
        probe("loc932-abc-0", abc, 0, (size_t)-1, 42);
        probe("loc932-empty-0", empty, 0, (size_t)-1, 42);
        probe("loc932-empty-1", empty, 1, 0, 0);
        probe("loc932-two-3", cp932two, 3, (size_t)-1, 42);
        probe("loc932-two-2", cp932two, 2, 2, 0);
        probe("loc932-two-1", cp932two, 1, (size_t)-1, 42);
        probe("loc932-badtrail-2", cp932badtrail, 2, (size_t)-1, 42);
        probe("loc932-leadend-1", cp932leadend, 1, (size_t)-1, 42);
        probe("loc932-high-5", high, 5, (size_t)-1, 42);
        probe("loc932-abc-3", abc, 3, 3, 0);
        setlocale(LC_ALL, "C");
    }
    if (pfn_setmbcp)
        pfn_setmbcp(0);
}
