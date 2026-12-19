/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for secure wide-character conversion functions
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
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


static int bytes8(const char *out, char ch, int zeros)
{
    char expect[8];
    memset(expect, 0x55, sizeof(expect));
    if (ch)
        expect[0] = ch;
    else
        memset(expect, 0, zeros);
    return !memcmp(out, expect, sizeof(expect));
}

static void probe_wctomb_bytes(const char *name, size_t size, wchar_t ch,
                               int expect_ret, int expect_errno, int expect_len,
                               char expect_ch, int expect_zeros)
{
    char out[8];
    int len = 777;
    int ret, err;

    memset(out, 0x55, sizeof(out));
    errno = 7;
    ret = pwctomb_s(&len, out, size, ch);
    err = errno;
    ok(ret == expect_ret, "%s ret=%d expected=%d\n", name, ret, expect_ret);
    ok(err == expect_errno, "%s errno=%d expected=%d\n", name, err, expect_errno);
    ok(len == expect_len, "%s len=%d expected=%d\n", name, len, expect_len);
    ok(bytes8(out, expect_ch, expect_zeros), "%s bytes=%02x %02x %02x %02x %02x %02x %02x %02x\n", name,
       (unsigned char)out[0], (unsigned char)out[1], (unsigned char)out[2], (unsigned char)out[3],
       (unsigned char)out[4], (unsigned char)out[5], (unsigned char)out[6], (unsigned char)out[7]);
}

static void probe_wctomb(const char *name, char *out, size_t size, wchar_t ch,
                         int expect_ret, int expect_errno, int expect_len)
{
    int len = 777;
    int ret, err;

    errno = 0;
    ret = pwctomb_s(&len, out, size, ch);
    err = errno;
    ok(ret == expect_ret, "%s ret=%d expected=%d\n", name, ret, expect_ret);
    ok(err == expect_errno, "%s errno=%d expected=%d\n", name, err, expect_errno);
    ok(len == expect_len, "%s len=%d expected=%d\n", name, len, expect_len);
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

    probe_wctomb("wctomb-null0", NULL, 0, L'A', 0, 0, 1);
    probe_wctomb("wctomb-nullsize", NULL, 1, L'A', 0, 0, 0);
    probe_wctomb("wctomb-toosmall", buf, 0, L'A', ERANGE, ERANGE, -1);
    probe_wctomb("wctomb-oversize", buf, (size_t)INT_MAX + 1, L'A', EINVAL, EINVAL, -1);
    probe_wctomb("wctomb-eilseq", buf, sizeof(buf), 0x100, EILSEQ, EILSEQ, -1);
    probe_wctomb("wctomb-null0eilseq", NULL, 0, 0x100, EILSEQ, EILSEQ, -1);
    probe_wctomb("wctomb-nullsizeeilseq", NULL, 1, 0x100, 0, 0, 0);

    probe_wctomb_bytes("wctomb-success-residue", sizeof(buf), L'A', 0, 7, 1, 'A', 0);
    probe_wctomb_bytes("wctomb-erange-residue", 0, L'A', ERANGE, ERANGE, -1, 0, 0);
    probe_wctomb_bytes("wctomb-oversize-residue", (size_t)INT_MAX + 1, L'A', EINVAL, EINVAL, -1, 0, 0);
    probe_wctomb_bytes("wctomb-eilseq4-residue", 4, 0x100, EILSEQ, EILSEQ, -1, 0, 4);
    probe_wctomb_bytes("wctomb-eilseq1-residue", 1, 0x100, EILSEQ, EILSEQ, -1, 0, 1);

    len = 777;
    errno = 7;
    ret = pwctomb_s(&len, NULL, 0, L'A');
    err = errno;
    ok(ret == 0, "wctomb-null0-errno ret=%d\n", ret);
    ok(err == 7, "wctomb-null0-errno errno=%d\n", err);
    ok(len == 1, "wctomb-null0-errno len=%d\n", len);
    len = 777;
    errno = 7;
    ret = pwctomb_s(&len, NULL, 1, L'A');
    err = errno;
    ok(ret == 0, "wctomb-nullsize-errno ret=%d\n", ret);
    ok(err == 7, "wctomb-nullsize-errno errno=%d\n", err);
    ok(len == 0, "wctomb-nullsize-errno len=%d\n", len);
}

static void probe_wcrtomb(const char *name, char *out, size_t size, wchar_t ch,
                          int expect_ret, int expect_errno, size_t expect_len)
{
    mbstate_t state = 0;
    size_t len = 777;
    int ret, err;

    errno = 0;
    ret = pwcrtomb_s(&len, out, size, ch, &state);
    err = errno;
    ok(ret == expect_ret, "%s ret=%d expected=%d\n", name, ret, expect_ret);
    ok(err == expect_errno, "%s errno=%d expected=%d\n", name, err, expect_errno);
    ok(len == expect_len, "%s len=%u expected=%u\n", name, (unsigned)len, (unsigned)expect_len);
    ok(state == 0, "%s state=%d\n", name, state);
}


static void probe_wcrtomb_bytes(const char *name, size_t size, wchar_t ch,
                                int expect_ret, int expect_errno, size_t expect_len,
                                int expect_state, char expect_ch, int expect_zeros)
{
    char out[8];
    mbstate_t state = 12345;
    size_t len = 777;
    int ret, err;

    memset(out, 0x55, sizeof(out));
    errno = 7;
    ret = pwcrtomb_s(&len, out, size, ch, &state);
    err = errno;
    ok(ret == expect_ret, "%s ret=%d expected=%d\n", name, ret, expect_ret);
    ok(err == expect_errno, "%s errno=%d expected=%d\n", name, err, expect_errno);
    ok(len == expect_len, "%s len=%u expected=%u\n", name, (unsigned)len, (unsigned)expect_len);
    ok(state == expect_state, "%s state=%d expected=%d\n", name, state, expect_state);
    ok(bytes8(out, expect_ch, expect_zeros), "%s bytes=%02x %02x %02x %02x %02x %02x %02x %02x\n", name,
       (unsigned char)out[0], (unsigned char)out[1], (unsigned char)out[2], (unsigned char)out[3],
       (unsigned char)out[4], (unsigned char)out[5], (unsigned char)out[6], (unsigned char)out[7]);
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
    ret = pwcrtomb_s(&len, buf, 1, L'A', &state);
    err = errno;
    ok(ret == 0, "wcrtomb-exact ret=%d\n", ret);
    ok(err == 0, "wcrtomb-exact errno=%d\n", err);
    ok(len == 1, "wcrtomb-exact len=%u\n", (unsigned)len);
    ok(buf[0] == 'A' && (unsigned char)buf[1] == 0x55,
       "wcrtomb-exact bytes=%02x %02x\n", (unsigned char)buf[0], (unsigned char)buf[1]);
    probe_wcrtomb("wcrtomb-oversize", buf, (size_t)INT_MAX + 1, L'A', 0, 0, 1);
    probe_wcrtomb("wcrtomb-eilseq", buf, sizeof(buf), 0x100, EILSEQ, EILSEQ, (size_t)-1);

    probe_wcrtomb_bytes("wcrtomb-success-residue", sizeof(buf), L'A', 0, 7, 1, 0, 'A', 0);
    probe_wcrtomb_bytes("wcrtomb-size0-residue", 0, L'A', 0, 7, 1, 0, 'A', 0);
    probe_wcrtomb_bytes("wcrtomb-exact-residue", 1, L'A', 0, 7, 1, 0, 'A', 0);
    probe_wcrtomb_bytes("wcrtomb-oversize-residue", (size_t)INT_MAX + 1, L'A', 0, 7, 1, 0, 'A', 0);
    probe_wcrtomb_bytes("wcrtomb-eilseq4-residue", 4, 0x100, EILSEQ, EILSEQ, (size_t)-1, 0, 0, 0);
    probe_wcrtomb_bytes("wcrtomb-eilseq1-residue", 1, 0x100, EILSEQ, EILSEQ, (size_t)-1, 0, 0, 0);

    len = 777;
    state = 12345;
    errno = 7;
    ret = pwcrtomb_s(&len, NULL, 0, L'A', &state);
    err = errno;
    ok(ret == 0, "wcrtomb-null0-errno ret=%d\n", ret);
    ok(err == 7, "wcrtomb-null0-errno errno=%d\n", err);
    ok(len == 1, "wcrtomb-null0-errno len=%u\n", (unsigned)len);
    ok(state == 0, "wcrtomb-null0-errno state=%d\n", state);
    len = 777;
    state = 12345;
    errno = 7;
    ret = pwcrtomb_s(&len, NULL, 1, L'A', &state);
    err = errno;
    ok(ret == EINVAL, "wcrtomb-nullsize-errno ret=%d\n", ret);
    ok(err == EINVAL, "wcrtomb-nullsize-errno errno=%d\n", err);
    ok(len == 777, "wcrtomb-nullsize-errno len=%u\n", (unsigned)len);
    ok(state == 12345, "wcrtomb-nullsize-errno state=%d\n", state);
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
