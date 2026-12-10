/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for secure runtime services
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>

typedef int (CDECL *UMASKS)(int, int *);
typedef int (CDECL *UMASK)(int);
typedef int (CDECL *RANDS)(unsigned int *);

static UMASKS p_umask_s;
static UMASK p_umask;
static RANDS p_rand_s;
static unsigned InvalidParameters;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

static int load(void)
{
    HMODULE dll = GetModuleHandleA(TEST_DLL_NAME);
    ok(dll != NULL, "module missing\n");
    if (!dll) return 0;
    p_umask_s = (UMASKS)GetProcAddress(dll, "_umask_s");
    p_umask = (UMASK)GetProcAddress(dll, "_umask");
    p_rand_s = (RANDS)GetProcAddress(dll, "rand_s");
    ok(p_umask_s != NULL, "_umask_s missing\n");
    ok(p_umask != NULL, "_umask missing\n");
    ok(p_rand_s != NULL, "rand_s missing\n");
    return p_umask_s && p_umask && p_rand_s;
}

static void test_umask_null(int mode)
{
    int ret, err;
    errno = 7;
    ret = p_umask_s(mode, NULL);
    err = errno;
    ok(ret == EINVAL, "umask-null ret=%d\n", ret);
    ok(err == EINVAL, "umask-null errno=%d\n", err);
}

static void test_umask_s(int mode, int expected_ret, int expected_old)
{
    int old = -1, ret, err;
    errno = 7;
    ret = p_umask_s(mode, &old);
    err = errno;
    ok(ret == expected_ret, "umask-s mode=%x ret=%d expected=%d\n", mode, ret, expected_ret);
    ok(err == (expected_ret ? EINVAL : 7), "umask-s mode=%x errno=%d\n", mode, err);
    ok(old == expected_old, "umask-s mode=%x old=%x expected=%x\n", mode, old, expected_old);
}

static void test_umask_plain(int mode, int expected_ret)
{
    int ret, err;
    errno = 7;
    ret = p_umask(mode);
    err = errno;
    ok(ret == expected_ret, "umask mode=%x ret=%x expected=%x\n", mode, ret, expected_ret);
    ok(err == 7, "umask mode=%x errno=%d\n", mode, err);
}

START_TEST(secure_runtime)
{
    unsigned int value = 0x55555555;
    int ret, err;

    if (!load())
    {
        skip("secure runtime exports missing\n");
        return;
    }
    _set_thread_local_invalid_parameter_handler(CountInvalidParameter);

    test_umask_null(0);
    test_umask_null(0x80);
    test_umask_s(0x80, 0, 0);
    test_umask_s(0x100, 0, 0x80);
    test_umask_s(0x180, 0, 0x100);
    test_umask_s(0x1, EINVAL, 0x180);
    test_umask_s(0x80, 0, 0x180);
    test_umask_s(0x200, EINVAL, 0x80);
    test_umask_s(0xffff, EINVAL, 0x80);
    test_umask_s(-1, EINVAL, 0x80);
    test_umask_s(0, 0, 0x80);

    test_umask_plain(0x1ff, 0);
    test_umask_plain(0, 0x180);
    test_umask_plain(0xffff, 0);
    test_umask_plain(0x80, 0x180);
    test_umask_plain(0, 0x80);
    test_umask_plain(0x80, 0);
    test_umask_plain(0x1, 0x80);
    test_umask_plain(0, 0);
    test_umask_plain(0x81, 0);
    test_umask_plain(0, 0x80);
    test_umask_plain(0, 0);

    errno = 7;
    ret = p_rand_s(NULL);
    err = errno;
    ok(ret == EINVAL, "rand-null ret=%d\n", ret);
    ok(err == EINVAL, "rand-null errno=%d\n", err);

    errno = 7;
    ret = p_rand_s(&value);
    err = errno;
    ok(ret == 0, "rand ret=%d\n", ret);
    ok(err == 7, "rand errno=%d\n", err);

    value = 0x55555555;
    errno = 7;
    ret = p_rand_s(&value);
    err = errno;
    ok(ret == 0, "rand-second ret=%d\n", ret);
    ok(err == 7, "rand-second errno=%d\n", err);

    ok(InvalidParameters == 7, "invalid handler count=%u\n", InvalidParameters);
}
