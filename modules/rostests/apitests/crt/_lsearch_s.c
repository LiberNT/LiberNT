/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test for _lsearch_s
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */
#include <apitest.h>

typedef void *(CDECL *PFN_lsearch_s)(const void *, void *, unsigned int *, size_t,
                                     int (CDECL *)(void *, const void *, const void *), void *);

static PFN_lsearch_s pfn;
static int calls;
static int context_ok;

static int CDECL compare_ints(void *context, const void *left, const void *right)
{
    calls++;
    if (context == (void *)0x12345678)
        context_ok++;
    return *(const int *)left - *(const int *)right;
}

static int CDECL compare_bytes(void *context, const void *left, const void *right)
{
    calls++;
    if (context == (void *)0x12345678)
        context_ok++;
    return *(const unsigned char *)left - *(const unsigned char *)right;
}

static void reset_compare(void)
{
    calls = 0;
    context_ok = 0;
    *_errno() = 0;
}

static void test_found(void)
{
    int values[8] = { 10, 20, 30 };
    unsigned int num = 3;
    int key = 20;
    void *ret;

    reset_compare();
    ret = pfn(&key, values, &num, sizeof(values[0]), compare_ints, (void *)0x12345678);
    ok(ret == values + 1, "found-middle returned %p\n", ret);
    ok_int(*_errno(), 0);
    ok_int(num, 3);
    ok_int(values[3], 0);
    ok_int(calls, 2);
    ok_int(context_ok, 2);
}

static void test_append(void)
{
    int values[8] = { 10, 20, 30 };
    unsigned int num = 3;
    int key = 40;
    void *ret;

    reset_compare();
    ret = pfn(&key, values, &num, sizeof(values[0]), compare_ints, (void *)0x12345678);
    ok(ret == values + 3, "append-int returned %p\n", ret);
    ok_int(*_errno(), 0);
    ok_int(num, 4);
    ok_int(values[3], 40);
    ok_int(calls, 3);
    ok_int(context_ok, 3);
}

static void test_empty(void)
{
    int values[8] = { 0 };
    unsigned int num = 0;
    int key = 77;
    void *ret;

    reset_compare();
    ret = pfn(&key, values, &num, sizeof(values[0]), compare_ints, (void *)0x12345678);
    ok(ret == values, "append-empty returned %p\n", ret);
    ok_int(*_errno(), 0);
    ok_int(num, 1);
    ok_int(values[0], 77);
    ok_int(calls, 0);
    ok_int(context_ok, 0);
}

static void test_bytes(void)
{
    unsigned char values[8] = { 0x11, 0x22 };
    unsigned int num = 2;
    unsigned char key = 0x33;
    void *ret;

    reset_compare();
    ret = pfn(&key, values, &num, 1, compare_bytes, (void *)0x12345678);
    ok(ret == values + 2, "append-byte returned %p\n", ret);
    ok_int(*_errno(), 0);
    ok_int(num, 3);
    ok_int(values[2], 0x33);
    ok_int(calls, 2);
    ok_int(context_ok, 2);
}

static void test_invalid(const void *key, void *base, unsigned int *num,
                         size_t width,
                         int (CDECL *compare)(void *, const void *, const void *))
{
    void *ret;

    reset_compare();
    ret = pfn(key, base, num, width, compare, (void *)0x12345678);
    ok(ret == NULL, "invalid call returned %p\n", ret);
    ok_int(*_errno(), EINVAL);
    ok_int(calls, 0);
}

START_TEST(_lsearch_s)
{
    HMODULE dll = LoadLibraryA(TEST_DLL_NAME);
    int values[1] = { 1 };
    unsigned int num = 1;
    int key = 1;

    ok(dll != NULL, "LoadLibraryA(%s) failed\n", TEST_DLL_NAME);
    if (!dll)
        return;
    pfn = (PFN_lsearch_s)GetProcAddress(dll, "_lsearch_s");
    ok(pfn != NULL, "missing _lsearch_s\n");
    if (!pfn)
        return;

    test_found();
    test_append();
    test_empty();
    test_bytes();

    test_invalid(NULL, values, &num, sizeof(values[0]), compare_ints);
    ok_int(num, 1);
    test_invalid(&key, NULL, &num, sizeof(values[0]), compare_ints);
    ok_int(num, 1);
    test_invalid(&key, values, NULL, sizeof(values[0]), compare_ints);
    test_invalid(&key, values, &num, 0, compare_ints);
    ok_int(num, 1);
    test_invalid(&key, values, &num, sizeof(values[0]), NULL);
    ok_int(num, 1);
}
