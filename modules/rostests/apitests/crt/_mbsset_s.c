/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test _mbsset_s and _mbsset_s_l edge cases
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */
#include <apitest.h>
#include <locale.h>

typedef int (CDECL *PFN_mbsset_s)(unsigned char *, size_t, unsigned int);
typedef int (CDECL *PFN_mbsset_s_l)(unsigned char *, size_t, unsigned int, void *);
typedef char *(CDECL *PFN_setlocale)(int, const char *);
static PFN_mbsset_s pfn;
static PFN_mbsset_s_l pfn_l;
static PFN_setlocale pfn_setlocale;

static void check_case(const char *name, const unsigned char *input, size_t size,
                       unsigned int value, int expected_ret, int expected_err,
                       const unsigned char *expected)
{
    unsigned char b[8];
    int ret, err;
    memcpy(b, input, sizeof(b));
    *_errno() = 0;
    ret = pfn_l(b, size, value, NULL);
    err = *_errno();
    ok(ret == expected_ret, "%s: ret %d, expected %d\n", name, ret, expected_ret);
    ok(err == expected_err, "%s: errno %d, expected %d\n", name, err, expected_err);
    ok(!memcmp(b, expected, sizeof(b)), "%s: hex %02x %02x %02x %02x %02x %02x %02x %02x\n",
       name, b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7]);
}

START_TEST(_mbsset_s)
{
    HMODULE dll = LoadLibraryA(TEST_DLL_NAME);
    static const unsigned char zeros[8] = {0};
    static const unsigned char allA[8] = { 'A','A','A','A','A','A','A','A' };
    static const unsigned char unterm4[8] = { 0,'x','x','A','A','A','A','A' };
    static const unsigned char abc[8] = { 'a','b','c',0,0,0,0,0 };
    static const unsigned char xxx[8] = { 'x','x','x',0,0,0,0,0 };
    static const unsigned char yyy[8] = { 'y','y','y',0,0,0,0,0 };
    static const unsigned char two[8] = { 0x82,0xa0,0x82,0xa1,0,0,0,0 };
    static const unsigned char twobyte[8] = { 0x82,0xa0,0,0,0,0,0,0 };
    static const unsigned char a4x4[8] = { 0xa4,0xa4,0xa4,0xa4,0,0,0,0 };
    static const unsigned char leadA[8] = { 'A',0x82,0,0,0,0,0,0 };
    static const unsigned char a4a4[8] = { 0xa4,0xa4,0,0,0,0,0,0 };
    static const unsigned char aa[8] = { 'A','A',0,0,0,0,0,0 };
    static const unsigned char ldl[8] = { 0x82,0x82,0,0,0,0,0,0 };
    unsigned char b[8];
    int ret, err;
    char *locale;

    ok(dll != NULL, "LoadLibraryA(%s) failed\n", TEST_DLL_NAME);
    if (!dll) return;
    pfn = (PFN_mbsset_s)GetProcAddress(dll, "_mbsset_s");
    pfn_l = (PFN_mbsset_s_l)GetProcAddress(dll, "_mbsset_s_l");
    pfn_setlocale = (PFN_setlocale)GetProcAddress(dll, "setlocale");
    ok(pfn != NULL, "missing _mbsset_s\n");
    ok(pfn_l != NULL, "missing _mbsset_s_l\n");
    ok(pfn_setlocale != NULL, "missing setlocale\n");
    if (!pfn || !pfn_l || !pfn_setlocale) return;

    *_errno() = 0; ret = pfn_l(NULL, 0, 'x', NULL); err = *_errno();
    ok(ret == EINVAL && err == EINVAL, "null size zero ret %d errno %d\n", ret, err);
    *_errno() = 0; ret = pfn_l(NULL, 4, 'x', NULL); err = *_errno();
    ok(ret == EINVAL && err == EINVAL, "null ret %d errno %d\n", ret, err);

    check_case("unterminated-size0", allA, 0, 'x', EINVAL, EINVAL, allA);
    check_case("unterminated-size4", allA, 4, 'x', EINVAL, EINVAL, unterm4);
    check_case("empty", zeros, 4, 'x', 0, 0, zeros);
    check_case("abc-size4", abc, 4, 'x', 0, 0, xxx);
    check_case("abc-size8", abc, 8, 'x', 0, 0, xxx);
    check_case("zero-value", abc, 4, 0, 0, 0, zeros);

    locale = pfn_setlocale(LC_CTYPE, "Japanese_Japan.932");
    ok(locale != NULL, "setlocale Japanese_Japan.932 failed\n");
    if (!locale) return;
    check_case("cp932-abc", abc, 4, 'x', 0, 0, xxx);
    check_case("cp932-double-byte-value", two, 8, 0x82a4, 0, 0, a4x4);
    check_case("cp932-trailing-lead", leadA, 8, 0x82a4, 0, 0, a4a4);
    check_case("cp932-low-zero", twobyte, 8, 0x8200, 0, 0, zeros);
    check_case("cp932-high-not-lead", twobyte, 8, 0x2041, 0, 0, aa);
    check_case("cp932-low-lead", twobyte, 8, 0x0082, 0, 0, ldl);

    memcpy(b, abc, sizeof(b));
    *_errno() = 0; ret = pfn(b, 4, 'y'); err = *_errno();
    ok(ret == 0 && err == 0, "plain ret %d errno %d\n", ret, err);
    ok(!memcmp(b, yyy, sizeof(b)), "plain hex %02x %02x %02x %02x\n", b[0], b[1], b[2], b[3]);
    pfn_setlocale(LC_CTYPE, "C");
}
