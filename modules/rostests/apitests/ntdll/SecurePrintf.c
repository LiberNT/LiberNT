/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the secure printf family exported by ntdll
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include "precomp.h"

typedef int (CDECL *SPRINTF8)(char *, size_t, const char *, ...);
typedef int (CDECL *SPRINTFW)(wchar_t *, size_t, const wchar_t *, ...);
typedef int (CDECL *SNPRINTF8)(char *, size_t, size_t, const char *, ...);
typedef int (CDECL *SNPRINTFW)(wchar_t *, size_t, size_t, const wchar_t *, ...);

static SPRINTF8 psprintf_s;
static SPRINTFW pswprintf_s;
static SNPRINTF8 psnprintf_s;
static SNPRINTFW psnwprintf_s;

static void
fill8(char *d)
{
    memset(d, 'Z', 8);
    d[8] = 0;
}

static void
wfill8(wchar_t *w)
{
    int i;
    for (i = 0; i < 8; i++)
        w[i] = L'Z';
    w[8] = 0;
}

/*
 * Every expectation below is the behavior observed on Windows 11 ntdll.dll
 * (black-box probe of the four exports): returns and buffer contents only.
 * ntdll does not report through the msvcrt errno channel, so errno is not
 * part of the contract checked here.
 */
START_TEST(SecurePrintf)
{
    char d[32];
    wchar_t w[32];
    int r;
    HMODULE m = GetModuleHandleA("ntdll.dll");

    ok(m != NULL, "ntdll not loaded\n");
    if (!m)
        return;

    psprintf_s = (SPRINTF8)GetProcAddress(m, "sprintf_s");
    pswprintf_s = (SPRINTFW)GetProcAddress(m, "swprintf_s");
    psnprintf_s = (SNPRINTF8)GetProcAddress(m, "_snprintf_s");
    psnwprintf_s = (SNPRINTFW)GetProcAddress(m, "_snwprintf_s");
    ok(psprintf_s != NULL, "sprintf_s missing from ntdll\n");
    ok(pswprintf_s != NULL, "swprintf_s missing from ntdll\n");
    ok(psnprintf_s != NULL, "_snprintf_s missing from ntdll\n");
    ok(psnwprintf_s != NULL, "_snwprintf_s missing from ntdll\n");
    if (!psprintf_s || !pswprintf_s || !psnprintf_s || !psnwprintf_s)
        return;

    /* sprintf_s */
    fill8(d);
    r = psprintf_s(d, 16, "ab%d", 12);
    ok(r == 4, "8-basic ret=%d\n", r);
    ok(!strcmp(d, "ab12"), "8-basic out=%s\n", d);

    fill8(d);
    r = psprintf_s(d, 16, NULL, 12);
    ok(r == -1, "8-nullfmt ret=%d\n", r);
    ok(!memcmp(d, "ZZZZZZZZ", 8), "8-nullfmt destination touched\n");

    fill8(d);
    r = psprintf_s(d, 16, "x%sy", (char *)NULL);
    ok(r == 8, "8-nullarg ret=%d\n", r);
    ok(!strcmp(d, "x(null)y"), "8-nullarg out=%s\n", d);

    fill8(d);
    r = psprintf_s(d, 16, "abc%", 12);
    ok(r == -1, "8-badfmt ret=%d\n", r);
    ok(!memcmp(d, "\0" "bcZZZZZ", 8), "8-badfmt destination differs: %02x %02x %02x %02x\n",
       (unsigned char)d[0], (unsigned char)d[1], (unsigned char)d[2], (unsigned char)d[3]);

    fill8(d);
    r = psprintf_s(d, 4, "abcdef", 0);
    ok(r == -1, "8-trunc ret=%d\n", r);
    ok(d[0] == 0, "8-trunc destination not empty: %s\n", d);

    /* _snprintf_s */
    r = psnprintf_s(NULL, 0, 0, "ab%d", 12);
    ok(r == 0, "n-nullquery ret=%d\n", r);
    r = psnprintf_s(NULL, 0, 0, NULL);
    ok(r == -1, "n-nullquery-nullfmt ret=%d\n", r);
    r = psnprintf_s(NULL, 1, 0, "ab%d", 12);
    ok(r == -1, "n-nullsize ret=%d\n", r);
    r = psnprintf_s(NULL, 0, 1, "ab%d", 12);
    ok(r == -1, "n-nullcount ret=%d\n", r);

    fill8(d);
    r = psnprintf_s(d, 16, 3, "abcdef");
    ok(r == -1, "n-count3 ret=%d\n", r);
    ok(!strcmp(d, "abc"), "n-count3 out=%s\n", d);

    fill8(d);
    r = psnprintf_s(d, 16, (size_t)-1, "abcdef");
    ok(r == 6, "n-countmax ret=%d\n", r);
    ok(!strcmp(d, "abcdef"), "n-countmax out=%s\n", d);

    fill8(d);
    r = psnprintf_s(d, 4, 16, "abcdef");
    ok(r == -1, "n-truncsize ret=%d\n", r);
    ok(d[0] == 0, "n-truncsize destination not empty: %s\n", d);

    /* swprintf_s */
    wfill8(w);
    r = pswprintf_s(w, 16, L"ab%d", 12);
    ok(r == 4, "w-basic ret=%d\n", r);
    ok(!wcscmp(w, L"ab12"), "w-basic out differs\n");

    wfill8(w);
    r = pswprintf_s(w, 16, NULL, 12);
    ok(r == -1, "w-nullfmt ret=%d\n", r);
    ok(w[0] == L'Z' && w[1] == L'Z', "w-nullfmt destination touched\n");

    wfill8(w);
    r = pswprintf_s(w, 16, L"abc%", 12);
    ok(r == -1, "w-badfmt ret=%d\n", r);
    ok(w[0] == 0 && w[1] == L'b' && w[2] == L'c', "w-badfmt destination differs: %04x %04x %04x\n",
       w[0], w[1], w[2]);

    wfill8(w);
    r = pswprintf_s(w, 4, L"abcdef", 0);
    ok(r == -1, "w-trunc ret=%d\n", r);
    ok(w[0] == 0, "w-trunc destination not empty\n");

    /* _snwprintf_s */
    wfill8(w);
    r = psnwprintf_s(w, 16, 3, L"abcdef");
    ok(r == -1, "wn-count3 ret=%d\n", r);
    ok(!wcscmp(w, L"abc"), "wn-count3 out differs\n");

    wfill8(w);
    r = psnwprintf_s(w, 16, 15, L"x%lsy", (wchar_t *)NULL);
    ok(r == 8, "w-nullarg ret=%d\n", r);
    ok(!wcscmp(w, L"x(null)y"), "w-nullarg out differs\n");
}
