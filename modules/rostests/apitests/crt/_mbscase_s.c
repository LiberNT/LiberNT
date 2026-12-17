/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for secure multibyte string case conversion
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <apitest.h>
#include <locale.h>

typedef int (CDECL *PFN_MBSCASE_S)(unsigned char *, size_t);
typedef int (CDECL *PFN_MBSCASE_S_L)(unsigned char *, size_t, void *);
typedef char *(CDECL *PFN_SETLOCALE)(int, const char *);
typedef void *(CDECL *PFN_CREATE_LOCALE)(int, const char *);

static PFN_MBSCASE_S pfn_mbslwr_s;
static PFN_MBSCASE_S_L pfn_mbslwr_s_l;
static PFN_MBSCASE_S pfn_mbsupr_s;
static PFN_MBSCASE_S_L pfn_mbsupr_s_l;
static PFN_SETLOCALE pfn_setlocale;
static PFN_CREATE_LOCALE pfn_create_locale;

static void init_dst(unsigned char *dst, const void *bytes, size_t len)
{
    memset(dst, 0x55, 20);
    memcpy(dst, bytes, len);
}

static void run_case(BOOL upper, const char *name, unsigned char *dst, size_t size,
        const unsigned char *src, void *locale, BOOL plain,
        int expected_ret, const unsigned char *expected, size_t expected_len)
{
    int ret;
    int error;
    int expected_errno;

    *_errno() = 7;
    if (upper)
        ret = plain ? pfn_mbsupr_s(dst, size) : pfn_mbsupr_s_l(dst, size, locale);
    else
        ret = plain ? pfn_mbslwr_s(dst, size) : pfn_mbslwr_s_l(dst, size, locale);
    error = *_errno();
    expected_errno = expected_ret == 0 ? 7 : expected_ret;
    ok(ret == expected_ret, "%c-%s ret=%d expected=%d\n", upper ? 'u' : 'l', name, ret, expected_ret);
    ok(error == expected_errno, "%c-%s errno=%d expected=%d\n", upper ? 'u' : 'l', name, error, expected_errno);
    if (expected)
        ok(!memcmp(dst, expected, expected_len), "%c-%s bytes differ\n", upper ? 'u' : 'l', name);
}

static void run_null(BOOL upper, const char *name, size_t size, int expected_ret)
{
    int ret;
    int error;
    int expected_errno;

    *_errno() = 7;
    ret = upper ? pfn_mbsupr_s_l(NULL, size, NULL) : pfn_mbslwr_s_l(NULL, size, NULL);
    error = *_errno();
    expected_errno = expected_ret == 0 ? 7 : expected_ret;
    ok(ret == expected_ret, "%c-%s ret=%d expected=%d\n", upper ? 'u' : 'l', name, ret, expected_ret);
    ok(error == expected_errno, "%c-%s errno=%d expected=%d\n", upper ? 'u' : 'l', name, error, expected_errno);
}

START_TEST(_mbscase_s)
{
    HMODULE module;
    unsigned char dst[20];
    void *japanese;
    void *clocale;
    static const unsigned char asciiu[] = "ABxy";
    static const unsigned char asciil[] = "abXY";
    static const unsigned char fullu[] = {0x82, 0x60, 0x82, 0x61, 0};
    static const unsigned char fulll[] = {0x82, 0x81, 0x82, 0x82, 0};
    static const unsigned char orphan[] = {0x82, 0};
    static const unsigned char badtrail[] = {0x82, 0x20, 0};
    static const unsigned char lateorphan[] = {'A', 0x82, 0};
    static const unsigned char leadx[] = {0x82, 'x', 0};
    static const unsigned char context[] = {0x82, 0x82, 'A', 0};
    static const unsigned char exp_sentinel_ascii_l[] = {0x61,0x62,0x58,0x59,0x00,0x55,0x55,0x55,0x55,0x55,0x55,0x55};
    static const unsigned char exp_sentinel_ascii_u[] = {0x41,0x42,0x78,0x79,0x00,0x55,0x55,0x55,0x55,0x55,0x55,0x55};
    static const unsigned char exp_empty[] = {0x00,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55};
    static const unsigned char exp_ascii_l[] = {0x61,0x62,0x78,0x79,0x00,0x55,0x55,0x55,0x55,0x55,0x55,0x55};
    static const unsigned char exp_ascii_u[] = {0x41,0x42,0x58,0x59,0x00,0x55,0x55,0x55,0x55,0x55,0x55,0x55};
    static const unsigned char exp_unterm_l[] = {0x00,0x62,0x58,0x59,0x00,0x55,0x55,0x55,0x55,0x55,0x55,0x55};
    static const unsigned char exp_unterm_u[] = {0x00,0x42,0x78,0x79,0x00,0x55,0x55,0x55,0x55,0x55,0x55,0x55};
    static const unsigned char exp_fullu[] = {0x82,0x60,0x82,0x61,0x00,0x55,0x55,0x55,0x55,0x55,0x55,0x55};
    static const unsigned char exp_fulll[] = {0x82,0x81,0x82,0x82,0x00,0x55,0x55,0x55,0x55,0x55,0x55,0x55};
    static const unsigned char exp_fullu_byteup[] = {0x82,0x60,0x82,0x41,0x00,0x55,0x55,0x55,0x55,0x55,0x55,0x55};
    static const unsigned char exp_unterm_full_l[] = {0x00,0x81,0x82,0x82,0x00,0x55,0x55,0x55,0x55,0x55,0x55,0x55};
    static const unsigned char exp_unterm_full_u[] = {0x00,0x60,0x82,0x61,0x00,0x55,0x55,0x55,0x55,0x55,0x55,0x55};
    static const unsigned char exp_orphan[] = {0x00,0x00,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55};
    static const unsigned char exp_badtrail[] = {0x00,0x20,0x00,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55};
    static const unsigned char exp_lateorphan[] = {0x00,0x82,0x00,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55};
    static const unsigned char exp_leadx_l[] = {0x82,0x99,0x00,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55};
    static const unsigned char exp_leadx_u[] = {0x82,0x78,0x00,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55};
    static const unsigned char exp_context_l[] = {0x82,0x82,0x61,0x00,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55};
    static const unsigned char exp_context_u[] = {0x82,0x61,0x41,0x00,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55};

    module = LoadLibraryA(TEST_DLL_NAME);
    ok(module != NULL, "failed to load %s\n", TEST_DLL_NAME);
    if (!module)
        return;
    pfn_mbslwr_s = (PFN_MBSCASE_S)GetProcAddress(module, "_mbslwr_s");
    pfn_mbslwr_s_l = (PFN_MBSCASE_S_L)GetProcAddress(module, "_mbslwr_s_l");
    pfn_mbsupr_s = (PFN_MBSCASE_S)GetProcAddress(module, "_mbsupr_s");
    pfn_mbsupr_s_l = (PFN_MBSCASE_S_L)GetProcAddress(module, "_mbsupr_s_l");
    pfn_setlocale = (PFN_SETLOCALE)GetProcAddress(module, "setlocale");
    pfn_create_locale = (PFN_CREATE_LOCALE)GetProcAddress(module, "_create_locale");
    ok(pfn_mbslwr_s != NULL, "_mbslwr_s export missing\n");
    ok(pfn_mbslwr_s_l != NULL, "_mbslwr_s_l export missing\n");
    ok(pfn_mbsupr_s != NULL, "_mbsupr_s export missing\n");
    ok(pfn_mbsupr_s_l != NULL, "_mbsupr_s_l export missing\n");
    if (!pfn_mbslwr_s || !pfn_mbslwr_s_l || !pfn_mbsupr_s || !pfn_mbsupr_s_l ||
            !pfn_setlocale || !pfn_create_locale)
        return;

    run_null(FALSE, "null0", 0, 0);
    run_null(TRUE, "null0", 0, 0);
    run_null(FALSE, "null8", 8, EINVAL);
    run_null(TRUE, "null8", 8, EINVAL);
    init_dst(dst, asciil, sizeof(asciil));
    run_case(FALSE, "size0", dst, 0, NULL, NULL, FALSE, EINVAL, exp_sentinel_ascii_l, 12);
    init_dst(dst, asciiu, sizeof(asciiu));
    run_case(TRUE, "size0", dst, 0, NULL, NULL, FALSE, EINVAL, exp_sentinel_ascii_u, 12);
    init_dst(dst, "", 1);
    run_case(FALSE, "empty", dst, 8, NULL, NULL, FALSE, 0, exp_empty, 12);
    init_dst(dst, "", 1);
    run_case(TRUE, "empty", dst, 8, NULL, NULL, FALSE, 0, exp_empty, 12);
    init_dst(dst, asciil, sizeof(asciil));
    run_case(FALSE, "ascii", dst, 8, NULL, NULL, FALSE, 0, exp_ascii_l, 12);
    init_dst(dst, asciiu, sizeof(asciiu));
    run_case(TRUE, "ascii", dst, 8, NULL, NULL, FALSE, 0, exp_ascii_u, 12);
    init_dst(dst, asciil, sizeof(asciil));
    run_case(FALSE, "exact", dst, 5, NULL, NULL, FALSE, 0, exp_ascii_l, 12);
    init_dst(dst, asciiu, sizeof(asciiu));
    run_case(TRUE, "exact", dst, 5, NULL, NULL, FALSE, 0, exp_ascii_u, 12);
    init_dst(dst, asciil, sizeof(asciil));
    run_case(FALSE, "unterm", dst, 4, NULL, NULL, FALSE, EINVAL, exp_unterm_l, 12);
    init_dst(dst, asciiu, sizeof(asciiu));
    run_case(TRUE, "unterm", dst, 4, NULL, NULL, FALSE, EINVAL, exp_unterm_u, 12);
    init_dst(dst, fulll, sizeof(fulll));
    run_case(FALSE, "pre-null-full", dst, 16, NULL, NULL, FALSE, 0, exp_fulll, 12);
    init_dst(dst, fullu, sizeof(fullu));
    run_case(TRUE, "pre-null-full", dst, 16, NULL, NULL, FALSE, 0, exp_fullu_byteup, 12);

    ok(pfn_setlocale(LC_CTYPE, "Japanese_Japan.932") != NULL, "setlocale failed\n");
    japanese = pfn_create_locale(LC_CTYPE, "Japanese_Japan.932");
    clocale = pfn_create_locale(LC_CTYPE, "C");
    ok(japanese != NULL, "Japanese locale missing\n");
    ok(clocale != NULL, "C locale missing\n");
    if (!japanese || !clocale)
        return;

    init_dst(dst, fulll, sizeof(fulll));
    run_case(FALSE, "c-full", dst, 16, NULL, clocale, FALSE, 0, exp_fulll, 12);
    init_dst(dst, fullu, sizeof(fullu));
    run_case(TRUE, "c-full", dst, 16, NULL, clocale, FALSE, 0, exp_fullu_byteup, 12);
    init_dst(dst, fulll, sizeof(fulll));
    run_case(FALSE, "j-full", dst, 16, NULL, japanese, FALSE, 0, exp_fulll, 12);
    init_dst(dst, fullu, sizeof(fullu));
    run_case(TRUE, "j-full", dst, 16, NULL, japanese, FALSE, 0, exp_fullu, 12);
    init_dst(dst, fullu, sizeof(fullu));
    run_case(FALSE, "j-fwupper", dst, 16, NULL, japanese, FALSE, 0, exp_fulll, 12);
    init_dst(dst, fulll, sizeof(fulll));
    run_case(TRUE, "j-fwlower", dst, 16, NULL, japanese, FALSE, 0, exp_fullu, 12);
    init_dst(dst, fullu, sizeof(fullu));
    run_case(FALSE, "null-fwupper", dst, 16, NULL, NULL, FALSE, 0, exp_fullu, 12);
    init_dst(dst, fulll, sizeof(fulll));
    run_case(TRUE, "null-fwlower", dst, 16, NULL, NULL, FALSE, 0, exp_fulll, 12);
    init_dst(dst, fullu, sizeof(fullu));
    run_case(FALSE, "plain-fwupper", dst, 16, NULL, NULL, TRUE, 0, exp_fullu, 12);
    init_dst(dst, fulll, sizeof(fulll));
    run_case(TRUE, "plain-fwlower", dst, 16, NULL, NULL, TRUE, 0, exp_fulll, 12);
    init_dst(dst, fullu, sizeof(fullu));
    run_case(FALSE, "c-fwupper", dst, 16, NULL, clocale, FALSE, 0, exp_fullu, 12);
    init_dst(dst, fulll, sizeof(fulll));
    run_case(TRUE, "c-fwlower", dst, 16, NULL, clocale, FALSE, 0, exp_fulll, 12);
    init_dst(dst, fulll, sizeof(fulll));
    run_case(FALSE, "j-exactfull", dst, 5, NULL, japanese, FALSE, 0, exp_fulll, 12);
    init_dst(dst, fullu, sizeof(fullu));
    run_case(TRUE, "j-exactfull", dst, 5, NULL, japanese, FALSE, 0, exp_fullu, 12);
    init_dst(dst, fulll, sizeof(fulll));
    run_case(FALSE, "j-untermfull", dst, 4, NULL, japanese, FALSE, EINVAL, exp_unterm_full_l, 12);
    init_dst(dst, fullu, sizeof(fullu));
    run_case(TRUE, "j-untermfull", dst, 4, NULL, japanese, FALSE, EINVAL, exp_unterm_full_u, 12);
    init_dst(dst, orphan, sizeof(orphan));
    run_case(FALSE, "j-orphan", dst, 16, NULL, japanese, FALSE, EILSEQ, exp_orphan, 12);
    init_dst(dst, orphan, sizeof(orphan));
    run_case(TRUE, "j-orphan", dst, 16, NULL, japanese, FALSE, EILSEQ, exp_orphan, 12);
    init_dst(dst, badtrail, sizeof(badtrail));
    run_case(FALSE, "j-badtrail", dst, 16, NULL, japanese, FALSE, EILSEQ, exp_badtrail, 12);
    init_dst(dst, badtrail, sizeof(badtrail));
    run_case(TRUE, "j-badtrail", dst, 16, NULL, japanese, FALSE, EILSEQ, exp_badtrail, 12);
    init_dst(dst, lateorphan, sizeof(lateorphan));
    run_case(FALSE, "j-lateorphan", dst, 16, NULL, japanese, FALSE, EILSEQ, exp_lateorphan, 12);
    init_dst(dst, lateorphan, sizeof(lateorphan));
    run_case(TRUE, "j-lateorphan", dst, 16, NULL, japanese, FALSE, EILSEQ, exp_lateorphan, 12);
    init_dst(dst, leadx, sizeof(leadx));
    run_case(FALSE, "j-leadx", dst, 16, NULL, japanese, FALSE, 0, exp_leadx_l, 12);
    init_dst(dst, leadx, sizeof(leadx));
    run_case(TRUE, "j-leadx", dst, 16, NULL, japanese, FALSE, 0, exp_leadx_u, 12);
    init_dst(dst, context, sizeof(context));
    run_case(FALSE, "j-context", dst, 16, NULL, japanese, FALSE, 0, exp_context_l, 12);
    init_dst(dst, context, sizeof(context));
    run_case(TRUE, "j-context", dst, 16, NULL, japanese, FALSE, 0, exp_context_u, 12);
    init_dst(dst, asciil, sizeof(asciil));
    run_case(FALSE, "j-ascii", dst, 8, NULL, japanese, FALSE, 0, exp_ascii_l, 12);
    init_dst(dst, asciiu, sizeof(asciiu));
    run_case(TRUE, "j-ascii", dst, 8, NULL, japanese, FALSE, 0, exp_ascii_u, 12);
}
