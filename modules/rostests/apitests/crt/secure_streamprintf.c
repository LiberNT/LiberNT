/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for secure stream formatted output functions
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <apitest.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

typedef int (CDECL *FPRINTF8)(FILE *, const char *, ...);
typedef int (CDECL *FPRINTFW)(FILE *, const wchar_t *, ...);
typedef int (CDECL *VFPRINTF8)(FILE *, const char *, va_list);
typedef int (CDECL *VFPRINTFW)(FILE *, const wchar_t *, va_list);
typedef int (CDECL *PRINTF8)(const char *, ...);
typedef int (CDECL *PRINTFW)(const wchar_t *, ...);
typedef int (CDECL *VPRINTF8)(const char *, va_list);
typedef int (CDECL *VPRINTFW)(const wchar_t *, va_list);

static FPRINTF8 pfprintf_s;
static FPRINTFW pfwprintf_s;
static VFPRINTF8 pvfprintf_s;
static VFPRINTFW pvfwprintf_s;
static PRINTF8 pprintf_s;
static PRINTFW pwprintf_s;
static VPRINTF8 pvprintf_s;
static VPRINTFW pvwprintf_s;

static FILE *openfile(void)
{
    return fopen("streamprintf.tmp", "w+");
}

static void check_file(const char *name, int ret, int error, int expected_ret, int expected_errno,
                       FILE *file, const unsigned char *expected)
{
    unsigned char out[8];

    ok(file != NULL, "%s temporary file missing\n", name);
    if (!file)
        return;
    memset(out, 0x5a, sizeof(out));
    fflush(file);
    rewind(file);
    fread(out, 1, sizeof(out), file);
    fclose(file);
    ok(ret == expected_ret, "%s ret=%d expected=%d\n", name, ret, expected_ret);
    ok(error == expected_errno, "%s errno=%d expected=%d\n", name, error, expected_errno);
    ok(!memcmp(out, expected, sizeof(out)), "%s bytes %02x %02x %02x %02x %02x %02x %02x %02x\n", name,
       out[0], out[1], out[2], out[3], out[4], out[5], out[6], out[7]);
}

static void check_result(const char *name, int ret, int error, int expected_ret, int expected_errno)
{
    ok(ret == expected_ret, "%s ret=%d expected=%d\n", name, ret, expected_ret);
    ok(error == expected_errno, "%s errno=%d expected=%d\n", name, error, expected_errno);
}

static int call_vf8(int *err, FILE *file, const char *format, ...)
{
    va_list ap;
    int ret;
    va_start(ap, format);
    errno = 7;
    ret = pvfprintf_s(file, format, ap);
    *err = errno;
    va_end(ap);
    return ret;
}

static int call_vfw(int *err, FILE *file, const wchar_t *format, ...)
{
    va_list ap;
    int ret;
    va_start(ap, format);
    errno = 7;
    ret = pvfwprintf_s(file, format, ap);
    *err = errno;
    va_end(ap);
    return ret;
}

static int call_vp8(int *err, const char *format, ...)
{
    va_list ap;
    int ret;
    va_start(ap, format);
    errno = 7;
    ret = pvprintf_s(format, ap);
    *err = errno;
    va_end(ap);
    return ret;
}

static int call_vpw(int *err, const wchar_t *format, ...)
{
    va_list ap;
    int ret;
    va_start(ap, format);
    errno = 7;
    ret = pvwprintf_s(format, ap);
    *err = errno;
    va_end(ap);
    return ret;
}

START_TEST(secure_streamprintf)
{
    static const unsigned char written[8] = {0x3c,0x31,0x32,0x3e,0x0a,0x5a,0x5a,0x5a};
    static const unsigned char untouched[8] = {0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a};
    HMODULE m = GetModuleHandleA(TEST_DLL_NAME);
    FILE *file;
    int r, e;

    ok(m != NULL, "load failed\n");
    if (!m) return;
    pfprintf_s = (FPRINTF8)GetProcAddress(m, "fprintf_s");
    pfwprintf_s = (FPRINTFW)GetProcAddress(m, "fwprintf_s");
    pvfprintf_s = (VFPRINTF8)GetProcAddress(m, "vfprintf_s");
    pvfwprintf_s = (VFPRINTFW)GetProcAddress(m, "vfwprintf_s");
    pprintf_s = (PRINTF8)GetProcAddress(m, "printf_s");
    pwprintf_s = (PRINTFW)GetProcAddress(m, "wprintf_s");
    pvprintf_s = (VPRINTF8)GetProcAddress(m, "vprintf_s");
    pvwprintf_s = (VPRINTFW)GetProcAddress(m, "vwprintf_s");
    ok(pfprintf_s != NULL, "fprintf_s missing\n");
    ok(pfwprintf_s != NULL, "fwprintf_s missing\n");
    ok(pvfprintf_s != NULL, "vfprintf_s missing\n");
    ok(pvfwprintf_s != NULL, "vfwprintf_s missing\n");
    ok(pprintf_s != NULL, "printf_s missing\n");
    ok(pwprintf_s != NULL, "wprintf_s missing\n");
    ok(pvprintf_s != NULL, "vprintf_s missing\n");
    ok(pvwprintf_s != NULL, "vwprintf_s missing\n");
    if (!pfprintf_s || !pfwprintf_s || !pvfprintf_s || !pvfwprintf_s ||
        !pprintf_s || !pwprintf_s || !pvprintf_s || !pvwprintf_s)
        return;

    file = openfile();
    errno = 7; r = file ? pfprintf_s(file, "<%d>\n", 12) : -2; e = errno;
    check_file("f8-basic", r, e, 5, 7, file, written);
    file = openfile();
    errno = 7; r = file ? pfwprintf_s(file, L"<%d>\n", 12) : -2; e = errno;
    check_file("fw-basic", r, e, 5, 7, file, written);
    file = openfile();
    r = call_vf8(&e, file, "<%d>\n", 12);
    check_file("vf8-basic", r, e, 5, 7, file, written);
    file = openfile();
    r = call_vfw(&e, file, L"<%d>\n", 12);
    check_file("vfw-basic", r, e, 5, 7, file, written);

    errno = 7; r = pfprintf_s(NULL, "<%d>\n", 12); e = errno;
    check_result("f8-nullfile", r, e, -1, EINVAL);
    errno = 7; r = pfwprintf_s(NULL, L"<%d>\n", 12); e = errno;
    check_result("fw-nullfile", r, e, -1, EINVAL);
    r = call_vf8(&e, NULL, "<%d>\n", 12);
    check_result("vf8-nullfile", r, e, -1, EINVAL);
    r = call_vfw(&e, NULL, L"<%d>\n", 12);
    check_result("vfw-nullfile", r, e, -1, EINVAL);

    file = openfile();
    errno = 7; r = file ? pfprintf_s(file, NULL, 12) : -2; e = errno;
    check_file("f8-nullfmt", r, e, -1, EINVAL, file, untouched);
    file = openfile();
    errno = 7; r = file ? pfwprintf_s(file, NULL, 12) : -2; e = errno;
    check_file("fw-nullfmt", r, e, -1, EINVAL, file, untouched);
    file = openfile();
    r = call_vf8(&e, file, NULL, 12);
    check_file("vf8-nullfmt", r, e, -1, EINVAL, file, untouched);
    file = openfile();
    r = call_vfw(&e, file, NULL, 12);
    check_file("vfw-nullfmt", r, e, -1, EINVAL, file, untouched);

    errno = 7; r = pprintf_s("<%d>\n", 12); e = errno;
    check_result("p8-basic", r, e, 5, 7);
    errno = 7; r = pwprintf_s(L"<%d>\n", 12); e = errno;
    check_result("pw-basic", r, e, 5, 7);
    r = call_vp8(&e, "<%d>\n", 12);
    check_result("vp8-basic", r, e, 5, 7);
    r = call_vpw(&e, L"<%d>\n", 12);
    check_result("vpw-basic", r, e, 5, 7);

    errno = 7; r = pprintf_s(NULL, 12); e = errno;
    check_result("p8-nullfmt", r, e, -1, EINVAL);
    errno = 7; r = pwprintf_s(NULL, 12); e = errno;
    check_result("pw-nullfmt", r, e, -1, EINVAL);
    r = call_vp8(&e, NULL, 12);
    check_result("vp8-nullfmt", r, e, -1, EINVAL);
    r = call_vpw(&e, NULL, 12);
    check_result("vpw-nullfmt", r, e, -1, EINVAL);
}
