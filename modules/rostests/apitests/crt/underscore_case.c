/*
 * PROJECT:         LiberNT API tests
 * LICENSE:         LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:         Tests for _tolower and _toupper
 * COPYRIGHT:       Copyright 2026 LiberNT contributors
 */

#include <apitest.h>

typedef int (__cdecl *PFN_caseconv)(int);

static PFN_caseconv p__tolower;
static PFN_caseconv p__toupper;

static BOOL Init(void)
{
    HMODULE hdll = LoadLibraryA(TEST_DLL_NAME);

    p__tolower = (PFN_caseconv)GetProcAddress(hdll, "_tolower");
    p__toupper = (PFN_caseconv)GetProcAddress(hdll, "_toupper");

    ok(p__tolower != NULL, "Failed to load _tolower from %s\n", TEST_DLL_NAME);
    ok(p__toupper != NULL, "Failed to load _toupper from %s\n", TEST_DLL_NAME);

    return p__tolower != NULL && p__toupper != NULL;
}

START_TEST(underscore_case)
{
    static const int Inputs[] =
    {
        -65, -33, -1, 0, 1, '0', 'A', 'Z', '[', '`', 'a', 'z', 0x7f, 0x80, 0xff, 0x100
    };
    size_t i;

    if (!Init())
    {
        skip("Skipping tests, because case conversion functions are not available\n");
        return;
    }

    for (i = 0; i < ARRAYSIZE(Inputs); i++)
    {
        int input = Inputs[i];
        int lower = p__tolower(input);
        int upper = p__toupper(input);

        trace("%d -> lower %d upper %d\n", input, lower, upper);
        ok_int(lower, input + 0x20);
        ok_int(upper, input - 0x20);
    }
}
