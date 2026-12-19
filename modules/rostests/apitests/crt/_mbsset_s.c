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
typedef void *(CDECL *PFN_create_locale)(int, const char *);
typedef void (CDECL *PFN_free_locale)(void *);

static PFN_mbsset_s pfn;
static PFN_mbsset_s_l pfn_l;
static PFN_setlocale pfn_setlocale;
static PFN_create_locale pfn_create_locale;
static PFN_free_locale pfn_free_locale;

static void check_l(const char *name, const unsigned char *input, size_t size,
                    unsigned int value, void *loc, int expected_ret, int expected_err,
                    const unsigned char *expected)
{
    unsigned char b[16];
    int ret, err;
    int expected_errno;
    memcpy(b, input, sizeof(b));
    *_errno() = 7;
    ret = pfn_l(b, size, value, loc);
    err = *_errno();
    expected_errno = expected_err == 0 ? 7 : expected_err;
    ok(ret == expected_ret, "%s: ret %d, expected %d\n", name, ret, expected_ret);
    ok(err == expected_errno, "%s: errno %d, expected %d\n", name, err, expected_errno);
    ok(!memcmp(b, expected, sizeof(b)), "%s: hex %02x %02x %02x %02x %02x %02x %02x %02x\n",
       name, b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7]);
}

static void check_plain(const char *name, const unsigned char *input, size_t size,
                        unsigned int value, int expected_ret, int expected_err,
                        const unsigned char *expected)
{
    unsigned char b[16];
    int ret, err;
    int expected_errno;
    memcpy(b, input, sizeof(b));
    *_errno() = 7;
    ret = pfn(b, size, value);
    err = *_errno();
    expected_errno = expected_err == 0 ? 7 : expected_err;
    ok(ret == expected_ret, "%s: ret %d, expected %d\n", name, ret, expected_ret);
    ok(err == expected_errno, "%s: errno %d, expected %d\n", name, err, expected_errno);
    ok(!memcmp(b, expected, sizeof(b)), "%s: hex %02x %02x %02x %02x %02x %02x %02x %02x\n",
       name, b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7]);
}

static void expect_pairs(unsigned char *out, unsigned int value, int pairs)
{
    int i;
    memset(out, 0, 16);
    for (i = 0; i < pairs; i++)
    {
        out[i * 2] = (unsigned char)(value >> 8);
        out[i * 2 + 1] = (unsigned char)value;
    }
}

static void expect_bytes(unsigned char *out, unsigned char value, int count)
{
    memset(out, 0, 16);
    memset(out, value, count);
}

START_TEST(_mbsset_s)
{
    HMODULE dll = LoadLibraryA(TEST_DLL_NAME);
    static const unsigned char zeros[16] = {0};
    static const unsigned char allA[16] = { 'A','A','A','A','A','A','A','A','A','A','A','A','A','A','A','A' };
    static const unsigned char abc[16] = { 'a','b','c',0 };
    static const unsigned char xxx[16] = { 'x','x','x',0 };
    static const unsigned char ascii4[16] = { 'a','b','c','d',0 };
    static const unsigned char ascii3[16] = { 'a','b','c',0 };
    static const unsigned char fourdb[16] = { 0x82,0xa0,0x82,0xa1,0x82,0xa2,0x82,0xa3,0 };
    unsigned char expected[16];
    unsigned char unterm_expected[16];
    unsigned char invalid_expected[16];
    unsigned char odd_expected[16];
    void *loc;
    int ret, err;
    char *locale;

    ok(dll != NULL, "LoadLibraryA(%s) failed\n", TEST_DLL_NAME);
    if (!dll) return;
    pfn = (PFN_mbsset_s)GetProcAddress(dll, "_mbsset_s");
    pfn_l = (PFN_mbsset_s_l)GetProcAddress(dll, "_mbsset_s_l");
    pfn_setlocale = (PFN_setlocale)GetProcAddress(dll, "setlocale");
    pfn_create_locale = (PFN_create_locale)GetProcAddress(dll, "_create_locale");
    pfn_free_locale = (PFN_free_locale)GetProcAddress(dll, "_free_locale");
    ok(pfn != NULL, "missing _mbsset_s\n");
    ok(pfn_l != NULL, "missing _mbsset_s_l\n");
    ok(pfn_setlocale != NULL, "missing setlocale\n");
    ok(pfn_create_locale != NULL, "missing _create_locale\n");
    if (!pfn || !pfn_l || !pfn_setlocale || !pfn_create_locale) return;

    *_errno() = 7; ret = pfn_l(NULL, 0, 'x', NULL); err = *_errno();
    ok(ret == EINVAL && err == EINVAL, "null size zero ret %d errno %d\n", ret, err);
    *_errno() = 7; ret = pfn_l(NULL, 4, 'x', NULL); err = *_errno();
    ok(ret == EINVAL && err == EINVAL, "null ret %d errno %d\n", ret, err);

    memcpy(unterm_expected, allA, sizeof(unterm_expected));
    unterm_expected[0] = 0;
    unterm_expected[1] = 'x';
    unterm_expected[2] = 'x';
    check_l("unterminated-size4", allA, 4, 'x', NULL, EINVAL, EINVAL, unterm_expected);
    check_l("empty", zeros, 4, 'x', NULL, 0, 0, zeros);
    check_l("abc-size4", abc, 4, 'x', NULL, 0, 0, xxx);
    check_l("abc-size8", abc, 8, 'x', NULL, 0, 0, xxx);
    check_l("zero-value", abc, 4, 0, NULL, 0, 0, zeros);

    locale = pfn_setlocale(LC_CTYPE, "Japanese_Japan.932");
    ok(locale != NULL, "setlocale Japanese_Japan.932 failed\n");
    loc = pfn_create_locale(LC_CTYPE, "Japanese_Japan.932");
    ok(loc != NULL, "_create_locale Japanese_Japan.932 failed\n");
    if (!locale || !loc) return;

    expect_bytes(expected, 0xa4, 8);
    check_l("lnull-valid-is-bytewise", fourdb, 16, 0x82a4, NULL, 0, 0, expected);
    expect_bytes(expected, 0x82, 8);
    check_l("lnull-reversed-is-bytewise", fourdb, 16, 0xa482, NULL, 0, 0, expected);

    expect_pairs(expected, 0x82a4, 4);
    check_l("lexplicit-valid", fourdb, 16, 0x82a4, loc, 0, 0, expected);
    expect_pairs(expected, 0x823f, 4);
    check_l("lexplicit-invalid-trail-byte", fourdb, 16, 0x823f, loc, 0, 0, expected);
    memcpy(invalid_expected, fourdb, sizeof(invalid_expected));
    invalid_expected[0] = 0;
    check_l("lexplicit-high-zero-lead", fourdb, 16, 0x0082, loc, EILSEQ, EILSEQ, invalid_expected);
    check_l("lexplicit-reversed", fourdb, 16, 0xa482, loc, EILSEQ, EILSEQ, invalid_expected);
    check_l("lexplicit-low-zero", fourdb, 16, 0x8200, loc, EILSEQ, EILSEQ, invalid_expected);
    check_l("lexplicit-high-not-lead", fourdb, 16, 0x2041, loc, EILSEQ, EILSEQ, invalid_expected);

    expect_pairs(expected, 0x82a4, 2);
    check_l("lexplicit-ascii-even", ascii4, 16, 0x82a4, loc, 0, 0, expected);
    memset(odd_expected, 0, sizeof(odd_expected));
    odd_expected[0] = 0x82;
    odd_expected[1] = 0xa4;
    check_l("lexplicit-ascii-odd", ascii3, 16, 0x82a4, loc, EILSEQ, EILSEQ, odd_expected);

    check_plain("plain-valid-high-invalid", fourdb, 16, 0x82a4, EILSEQ, EILSEQ, invalid_expected);
    expect_bytes(expected, 0x82, 8);
    check_plain("plain-high-zero", fourdb, 16, 0x0082, 0, 0, expected);
    expect_bytes(expected, 'x', 3);
    check_plain("plain-ascii", abc, 4, 'x', 0, 0, expected);

    if (pfn_free_locale)
        pfn_free_locale(loc);
    pfn_setlocale(LC_CTYPE, "C");
}
