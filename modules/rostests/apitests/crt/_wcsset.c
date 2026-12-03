/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for _wcsset
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

#include <string.h>
#include <wchar.h>

typedef wchar_t *(__cdecl *PFN_wcsset)(wchar_t *str, wchar_t value);
static PFN_wcsset p_wcsset;

static BOOL Init(void)
{
    HMODULE hdll = LoadLibraryA(TEST_DLL_NAME);
    p_wcsset = (PFN_wcsset)GetProcAddress(hdll, "_wcsset");
    ok(p_wcsset != NULL, "Failed to load _wcsset from %s\n", TEST_DLL_NAME);
    return p_wcsset != NULL;
}

static void CheckCase(const char *name, const wchar_t *input, wchar_t value, const wchar_t *expected, size_t count)
{
    wchar_t buf[16];
    wchar_t *ret;

    memcpy(buf, input, count * sizeof(*buf));
    ret = p_wcsset(buf, value);
    ok(ret == buf, "%s ret=%p expected=%p\n", name, ret, buf);
    ok(!memcmp(buf, expected, count * sizeof(*buf)), "%s contents mismatch\n", name);
}

START_TEST(_wcsset)
{
    static const wchar_t empty_in[4] = {0, L'!', L'!', L'!'};
    static const wchar_t empty_out[4] = {0, L'!', L'!', L'!'};
    static const wchar_t text_in[8] = {L'a', L'b', L'c', 0, L'!', L'!', L'!', L'!'};
    static const wchar_t x_out[8] = {L'x', L'x', L'x', 0, L'!', L'!', L'!', L'!'};
    static const wchar_t zero_out[8] = {0, 0, 0, 0, L'!', L'!', L'!', L'!'};
    static const wchar_t wide_out[8] = {0x3042, 0x3042, 0x3042, 0, L'!', L'!', L'!', L'!'};
    static const wchar_t embedded_in[8] = {L'a', L'b', 0, L'c', L'd', L'!', L'!', L'!'};
    static const wchar_t embedded_out[8] = {L'q', L'q', 0, L'c', L'd', L'!', L'!', L'!'};

#ifdef TEST_STATIC_CRT
    p_wcsset = _wcsset;
#else
    if (!Init())
    {
        skip("Skipping tests, because _wcsset is not available\n");
        return;
    }
#endif

    CheckCase("empty", empty_in, L'x', empty_out, 4);
    CheckCase("basic", text_in, L'x', x_out, 8);
    CheckCase("zero-value", text_in, 0, zero_out, 8);
    CheckCase("wide-value", text_in, 0x3042, wide_out, 8);
    CheckCase("embedded-nul", embedded_in, L'q', embedded_out, 8);
}
