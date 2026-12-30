/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for _mbsnbcpy_s
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <apitest.h>
#include <locale.h>

typedef int (CDECL *PFN_MBSNBCPY_S)(unsigned char *, size_t, const unsigned char *, size_t);
typedef int (CDECL *PFN_MBSNBCPY_S_L)(unsigned char *, size_t, const unsigned char *, size_t, void *);
typedef char *(CDECL *PFN_SETLOCALE)(int, const char *);
typedef void *(CDECL *PFN_CREATE_LOCALE)(int, const char *);
typedef int (CDECL *PFN_SETMBCP)(int);
typedef int (CDECL *PFN_GETMBCP)(void);

static PFN_MBSNBCPY_S pfn;
static PFN_MBSNBCPY_S_L pfn_l;
static PFN_SETLOCALE pfn_setlocale;
static PFN_CREATE_LOCALE pfn_create_locale;
static PFN_SETMBCP pfn_setmbcp;
static PFN_GETMBCP pfn_getmbcp;

static void expect_buf(const char *name, const unsigned char *buf,
        unsigned char b0, unsigned char b1, unsigned char b2, unsigned char b3,
        unsigned char b4, unsigned char b5, unsigned char b6, unsigned char b7)
{
    ok(buf[0] == b0, "%s byte0=%02x expected=%02x\n", name, buf[0], b0);
    ok(buf[1] == b1, "%s byte1=%02x expected=%02x\n", name, buf[1], b1);
    ok(buf[2] == b2, "%s byte2=%02x expected=%02x\n", name, buf[2], b2);
    ok(buf[3] == b3, "%s byte3=%02x expected=%02x\n", name, buf[3], b3);
    ok(buf[4] == b4, "%s byte4=%02x expected=%02x\n", name, buf[4], b4);
    ok(buf[5] == b5, "%s byte5=%02x expected=%02x\n", name, buf[5], b5);
    ok(buf[6] == b6, "%s byte6=%02x expected=%02x\n", name, buf[6], b6);
    ok(buf[7] == b7, "%s byte7=%02x expected=%02x\n", name, buf[7], b7);
}

static void run_case(const char *name, size_t size, const unsigned char *src,
        size_t count, void *locale, BOOL plain, int expected_ret, int expected_err,
        unsigned char b0, unsigned char b1, unsigned char b2, unsigned char b3,
        unsigned char b4, unsigned char b5, unsigned char b6, unsigned char b7)
{
    unsigned char buf[8];
    int ret, err;
    int expected_errno;

    memset(buf, 0xaa, sizeof(buf));
    *_errno() = 7;
    ret = plain ? pfn(buf, size, src, count) : pfn_l(buf, size, src, count, locale);
    err = *_errno();
    expected_errno = expected_err == 0 ? 7 : expected_err;
    ok(ret == expected_ret, "%s ret=%d expected=%d\n", name, ret, expected_ret);
    ok(err == expected_errno, "%s errno=%d expected=%d\n", name, err, expected_errno);
    expect_buf(name, buf, b0, b1, b2, b3, b4, b5, b6, b7);
}

static void run_null_dst(const char *name, size_t size, const unsigned char *src,
        size_t count, int expected_ret)
{
    int ret, err;
    int expected_errno;

    *_errno() = 7;
    ret = pfn_l(NULL, size, src, count, NULL);
    err = *_errno();
    expected_errno = expected_ret == 0 ? 7 : expected_ret;
    ok(ret == expected_ret, "%s ret=%d expected=%d\n", name, ret, expected_ret);
    ok(err == expected_errno, "%s errno=%d expected=%d\n", name, err, expected_errno);
}

START_TEST(_mbsnbcpy_s)
{
    HMODULE module;
    void *japanese, *clocale;
    int codepage;
    static const unsigned char empty[] = "";
    static const unsigned char abc[] = "abc";
    static const unsigned char abcdef[] = "abcdef";
    static const unsigned char embedded[] = {'a','b',0,'c','d',0};
    static const unsigned char two[] = {0x82,0xa0,0x82,0xa1,0};
    static const unsigned char lonelead[] = {0x82,0,0x41,0};
    static const unsigned char badtrail[] = {0x82,0x20,0x41,0};
    static const unsigned char leadend[] = {0x41,0x82,0};

    module = LoadLibraryA(TEST_DLL_NAME);
    ok(module != NULL, "failed to load %s\n", TEST_DLL_NAME);
    if (!module)
        return;
    pfn = (PFN_MBSNBCPY_S)GetProcAddress(module, "_mbsnbcpy_s");
    pfn_l = (PFN_MBSNBCPY_S_L)GetProcAddress(module, "_mbsnbcpy_s_l");
    pfn_setlocale = (PFN_SETLOCALE)GetProcAddress(module, "setlocale");
    pfn_create_locale = (PFN_CREATE_LOCALE)GetProcAddress(module, "_create_locale");
    pfn_setmbcp = (PFN_SETMBCP)GetProcAddress(module, "_setmbcp");
    pfn_getmbcp = (PFN_GETMBCP)GetProcAddress(module, "_getmbcp");
    ok(pfn != NULL, "_mbsnbcpy_s export missing\n");
    ok(pfn_l != NULL, "_mbsnbcpy_s_l export missing\n");
    if (!pfn || !pfn_l || !pfn_setlocale || !pfn_create_locale || !pfn_setmbcp || !pfn_getmbcp)
        return;

    run_null_dst("nd-s0-sn-c0", 0, NULL, 0, 0);
    run_null_dst("nd-s0-sa-c0", 0, abc, 0, 0);
    run_null_dst("nd-s8-sn-c0", 8, NULL, 0, EINVAL);
    run_null_dst("nd-s8-sa-c0", 8, abc, 0, EINVAL);
    run_null_dst("nd-s8-sa-c1", 8, abc, 1, EINVAL);
    run_case("z-sn-c0", 0, NULL, 0, NULL, FALSE, EINVAL, EINVAL, 0xaa,0xaa,0xaa,0xaa,0xaa,0xaa,0xaa,0xaa);
    run_case("z-sa-c0", 0, abc, 0, NULL, FALSE, EINVAL, EINVAL, 0xaa,0xaa,0xaa,0xaa,0xaa,0xaa,0xaa,0xaa);
    run_case("z-sa-c1", 0, abc, 1, NULL, FALSE, EINVAL, EINVAL, 0xaa,0xaa,0xaa,0xaa,0xaa,0xaa,0xaa,0xaa);
    run_case("n-sn-c0", 8, NULL, 0, NULL, FALSE, 0, 0, 0x00,0xaa,0xaa,0xaa,0xaa,0xaa,0xaa,0xaa);
    run_case("n-sn-c1", 8, NULL, 1, NULL, FALSE, EINVAL, EINVAL, 0x00,0xaa,0xaa,0xaa,0xaa,0xaa,0xaa,0xaa);

    run_case("empty-c0-s1", 1, empty, 0, NULL, FALSE, 0, 0, 0x00,0xaa,0xaa,0xaa,0xaa,0xaa,0xaa,0xaa);
    run_case("empty-c1-s1", 1, empty, 1, NULL, FALSE, 0, 0, 0x00,0xaa,0xaa,0xaa,0xaa,0xaa,0xaa,0xaa);
    run_case("a-c0", 8, abc, 0, NULL, FALSE, 0, 0, 0x00,0xaa,0xaa,0xaa,0xaa,0xaa,0xaa,0xaa);
    run_case("a-c1", 8, abc, 1, NULL, FALSE, 0, 0, 0x61,0x00,0xaa,0xaa,0xaa,0xaa,0xaa,0xaa);
    run_case("a-c2", 8, abc, 2, NULL, FALSE, 0, 0, 0x61,0x62,0x00,0xaa,0xaa,0xaa,0xaa,0xaa);
    run_case("a-c3", 8, abc, 3, NULL, FALSE, 0, 0, 0x61,0x62,0x63,0x00,0xaa,0xaa,0xaa,0xaa);
    run_case("a-c4", 8, abc, 4, NULL, FALSE, 0, 0, 0x61,0x62,0x63,0x00,0xaa,0xaa,0xaa,0xaa);
    run_case("a-c5", 8, abc, 5, NULL, FALSE, 0, 0, 0x61,0x62,0x63,0x00,0xaa,0xaa,0xaa,0xaa);
    run_case("a-c3-s4", 4, abc, 3, NULL, FALSE, 0, 0, 0x61,0x62,0x63,0x00,0xaa,0xaa,0xaa,0xaa);
    run_case("a-c4-s4", 4, abc, 4, NULL, FALSE, 0, 0, 0x61,0x62,0x63,0x00,0xaa,0xaa,0xaa,0xaa);
    run_case("a-c3-s3", 3, abc, 3, NULL, FALSE, ERANGE, ERANGE, 0x00,0x62,0x63,0xaa,0xaa,0xaa,0xaa,0xaa);
    run_case("a-c2-s2", 2, abc, 2, NULL, FALSE, ERANGE, ERANGE, 0x00,0x62,0xaa,0xaa,0xaa,0xaa,0xaa,0xaa);
    run_case("a-c6-s4", 4, abcdef, 6, NULL, FALSE, ERANGE, ERANGE, 0x00,0x62,0x63,0x64,0xaa,0xaa,0xaa,0xaa);
    run_case("a-trunc-s1", 1, abcdef, (size_t)-1, NULL, FALSE, STRUNCATE, 0, 0x00,0xaa,0xaa,0xaa,0xaa,0xaa,0xaa,0xaa);
    run_case("a-trunc-s2", 2, abcdef, (size_t)-1, NULL, FALSE, STRUNCATE, 0, 0x61,0x00,0xaa,0xaa,0xaa,0xaa,0xaa,0xaa);
    run_case("a-trunc-s4", 4, abcdef, (size_t)-1, NULL, FALSE, STRUNCATE, 0, 0x61,0x62,0x63,0x00,0xaa,0xaa,0xaa,0xaa);
    run_case("a-trunc-s7", 7, abcdef, (size_t)-1, NULL, FALSE, 0, 0, 0x61,0x62,0x63,0x64,0x65,0x66,0x00,0xaa);
    run_case("embedded", 8, embedded, 5, NULL, FALSE, 0, 0, 0x61,0x62,0x00,0xaa,0xaa,0xaa,0xaa,0xaa);

    ok(pfn_setlocale(LC_CTYPE, "Japanese_Japan.932") != NULL, "setlocale failed\n");
    japanese = pfn_create_locale(LC_CTYPE, "Japanese_Japan.932");
    clocale = pfn_create_locale(LC_CTYPE, "C");
    ok(japanese != NULL, "Japanese locale missing\n");
    ok(clocale != NULL, "C locale missing\n");
    if (!japanese || !clocale)
        return;

    run_case("jc-two-c1", 8, two, 1, clocale, FALSE, 0, 0, 0x82,0x00,0xaa,0xaa,0xaa,0xaa,0xaa,0xaa);
    run_case("jc-two-c2", 8, two, 2, clocale, FALSE, 0, 0, 0x82,0xa0,0x00,0xaa,0xaa,0xaa,0xaa,0xaa);
    run_case("jc-two-c3", 8, two, 3, clocale, FALSE, 0, 0, 0x82,0xa0,0x82,0x00,0xaa,0xaa,0xaa,0xaa);
    run_case("jc-two-c4", 8, two, 4, clocale, FALSE, 0, 0, 0x82,0xa0,0x82,0xa1,0x00,0xaa,0xaa,0xaa);
    run_case("jj-two-c1", 8, two, 1, japanese, FALSE, EILSEQ, EILSEQ, 0x00,0x00,0xaa,0xaa,0xaa,0xaa,0xaa,0xaa);
    run_case("jj-two-c2", 8, two, 2, japanese, FALSE, 0, 0, 0x82,0xa0,0x00,0xaa,0xaa,0xaa,0xaa,0xaa);
    run_case("jj-two-c3", 8, two, 3, japanese, FALSE, EILSEQ, EILSEQ, 0x82,0xa0,0x00,0x00,0xaa,0xaa,0xaa,0xaa);
    run_case("jj-two-c4", 8, two, 4, japanese, FALSE, 0, 0, 0x82,0xa0,0x82,0xa1,0x00,0xaa,0xaa,0xaa);
    run_case("jj-two-c5", 8, two, 5, japanese, FALSE, 0, 0, 0x82,0xa0,0x82,0xa1,0x00,0xaa,0xaa,0xaa);
    run_case("jj-two-c4-s4", 4, two, 4, japanese, FALSE, ERANGE, ERANGE, 0x00,0xa0,0x82,0xa1,0xaa,0xaa,0xaa,0xaa);
    run_case("jj-two-c4-s5", 5, two, 4, japanese, FALSE, 0, 0, 0x82,0xa0,0x82,0xa1,0x00,0xaa,0xaa,0xaa);
    run_case("jj-two-c5-s5", 5, two, 5, japanese, FALSE, 0, 0, 0x82,0xa0,0x82,0xa1,0x00,0xaa,0xaa,0xaa);
    run_case("jj-two-c3-s3", 3, two, 3, japanese, FALSE, EILSEQ, EILSEQ, 0x82,0xa0,0x00,0xaa,0xaa,0xaa,0xaa,0xaa);
    run_case("jj-two-c2-s2", 2, two, 2, japanese, FALSE, ERANGE, ERANGE, 0x00,0xa0,0xaa,0xaa,0xaa,0xaa,0xaa,0xaa);
    run_case("jj-two-c2-s1", 1, two, 2, japanese, FALSE, ERANGE, ERANGE, 0x00,0xaa,0xaa,0xaa,0xaa,0xaa,0xaa,0xaa);
    run_case("jj-lone-c2", 8, lonelead, 2, japanese, FALSE, EILSEQ, EILSEQ, 0x00,0x00,0xaa,0xaa,0xaa,0xaa,0xaa,0xaa);
    run_case("jj-lone-c3", 8, lonelead, 3, japanese, FALSE, EILSEQ, EILSEQ, 0x00,0x00,0xaa,0xaa,0xaa,0xaa,0xaa,0xaa);
    run_case("jj-bad-c3", 8, badtrail, 3, japanese, FALSE, 0, 0, 0x82,0x20,0x41,0x00,0xaa,0xaa,0xaa,0xaa);
    run_case("jj-leadend-c2", 8, leadend, 2, japanese, FALSE, EILSEQ, EILSEQ, 0x41,0x00,0x00,0xaa,0xaa,0xaa,0xaa,0xaa);
    run_case("jj-leadend-c3", 8, leadend, 3, japanese, FALSE, EILSEQ, EILSEQ, 0x41,0x00,0x00,0xaa,0xaa,0xaa,0xaa,0xaa);

    run_case("jj-trunc-s2", 2, two, (size_t)-1, japanese, FALSE, STRUNCATE, 0, 0x00,0xa0,0xaa,0xaa,0xaa,0xaa,0xaa,0xaa);
    run_case("jj-trunc-s3", 3, two, (size_t)-1, japanese, FALSE, STRUNCATE, 0, 0x82,0xa0,0x00,0xaa,0xaa,0xaa,0xaa,0xaa);
    run_case("jj-trunc-s4", 4, two, (size_t)-1, japanese, FALSE, STRUNCATE, 0, 0x82,0xa0,0x00,0xa1,0xaa,0xaa,0xaa,0xaa);
    run_case("jj-trunc-s5", 5, two, (size_t)-1, japanese, FALSE, 0, 0, 0x82,0xa0,0x82,0xa1,0x00,0xaa,0xaa,0xaa);
    run_case("jj-trunc-s8", 8, two, (size_t)-1, japanese, FALSE, 0, 0, 0x82,0xa0,0x82,0xa1,0x00,0xaa,0xaa,0xaa);
    run_case("jc-trunc-s3", 3, two, (size_t)-1, clocale, FALSE, STRUNCATE, 0, 0x82,0xa0,0x00,0xaa,0xaa,0xaa,0xaa,0xaa);
    run_case("jc-trunc-s4", 4, two, (size_t)-1, clocale, FALSE, STRUNCATE, 0, 0x82,0xa0,0x82,0x00,0xaa,0xaa,0xaa,0xaa);
    run_case("jj-leadend-trunc-s3", 3, leadend, (size_t)-1, japanese, FALSE, EILSEQ, EILSEQ, 0x41,0x00,0x00,0xaa,0xaa,0xaa,0xaa,0xaa);

    run_case("jn-two-c1", 8, two, 1, NULL, FALSE, 0, 0, 0x82,0x00,0xaa,0xaa,0xaa,0xaa,0xaa,0xaa);
    run_case("jn-two-c2", 8, two, 2, NULL, FALSE, 0, 0, 0x82,0xa0,0x00,0xaa,0xaa,0xaa,0xaa,0xaa);
    run_case("jn-two-c3", 8, two, 3, NULL, FALSE, 0, 0, 0x82,0xa0,0x82,0x00,0xaa,0xaa,0xaa,0xaa);
    run_case("jp-two-c1", 8, two, 1, NULL, TRUE, 0, 0, 0x82,0x00,0xaa,0xaa,0xaa,0xaa,0xaa,0xaa);
    run_case("jp-two-c2", 8, two, 2, NULL, TRUE, 0, 0, 0x82,0xa0,0x00,0xaa,0xaa,0xaa,0xaa,0xaa);
    run_case("jp-two-c3", 8, two, 3, NULL, TRUE, 0, 0, 0x82,0xa0,0x82,0x00,0xaa,0xaa,0xaa,0xaa);
    pfn_setlocale(LC_CTYPE, "C");
    run_case("creset-two-c1", 8, two, 1, NULL, TRUE, 0, 0, 0x82,0x00,0xaa,0xaa,0xaa,0xaa,0xaa,0xaa);
    run_case("creset-two-c2", 8, two, 2, NULL, TRUE, 0, 0, 0x82,0xa0,0x00,0xaa,0xaa,0xaa,0xaa,0xaa);

    codepage = pfn_getmbcp();
    ok(pfn_setmbcp(932) == 0, "_setmbcp(932) failed\n");
    run_case("mbcp-null-two-c1", 8, two, 1, NULL, FALSE, EILSEQ, EILSEQ, 0x00,0x00,0xaa,0xaa,0xaa,0xaa,0xaa,0xaa);
    run_case("mbcp-plain-two-c1", 8, two, 1, NULL, TRUE, EILSEQ, EILSEQ, 0x00,0x00,0xaa,0xaa,0xaa,0xaa,0xaa,0xaa);
    run_case("mbcp-null-two-c3", 8, two, 3, NULL, FALSE, EILSEQ, EILSEQ, 0x82,0xa0,0x00,0x00,0xaa,0xaa,0xaa,0xaa);
    run_case("mbcp-null-trunc-s4", 4, two, (size_t)-1, NULL, FALSE, STRUNCATE, 0, 0x82,0xa0,0x00,0xa1,0xaa,0xaa,0xaa,0xaa);
    pfn_setmbcp(codepage);
}
