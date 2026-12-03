/* PROJECT: LiberNT API tests LICENSE: GPL-3.0-or-later */
#include <apitest.h>
#include <string.h>
#include <wchar.h>

typedef int (CDECL *WCSRTOMBSFN)(size_t *, char *, size_t, const wchar_t **, size_t, mbstate_t *);
static WCSRTOMBSFN pwcsrtombs_s;

static void probe_wcsrtombs(const char *name, const wchar_t *input, size_t size, size_t count,
                            int expect_ret, int expect_errno, size_t expect_conv,
                            int expect_pos, const char *expect_out)
{
    char out[10];
    mbstate_t state = 0;
    const wchar_t *p = input;
    size_t conv = 777;
    int ret, err;

    memset(out, 0x55, sizeof(out));
    errno = 0;
    ret = pwcsrtombs_s(&conv, out, size, &p, count, &state);
    err = errno;
    ok(ret == expect_ret, "%s ret=%d expected=%d\n", name, ret, expect_ret);
    ok(err == expect_errno, "%s errno=%d expected=%d\n", name, err, expect_errno);
    ok(conv == expect_conv, "%s conv=%u expected=%u\n", name, (unsigned)conv, (unsigned)expect_conv);
    if (expect_pos == -2)
        ok(p == NULL, "%s pos not null\n", name);
    else if (expect_pos >= 0)
        ok(p == input + expect_pos, "%s pos=%d expected=%d\n", name, (int)(p ? p - input : -99), expect_pos);
    if (expect_out)
        ok(!strcmp(out, expect_out), "%s out=%02x %02x %02x %02x %02x\n", name,
           (unsigned char)out[0], (unsigned char)out[1], (unsigned char)out[2], (unsigned char)out[3], (unsigned char)out[4]);
}

START_TEST(secure_wcsstring)
{
    HMODULE m = LoadLibraryA(TEST_DLL_NAME);
    char out[10];
    mbstate_t state = 0;
    const wchar_t *p;
    size_t conv;
    int ret, err;

    ok(m != NULL, "load failed\n");
    if (!m) return;
    pwcsrtombs_s = (WCSRTOMBSFN)GetProcAddress(m, "wcsrtombs_s");
    ok(pwcsrtombs_s != NULL, "wcsrtombs_s missing\n");
    if (!pwcsrtombs_s) { skip("export missing\n"); return; }

    probe_wcsrtombs("wcsr-full", L"abc", 8, 8, 0, 0, 4, -2, "abc");
    probe_wcsrtombs("wcsr-count2", L"abc", 8, 2, 0, 0, 3, 2, "ab");
    probe_wcsrtombs("wcsr-count0", L"abc", 8, 0, 0, 0, 1, 0, "");
    probe_wcsrtombs("wcsr-short", L"hallo", 3, 5, ERANGE, ERANGE, (size_t)-1, -1, "");
    probe_wcsrtombs("wcsr-truncate", L"hallo", 5, (size_t)-1, ERANGE, ERANGE, (size_t)-1, -1, "");

    p = L"abc";
    conv = 777;
    errno = 0;
    ret = pwcsrtombs_s(&conv, NULL, 0, &p, 7, &state);
    err = errno;
    ok(ret == 0, "wcsr-query ret=%d\n", ret);
    ok(err == 0, "wcsr-query errno=%d\n", err);
    ok(conv == 4, "wcsr-query conv=%u\n", (unsigned)conv);
    ok(p != NULL && p[0] == L'a', "wcsr-query pos changed\n");

    p = L"abc";
    conv = 777;
    errno = 0;
    ret = pwcsrtombs_s(&conv, NULL, 5, &p, 7, &state);
    err = errno;
    ok(ret == EINVAL, "wcsr-nullsize ret=%d\n", ret);
    ok(err == EINVAL, "wcsr-nullsize errno=%d\n", err);
    ok(conv == (size_t)-1, "wcsr-nullsize conv=%u\n", (unsigned)conv);

    memset(out, 0x55, sizeof(out));
    conv = 777;
    errno = 0;
    ret = pwcsrtombs_s(&conv, out, 6, NULL, 6, &state);
    err = errno;
    ok(ret == EINVAL, "wcsr-nullwcstr ret=%d\n", ret);
    ok(err == EINVAL, "wcsr-nullwcstr errno=%d\n", err);
    ok(conv == (size_t)-1, "wcsr-nullwcstr conv=%u\n", (unsigned)conv);
    ok(out[0] == 0, "wcsr-nullwcstr out0=%02x\n", (unsigned char)out[0]);

    p = L"abc";
    memset(out, 0x55, sizeof(out));
    errno = 0;
    ret = pwcsrtombs_s(NULL, out, 6, &p, 6, NULL);
    err = errno;
    ok(ret == 0, "wcsr-nullretstate ret=%d\n", ret);
    ok(err == 0, "wcsr-nullretstate errno=%d\n", err);
    ok(p == NULL, "wcsr-nullretstate pos\n");
    ok(!strcmp(out, "abc"), "wcsr-nullretstate out\n");
}
