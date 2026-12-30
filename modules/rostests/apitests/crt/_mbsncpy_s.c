/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test for _mbsncpy_s
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */
#include <apitest.h>
#include <locale.h>

typedef int (CDECL *PFN_mbsncpy_s)(unsigned char *, size_t, const unsigned char *, size_t);
typedef int (CDECL *PFN_mbsncpy_s_l)(unsigned char *, size_t, const unsigned char *, size_t, void *);
typedef char *(CDECL *PFN_setlocale)(int, const char *);

static PFN_mbsncpy_s pfn;
static PFN_mbsncpy_s_l pfn_l;
static PFN_setlocale pfn_setlocale;

static int run_case(unsigned char *buf, size_t size, const unsigned char *src,
                    size_t count, int *err)
{
    int ret;

    memset(buf, 0xaa, 8);
    *_errno() = 7;
    ret = pfn(buf, size, src, count);
    *err = *_errno();
    return ret;
}

static void expect_buf(const unsigned char *buf, unsigned char b0, unsigned char b1,
                       unsigned char b2, unsigned char b3)
{
    ok_int(buf[0], b0);
    ok_int(buf[1], b1);
    ok_int(buf[2], b2);
    ok_int(buf[3], b3);
    ok_int(buf[4], 0xaa);
}

static void test_copy(const unsigned char *src, size_t count, size_t size,
                      int expected_ret, int expected_err,
                      unsigned char b0, unsigned char b1, unsigned char b2, unsigned char b3)
{
    unsigned char buf[8];
    int ret, err;

    ret = run_case(buf, size, src, count, &err);
    ok_int(ret, expected_ret);
    ok_int(err, expected_err == 0 ? 7 : expected_err);
    expect_buf(buf, b0, b1, b2, b3);
}

static void test_invalid_dest(unsigned char *dst, size_t size,
                              const unsigned char *src, size_t count)
{
    int ret, err;

    *_errno() = 7;
    ret = pfn(dst, size, src, count);
    err = *_errno();
    ok_int(ret, EINVAL);
    ok_int(err, EINVAL);
}

START_TEST(_mbsncpy_s)
{
    HMODULE dll = LoadLibraryA(TEST_DLL_NAME);
    static const unsigned char abc[] = "abc";
    static const unsigned char abcdef[] = "abcdef";
    static const unsigned char two[] = { 0x82, 0xa0, 0x82, 0xa1, 0 };
    static const unsigned char lonelead[] = { 0x82, 0, 0x41, 0 };
    static const unsigned char badtrail[] = { 0x82, 0x20, 0x41, 0 };
    static const unsigned char leadend[] = { 0x41, 0x82, 0 };
    static const unsigned char nullbad[] = { 0x41, 0, 0x82, 0x20, 0 };
    unsigned char buf[8];
    int ret, err;

    ok(dll != NULL, "LoadLibraryA(%s) failed\n", TEST_DLL_NAME);
    if (!dll)
        return;
    pfn = (PFN_mbsncpy_s)GetProcAddress(dll, "_mbsncpy_s");
    ok(pfn != NULL, "missing _mbsncpy_s\n");
    pfn_l = (PFN_mbsncpy_s_l)GetProcAddress(dll, "_mbsncpy_s_l");
    ok(pfn_l != NULL, "missing _mbsncpy_s_l\n");
    if (!pfn || !pfn_l)
        return;
    pfn_setlocale = (PFN_setlocale)GetProcAddress(dll, "setlocale");
    ok(pfn_setlocale != NULL, "missing setlocale\n");
    if (!pfn_setlocale)
        return;

    test_copy(NULL, 0, 8, 0, 0, 0x00, 0xaa, 0xaa, 0xaa);
    test_copy(abc, 2, 8, 0, 0, 'a', 'b', 0, 0xaa);
    test_copy(abc, 3, 8, 0, 0, 'a', 'b', 'c', 0);
    test_copy(abc, 4, 8, 0, 0, 'a', 'b', 'c', 0);
    test_copy(abc, 3, 3, ERANGE, ERANGE, 0, 'b', 'c', 0xaa);
    test_copy(abc, 3, 4, 0, 0, 'a', 'b', 'c', 0);
    test_copy(abc, (size_t)-1, 3, STRUNCATE, 0, 'a', 'b', 0, 0xaa);
    test_copy(abc, (size_t)-1, 4, 0, 0, 'a', 'b', 'c', 0);
    test_copy(abcdef, (size_t)-1, 4, STRUNCATE, 0, 'a', 'b', 'c', 0);
    test_copy(NULL, 1, 8, EINVAL, EINVAL, 0, 0xaa, 0xaa, 0xaa);

    *_errno() = 7;
    ret = pfn(NULL, 0, NULL, 0);
    err = *_errno();
    ok_int(ret, 0);
    ok_int(err, 7);
    test_invalid_dest(NULL, 0, abc, 1);
    test_invalid_dest(NULL, 1, NULL, 0);
    test_invalid_dest(NULL, 1, abc, 1);
    memset(buf, 0xaa, sizeof(buf));
    test_invalid_dest(buf, 0, NULL, 0);
    ok_int(buf[0], 0xaa);
    test_invalid_dest(buf, 0, abc, 1);
    ok_int(buf[0], 0xaa);

    memset(buf, 0xaa, sizeof(buf));
    *_errno() = 7;
    ret = pfn_l(buf, sizeof(buf), abc, 2, NULL);
    err = *_errno();
    ok_int(ret, 0);
    ok_int(err, 7);
    expect_buf(buf, 'a', 'b', 0, 0xaa);

    ok(pfn_setlocale(LC_CTYPE, "Japanese_Japan.932") != NULL, "setlocale Japanese failed\n");
    test_copy(two, 1, 8, 0, 0, 0x82, 0, 0xaa, 0xaa);
    test_copy(two, 2, 8, 0, 0, 0x82, 0xa0, 0, 0xaa);
    test_copy(two, 2, 4, 0, 0, 0x82, 0xa0, 0, 0xaa);
    test_copy(two, 2, 5, 0, 0, 0x82, 0xa0, 0, 0xaa);
    test_copy(two, (size_t)-1, 3, STRUNCATE, 0, 0x82, 0xa0, 0, 0xaa);
    test_copy(two, (size_t)-1, 4, STRUNCATE, 0, 0x82, 0xa0, 0x82, 0);
    test_copy(lonelead, 2, 8, 0, 0, 0x82, 0, 0xaa, 0xaa);
    test_copy(badtrail, 2, 8, 0, 0, 0x82, 0x20, 0, 0xaa);
    test_copy(leadend, 2, 8, 0, 0, 0x41, 0x82, 0, 0xaa);
    test_copy(nullbad, 4, 8, 0, 0, 0x41, 0, 0xaa, 0xaa);
    pfn_setlocale(LC_CTYPE, "C");
}
