/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for secure multibyte string concatenation
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <apitest.h>
#include <locale.h>

typedef int (CDECL *PFN_MBSCAT_S)(unsigned char *, size_t, const unsigned char *);
typedef int (CDECL *PFN_MBSCAT_S_L)(unsigned char *, size_t, const unsigned char *, void *);
typedef char *(CDECL *PFN_SETLOCALE)(int, const char *);
typedef void *(CDECL *PFN_CREATE_LOCALE)(int, const char *);
typedef int (CDECL *PFN_SETMBCP)(int);
typedef int (CDECL *PFN_GETMBCP)(void);

static PFN_MBSCAT_S pfn_mbscat_s;
static PFN_MBSCAT_S_L pfn_mbscat_s_l;
static PFN_SETLOCALE pfn_setlocale;
static PFN_CREATE_LOCALE pfn_create_locale;
static PFN_SETMBCP pfn_setmbcp;
static PFN_GETMBCP pfn_getmbcp;

static void init_dst(unsigned char *dst, const void *bytes, size_t len)
{
    memset(dst, 0x55, 20);
    memcpy(dst, bytes, len);
}

static void run_case(const char *name, unsigned char *dst, size_t size,
        const unsigned char *src, void *locale, BOOL plain,
        int expected_ret, const unsigned char *expected, size_t expected_len)
{
    int ret;
    int error;
    int expected_errno;

    *_errno() = 7;
    if (plain)
        ret = pfn_mbscat_s(dst, size, src);
    else
        ret = pfn_mbscat_s_l(dst, size, src, locale);
    error = *_errno();
    expected_errno = expected_ret == 0 ? 7 : expected_ret;
    ok(ret == expected_ret, "%s ret=%d expected=%d\n", name, ret, expected_ret);
    ok(error == expected_errno, "%s errno=%d expected=%d\n", name, error, expected_errno);
    if (expected)
        ok(!memcmp(dst, expected, expected_len), "%s bytes differ\n", name);
}

START_TEST(_mbscat_s)
{
    HMODULE module;
    unsigned char dst[20];
    void *japanese;
    void *clocale;
    int codepage;
    static const unsigned char dbdst[] = {0x82, 0xa0, 0};
    static const unsigned char dbfull[] = {0x82, 0xa1, 0x82, 0xa2, 0};
    static const unsigned char dbodd[] = {0x82, 0xa1, 0x82, 0};
    static const unsigned char leadonly[] = {0x82, 0};
    static const unsigned char ctxdst[] = {0x82, 0x82, 0};
    static const unsigned char ab_init[] = {'a', 'b', 0};
    static const unsigned char exp_ab[] = {0x61,0x62,0x00,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55};
    static const unsigned char exp_nullsrc[] = {0x00,0x62,0x00,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55};
    static const unsigned char exp_unterm[] = {0x00,0x41,0x41,0x41,0x41,0x41,0x41,0x41,0x41,0x41,0x41,0x41};
    static const unsigned char exp_fit4[] = {0x61,0x62,0x78,0x00,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55};
    static const unsigned char exp_small3[] = {0x00,0x62,0x78,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55};
    static const unsigned char exp_ascii[] = {0x61,0x62,0x78,0x79,0x00,0x55,0x55,0x55,0x55,0x55,0x55,0x55};
    static const unsigned char exp_dbfull[] = {0x82,0xa0,0x82,0xa1,0x82,0xa2,0x00,0x55,0x55,0x55,0x55,0x55};
    static const unsigned char exp_dbodd_byte[] = {0x82,0xa0,0x82,0xa1,0x82,0x00,0x55,0x55,0x55,0x55,0x55,0x55};
    static const unsigned char exp_dbodd_mbcs[] = {0x82,0xa0,0x82,0xa1,0x00,0x00,0x55,0x55,0x55,0x55,0x55,0x55};
    static const unsigned char exp_dstlead_empty[] = {0x00,0x00,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55};
    static const unsigned char exp_dstlead_x[] = {0x78,0x00,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55};
    static const unsigned char exp_context[] = {0x82,0x82,0x78,0x00,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55};
    static const unsigned char exp_srclead[] = {0x61,0x62,0x00,0x00,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55};
    static const unsigned char exp_jsmall[] = {0x00,0x62,0x82,0xa1,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55};
    static const unsigned char exp_exactsmall[] = {0x00,0xa0,0x82,0xa1,0x82,0x55,0x55,0x55,0x55,0x55,0x55,0x55};

    module = LoadLibraryA(TEST_DLL_NAME);
    ok(module != NULL, "failed to load %s\n", TEST_DLL_NAME);
    if (!module)
        return;
    pfn_mbscat_s = (PFN_MBSCAT_S)GetProcAddress(module, "_mbscat_s");
    pfn_mbscat_s_l = (PFN_MBSCAT_S_L)GetProcAddress(module, "_mbscat_s_l");
    pfn_setlocale = (PFN_SETLOCALE)GetProcAddress(module, "setlocale");
    pfn_create_locale = (PFN_CREATE_LOCALE)GetProcAddress(module, "_create_locale");
    pfn_setmbcp = (PFN_SETMBCP)GetProcAddress(module, "_setmbcp");
    pfn_getmbcp = (PFN_GETMBCP)GetProcAddress(module, "_getmbcp");
    ok(pfn_mbscat_s != NULL, "_mbscat_s export missing\n");
    ok(pfn_mbscat_s_l != NULL, "_mbscat_s_l export missing\n");
    if (!pfn_mbscat_s || !pfn_mbscat_s_l || !pfn_setlocale || !pfn_create_locale ||
        !pfn_setmbcp || !pfn_getmbcp)
        return;

    run_case("null-dst0", NULL, 0, (const unsigned char *)"x", NULL, FALSE, EINVAL, NULL, 0);
    init_dst(dst, ab_init, sizeof(ab_init));
    run_case("size0", dst, 0, (const unsigned char *)"x", NULL, FALSE, EINVAL, exp_ab, 12);
    init_dst(dst, ab_init, sizeof(ab_init));
    run_case("nullsrc", dst, 8, NULL, NULL, FALSE, EINVAL, exp_nullsrc, 12);
    memset(dst, 'A', sizeof(dst));
    run_case("unterminated", dst, 4, (const unsigned char *)"x", NULL, FALSE, EINVAL, exp_unterm, 12);
    init_dst(dst, ab_init, sizeof(ab_init));
    run_case("empty", dst, 8, (const unsigned char *)"", NULL, FALSE, 0, exp_ab, 12);
    init_dst(dst, ab_init, sizeof(ab_init));
    run_case("fit4", dst, 4, (const unsigned char *)"x", NULL, FALSE, 0, exp_fit4, 12);
    init_dst(dst, ab_init, sizeof(ab_init));
    run_case("small3", dst, 3, (const unsigned char *)"x", NULL, FALSE, ERANGE, exp_small3, 12);
    init_dst(dst, ab_init, sizeof(ab_init));
    run_case("ascii", dst, 8, (const unsigned char *)"xy", NULL, FALSE, 0, exp_ascii, 12);

    ok(pfn_setlocale(LC_CTYPE, "Japanese_Japan.932") != NULL, "setlocale failed\n");
    japanese = pfn_create_locale(LC_CTYPE, "Japanese_Japan.932");
    clocale = pfn_create_locale(LC_CTYPE, "C");
    ok(japanese != NULL, "Japanese locale missing\n");
    ok(clocale != NULL, "C locale missing\n");
    if (!japanese || !clocale)
        return;

    init_dst(dst, dbdst, sizeof(dbdst));
    run_case("c-dbodd", dst, 16, dbodd, clocale, FALSE, 0, exp_dbodd_byte, 12);
    init_dst(dst, dbdst, sizeof(dbdst));
    run_case("j-dbfull", dst, 16, dbfull, japanese, FALSE, 0, exp_dbfull, 12);
    init_dst(dst, dbdst, sizeof(dbdst));
    run_case("null-dbodd", dst, 16, dbodd, NULL, FALSE, 0, exp_dbodd_byte, 12);
    init_dst(dst, dbdst, sizeof(dbdst));
    run_case("plain-dbodd", dst, 16, dbodd, NULL, TRUE, 0, exp_dbodd_byte, 12);
    init_dst(dst, dbdst, sizeof(dbdst));
    run_case("j-dbodd", dst, 16, dbodd, japanese, FALSE, EILSEQ, exp_dbodd_mbcs, 12);
    init_dst(dst, leadonly, sizeof(leadonly));
    run_case("j-dstlead-empty", dst, 16, (const unsigned char *)"", japanese, FALSE, EILSEQ, exp_dstlead_empty, 12);
    init_dst(dst, leadonly, sizeof(leadonly));
    run_case("j-dstlead-x", dst, 16, (const unsigned char *)"x", japanese, FALSE, EILSEQ, exp_dstlead_x, 12);
    init_dst(dst, ctxdst, sizeof(ctxdst));
    run_case("j-context", dst, 16, (const unsigned char *)"x", japanese, FALSE, 0, exp_context, 12);
    init_dst(dst, ab_init, sizeof(ab_init));
    run_case("j-srclead", dst, 16, leadonly, japanese, FALSE, EILSEQ, exp_srclead, 12);
    init_dst(dst, ab_init, sizeof(ab_init));
    run_case("j-small", dst, 4, dbfull, japanese, FALSE, ERANGE, exp_jsmall, 12);
    init_dst(dst, dbdst, sizeof(dbdst));
    run_case("j-exactsmall", dst, 5, dbfull, japanese, FALSE, ERANGE, exp_exactsmall, 12);
    init_dst(dst, dbdst, sizeof(dbdst));
    run_case("j-exactfit", dst, 7, dbfull, japanese, FALSE, 0, exp_dbfull, 12);
    init_dst(dst, dbdst, sizeof(dbdst));
    run_case("j-edgeodd", dst, 6, dbodd, japanese, FALSE, EILSEQ, exp_dbodd_mbcs, 12);
    init_dst(dst, ab_init, sizeof(ab_init));
    run_case("j-ascii", dst, 8, (const unsigned char *)"xy", japanese, FALSE, 0, exp_ascii, 12);
    init_dst(dst, ab_init, sizeof(ab_init));
    run_case("j-smallascii", dst, 3, (const unsigned char *)"x", japanese, FALSE, ERANGE, exp_small3, 12);
    init_dst(dst, ab_init, sizeof(ab_init));
    run_case("j-nullsrc", dst, 8, NULL, japanese, FALSE, EINVAL, exp_nullsrc, 12);
    memset(dst, 'A', sizeof(dst));
    run_case("j-unterminated", dst, 4, (const unsigned char *)"x", japanese, FALSE, EINVAL, exp_unterm, 12);

    codepage = pfn_getmbcp();
    ok(pfn_setmbcp(932) == 0, "_setmbcp(932) failed\n");
    init_dst(dst, dbdst, sizeof(dbdst));
    run_case("mbcp-null-dbodd", dst, 16, dbodd, NULL, FALSE, EILSEQ, exp_dbodd_mbcs, 12);
    init_dst(dst, dbdst, sizeof(dbdst));
    run_case("mbcp-plain-dbodd", dst, 16, dbodd, NULL, TRUE, EILSEQ, exp_dbodd_mbcs, 12);
    init_dst(dst, ab_init, sizeof(ab_init));
    run_case("mbcp-null-srclead", dst, 16, leadonly, NULL, FALSE, EILSEQ, exp_srclead, 12);
    pfn_setmbcp(codepage);
}
