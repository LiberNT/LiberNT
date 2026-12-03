/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for _strrev
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

#include <string.h>
#include <wchar.h>

typedef char *(__cdecl *PFN_strrev)(char *str);
static PFN_strrev p_strrev;

static BOOL Init(void)
{
    HMODULE hdll = LoadLibraryA(TEST_DLL_NAME);
    p_strrev = (PFN_strrev)GetProcAddress(hdll, "_strrev");
    ok(p_strrev != NULL, "Failed to load _strrev from %s\n", TEST_DLL_NAME);
    return p_strrev != NULL;
}

static void CheckCase(const char *name, const char *input, const char *expected, size_t size)
{
    char buf[16];
    char *ret;

    memcpy(buf, input, size);
    ret = p_strrev(buf);
    ok(ret == buf, "%s ret=%p expected=%p\n", name, ret, buf);
    ok(!memcmp(buf, expected, size), "%s contents mismatch\n", name);
}

START_TEST(_strrev)
{
    static const char empty_in[4] = {0, '!', '!', '!'};
    static const char empty_out[4] = {0, '!', '!', '!'};
    static const char one_in[4] = {'a', 0, '!', '!'};
    static const char one_out[4] = {'a', 0, '!', '!'};
    static const char odd_in[8] = {'a', 'b', 'c', 'd', 'e', 0, '!', '!'};
    static const char odd_out[8] = {'e', 'd', 'c', 'b', 'a', 0, '!', '!'};
    static const char even_in[8] = {'a', 'b', 'c', 'd', 0, '!', '!', '!'};
    static const char even_out[8] = {'d', 'c', 'b', 'a', 0, '!', '!', '!'};
    static const char high_in[8] = {'a', (char)0x80, (char)0xff, 'z', 0, '!', '!', '!'};
    static const char high_out[8] = {'z', (char)0xff, (char)0x80, 'a', 0, '!', '!', '!'};
    static const char embedded_in[8] = {'a', 'b', 0, 'c', 'd', '!', '!', '!'};
    static const char embedded_out[8] = {'b', 'a', 0, 'c', 'd', '!', '!', '!'};

#ifdef TEST_STATIC_CRT
    p_strrev = _strrev;
#else
    if (!Init())
    {
        skip("Skipping tests, because _strrev is not available\n");
        return;
    }
#endif

    CheckCase("empty", empty_in, empty_out, sizeof(empty_in));
    CheckCase("one", one_in, one_out, sizeof(one_in));
    CheckCase("odd", odd_in, odd_out, sizeof(odd_in));
    CheckCase("even", even_in, even_out, sizeof(even_in));
    CheckCase("high-bytes", high_in, high_out, sizeof(high_in));
    CheckCase("embedded-nul", embedded_in, embedded_out, sizeof(embedded_in));
}
