/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for _wcsrev
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

#include <string.h>
#include <wchar.h>

typedef wchar_t *(__cdecl *PFN_wcsrev)(wchar_t *str);
static PFN_wcsrev p_wcsrev;

static BOOL Init(void)
{
    HMODULE hdll = LoadLibraryA(TEST_DLL_NAME);
    p_wcsrev = (PFN_wcsrev)GetProcAddress(hdll, "_wcsrev");
    ok(p_wcsrev != NULL, "Failed to load _wcsrev from %s\n", TEST_DLL_NAME);
    return p_wcsrev != NULL;
}

static void CheckCase(const char *name, const wchar_t *input, const wchar_t *expected, size_t count)
{
    wchar_t buf[16];
    wchar_t *ret;

    memcpy(buf, input, count * sizeof(*buf));
    ret = p_wcsrev(buf);
    ok(ret == buf, "%s ret=%p expected=%p\n", name, ret, buf);
    ok(!memcmp(buf, expected, count * sizeof(*buf)), "%s contents mismatch\n", name);
}

START_TEST(_wcsrev)
{
    static const wchar_t empty_in[4] = {0, L'!', L'!', L'!'};
    static const wchar_t empty_out[4] = {0, L'!', L'!', L'!'};
    static const wchar_t one_in[4] = {L'a', 0, L'!', L'!'};
    static const wchar_t one_out[4] = {L'a', 0, L'!', L'!'};
    static const wchar_t odd_in[8] = {L'a', L'b', L'c', L'd', L'e', 0, L'!', L'!'};
    static const wchar_t odd_out[8] = {L'e', L'd', L'c', L'b', L'a', 0, L'!', L'!'};
    static const wchar_t even_in[8] = {L'a', L'b', L'c', L'd', 0, L'!', L'!', L'!'};
    static const wchar_t even_out[8] = {L'd', L'c', L'b', L'a', 0, L'!', L'!', L'!'};
    static const wchar_t wide_in[8] = {L'a', 0x3042, 0x20ac, L'z', 0, L'!', L'!', L'!'};
    static const wchar_t wide_out[8] = {L'z', 0x20ac, 0x3042, L'a', 0, L'!', L'!', L'!'};
    static const wchar_t embedded_in[8] = {L'a', L'b', 0, L'c', L'd', L'!', L'!', L'!'};
    static const wchar_t embedded_out[8] = {L'b', L'a', 0, L'c', L'd', L'!', L'!', L'!'};

#ifdef TEST_STATIC_CRT
    p_wcsrev = _wcsrev;
#else
    if (!Init())
    {
        skip("Skipping tests, because _wcsrev is not available\n");
        return;
    }
#endif

    CheckCase("empty", empty_in, empty_out, 4);
    CheckCase("one", one_in, one_out, 4);
    CheckCase("odd", odd_in, odd_out, 8);
    CheckCase("even", even_in, even_out, 8);
    CheckCase("wide-chars", wide_in, wide_out, 8);
    CheckCase("embedded-nul", embedded_in, embedded_out, 8);
}
