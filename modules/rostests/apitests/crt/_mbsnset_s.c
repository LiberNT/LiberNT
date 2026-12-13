/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test _mbsnset_s and _mbsnset_s_l edge cases
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */
#include <apitest.h>
#include <locale.h>

typedef int (CDECL *PFN_mbsnset_s)(unsigned char *, size_t, unsigned int, size_t);
typedef int (CDECL *PFN_mbsnset_s_l)(unsigned char *, size_t, unsigned int, size_t, void *);
typedef char *(CDECL *PFN_setlocale)(int, const char *);
typedef void *(CDECL *PFN_create_locale)(int, const char *);
typedef void (CDECL *PFN_free_locale)(void *);

static PFN_mbsnset_s pfn;
static PFN_mbsnset_s_l pfn_l;
static PFN_setlocale pfn_setlocale;
static PFN_create_locale pfn_create_locale;
static PFN_free_locale pfn_free_locale;

static void check_l(const char *name, const unsigned char *input, size_t size,
                    unsigned int value, size_t count, void *loc,
                    int expected_ret, int expected_err, const unsigned char *expected)
{
    unsigned char b[16];
    int ret, err;
    int expected_errno;
    memcpy(b, input, sizeof(b));
    *_errno() = 7;
    ret = pfn_l(b, size, value, count, loc);
    err = *_errno();
    expected_errno = expected_err == 0 ? 7 : expected_err;
    ok(ret == expected_ret, "%s: ret %d, expected %d\n", name, ret, expected_ret);
    ok(err == expected_errno, "%s: errno %d, expected %d\n", name, err, expected_errno);
    ok(!memcmp(b, expected, sizeof(b)), "%s: hex %02x %02x %02x %02x %02x %02x %02x %02x\n",
       name, b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7]);
}

static void check_plain(const char *name, const unsigned char *input, size_t size,
                        unsigned int value, size_t count,
                        int expected_ret, int expected_err, const unsigned char *expected)
{
    unsigned char b[16];
    int ret, err;
    int expected_errno;
    memcpy(b, input, sizeof(b));
    *_errno() = 7;
    ret = pfn(b, size, value, count);
    err = *_errno();
    expected_errno = expected_err == 0 ? 7 : expected_err;
    ok(ret == expected_ret, "%s: ret %d, expected %d\n", name, ret, expected_ret);
    ok(err == expected_errno, "%s: errno %d, expected %d\n", name, err, expected_errno);
    ok(!memcmp(b, expected, sizeof(b)), "%s: hex %02x %02x %02x %02x %02x %02x %02x %02x\n",
       name, b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7]);
}

static void apply_bytes(unsigned char *out, const unsigned char *input,
                        unsigned char value, size_t count)
{
    memcpy(out, input, 16);
    memset(out, value, count);
}

static void apply_pairs(unsigned char *out, const unsigned char *input,
                        unsigned int value, size_t count)
{
    size_t i;
    memcpy(out, input, 16);
    for (i = 0; i < count; i++)
    {
        out[i * 2] = (unsigned char)(value >> 8);
        out[i * 2 + 1] = (unsigned char)value;
    }
}

START_TEST(_mbsnset_s)
{
    HMODULE dll = LoadLibraryA(TEST_DLL_NAME);
    static const unsigned char allA[16] = { 'A','A','A','A','A','A','A','A','A','A','A','A','A','A','A','A' };
    static const unsigned char abc[16] = { 'a','b','c',0 };
    static const unsigned char ascii4[16] = { 'a','b','c','d',0 };
    static const unsigned char orphan[16] = { 0x82,0xa0,0x82,0 };
    static const unsigned char fourdb[16] = { 0x82,0xa0,0x82,0xa1,0x82,0xa2,0x82,0xa3,0 };
    unsigned char expected[16];
    unsigned char invalid_expected[16];
    void *loc;
    int ret, err;
    char *locale;

    ok(dll != NULL, "LoadLibraryA(%s) failed\n", TEST_DLL_NAME);
    if (!dll) return;
    pfn = (PFN_mbsnset_s)GetProcAddress(dll, "_mbsnset_s");
    pfn_l = (PFN_mbsnset_s_l)GetProcAddress(dll, "_mbsnset_s_l");
    pfn_setlocale = (PFN_setlocale)GetProcAddress(dll, "setlocale");
    pfn_create_locale = (PFN_create_locale)GetProcAddress(dll, "_create_locale");
    pfn_free_locale = (PFN_free_locale)GetProcAddress(dll, "_free_locale");
    ok(pfn != NULL, "missing _mbsnset_s\n");
    ok(pfn_l != NULL, "missing _mbsnset_s_l\n");
    ok(pfn_setlocale != NULL, "missing setlocale\n");
    ok(pfn_create_locale != NULL, "missing _create_locale\n");
    if (!pfn || !pfn_l || !pfn_setlocale || !pfn_create_locale) return;

    *_errno() = 7; ret = pfn_l(NULL, 0, 'x', 0, NULL); err = *_errno();
    ok(ret == 0 && err == 7, "null count zero ret %d errno %d\n", ret, err);
    *_errno() = 7; ret = pfn_l(NULL, 0, 'x', 1, NULL); err = *_errno();
    ok(ret == EINVAL && err == EINVAL, "null size zero ret %d errno %d\n", ret, err);
    *_errno() = 7; ret = pfn_l(NULL, 4, 'x', 1, NULL); err = *_errno();
    ok(ret == EINVAL && err == EINVAL, "null ret %d errno %d\n", ret, err);
    *_errno() = 7; ret = pfn_l(NULL, 4, 'x', 0, NULL); err = *_errno();
    ok(ret == EINVAL && err == EINVAL, "null count zero nonzero size ret %d errno %d\n", ret, err);

    memcpy(expected, allA, sizeof(expected)); expected[0] = 0;
    check_l("unterminated-count0", allA, 4, 'x', 0, NULL, EINVAL, EINVAL, expected);
    check_l("abc-count0", abc, 4, 'x', 0, NULL, 0, 0, abc);
    apply_bytes(expected, abc, 'x', 1);
    check_l("abc-count1", abc, 4, 'x', 1, NULL, 0, 0, expected);
    apply_bytes(expected, abc, 'x', 2);
    check_l("abc-count2", abc, 4, 'x', 2, NULL, 0, 0, expected);
    apply_bytes(expected, abc, 'x', 3);
    check_l("abc-count10", abc, 4, 'x', 10, NULL, 0, 0, expected);

    memcpy(expected, allA, sizeof(expected));
    expected[0] = 0;
    check_l("unterminated-count1", allA, 4, 'x', 1, NULL, EINVAL, EINVAL, expected);
    expected[1] = 'x';
    expected[2] = 'x';
    check_l("unterminated-count10", allA, 4, 'x', 10, NULL, EINVAL, EINVAL, expected);

    locale = pfn_setlocale(LC_CTYPE, "Japanese_Japan.932");
    ok(locale != NULL, "setlocale Japanese_Japan.932 failed\n");
    loc = pfn_create_locale(LC_CTYPE, "Japanese_Japan.932");
    ok(loc != NULL, "_create_locale Japanese_Japan.932 failed\n");
    if (!locale || !loc) return;

    apply_bytes(expected, fourdb, 0xa4, 1);
    check_l("lnull-valid-count1", fourdb, 16, 0x82a4, 1, NULL, 0, 0, expected);
    apply_bytes(expected, fourdb, 0xa4, 2);
    check_l("lnull-valid-count2", fourdb, 16, 0x82a4, 2, NULL, 0, 0, expected);
    apply_bytes(expected, fourdb, 0xa4, 3);
    check_l("lnull-valid-count3", fourdb, 16, 0x82a4, 3, NULL, 0, 0, expected);

    apply_pairs(expected, fourdb, 0x82a4, 1);
    check_l("lexplicit-count1", fourdb, 16, 0x82a4, 1, loc, 0, 0, expected);
    apply_pairs(expected, fourdb, 0x82a4, 2);
    check_l("lexplicit-count2", fourdb, 16, 0x82a4, 2, loc, 0, 0, expected);
    apply_pairs(expected, fourdb, 0x82a4, 4);
    check_l("lexplicit-count4", fourdb, 16, 0x82a4, 4, loc, 0, 0, expected);
    check_l("lexplicit-count5", fourdb, 16, 0x82a4, 5, loc, 0, 0, expected);

    apply_pairs(expected, ascii4, 0x82a4, 1);
    check_l("lexplicit-ascii4-count1", ascii4, 16, 0x82a4, 1, loc, 0, 0, expected);
    apply_pairs(expected, ascii4, 0x82a4, 2);
    check_l("lexplicit-ascii4-count2", ascii4, 16, 0x82a4, 2, loc, 0, 0, expected);
    check_l("lexplicit-ascii4-count3", ascii4, 16, 0x82a4, 3, loc, 0, 0, expected);

    apply_pairs(expected, orphan, 0x82a4, 1);
    check_l("lexplicit-orphan-count1", orphan, 16, 0x82a4, 1, loc, 0, 0, expected);
    memset(expected, 0, sizeof(expected));
    expected[0] = 0x82;
    expected[1] = 0xa4;
    check_l("lexplicit-orphan-count2", orphan, 16, 0x82a4, 2, loc, EILSEQ, EILSEQ, expected);

    memcpy(invalid_expected, fourdb, sizeof(invalid_expected));
    invalid_expected[0] = 0;
    check_l("lexplicit-reversed", fourdb, 16, 0xa482, 2, loc, EILSEQ, EILSEQ, invalid_expected);
    check_l("lexplicit-low-zero", fourdb, 16, 0x8200, 2, loc, EILSEQ, EILSEQ, invalid_expected);
    check_l("lexplicit-high-not-lead", fourdb, 16, 0x2041, 2, loc, EILSEQ, EILSEQ, invalid_expected);
    check_l("lexplicit-high-zero-lead", fourdb, 16, 0x0082, 2, loc, EILSEQ, EILSEQ, invalid_expected);
    memcpy(expected, fourdb, sizeof(expected)); expected[0] = 'x'; expected[1] = ' ';
    check_l("lexplicit-single-overlap1", fourdb, 16, 'x', 1, loc, EILSEQ, EILSEQ, expected);
    memcpy(expected, fourdb, sizeof(expected)); expected[0] = 'x'; expected[1] = 'x';
    check_l("lexplicit-single-overlap2", fourdb, 16, 'x', 2, loc, 0, 0, expected);
    memcpy(expected, fourdb, sizeof(expected)); expected[0] = 'x'; expected[1] = 'x'; expected[2] = 'x'; expected[3] = ' ';
    check_l("lexplicit-single-overlap3", fourdb, 16, 'x', 3, loc, EILSEQ, EILSEQ, expected);

    check_plain("plain-valid-high-invalid", fourdb, 16, 0x82a4, 2, EILSEQ, EILSEQ, invalid_expected);
    apply_bytes(expected, fourdb, 0x82, 1);
    check_plain("plain-high-zero-count1", fourdb, 16, 0x0082, 1, 0, 0, expected);
    apply_bytes(expected, fourdb, 0x82, 3);
    check_plain("plain-high-zero-count3", fourdb, 16, 0x0082, 3, 0, 0, expected);
    apply_bytes(expected, abc, 'x', 2);
    check_plain("plain-ascii", abc, 4, 'x', 2, 0, 0, expected);

    if (pfn_free_locale)
        pfn_free_locale(loc);
    pfn_setlocale(LC_CTYPE, "C");
}
