/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for secure formatted output functions
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <string.h>
#include <wchar.h>

typedef int(CDECL *SPRINTF8)(char *, size_t, const char *, ...);
typedef int(CDECL *SPRINTFW)(wchar_t *, size_t, const wchar_t *, ...);
typedef int(CDECL *SNPRINTF8)(char *, size_t, size_t, const char *, ...);
typedef int(CDECL *SNPRINTFW)(wchar_t *, size_t, size_t, const wchar_t *, ...);
static SPRINTF8 psprintf_s;
static SPRINTFW pswprintf_s;
static SNPRINTF8 psnprintf_s;
static SNPRINTFW psnwprintf_s;

static int
load(void)
{
    HMODULE m = GetModuleHandleA(TEST_DLL_NAME);
    ok(m != NULL, "load failed\n");
    if (!m)
        return 0;
    psprintf_s = (void *)GetProcAddress(m, "sprintf_s");
    ok(psprintf_s != NULL, "sprintf_s missing\n");
    pswprintf_s = (void *)GetProcAddress(m, "swprintf_s");
    ok(pswprintf_s != NULL, "swprintf_s missing\n");
    psnprintf_s = (void *)GetProcAddress(m, "_snprintf_s");
    ok(psnprintf_s != NULL, "_snprintf_s missing\n");
    psnwprintf_s = (void *)GetProcAddress(m, "_snwprintf_s");
    ok(psnwprintf_s != NULL, "_snwprintf_s missing\n");
    return psprintf_s && pswprintf_s && psnprintf_s && psnwprintf_s;
}

static void
fill8(char *d)
{
    memset(d, 0x5a, 16);
}
static void
fillw(wchar_t *d)
{
    int i;
    for (i = 0; i < 16; i++)
        d[i] = L'Z';
}
START_TEST(secure_printf)
{
    char d[16];
    wchar_t w[16];
    int r, e;
    if (!load())
    {
        skip("secure printf exports missing\n");
        return;
    }

    fill8(d);
    errno = 0;
    r = psprintf_s(d, 16, "ab%d", 12);
    e = errno;
    ok(r == 4, "8-basic ret=%d\n", r);
    ok(e == 0, "8-basic errno=%d\n", e);
    ok(!strcmp(d, "ab12"), "8-basic out=%s\n", d);
    ok(!memcmp(d, "ab12\0ZZZ", 8), "8-basic destination differs\n");
    fill8(d);
    errno = 0;
    r = psprintf_s(d, 5, "ab%d", 12);
    e = errno;
    ok(r == 4, "8-exact ret=%d\n", r);
    ok(e == 0, "8-exact errno=%d\n", e);
    ok(!strcmp(d, "ab12"), "8-exact out=%s\n", d);
    ok(!memcmp(d, "ab12\0ZZZ", 8), "8-exact destination differs\n");
    fill8(d);
    errno = 0;
    r = psprintf_s(d, 4, "ab%d", 12);
    e = errno;
    ok(r == -1, "8-short ret=%d\n", r);
    ok(e == ERANGE, "8-short errno=%d\n", e);
    ok(!memcmp(d, "\0b1\0ZZZZ", 8), "8-short destination differs\n");
    fill8(d);
    errno = 0;
    r = psprintf_s(d, 0, "ab%d", 12);
    e = errno;
    ok(r == -1, "8-zero ret=%d\n", r);
    ok(e == EINVAL, "8-zero errno=%d\n", e);
    ok(!memcmp(d, "ZZZZZZZZ", 8), "8-zero destination differs\n");
    fill8(d);
    errno = 0;
    r = psprintf_s(d, 16, NULL, 12);
    e = errno;
    ok(r == -1, "8-nullfmt ret=%d\n", r);
    ok(e == EINVAL, "8-nullfmt errno=%d\n", e);
    ok(!memcmp(d, "ZZZZZZZZ", 8), "8-nullfmt destination differs\n");
    fill8(d);
    errno = 0;
    r = psprintf_s(d, 16, "x%sy", (char *)NULL);
    e = errno;
    ok(r == 8, "8-nullarg ret=%d\n", r);
    ok(e == 0, "8-nullarg errno=%d\n", e);
    ok(!strcmp(d, "x(null)y"), "8-nullarg out=%s\n", d);
    ok(!memcmp(d, "x(null)y", 8), "8-nullarg destination differs\n");
    fill8(d);
    errno = 0;
    r = psprintf_s(d, 16, "abc%", 12);
    e = errno;
    ok(r == -1, "8-badfmt ret=%d\n", r);
    ok(e == EINVAL, "8-badfmt errno=%d\n", e);
    ok(!memcmp(d, "\0bcZZZZZ", 8), "8-badfmt destination differs\n");

    errno = 0;
    r = psnprintf_s(NULL, 0, 0, "ab%d", 12);
    e = errno;
    ok(r == 0, "n-nullquery ret=%d\n", r);
    ok(e == 0, "n-nullquery errno=%d\n", e);
    errno = 0;
    r = psnprintf_s(NULL, 0, 0, NULL);
    e = errno;
    ok(r == -1, "n-nullquery-nullfmt ret=%d\n", r);
    ok(e == EINVAL, "n-nullquery-nullfmt errno=%d\n", e);
    errno = 0;
    r = psnprintf_s(NULL, 1, 0, "ab%d", 12);
    e = errno;
    ok(r == -1, "n-nullsize ret=%d\n", r);
    ok(e == EINVAL, "n-nullsize errno=%d\n", e);
    errno = 0;
    r = psnprintf_s(NULL, 0, 1, "ab%d", 12);
    e = errno;
    ok(r == -1, "n-nullcount ret=%d\n", r);
    ok(e == EINVAL, "n-nullcount errno=%d\n", e);
    fill8(d);
    errno = 0;
    r = psnprintf_s(d, 0, 0, "ab%d", 12);
    e = errno;
    ok(r == -1, "n-zero ret=%d\n", r);
    ok(e == EINVAL, "n-zero errno=%d\n", e);
    ok(!memcmp(d, "ZZZZZZZZ", 8), "n-zero destination differs\n");
    fill8(d);
    errno = 0;
    r = psnprintf_s(d, 16, 0, "ab%d", 12);
    e = errno;
    ok(r == -1, "n-count0 ret=%d\n", r);
    ok(e == ERANGE, "n-count0 errno=%d\n", e);
    ok(!memcmp(d, "\0ZZZZZZZ", 8), "n-count0 destination differs\n");
    fill8(d);
    errno = 0;
    r = psnprintf_s(d, 4, 2, "ab%d", 12);
    e = errno;
    ok(r == -1, "n-count2 ret=%d\n", r);
    ok(e == ERANGE, "n-count2 errno=%d\n", e);
    ok(!memcmp(d, "ab\0ZZZZZ", 8), "n-count2 destination differs\n");
    fill8(d);
    errno = 0;
    r = psnprintf_s(d, 4, _TRUNCATE, "ab%d", 12);
    e = errno;
    ok(r == -1, "n-trunc ret=%d\n", r);
    ok(e == ERANGE, "n-trunc errno=%d\n", e);
    ok(!memcmp(d, "ab1\0ZZZZ", 8), "n-trunc destination differs\n");
    fill8(d);
    errno = 0;
    r = psnprintf_s(d, 5, _TRUNCATE, "ab%d", 12);
    e = errno;
    ok(r == 4, "n-truncfit ret=%d\n", r);
    ok(e == 0, "n-truncfit errno=%d\n", e);
    ok(!memcmp(d, "ab12\0ZZZ", 8), "n-truncfit destination differs\n");

    fillw(w);
    errno = 0;
    r = pswprintf_s(w, 16, L"ab%d", 12);
    e = errno;
    ok(r == 4, "w-basic ret=%d\n", r);
    ok(e == 0, "w-basic errno=%d\n", e);
    ok(!wcscmp(w, L"ab12"), "w-basic differs\n");
    fillw(w);
    errno = 0;
    r = pswprintf_s(w, 5, L"ab%d", 12);
    e = errno;
    ok(r == 4, "w-exact ret=%d\n", r);
    ok(e == 0, "w-exact errno=%d\n", e);
    ok(!wcscmp(w, L"ab12"), "w-exact differs\n");
    fillw(w);
    errno = 0;
    r = pswprintf_s(w, 4, L"ab%d", 12);
    e = errno;
    ok(r == -1, "w-short ret=%d\n", r);
    ok(e == ERANGE, "w-short errno=%d\n", e);
    ok(!memcmp(w, L"\0b1\0ZZ", 6 * sizeof(*w)), "w-short destination differs\n");
    fillw(w);
    errno = 0;
    r = pswprintf_s(w, 0, L"ab%d", 12);
    e = errno;
    ok(r == -1, "w-zero ret=%d\n", r);
    ok(e == EINVAL, "w-zero errno=%d\n", e);
    ok(!memcmp(w, L"ZZZ", 3 * sizeof(*w)), "w-zero destination differs\n");
    fillw(w);
    errno = 0;
    r = pswprintf_s(w, 16, NULL, 12);
    e = errno;
    ok(r == -1, "w-nullfmt ret=%d\n", r);
    ok(e == EINVAL, "w-nullfmt errno=%d\n", e);
    ok(!memcmp(w, L"ZZZ", 3 * sizeof(*w)), "w-nullfmt destination differs\n");
    fillw(w);
    errno = 0;
    r = pswprintf_s(w, 16, L"x%sy", (char *)NULL);
    e = errno;
    ok(r == 8, "w-nullarg ret=%d\n", r);
    ok(e == 0, "w-nullarg errno=%d\n", e);
    ok(!wcscmp(w, L"x(null)y"), "w-nullarg differs\n");
    fillw(w);
    errno = 0;
    r = pswprintf_s(w, 16, L"abc%", 12);
    e = errno;
    ok(r == -1, "w-badfmt ret=%d\n", r);
    ok(e == EINVAL, "w-badfmt errno=%d\n", e);
    ok(!memcmp(w, L"\0bc", 3 * sizeof(*w)), "w-badfmt destination differs\n");

    errno = 0;
    r = psnwprintf_s(NULL, 0, 0, L"ab%d", 12);
    e = errno;
    ok(r == 0, "wn-nullquery ret=%d\n", r);
    ok(e == 0, "wn-nullquery errno=%d\n", e);
    fillw(w);
    errno = 0;
    r = psnwprintf_s(w, 16, 0, L"ab%d", 12);
    e = errno;
    ok(r == -1, "wn-count0 ret=%d\n", r);
    ok(e == 0, "wn-count0 errno=%d\n", e);
    ok(!memcmp(w, L"\0ZZZZZ", 6 * sizeof(*w)), "wn-count0 destination differs\n");
    fillw(w);
    errno = 0;
    r = psnwprintf_s(w, 4, 2, L"ab%d", 12);
    e = errno;
    ok(r == -1, "wn-count2 ret=%d\n", r);
    ok(e == 0, "wn-count2 errno=%d\n", e);
    ok(!memcmp(w, L"ab\0ZZZ", 6 * sizeof(*w)), "wn-count2 destination differs\n");
    fillw(w);
    errno = 0;
    r = psnwprintf_s(w, 4, _TRUNCATE, L"ab%d", 12);
    e = errno;
    ok(r == -1, "wn-trunc ret=%d\n", r);
    ok(e == ERANGE, "wn-trunc errno=%d\n", e);
    ok(!memcmp(w, L"ab1\0ZZ", 6 * sizeof(*w)), "wn-trunc destination differs\n");

    fill8(d);
    errno = 0;
    r = psnprintf_s(d, 4, 4, "abcd");
    ok(r == -1 && errno == ERANGE, "d equal capacity: return %d, errno %d\n", r, errno);
    ok(!memcmp(d, "\0bc\0Z", 5 * sizeof(*d)), "d equal capacity: destination differs\n");

    fill8(d);
    errno = 0;
    r = psnprintf_s(d, 4, 0, "");
    ok(r == 0 && errno == 0, "d empty with zero count: return %d, errno %d\n", r, errno);
    ok(!memcmp(d, "\0ZZZZ", 5 * sizeof(*d)), "d empty with zero count: destination differs\n");

    fill8(d);
    errno = 0;
    r = psnprintf_s(d, 4, 0, "%");
    ok(r == -1 && errno == EINVAL, "d invalid with zero count: return %d, errno %d\n", r, errno);
    ok(!memcmp(d, "\0ZZZZ", 5 * sizeof(*d)), "d invalid with zero count: destination differs\n");

    fill8(d);
    errno = 0;
    r = psnprintf_s(d, 6, 3, "a");
    ok(r == 1 && errno == 0, "d trailing terminator: return %d, errno %d\n", r, errno);
    ok(!memcmp(d, "a\0Z\0Z", 5 * sizeof(*d)), "d trailing terminator: destination differs\n");

    fill8(d);
    errno = 0;
    r = psnprintf_s(d, 4, 0, "a");
    ok(r == -1 && errno == ERANGE, "d single with zero count: return %d, errno %d\n", r, errno);
    ok(!memcmp(d, "\0ZZZZ", 5 * sizeof(*d)), "d single with zero count: destination differs\n");

    fillw(w);
    errno = 0;
    r = psnwprintf_s(w, 4, 4, L"abcd");
    ok(r == -1 && errno == ERANGE, "w equal capacity: return %d, errno %d\n", r, errno);
    ok(!memcmp(w, L"\0bc\0Z", 5 * sizeof(*w)), "w equal capacity: destination differs\n");

    fillw(w);
    errno = 0;
    r = psnwprintf_s(w, 4, 0, L"");
    ok(r == 0 && errno == 0, "w empty with zero count: return %d, errno %d\n", r, errno);
    ok(!memcmp(w, L"\0ZZZZ", 5 * sizeof(*w)), "w empty with zero count: destination differs\n");

    fillw(w);
    errno = 0;
    r = psnwprintf_s(w, 4, 0, L"%");
    ok(r == -1 && errno == EINVAL, "w invalid with zero count: return %d, errno %d\n", r, errno);
    ok(!memcmp(w, L"\0ZZZZ", 5 * sizeof(*w)), "w invalid with zero count: destination differs\n");

    fillw(w);
    errno = 0;
    r = psnwprintf_s(w, 6, 3, L"a");
    ok(r == 1 && errno == 0, "w trailing terminator: return %d, errno %d\n", r, errno);
    ok(!memcmp(w, L"a\0Z\0Z", 5 * sizeof(*w)), "w trailing terminator: destination differs\n");

    fillw(w);
    errno = 0;
    r = psnwprintf_s(w, 4, 0, L"a");
    ok(r == -1 && errno == ERANGE, "w single with zero count: return %d, errno %d\n", r, errno);
    ok(!memcmp(w, L"\0ZZZZ", 5 * sizeof(*w)), "w single with zero count: destination differs\n");

    fill8(d);
    errno = 0;
    r = psnprintf_s(d, 4, 2, "a%d", 2);
    e = errno;
    ok(r == 2, "n-countfit ret=%d\n", r);
    ok(e == 0, "n-countfit errno=%d\n", e);
    ok(!strcmp(d, "a2"), "n-countfit out=%s\n", d);
    ok(!memcmp(d, "a2\0ZZ", 5 * sizeof(*d)), "n-countfit destination differs\n");
    fill8(d);
    errno = 0;
    r = psnprintf_s(d, 5, 5, "ab%d", 12);
    e = errno;
    ok(r == 4, "n-counteqfit ret=%d\n", r);
    ok(e == 0, "n-counteqfit errno=%d\n", e);
    ok(!strcmp(d, "ab12"), "n-counteqfit out=%s\n", d);
    ok(!memcmp(d, "ab12\0", 5 * sizeof(*d)), "n-counteqfit destination differs\n");
    fill8(d);
    errno = 0;
    r = psnprintf_s(d, 4, 4, "ab%d", 12);
    e = errno;
    ok(r == -1, "n-counteqfull ret=%d\n", r);
    ok(e == ERANGE, "n-counteqfull errno=%d\n", e);
    ok(!memcmp(d, "\0b1\0Z", 5 * sizeof(*d)), "n-counteqfull destination differs\n");
    fill8(d);
    errno = 0;
    r = psnprintf_s(d, 5, 8, "ab%d", 12);
    e = errno;
    ok(r == 4, "n-countgtfit ret=%d\n", r);
    ok(e == 0, "n-countgtfit errno=%d\n", e);
    ok(!strcmp(d, "ab12"), "n-countgtfit out=%s\n", d);
    ok(!memcmp(d, "ab12\0", 5 * sizeof(*d)), "n-countgtfit destination differs\n");
    fill8(d);
    errno = 0;
    r = psnprintf_s(d, 4, 8, "ab%d", 12);
    e = errno;
    ok(r == -1, "n-countgtfull ret=%d\n", r);
    ok(e == ERANGE, "n-countgtfull errno=%d\n", e);
    ok(!memcmp(d, "\0b1\0Z", 5 * sizeof(*d)), "n-countgtfull destination differs\n");
    fillw(w);
    errno = 0;
    r = psnwprintf_s(w, 4, 2, L"a%d", 2);
    e = errno;
    ok(r == 2, "wn-countfit ret=%d\n", r);
    ok(e == 0, "wn-countfit errno=%d\n", e);
    ok(!wcscmp(w, L"a2"), "wn-countfit differs\n");
    ok(!memcmp(w, L"a2\0ZZ", 5 * sizeof(*w)), "wn-countfit destination differs\n");
    fillw(w);
    errno = 0;
    r = psnwprintf_s(w, 5, 5, L"ab%d", 12);
    e = errno;
    ok(r == 4, "wn-counteqfit ret=%d\n", r);
    ok(e == 0, "wn-counteqfit errno=%d\n", e);
    ok(!wcscmp(w, L"ab12"), "wn-counteqfit differs\n");
    ok(!memcmp(w, L"ab12\0", 5 * sizeof(*w)), "wn-counteqfit destination differs\n");
    fillw(w);
    errno = 0;
    r = psnwprintf_s(w, 4, 4, L"ab%d", 12);
    e = errno;
    ok(r == -1, "wn-counteqfull ret=%d\n", r);
    ok(e == ERANGE, "wn-counteqfull errno=%d\n", e);
    ok(!memcmp(w, L"\0b1\0Z", 5 * sizeof(*w)), "wn-counteqfull destination differs\n");
    fillw(w);
    errno = 0;
    r = psnwprintf_s(w, 5, 8, L"ab%d", 12);
    e = errno;
    ok(r == 4, "wn-countgtfit ret=%d\n", r);
    ok(e == 0, "wn-countgtfit errno=%d\n", e);
    ok(!wcscmp(w, L"ab12"), "wn-countgtfit differs\n");
    ok(!memcmp(w, L"ab12\0", 5 * sizeof(*w)), "wn-countgtfit destination differs\n");
    fillw(w);
    errno = 0;
    r = psnwprintf_s(w, 4, 8, L"ab%d", 12);
    e = errno;
    ok(r == -1, "wn-countgtfull ret=%d\n", r);
    ok(e == ERANGE, "wn-countgtfull errno=%d\n", e);
    ok(!memcmp(w, L"\0b1\0Z", 5 * sizeof(*w)), "wn-countgtfull destination differs\n");
    fill8(d);
    errno = 0;
    r = psnprintf_s(d, 16, 9, "ab%d", 12);
    e = errno;
    ok(r == 4, "8n-countgtout ret=%d\n", r);
    ok(e == 0, "8n-countgtout errno=%d\n", e);
    ok(!memcmp(d, "ab12\0ZZZZ\0ZZZZZZ", 16), "8n-countgtout destination differs\n");
    fill8(d);
    errno = 0;
    r = psnprintf_s(d, (size_t)-1, 9, "%02X%02X%02X%02X", 0, 0, 0, 255);
    e = errno;
    ok(r == 8, "8n-unbounded ret=%d\n", r);
    ok(e == 0, "8n-unbounded errno=%d\n", e);
    ok(!memcmp(d, "000000FF\0\0ZZZZZZ", 16), "8n-unbounded destination differs\n");
    fillw(w);
    errno = 0;
    r = psnwprintf_s(w, 16, 9, L"ab%d", 12);
    e = errno;
    ok(r == 4, "wn-countgtout ret=%d\n", r);
    ok(e == 0, "wn-countgtout errno=%d\n", e);
    ok(!memcmp(w, L"ab12\0ZZZZ\0ZZZZZZ", 16 * sizeof(*w)), "wn-countgtout destination differs\n");
}
