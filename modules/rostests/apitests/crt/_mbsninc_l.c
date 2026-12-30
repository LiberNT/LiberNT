/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test _mbsninc_l edge cases
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */
#include <apitest.h>
#include <locale.h>

typedef unsigned char *(CDECL *PFN_mbsninc_l)(const unsigned char *, size_t, void *);
typedef char *(CDECL *PFN_setlocale)(int, const char *);

static PFN_mbsninc_l pfn;
static PFN_setlocale pfn_setlocale;

static void check_inc(const char *name,
                      const unsigned char *str,
                      size_t count,
                      unsigned int expected_offset,
                      unsigned int expected_byte)
{
    unsigned char *ret;
    int err;

    *_errno() = 0;
    ret = pfn(str, count, NULL);
    err = *_errno();
    ok(ret == str + expected_offset, "%s: offset %u, expected %u\n",
       name, ret ? (unsigned int)(ret - str) : 9999, expected_offset);
    ok(ret != NULL && *ret == expected_byte, "%s: byte %02x, expected %02x\n",
       name, ret ? *ret : 0xff, expected_byte);
    ok(err == 0, "%s: errno %d, expected 0\n", name, err);
}

START_TEST(_mbsninc_l)
{
    HMODULE dll = LoadLibraryA(TEST_DLL_NAME);
    static const unsigned char abc[] = "abc";
    static const unsigned char anul[] = { 'a', 0, 'b', 0 };
    static const unsigned char two[] = { 0x82, 0xa0, 0x82, 0xa1, 0 };
    static const unsigned char lonelead[] = { 0x82, 0, 0x41, 0 };
    static const unsigned char badtrail[] = { 0x82, 0x20, 0x41, 0 };
    static const unsigned char leadend[] = { 0x41, 0x82, 0 };
    char *locale;
    int err;

    ok(dll != NULL, "LoadLibraryA(%s) failed\n", TEST_DLL_NAME);
    if (!dll)
        return;
    pfn = (PFN_mbsninc_l)GetProcAddress(dll, "_mbsninc_l");
    ok(pfn != NULL, "missing _mbsninc_l\n");
    if (!pfn)
        return;
    pfn_setlocale = (PFN_setlocale)GetProcAddress(dll, "setlocale");
    ok(pfn_setlocale != NULL, "missing setlocale\n");
    if (!pfn_setlocale)
        return;

    *_errno() = 0;
    ok(pfn(NULL, 0, NULL) == NULL, "null count zero did not return NULL\n");
    err = *_errno();
    ok(err == 0, "null count zero errno %d, expected 0\n", err);
    *_errno() = 0;
    ok(pfn(NULL, 1, NULL) == NULL, "null count nonzero did not return NULL\n");
    err = *_errno();
    ok(err == 0, "null count nonzero errno %d, expected 0\n", err);

    check_inc("abc-n0", abc, 0, 0, 0x61);
    check_inc("abc-n1", abc, 1, 1, 0x62);
    check_inc("abc-n3", abc, 3, 3, 0x00);
    check_inc("abc-n4", abc, 4, 3, 0x00);
    check_inc("abc-n100", abc, 100, 3, 0x00);
    check_inc("anul-n2", anul, 2, 1, 0x00);

    locale = pfn_setlocale(LC_CTYPE, "Japanese_Japan.932");
    ok(locale != NULL, "setlocale Japanese_Japan.932 failed\n");
    if (!locale)
        return;

    check_inc("cp932-two-n0", two, 0, 0, 0x82);
    check_inc("cp932-two-n1", two, 1, 1, 0xa0);
    check_inc("cp932-two-n2", two, 2, 2, 0x82);
    check_inc("cp932-two-n3", two, 3, 3, 0xa1);
    check_inc("cp932-two-n100", two, 100, 4, 0x00);
    check_inc("cp932-lonelead-n1", lonelead, 1, 1, 0x00);
    check_inc("cp932-lonelead-n2", lonelead, 2, 1, 0x00);
    check_inc("cp932-badtrail-n1", badtrail, 1, 1, 0x20);
    check_inc("cp932-badtrail-n2", badtrail, 2, 2, 0x41);
    check_inc("cp932-leadend-n1", leadend, 1, 1, 0x82);
    check_inc("cp932-leadend-n2", leadend, 2, 2, 0x00);

    pfn_setlocale(LC_CTYPE, "C");
}
