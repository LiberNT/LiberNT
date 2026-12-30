/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for secure console formatted output functions
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <apitest.h>
#include <wincon.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <wchar.h>

typedef int (CDECL *CPRINTF8)(const char *, ...);
typedef int (CDECL *CPRINTFW)(const wchar_t *, ...);
typedef int (CDECL *VCPRINTF8)(const char *, va_list);
typedef int (CDECL *VCPRINTFW)(const wchar_t *, va_list);

static CPRINTF8 pcprintf_s;
static CPRINTFW pcwprintf_s;
static VCPRINTF8 pvcprintf_s;
static VCPRINTFW pvcwprintf_s;

static int
load(void)
{
    HMODULE m = GetModuleHandleA(TEST_DLL_NAME);
    ok(m != NULL, "load failed\n");
    if (!m)
        return 0;
    pcprintf_s = (void *)GetProcAddress(m, "_cprintf_s");
    ok(pcprintf_s != NULL, "_cprintf_s missing\n");
    pcwprintf_s = (void *)GetProcAddress(m, "_cwprintf_s");
    ok(pcwprintf_s != NULL, "_cwprintf_s missing\n");
    pvcprintf_s = (void *)GetProcAddress(m, "_vcprintf_s");
    ok(pvcprintf_s != NULL, "_vcprintf_s missing\n");
    pvcwprintf_s = (void *)GetProcAddress(m, "_vcwprintf_s");
    ok(pvcwprintf_s != NULL, "_vcwprintf_s missing\n");
    return pcprintf_s && pcwprintf_s && pvcprintf_s && pvcwprintf_s;
}

static int
call_vc8(int *err, const char *format, ...)
{
    va_list ap;
    int ret;

    va_start(ap, format);
    errno = 7;
    ret = pvcprintf_s(format, ap);
    *err = errno;
    va_end(ap);
    return ret;
}

static int
call_vcw(int *err, const wchar_t *format, ...)
{
    va_list ap;
    int ret;

    va_start(ap, format);
    errno = 7;
    ret = pvcwprintf_s(format, ap);
    *err = errno;
    va_end(ap);
    return ret;
}

static void
check8(const char *name, int ret, int error, int expected)
{
    ok(ret == expected, "%s ret=%d expected=%d\n", name, ret, expected);
    ok(error == 7, "%s errno=%d\n", name, error);
}

static void
check8_inval(const char *name, int ret, int error)
{
    ok(ret == -1, "%s ret=%d\n", name, ret);
    ok(error == EINVAL, "%s errno=%d\n", name, error);
}

START_TEST(secure_consoleprintf)
{
    int r, e;

    if (!load())
    {
        skip("secure console printf exports missing\n");
        return;
    }

    errno = 7;
    r = pcprintf_s("<%d>\n", 12);
    e = errno;
    check8("c8-basic", r, e, 5);
    errno = 7;
    r = pcwprintf_s(L"<%d>\n", 12);
    e = errno;
    check8("cw-basic", r, e, 5);
    r = call_vc8(&e, "<%d>\n", 12);
    check8("vc8-basic", r, e, 5);
    r = call_vcw(&e, L"<%d>\n", 12);
    check8("vcw-basic", r, e, 5);

    errno = 7;
    r = pcprintf_s("", 12);
    e = errno;
    check8("c8-empty", r, e, 0);
    errno = 7;
    r = pcwprintf_s(L"", 12);
    e = errno;
    check8("cw-empty", r, e, 0);
    r = call_vc8(&e, "", 12);
    check8("vc8-empty", r, e, 0);
    r = call_vcw(&e, L"", 12);
    check8("vcw-empty", r, e, 0);

    errno = 7;
    r = pcprintf_s(NULL, 12);
    e = errno;
    check8_inval("c8-nullfmt", r, e);
    errno = 7;
    r = pcwprintf_s(NULL, 12);
    e = errno;
    check8_inval("cw-nullfmt", r, e);
    r = call_vc8(&e, NULL, 12);
    check8_inval("vc8-nullfmt", r, e);
    r = call_vcw(&e, NULL, 12);
    check8_inval("vcw-nullfmt", r, e);

    r = FreeConsole();
    ok(r != 0, "FreeConsole ret=%d\n", r);

    errno = 7;
    r = pcprintf_s("<%d>\n", 12);
    e = errno;
    check8("c8-noconsole", r, e, 5);
    errno = 7;
    r = pcwprintf_s(L"<%d>\n", 12);
    e = errno;
    check8("cw-noconsole", r, e, -1);
    r = call_vc8(&e, "<%d>\n", 12);
    check8("vc8-noconsole", r, e, 5);
    r = call_vcw(&e, L"<%d>\n", 12);
    check8("vcw-noconsole", r, e, -1);
    errno = 7;
    r = pcprintf_s("", 12);
    e = errno;
    check8("c8-ncempty", r, e, 0);
    errno = 7;
    r = pcwprintf_s(L"", 12);
    e = errno;
    check8("cw-ncempty", r, e, 0);
}
