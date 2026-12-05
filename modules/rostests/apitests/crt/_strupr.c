/*
 * PROJECT:         ReactOS API tests
 * LICENSE:         LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:         Tests for _strupr
 * COPYRIGHT:       Copyright 2025 Timo Kreuzer (timo.kreuzer@reactos.org)
 */

#define WIN32_NO_STATUS
#include <apitest.h>
#include <pseh/pseh2.h>
#include <ndk/umtypes.h>

typedef char* (__cdecl *PFN_strupr)(char* _String);
static PFN_strupr p_strupr;

static BOOL Init(void)
{
    HMODULE hdll = LoadLibraryA(TEST_DLL_NAME);
    p_strupr = (PFN_strupr)GetProcAddress(hdll, "_strupr");
    ok(p_strupr != NULL, "Failed to load _strupr from %s\n", TEST_DLL_NAME);
    return (p_strupr != NULL);
}

START_TEST(_strupr)
{
    char *result;

#ifndef TEST_STATIC_CRT
    if (!Init())
    {
        skip("Skipping tests, because _strupr is not available\n");
        return;
    }
#endif

    typedef struct _TEST_CASE
    {
        char input[12];
        char expected[12];
    } TEST_CASE;

    static const TEST_CASE Tests[] =
    {
        { "aBcXyZ09_[]", "ABCXYZ09_[]" },
        { "", "" },
        {
            { 'A', (char)0x80, 'Z', (char)0xff, 'z' },
            { 'A', (char)0x80, 'Z', (char)0xff, 'Z' }
        },
    };
    size_t i;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        char buffer[12];

        memcpy(buffer, Tests[i].input, sizeof(buffer));
        result = p_strupr(buffer);
        ok_ptr(result, buffer);
        ok(!memcmp(buffer, Tests[i].expected, sizeof(buffer)),
           "Test %u: got %s\n", (unsigned int)i, buffer);
    }

    // The NT version of _strupr has a NULL check (as opposed to _strlwr)
    StartSeh()
        result = p_strupr(NULL);
        ok_ptr(result, NULL);
    EndSeh((is_reactos() || GetNTVersion() >= _WIN32_WINNT_VISTA) ? STATUS_SUCCESS : STATUS_ACCESS_VIOLATION);
}
