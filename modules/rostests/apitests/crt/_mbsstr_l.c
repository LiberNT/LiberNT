/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test _mbsstr_l edge cases
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */
#include <apitest.h>
#include <locale.h>

typedef unsigned char *(CDECL *PFN_mbsstr_l)(const unsigned char *, const unsigned char *, void *);
typedef char *(CDECL *PFN_setlocale)(int, const char *);
static PFN_mbsstr_l pfn;
static PFN_setlocale pfn_setlocale;

static unsigned int call_search(const unsigned char *hay, const unsigned char *needle, unsigned char **ret)
{
    unsigned int exc = 0;
    *_errno() = 0;
    _SEH2_TRY
    {
        *ret = pfn(hay, needle, NULL);
    }
    _SEH2_EXCEPT(exc = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER)
    {
        *ret = NULL;
    }
    _SEH2_END;
    return exc;
}

static void check_found(const char *name, const unsigned char *hay, const unsigned char *needle,
                        unsigned int expected_offset, unsigned int expected_byte)
{
    unsigned char *ret = NULL;
    unsigned int exc = call_search(hay, needle, &ret);
    int err = *_errno();
    ok(exc == 0, "%s: exception %08x\n", name, exc);
    ok(ret == hay + expected_offset, "%s: offset %u, expected %u\n",
       name, ret ? (unsigned int)(ret - hay) : 9999, expected_offset);
    ok(ret != NULL && *ret == expected_byte, "%s: byte %02x, expected %02x\n",
       name, ret ? *ret : 0xff, expected_byte);
    ok(err == 0, "%s: errno %d, expected 0\n", name, err);
}

static void check_notfound(const char *name, const unsigned char *hay, const unsigned char *needle)
{
    unsigned char *ret = NULL;
    unsigned int exc = call_search(hay, needle, &ret);
    int err = *_errno();
    ok(exc == 0, "%s: exception %08x\n", name, exc);
    ok(ret == NULL, "%s: returned %p, expected NULL\n", name, ret);
    ok(err == 0, "%s: errno %d, expected 0\n", name, err);
}

static void check_crash(const char *name, const unsigned char *hay, const unsigned char *needle)
{
    unsigned char *ret = NULL;
    unsigned int exc = call_search(hay, needle, &ret);
    int err = *_errno();
    ok(exc == 0xc0000005u, "%s: exception %08x, expected access violation\n", name, exc);
    ok(err == 0, "%s: errno %d, expected 0\n", name, err);
}

START_TEST(_mbsstr_l)
{
    HMODULE dll = LoadLibraryA(TEST_DLL_NAME);
    static const unsigned char abc[] = "abcabc";
    static const unsigned char bc[] = "bc";
    static const unsigned char empty[] = "";
    static const unsigned char x[] = "x";
    static const unsigned char trailhay[] = { 0x82, 0xa0, 0xa0, 0 };
    static const unsigned char trailneedle[] = { 0xa0, 0 };
    static const unsigned char dbcs[] = { 0x82, 0xa0, 0 };
    static const unsigned char two[] = { 0x82, 0xa0, 0x82, 0xa0, 0 };
    char *locale;

    ok(dll != NULL, "LoadLibraryA(%s) failed\n", TEST_DLL_NAME);
    if (!dll) return;
    pfn = (PFN_mbsstr_l)GetProcAddress(dll, "_mbsstr_l");
    ok(pfn != NULL, "missing _mbsstr_l\n");
    if (!pfn) return;
    pfn_setlocale = (PFN_setlocale)GetProcAddress(dll, "setlocale");
    ok(pfn_setlocale != NULL, "missing setlocale\n");
    if (!pfn_setlocale) return;

    check_crash("null-null", NULL, NULL);
    check_notfound("null-empty", NULL, empty);
    check_crash("null-x", NULL, x);
    check_crash("abc-null", abc, NULL);
    check_found("abc-empty", abc, empty, 0, 0x61);
    check_found("abc-bc", abc, bc, 1, 0x62);
    check_notfound("abc-x", abc, x);

    locale = pfn_setlocale(LC_CTYPE, "Japanese_Japan.932");
    ok(locale != NULL, "setlocale Japanese_Japan.932 failed\n");
    if (!locale) return;
    check_found("cp932-trailhay-trailneedle", trailhay, trailneedle, 1, 0xa0);
    check_found("cp932-two-dbcs", two, dbcs, 0, 0x82);
    check_found("cp932-two-trailneedle", two, trailneedle, 1, 0xa0);
    pfn_setlocale(LC_CTYPE, "C");
}
