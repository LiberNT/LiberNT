/*
 * PROJECT:         LiberNT API tests
 * LICENSE:         LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:         Tests for integer-to-string minimum values
 * COPYRIGHT:       Copyright 2026 LiberNT contributors
 */

#define WIN32_NO_STATUS
#include <apitest.h>
#include <wchar.h>

typedef char *(__cdecl *PFN_I64TOA)(long long value, char *str, int radix);
typedef wchar_t *(__cdecl *PFN_I64TOW)(long long value, wchar_t *str, int radix);
typedef char *(__cdecl *PFN_LTOA)(long value, char *str, int radix);
typedef wchar_t *(__cdecl *PFN_LTOW)(long value, wchar_t *str, int radix);

static PFN_I64TOA p_i64toa;
static PFN_I64TOW p_i64tow;
static PFN_LTOA p_ltoa;
static PFN_LTOW p_ltow;

static BOOL Init(void)
{
    HMODULE hdll = LoadLibraryA(TEST_DLL_NAME);

    p_i64toa = (PFN_I64TOA)GetProcAddress(hdll, "_i64toa");
    p_i64tow = (PFN_I64TOW)GetProcAddress(hdll, "_i64tow");
    p_ltoa = (PFN_LTOA)GetProcAddress(hdll, "_ltoa");
    p_ltow = (PFN_LTOW)GetProcAddress(hdll, "_ltow");
    ok(p_i64toa != NULL, "Failed to load _i64toa from %s\n", TEST_DLL_NAME);
    ok(p_i64tow != NULL, "Failed to load _i64tow from %s\n", TEST_DLL_NAME);
    ok(p_ltoa != NULL, "Failed to load _ltoa from %s\n", TEST_DLL_NAME);
    ok(p_ltow != NULL, "Failed to load _ltow from %s\n", TEST_DLL_NAME);
    return p_i64toa != NULL && p_i64tow != NULL && p_ltoa != NULL && p_ltow != NULL;
}

START_TEST(_i64toa)
{
    char narrow[80];
    wchar_t wide[80];
    long long i64min = -9223372036854775807LL - 1;
    long lmin = -2147483647L - 1;

    if (!Init())
    {
        skip("Skipping tests, because integer conversion exports are not available\n");
        return;
    }

    ok(p_i64toa(i64min, narrow, 10) == narrow, "_i64toa did not return str\n");
    ok(strcmp(narrow, "-9223372036854775808") == 0, "_i64toa minimum produced %s\n", narrow);
    ok(p_i64tow(i64min, wide, 10) == wide, "_i64tow did not return str\n");
    ok(wcscmp(wide, L"-9223372036854775808") == 0, "_i64tow minimum mismatch\n");
    ok(p_ltoa(lmin, narrow, 10) == narrow, "_ltoa did not return str\n");
    ok(strcmp(narrow, "-2147483648") == 0, "_ltoa minimum produced %s\n", narrow);
    ok(p_ltow(lmin, wide, 10) == wide, "_ltow did not return str\n");
    ok(wcscmp(wide, L"-2147483648") == 0, "_ltow minimum mismatch\n");

    ok(p_i64toa(i64min, narrow, 16) == narrow, "_i64toa hex did not return str\n");
    ok(strcmp(narrow, "8000000000000000") == 0, "_i64toa hex minimum produced %s\n", narrow);
    ok(p_ltoa(lmin, narrow, 16) == narrow, "_ltoa hex did not return str\n");
    ok(strcmp(narrow, "80000000") == 0, "_ltoa hex minimum produced %s\n", narrow);
}
