/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for _wcsnset
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

#include <string.h>
#include <wchar.h>

typedef wchar_t *(__cdecl *PFN_wcsnset)(wchar_t *str, wchar_t value, size_t count);
static PFN_wcsnset p_wcsnset;

static BOOL Init(void)
{
    HMODULE hdll = LoadLibraryA(TEST_DLL_NAME);
    p_wcsnset = (PFN_wcsnset)GetProcAddress(hdll, "_wcsnset");
    ok(p_wcsnset != NULL, "Failed to load _wcsnset from %s\n", TEST_DLL_NAME);
    return p_wcsnset != NULL;
}

static void CheckCase(const char *name, const wchar_t *input, wchar_t value, size_t setcount,
                      const wchar_t *expected, size_t count)
{
    wchar_t buf[16];
    wchar_t *ret;

    memcpy(buf, input, count * sizeof(*buf));
    ret = p_wcsnset(buf, value, setcount);
    ok(ret == buf, "%s ret=%p expected=%p\n", name, ret, buf);
    ok(!memcmp(buf, expected, count * sizeof(*buf)), "%s contents mismatch\n", name);
}

START_TEST(_wcsnset)
{
    static const wchar_t empty_in[4] = {0, L'!', L'!', L'!'};
    static const wchar_t empty_out[4] = {0, L'!', L'!', L'!'};
    static const wchar_t text_in[8] = {L'a', L'b', L'c', 0, L'!', L'!', L'!', L'!'};
    static const wchar_t zero_out[8] = {L'a', L'b', L'c', 0, L'!', L'!', L'!', L'!'};
    static const wchar_t two_out[8] = {L'x', L'x', L'c', 0, L'!', L'!', L'!', L'!'};
    static const wchar_t three_out[8] = {L'x', L'x', L'x', 0, L'!', L'!', L'!', L'!'};
    static const wchar_t wide_out[8] = {0x3042, 0x3042, 0x3042, 0, L'!', L'!', L'!', L'!'};
    static const wchar_t embedded_in[8] = {L'a', L'b', 0, L'c', L'd', L'!', L'!', L'!'};
    static const wchar_t embedded_out[8] = {L'q', L'q', 0, L'c', L'd', L'!', L'!', L'!'};

#ifdef TEST_STATIC_CRT
    p_wcsnset = _wcsnset;
#else
    if (!Init())
    {
        skip("Skipping tests, because _wcsnset is not available\n");
        return;
    }
#endif

    CheckCase("empty", empty_in, L'x', 3, empty_out, 4);
    CheckCase("zero-count", text_in, L'x', 0, zero_out, 8);
    CheckCase("two", text_in, L'x', 2, two_out, 8);
    CheckCase("exact-length", text_in, L'x', 3, three_out, 8);
    CheckCase("past-length-wide", text_in, 0x3042, 8, wide_out, 8);
    CheckCase("embedded-nul", embedded_in, L'q', 4, embedded_out, 8);
}
