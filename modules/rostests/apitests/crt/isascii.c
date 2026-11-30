/*
 * PROJECT:         LiberNT API tests
 * LICENSE:         LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for __isascii
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <apitest.h>

typedef int (__cdecl *PFN_isascii)(int);
static PFN_isascii p_isascii;

static BOOL Init(void)
{
    HMODULE hdll = LoadLibraryA(TEST_DLL_NAME);
    p_isascii = (PFN_isascii)GetProcAddress(hdll, "__isascii");
    ok(p_isascii != NULL, "Failed to load __isascii from %s\n", TEST_DLL_NAME);
    return (p_isascii != NULL);
}

START_TEST(isascii)
{
    static const struct
    {
        int Input;
        int Expected;
    } Cases[] =
    {
        { -256, 0 },
        { -129, 0 },
        { -1, 0 },
        { 0, 1 },
        { 1, 1 },
        { 'a', 1 },
        { 0x7f, 1 },
        { 0x80, 0 },
        { 0xff, 0 },
        { 0x100, 0 },
        { 0x17f, 0 },
        { 0x180, 0 },
    };
    size_t i;

    if (!Init())
    {
        skip("Skipping tests, because __isascii is not available\n");
        return;
    }

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        int result = p_isascii(Cases[i].Input);
        trace("%d -> %d\n", Cases[i].Input, result);
        ok_int(result, Cases[i].Expected);
    }
}
