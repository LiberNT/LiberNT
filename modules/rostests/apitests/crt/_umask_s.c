/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test for _umask_s
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */
#include <apitest.h>

typedef int (CDECL *PFN_umask_s)(int, int *);
typedef int (CDECL *PFN_umask)(int);

static PFN_umask_s pfn;
static PFN_umask pfn_umask;

static void test_s(int mode, int expected_ret, int expected_old)
{
    int old = -1;
    int ret;

    *_errno() = 0;
    ret = pfn(mode, &old);
    ok_int(ret, expected_ret);
    if (expected_ret)
        ok_int(*_errno(), EINVAL);
    else
        ok_int(*_errno(), 0);
    ok_int(old, expected_old);
}

static void test_null(int mode)
{
    int ret;

    *_errno() = 0;
    ret = pfn(mode, NULL);
    ok_int(ret, EINVAL);
    ok_int(*_errno(), EINVAL);
}

static void test_plain(int mode, int expected_ret)
{
    int ret;

    *_errno() = 0;
    ret = pfn_umask(mode);
    ok_int(ret, expected_ret);
    ok_int(*_errno(), 0);
}

START_TEST(_umask_s)
{
    HMODULE dll = LoadLibraryA(TEST_DLL_NAME);

    ok(dll != NULL, "LoadLibraryA(%s) failed\n", TEST_DLL_NAME);
    if (!dll)
        return;

    pfn = (PFN_umask_s)GetProcAddress(dll, "_umask_s");
    ok(pfn != NULL, "missing _umask_s\n");
    if (pfn)
    {
        test_null(0);
        test_null(0x80);
        test_s(0x80, 0, 0);
        test_s(0x100, 0, 0x80);
        test_s(0x180, 0, 0x100);
        test_s(0x1, EINVAL, 0x180);
        test_s(0x80, 0, 0x180);
        test_s(0x200, EINVAL, 0x80);
        test_s(0xffff, EINVAL, 0x80);
        test_s(-1, EINVAL, 0x80);
        test_s(0, 0, 0x80);
    }

    pfn_umask = (PFN_umask)GetProcAddress(dll, "_umask");
    ok(pfn_umask != NULL, "missing _umask\n");
    if (!pfn_umask)
        return;

    test_plain(0x1ff, 0);
    test_plain(0, 0x180);
    test_plain(0xffff, 0);
    test_plain(0x80, 0x180);
    test_plain(0, 0x80);
    test_plain(0x80, 0);
    test_plain(0x1, 0x80);
    test_plain(0, 0);
    test_plain(0x81, 0);
    test_plain(0, 0x80);
    test_plain(0, 0);
}
