/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for secure restartable multibyte string conversion
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <string.h>
#include <wchar.h>

typedef int (CDECL *MBSRTOWCSFN)(size_t *, wchar_t *, size_t, const char **, size_t, mbstate_t *);

static MBSRTOWCSFN pmbsrtowcs_s;

static int load(void)
{
    HMODULE m = LoadLibraryA(TEST_DLL_NAME);

    ok(m != NULL, "load failed\n");
    if (!m) return 0;
    pmbsrtowcs_s = (MBSRTOWCSFN)GetProcAddress(m, "mbsrtowcs_s");
    ok(pmbsrtowcs_s != NULL, "mbsrtowcs_s missing\n");
    return pmbsrtowcs_s != NULL;
}

static int wide_is_ascii(const wchar_t *wide, const char *ascii)
{
    size_t i;

    for (i = 0; ascii[i]; i++)
        if (wide[i] != (unsigned char)ascii[i])
            return 0;
    return wide[i] == 0;
}

static void probe_mbsrtowcs(const char *name, const char *input, size_t len, size_t count,
                            int expect_ret, int expect_errno, size_t expect_conv,
                            int expect_pos, const char *expect_out)
{
    wchar_t out[8];
    mbstate_t state = 0;
    const char *p = input;
    size_t conv = 777;
    int ret, err;

    memset(out, 0x55, sizeof(out));
    errno = 0;
    ret = pmbsrtowcs_s(&conv, out, len, &p, count, &state);
    err = errno;
    ok(ret == expect_ret, "%s ret=%d expected=%d\n", name, ret, expect_ret);
    ok(err == expect_errno, "%s errno=%d expected=%d\n", name, err, expect_errno);
    ok(conv == expect_conv, "%s conv=%u expected=%u\n", name, (unsigned)conv, (unsigned)expect_conv);
    if (expect_pos == -2)
        ok(p == NULL, "%s pos not null\n", name);
    else if (expect_pos >= 0)
        ok(p == input + expect_pos, "%s pos=%d expected=%d\n", name, (int)(p ? p - input : -99), expect_pos);
    if (expect_out)
        ok(wide_is_ascii(out, expect_out), "%s out0=%x out1=%x out2=%x out3=%x out4=%x\n",
           name, out[0], out[1], out[2], out[3], out[4]);
}

static void test_mbsrtowcs(void)
{
    wchar_t out[8];
    mbstate_t state = 123;
    const char *p;
    size_t conv;
    int ret, err;

    probe_mbsrtowcs("mbsr-full", "abc", 6, 6, 0, 0, 4, -2, "abc");
    probe_mbsrtowcs("mbsr-count2", "abc", 10, 2, 0, 0, 3, 2, "ab");
    probe_mbsrtowcs("mbsr-count0", "abc", 10, 0, 0, 0, 1, 0, "");
    probe_mbsrtowcs("mbsr-short", "hallo", 3, 5, 0, 0, 4, -1, "");
    probe_mbsrtowcs("mbsr-truncate", "hallo", 5, (size_t)-1, 0, 0, 6, 5, "");

    p = "abc";
    conv = 777;
    errno = 0;
    ret = pmbsrtowcs_s(&conv, NULL, 0, &p, 7, &state);
    err = errno;
    ok(ret == 0, "mbsr-query ret=%d\n", ret);
    ok(err == 0, "mbsr-query errno=%d\n", err);
    ok(conv == 4, "mbsr-query conv=%u\n", (unsigned)conv);
    ok(p != NULL && !strcmp(p, "abc"), "mbsr-query pos changed\n");

    p = "abc";
    conv = 777;
    errno = 0;
    ret = pmbsrtowcs_s(&conv, NULL, 5, &p, 7, &state);
    err = errno;
    ok(ret == EINVAL, "mbsr-nullsize ret=%d\n", ret);
    ok(err == EINVAL, "mbsr-nullsize errno=%d\n", err);
    ok(conv == (size_t)-1, "mbsr-nullsize conv=%u\n", (unsigned)conv);

    memset(out, 0x55, sizeof(out));
    conv = 777;
    errno = 0;
    ret = pmbsrtowcs_s(&conv, out, 6, NULL, 6, &state);
    err = errno;
    ok(ret == EINVAL, "mbsr-nullmbstr ret=%d\n", ret);
    ok(err == EINVAL, "mbsr-nullmbstr errno=%d\n", err);
    ok(conv == (size_t)-1, "mbsr-nullmbstr conv=%u\n", (unsigned)conv);
    ok(out[0] == 0, "mbsr-nullmbstr out0=%x\n", out[0]);

    p = NULL;
    memset(out, 0x55, sizeof(out));
    conv = 777;
    errno = 0;
    ret = pmbsrtowcs_s(&conv, out, 6, &p, 6, &state);
    err = errno;
    ok(ret == 0, "mbsr-nullindirect ret=%d\n", ret);
    ok(err == 0, "mbsr-nullindirect errno=%d\n", err);
    ok(conv == 1, "mbsr-nullindirect conv=%u\n", (unsigned)conv);
    ok(out[0] == 0, "mbsr-nullindirect out0=%x\n", out[0]);

    p = "abc";
    memset(out, 0x55, sizeof(out));
    errno = 0;
    ret = pmbsrtowcs_s(NULL, out, 6, &p, 6, NULL);
    err = errno;
    ok(ret == 0, "mbsr-nullretstate ret=%d\n", ret);
    ok(err == 0, "mbsr-nullretstate errno=%d\n", err);
    ok(p == NULL, "mbsr-nullretstate pos\n");
    ok(wide_is_ascii(out, "abc"), "mbsr-nullretstate out\n");
}

START_TEST(secure_mbstring)
{
    if (!load())
    {
        skip("secure restartable multibyte conversion export missing\n");
        return;
    }

    test_mbsrtowcs();
}
