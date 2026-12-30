/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for secure variadic formatted output functions
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <apitest.h>
#include <errno.h>
#include <stdarg.h>
#include <string.h>
#include <wchar.h>

typedef int (CDECL *VSPRINTF8)(char *, size_t, const char *, va_list);
typedef int (CDECL *VSPRINTFW)(wchar_t *, size_t, const wchar_t *, va_list);
typedef int (CDECL *VSNPRINTF8)(char *, size_t, size_t, const char *, va_list);
typedef int (CDECL *VSNPRINTFW)(wchar_t *, size_t, size_t, const wchar_t *, va_list);

static VSPRINTF8 pvsprintf_s;
static VSPRINTFW pvswprintf_s;
static VSNPRINTF8 pvsnprintf_s;
static VSNPRINTFW pvsnwprintf_s;

static void fill8(char *d)
{
    memset(d, 0x5a, 16);
}

static void fillw(wchar_t *d)
{
    int i;
    for (i = 0; i < 16; i++) d[i] = L'Z';
}

static int call_vs8(int *err, char *d, size_t size, const char *fmt, ...)
{
    va_list ap;
    int r;
    va_start(ap, fmt);
    errno = 7;
    r = pvsprintf_s(d, size, fmt, ap);
    *err = errno;
    va_end(ap);
    return r;
}

static int call_vsw(int *err, wchar_t *d, size_t size, const wchar_t *fmt, ...)
{
    va_list ap;
    int r;
    va_start(ap, fmt);
    errno = 7;
    r = pvswprintf_s(d, size, fmt, ap);
    *err = errno;
    va_end(ap);
    return r;
}

static int call_vsn8(int *err, char *d, size_t size, size_t count, const char *fmt, ...)
{
    va_list ap;
    int r;
    va_start(ap, fmt);
    errno = 7;
    r = pvsnprintf_s(d, size, count, fmt, ap);
    *err = errno;
    va_end(ap);
    return r;
}

static int call_vsnw(int *err, wchar_t *d, size_t size, size_t count, const wchar_t *fmt, ...)
{
    va_list ap;
    int r;
    va_start(ap, fmt);
    errno = 7;
    r = pvsnwprintf_s(d, size, count, fmt, ap);
    *err = errno;
    va_end(ap);
    return r;
}

static void check8(const char *name, int ret, int error, int expected_ret, int expected_errno,
                   const char *out, const unsigned char *expected)
{
    ok(ret == expected_ret, "%s ret=%d expected=%d\n", name, ret, expected_ret);
    ok(error == expected_errno, "%s errno=%d expected=%d\n", name, error, expected_errno);
    ok(!memcmp(out, expected, 8), "%s bytes %02x %02x %02x %02x %02x %02x %02x %02x\n", name,
       (unsigned char)out[0], (unsigned char)out[1], (unsigned char)out[2], (unsigned char)out[3],
       (unsigned char)out[4], (unsigned char)out[5], (unsigned char)out[6], (unsigned char)out[7]);
}

static void checkw(const char *name, int ret, int error, int expected_ret, int expected_errno,
                   const wchar_t *out, const wchar_t *expected)
{
    ok(ret == expected_ret, "%s ret=%d expected=%d\n", name, ret, expected_ret);
    ok(error == expected_errno, "%s errno=%d expected=%d\n", name, error, expected_errno);
    ok(!memcmp(out, expected, 6 * sizeof(*out)), "%s units %04x %04x %04x %04x %04x %04x\n", name,
       (unsigned int)out[0], (unsigned int)out[1], (unsigned int)out[2],
       (unsigned int)out[3], (unsigned int)out[4], (unsigned int)out[5]);
}

static void check_null(const char *name, int ret, int error, int expected_ret, int expected_errno)
{
    ok(ret == expected_ret, "%s ret=%d expected=%d\n", name, ret, expected_ret);
    ok(error == expected_errno, "%s errno=%d expected=%d\n", name, error, expected_errno);
}

START_TEST(secure_vprintf)
{
    HMODULE m = GetModuleHandleA(TEST_DLL_NAME);
    char d[16];
    wchar_t w[16];
    int r, e;

    ok(m != NULL, "load failed\n");
    if (!m) return;
    pvsprintf_s = (VSPRINTF8)GetProcAddress(m, "vsprintf_s");
    pvswprintf_s = (VSPRINTFW)GetProcAddress(m, "vswprintf_s");
    pvsnprintf_s = (VSNPRINTF8)GetProcAddress(m, "_vsnprintf_s");
    pvsnwprintf_s = (VSNPRINTFW)GetProcAddress(m, "_vsnwprintf_s");
    ok(pvsprintf_s != NULL, "vsprintf_s missing\n");
    ok(pvswprintf_s != NULL, "vswprintf_s missing\n");
    ok(pvsnprintf_s != NULL, "_vsnprintf_s missing\n");
    ok(pvsnwprintf_s != NULL, "_vsnwprintf_s missing\n");
    if (!pvsprintf_s || !pvswprintf_s || !pvsnprintf_s || !pvsnwprintf_s) return;

    fill8(d); r = call_vs8(&e, d, 16, "ab%d", 12);
    check8("s8-basic", r, e, 4, 7, d, (const unsigned char[]){0x61,0x62,0x31,0x32,0x00,0x5a,0x5a,0x5a});
    fill8(d); r = call_vs8(&e, d, 5, "ab%d", 12);
    check8("s8-exact", r, e, 4, 7, d, (const unsigned char[]){0x61,0x62,0x31,0x32,0x00,0x5a,0x5a,0x5a});
    fill8(d); r = call_vs8(&e, d, 4, "ab%d", 12);
    check8("s8-short", r, e, -1, ERANGE, d, (const unsigned char[]){0x00,0x62,0x31,0x00,0x5a,0x5a,0x5a,0x5a});
    fill8(d); r = call_vs8(&e, d, 0, "ab%d", 12);
    check8("s8-zero", r, e, -1, EINVAL, d, (const unsigned char[]){0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a});
    fill8(d); r = call_vs8(&e, d, 16, NULL, 12);
    check8("s8-nullfmt", r, e, -1, EINVAL, d, (const unsigned char[]){0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a});
    fill8(d); r = call_vs8(&e, d, 16, "abc%", 12);
    check8("s8-badfmt", r, e, -1, EINVAL, d, (const unsigned char[]){0x00,0x62,0x63,0x5a,0x5a,0x5a,0x5a,0x5a});

    fillw(w); r = call_vsw(&e, w, 16, L"ab%d", 12);
    checkw("sw-basic", r, e, 4, 7, w, (const wchar_t[]){0x61,0x62,0x31,0x32,0x00,0x5a});
    fillw(w); r = call_vsw(&e, w, 5, L"ab%d", 12);
    checkw("sw-exact", r, e, 4, 7, w, (const wchar_t[]){0x61,0x62,0x31,0x32,0x00,0x5a});
    fillw(w); r = call_vsw(&e, w, 4, L"ab%d", 12);
    checkw("sw-short", r, e, -1, ERANGE, w, (const wchar_t[]){0x00,0x62,0x31,0x00,0x5a,0x5a});
    fillw(w); r = call_vsw(&e, w, 0, L"ab%d", 12);
    checkw("sw-zero", r, e, -1, EINVAL, w, (const wchar_t[]){0x5a,0x5a,0x5a,0x5a,0x5a,0x5a});
    fillw(w); r = call_vsw(&e, w, 16, NULL, 12);
    checkw("sw-nullfmt", r, e, -1, EINVAL, w, (const wchar_t[]){0x5a,0x5a,0x5a,0x5a,0x5a,0x5a});
    fillw(w); r = call_vsw(&e, w, 16, L"abc%", 12);
    checkw("sw-badfmt", r, e, -1, EINVAL, w, (const wchar_t[]){0x00,0x62,0x63,0x5a,0x5a,0x5a});

    fill8(d); r = call_vsn8(&e, d, 16, 0, "ab%d", 12);
    check8("n8-count0", r, e, -1, ERANGE, d, (const unsigned char[]){0x00,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a});
    fill8(d); r = call_vsn8(&e, d, 4, 2, "ab%d", 12);
    check8("n8-count2", r, e, -1, ERANGE, d, (const unsigned char[]){0x61,0x62,0x00,0x5a,0x5a,0x5a,0x5a,0x5a});
    fill8(d); r = call_vsn8(&e, d, 4, _TRUNCATE, "ab%d", 12);
    check8("n8-trunc", r, e, -1, ERANGE, d, (const unsigned char[]){0x61,0x62,0x31,0x00,0x5a,0x5a,0x5a,0x5a});
    fill8(d); r = call_vsn8(&e, d, 5, _TRUNCATE, "ab%d", 12);
    check8("n8-truncfit", r, e, 4, 7, d, (const unsigned char[]){0x61,0x62,0x31,0x32,0x00,0x5a,0x5a,0x5a});
    fill8(d); r = call_vsn8(&e, d, 0, 0, "ab%d", 12);
    check8("n8-zero", r, e, -1, EINVAL, d, (const unsigned char[]){0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a});

    fillw(w); r = call_vsnw(&e, w, 16, 0, L"ab%d", 12);
    checkw("nw-count0", r, e, -1, 7, w, (const wchar_t[]){0x00,0x5a,0x5a,0x5a,0x5a,0x5a});
    fillw(w); r = call_vsnw(&e, w, 4, 2, L"ab%d", 12);
    checkw("nw-count2", r, e, -1, 7, w, (const wchar_t[]){0x61,0x62,0x00,0x5a,0x5a,0x5a});
    fillw(w); r = call_vsnw(&e, w, 4, _TRUNCATE, L"ab%d", 12);
    checkw("nw-trunc", r, e, -1, ERANGE, w, (const wchar_t[]){0x61,0x62,0x31,0x00,0x5a,0x5a});
    fillw(w); r = call_vsnw(&e, w, 5, _TRUNCATE, L"ab%d", 12);
    checkw("nw-truncfit", r, e, 4, 7, w, (const wchar_t[]){0x61,0x62,0x31,0x32,0x00,0x5a});
    fillw(w); r = call_vsnw(&e, w, 0, 0, L"ab%d", 12);
    checkw("nw-zero", r, e, -1, EINVAL, w, (const wchar_t[]){0x5a,0x5a,0x5a,0x5a,0x5a,0x5a});

    r = call_vs8(&e, NULL, 0, "ab%d", 12);
    check_null("s8-nulldst0", r, e, -1, EINVAL);
    r = call_vs8(&e, NULL, 8, "ab%d", 12);
    check_null("s8-nulldst8", r, e, -1, EINVAL);
    r = call_vsw(&e, NULL, 0, L"ab%d", 12);
    check_null("sw-nulldst0", r, e, -1, EINVAL);
    r = call_vsw(&e, NULL, 8, L"ab%d", 12);
    check_null("sw-nulldst8", r, e, -1, EINVAL);

    r = call_vsn8(&e, NULL, 0, 0, "ab%d", 12);
    check_null("n8-nullquery", r, e, 0, 7);
    r = call_vsn8(&e, NULL, 0, 0, NULL, 12);
    check_null("n8-nullqueryfmt", r, e, -1, EINVAL);
    r = call_vsn8(&e, NULL, 1, 0, "ab%d", 12);
    check_null("n8-nullsize", r, e, -1, EINVAL);
    r = call_vsn8(&e, NULL, 0, 1, "ab%d", 12);
    check_null("n8-nullcount", r, e, -1, EINVAL);
    r = call_vsnw(&e, NULL, 0, 0, L"ab%d", 12);
    check_null("nw-nullquery", r, e, 0, 7);
    r = call_vsnw(&e, NULL, 0, 0, NULL, 12);
    check_null("nw-nullqueryfmt", r, e, -1, EINVAL);
    r = call_vsnw(&e, NULL, 1, 0, L"ab%d", 12);
    check_null("nw-nullsize", r, e, -1, EINVAL);
    r = call_vsnw(&e, NULL, 0, 1, L"ab%d", 12);
    check_null("nw-nullcount", r, e, -1, EINVAL);
}
