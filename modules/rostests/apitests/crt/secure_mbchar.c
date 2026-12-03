/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for secure wide-character conversion functions
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <apitest.h>
#include <string.h>
#include <wchar.h>
#include <limits.h>

typedef int (CDECL *WCTOMBFN)(int *, char *, size_t, wchar_t);
typedef int (CDECL *WCRTOMBFN)(size_t *, char *, size_t, wchar_t, mbstate_t *);

static WCTOMBFN pwctomb_s;
static WCRTOMBFN pwcrtomb_s;

static int load(void)
{
    HMODULE m = LoadLibraryA(TEST_DLL_NAME);

    ok(m != NULL, "load failed\n");
    if (!m) return 0;
    pwctomb_s = (WCTOMBFN)GetProcAddress(m, "wctomb_s");
    ok(pwctomb_s != NULL, "wctomb_s missing\n");
    pwcrtomb_s = (WCRTOMBFN)GetProcAddress(m, "wcrtomb_s");
    ok(pwcrtomb_s != NULL, "wcrtomb_s missing\n");
    return pwctomb_s && pwcrtomb_s;
}

static void probe_wctomb(const char *name, char *out, size_t size, wchar_t ch,
                         int expect_ret, int expect_errno, int expect_len,
                         int expect_byte, int check_byte)
{
    char buf[8];
    int len = 777;
    int ret, err;

    memset(buf, 0x55, sizeof(buf));
    errno = 0;
    ret = pwctomb_s(&len, out ? out : NULL, size, ch);
    err = errno;
    ok(ret == expect_ret, "%s ret=%d expected=%d\n", name, ret, expect_ret);
    ok(err == expect_errno, "%s errno=%d expected=%d\n", name, err, expect_errno);
    ok(len == expect_len, "%s len=%d expected=%d\n", name, len, expect_len);
    if (check_byte)
        ok((unsigned char)buf[0] == (unsigned char)expect_byte,
           "%s byte0=%02x expected=%02x\n", name, (unsigned char)buf[0], (unsigned char)expect_byte);
    (void)out;
}

static void test_wctomb(void)
{
    char buf[8];
    int len, ret, err;

    memset(buf, 0x55, sizeof(buf));
    len = 777;
    errno = 0;
    ret = pwctomb_s(&len, buf, sizeof(buf), L'A');
    err = errno;
    ok(ret == 0, "wctomb-A ret=%d\n", ret);
    ok(err == 0, "wctomb-A errno=%d\n", err);
    ok(len == 1, "wctomb-A len=%d\n", len);
    ok(buf[0] == 'A', "wctomb-A byte=%02x\n", (unsigned char)buf[0]);
    ok((unsigned char)buf[1] == 0x55, "wctomb-A sentinel=%02x\n", (unsigned char)buf[1]);

    memset(buf, 0x55, sizeof(buf));
    len = 777;
    errno = 0;
    ret = pwctomb_s(&len, buf, sizeof(buf), L'\0');
    err = errno;
    ok(ret == 0, "wctomb-nul ret=%d\n", ret);
    ok(err == 0, "wctomb-nul errno=%d\n", err);
    ok(len == 1, "wctomb-nul len=%d\n", len);
    ok(buf[0] == 0, "wctomb-nul byte=%02x\n", (unsigned char)buf[0]);

    memset(buf, 0x55, sizeof(buf));
    errno = 0;
    ret = pwctomb_s(NULL, buf, sizeof(buf), L'B');
    err = errno;
    ok(ret == 0, "wctomb-nulllen ret=%d\n", ret);
    ok(err == 0, "wctomb-nulllen errno=%d\n", err);
    ok(buf[0] == 'B', "wctomb-nulllen byte=%02x\n", (unsigned char)buf[0]);

    probe_wctomb("wctomb-null0", NULL, 0, L'A', 0, 0, 1, 0, 0);
    probe_wctomb("wctomb-nullsize", NULL, 1, L'A', 0, 0, 0, 0, 0);
    probe_wctomb("wctomb-toosmall", buf, 0, L'A', ERANGE, ERANGE, -1, 0, 0);
    probe_wctomb("wctomb-oversize", buf, (size_t)INT_MAX + 1, L'A', EINVAL, EINVAL, -1, 0, 0);
    probe_wctomb("wctomb-eilseq", buf, sizeof(buf), 0x100, EILSEQ, EILSEQ, -1, 0, 0);
    probe_wctomb("wctomb-null0eilseq", NULL, 0, 0x100, EILSEQ, EILSEQ, -1, 0, 0);
    probe_wctomb("wctomb-nullsizeeilseq", NULL, 1, 0x100, 0, 0, 0, 0, 0);
}

static void probe_wcrtomb(const char *name, char *out, size_t size, wchar_t ch,
                          int expect_ret, int expect_errno, size_t expect_len)
{
    char buf[8];
    mbstate_t state = 0;
    size_t len = 777;
    int ret, err;

    memset(buf, 0x55, sizeof(buf));
    errno = 0;
    ret = pwcrtomb_s(&len, out ? out : NULL, size, ch, &state);
    err = errno;
    ok(ret == expect_ret, "%s ret=%d expected=%d\n", name, ret, expect_ret);
    ok(err == expect_errno, "%s errno=%d expected=%d\n", name, err, expect_errno);
    ok(len == expect_len, "%s len=%u expected=%u\n", name, (unsigned)len, (unsigned)expect_len);
    ok(state == 0, "%s state=%d\n", name, state);
    (void)buf;
    (void)out;
}

static void test_wcrtomb(void)
{
    char buf[8];
    mbstate_t state = 12345;
    size_t len;
    int ret, err;

    memset(buf, 0x55, sizeof(buf));
    len = 777;
    errno = 0;
    ret = pwcrtomb_s(&len, buf, sizeof(buf), L'A', &state);
    err = errno;
    ok(ret == 0, "wcrtomb-A ret=%d\n", ret);
    ok(err == 0, "wcrtomb-A errno=%d\n", err);
    ok(len == 1, "wcrtomb-A len=%u\n", (unsigned)len);
    ok(buf[0] == 'A', "wcrtomb-A byte=%02x\n", (unsigned char)buf[0]);
    ok((unsigned char)buf[1] == 0x55, "wcrtomb-A sentinel=%02x\n", (unsigned char)buf[1]);
    ok(state == 0, "wcrtomb-A state=%d\n", state);

    memset(buf, 0x55, sizeof(buf));
    len = 777;
    errno = 0;
    ret = pwcrtomb_s(&len, buf, sizeof(buf), L'B', NULL);
    err = errno;
    ok(ret == 0, "wcrtomb-nullstate ret=%d\n", ret);
    ok(err == 0, "wcrtomb-nullstate errno=%d\n", err);
    ok(len == 1, "wcrtomb-nullstate len=%u\n", (unsigned)len);
    ok(buf[0] == 'B', "wcrtomb-nullstate byte=%02x\n", (unsigned char)buf[0]);

    memset(buf, 0x55, sizeof(buf));
    errno = 0;
    ret = pwcrtomb_s(NULL, buf, sizeof(buf), L'C', NULL);
    err = errno;
    ok(ret == 0, "wcrtomb-nulllen ret=%d\n", ret);
    ok(err == 0, "wcrtomb-nulllen errno=%d\n", err);
    ok(buf[0] == 'C', "wcrtomb-nulllen byte=%02x\n", (unsigned char)buf[0]);

    probe_wcrtomb("wcrtomb-null0", NULL, 0, L'\0', 0, 0, 1);
    probe_wcrtomb("wcrtomb-nullsize", NULL, 1, L'A', EINVAL, EINVAL, 777);
    memset(buf, 0x55, sizeof(buf));
    len = 777;
    state = 0;
    errno = 0;
    ret = pwcrtomb_s(&len, buf, 0, L'A', &state);
    err = errno;
    ok(ret == 0, "wcrtomb-toosmall ret=%d\n", ret);
    ok(err == 0, "wcrtomb-toosmall errno=%d\n", err);
    ok(len == 1, "wcrtomb-toosmall len=%u\n", (unsigned)len);
    ok(buf[0] == 'A', "wcrtomb-toosmall byte=%02x\n", (unsigned char)buf[0]);
    probe_wcrtomb("wcrtomb-oversize", buf, (size_t)INT_MAX + 1, L'A', 0, 0, 1);
    probe_wcrtomb("wcrtomb-eilseq", buf, sizeof(buf), 0x100, EILSEQ, EILSEQ, (size_t)-1);
}

START_TEST(secure_mbchar)
{
    if (!load())
    {
        skip("secure multibyte character exports missing\n");
        return;
    }

    test_wctomb();
    test_wcrtomb();
}
