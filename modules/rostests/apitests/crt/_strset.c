/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for _strset
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

#include <string.h>
#include <wchar.h>

typedef char *(__cdecl *PFN_strset)(char *str, int value);
static PFN_strset p_strset;

static BOOL Init(void)
{
    HMODULE hdll = LoadLibraryA(TEST_DLL_NAME);
    p_strset = (PFN_strset)GetProcAddress(hdll, "_strset");
    ok(p_strset != NULL, "Failed to load _strset from %s\n", TEST_DLL_NAME);
    return p_strset != NULL;
}

static void CheckCase(const char *name, const char *input, int value, const char *expected, size_t size)
{
    char buf[16];
    char *ret;

    memcpy(buf, input, size);
    ret = p_strset(buf, value);
    ok(ret == buf, "%s ret=%p expected=%p\n", name, ret, buf);
    ok(!memcmp(buf, expected, size), "%s contents mismatch\n", name);
}

START_TEST(_strset)
{
    static const char empty_in[4] = {0, '!', '!', '!'};
    static const char empty_out[4] = {0, '!', '!', '!'};
    static const char text_in[8] = {'a', 'b', 'c', 0, '!', '!', '!', '!'};
    static const char x_out[8] = {'x', 'x', 'x', 0, '!', '!', '!', '!'};
    static const char nulfill_out[8] = {0, 0, 0, 0, '!', '!', '!', '!'};
    static const char trunc_out[8] = {(char)0x23, (char)0x23, (char)0x23, 0, '!', '!', '!', '!'};
    static const char high_out[8] = {(char)0xff, (char)0xff, (char)0xff, 0, '!', '!', '!', '!'};
    static const char embedded_in[8] = {'a', 'b', 0, 'c', 'd', '!', '!', '!'};
    static const char embedded_out[8] = {'q', 'q', 0, 'c', 'd', '!', '!', '!'};

#ifdef TEST_STATIC_CRT
    p_strset = _strset;
#else
    if (!Init())
    {
        skip("Skipping tests, because _strset is not available\n");
        return;
    }
#endif

    CheckCase("empty", empty_in, 'x', empty_out, sizeof(empty_in));
    CheckCase("basic", text_in, 'x', x_out, sizeof(text_in));
    CheckCase("zero-value", text_in, 0, nulfill_out, sizeof(text_in));
    CheckCase("truncated-value", text_in, 0x123, trunc_out, sizeof(text_in));
    CheckCase("high-value", text_in, 0xff, high_out, sizeof(text_in));
    CheckCase("embedded-nul", embedded_in, 'q', embedded_out, sizeof(embedded_in));
}
