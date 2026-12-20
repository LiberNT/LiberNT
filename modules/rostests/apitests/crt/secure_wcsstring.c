/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for secure restartable wide string conversion
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <locale.h>
#include <stdlib.h>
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
        ok(p == input + expect_pos, "%s source=%p expected=%p\n", name, p, input + expect_pos);
    if (expect_out)
        ok(!memcmp(out, expect_out, strlen(expect_out) + 1), "%s out=%02x %02x %02x %02x %02x\n", name,
           (unsigned char)out[0], (unsigned char)out[1], (unsigned char)out[2], (unsigned char)out[3], (unsigned char)out[4]);
}

START_TEST(secure_wcsstring)
{
    HMODULE m = GetModuleHandleA(TEST_DLL_NAME);
    char out[10];
    mbstate_t state = 0;
    const wchar_t *p;
    const wchar_t *ascii = L"abc";
    const wchar_t *badinput = L"a\x4e00z";
    const wchar_t *euroinput = L"a\x20acz";
    const wchar_t *e9input = L"a\x00e9z";
    size_t conv;
    int ret, err;
    const char *current;
    char *saved_locale;

    ok(m != NULL, "load failed\n");
    if (!m) return;
    pwcsrtombs_s = (WCSRTOMBSFN)GetProcAddress(m, "wcsrtombs_s");
    ok(pwcsrtombs_s != NULL, "wcsrtombs_s missing\n");
    if (!pwcsrtombs_s) { skip("export missing\n"); return; }

    current = setlocale(LC_CTYPE, NULL);
    saved_locale = current ? _strdup(current) : NULL;
    ok(saved_locale != NULL, "Cannot save LC_CTYPE\n");
    if (!saved_locale) return;
    if (!setlocale(LC_CTYPE, "C"))
    {
        ok(0, "Cannot select the C locale\n");
        free(saved_locale);
        return;
    }

    errno = 0;
    conv = wcstombs(NULL, badinput, 0);
    ok(conv == 3 && !errno, "wcstombs length=%Iu errno=%d\n", conv, errno);
    errno = 0;
    ret = wcstombs_s(&conv, NULL, 0, badinput, 0);
    ok(!ret && !errno && conv == 4, "wcstombs_s length=%Iu ret=%d errno=%d\n", conv, ret, errno);

    probe_wcsrtombs("wcsr-full", L"abc", 8, 8, 0, 0, 4, -2, "abc");
    probe_wcsrtombs("wcsr-count2", L"abc", 8, 2, 0, 0, 3, 2, "ab");
    probe_wcsrtombs("wcsr-count0", L"abc", 8, 0, 0, 0, 1, 0, "");
    probe_wcsrtombs("wcsr-short", L"hallo", 3, 5, ERANGE, ERANGE, (size_t)-1, 3, "");
    probe_wcsrtombs("wcsr-truncate", L"hallo", 5, (size_t)-1, ERANGE, ERANGE, (size_t)-1, 5, "");
    probe_wcsrtombs("wcsr-eilseq", L"a\x4e00z", 8, 8, EILSEQ, EILSEQ, (size_t)-1, 1, "");

    p = L"hallo";
    memset(out, 0x55, sizeof(out));
    ret = pwcsrtombs_s(&conv, out, 5, &p, (size_t)-1, &state);
    ok(ret == ERANGE && !memcmp(out, "\0allo\x55", 6),
       "restartable truncation ret=%d last=%02x guard=%02x\n",
       ret, (unsigned char)out[4], (unsigned char)out[5]);

    p = badinput;
    conv = 777;
    errno = 0;
    ret = pwcsrtombs_s(&conv, NULL, 0, &p, 8, &state);
    err = errno;
    ok(ret == EILSEQ, "wcsr-eilseq-query ret=%d\n", ret);
    ok(err == EILSEQ, "wcsr-eilseq-query errno=%d\n", err);
    ok(conv == (size_t)-1, "wcsr-eilseq-query conv=%u\n", (unsigned)conv);
    ok(p == badinput, "wcsr-eilseq-query source=%p\n", p);

    probe_wcsrtombs("wcsr-euro", L"a\x20acz", 8, 8, EILSEQ, EILSEQ, (size_t)-1, 1, "");

    p = euroinput;
    conv = 777;
    errno = 0;
    ret = pwcsrtombs_s(&conv, NULL, 0, &p, 8, &state);
    err = errno;
    ok(ret == EILSEQ, "wcsr-euro-query ret=%d\n", ret);
    ok(err == EILSEQ, "wcsr-euro-query errno=%d\n", err);
    ok(conv == (size_t)-1, "wcsr-euro-query conv=%u\n", (unsigned)conv);
    ok(p == euroinput, "wcsr-euro-query source=%p\n", p);

    probe_wcsrtombs("wcsr-del", L"a\x007fz", 8, 8, 0, 0, 4, -2, "a\177z");
    probe_wcsrtombs("wcsr-0080", L"a\x0080z", 8, 8, 0, 0, 4, -2, "a\200z");
    probe_wcsrtombs("wcsr-e9", L"a\x00e9z", 8, 8, 0, 0, 4, -2, "a\351z");

    p = e9input;
    conv = 777;
    errno = 0;
    ret = pwcsrtombs_s(&conv, NULL, 0, &p, 8, &state);
    err = errno;
    ok(ret == 0, "wcsr-e9-query ret=%d\n", ret);
    ok(err == 0, "wcsr-e9-query errno=%d\n", err);
    ok(conv == 4, "wcsr-e9-query conv=%u\n", (unsigned)conv);
    ok(p == e9input, "wcsr-e9-query source=%p\n", p);

    p = ascii;
    conv = 777;
    errno = 0;
    ret = pwcsrtombs_s(&conv, NULL, 0, &p, 7, &state);
    err = errno;
    ok(ret == 0, "wcsr-query ret=%d\n", ret);
    ok(err == 0, "wcsr-query errno=%d\n", err);
    ok(conv == 4, "wcsr-query conv=%u\n", (unsigned)conv);
    ok(p == ascii, "wcsr-query pos changed\n");

    p = ascii;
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

    p = ascii;
    memset(out, 0x55, sizeof(out));
    errno = 0;
    ret = pwcsrtombs_s(NULL, out, 6, &p, 6, NULL);
    err = errno;
    ok(ret == 0, "wcsr-nullretstate ret=%d\n", ret);
    ok(err == 0, "wcsr-nullretstate errno=%d\n", err);
    ok(p == NULL, "wcsr-nullretstate pos\n");
    ok(!memcmp(out, "abc", 4), "wcsr-nullretstate out\n");
    if (setlocale(LC_CTYPE, ".1252"))
        probe_wcsrtombs("wcsr-bounded-cp1252", badinput, 8, 1, 0, 0, 2, 1, "a");
    else
        skip("Code page 1252 is unavailable\n");
    ok(setlocale(LC_CTYPE, saved_locale) != NULL, "Cannot restore LC_CTYPE\n");
    free(saved_locale);
}
