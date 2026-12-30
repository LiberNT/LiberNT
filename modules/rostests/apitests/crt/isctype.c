/*
 * PROJECT:         LiberNT API tests
 * LICENSE:         LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:         Tests for ctype character classification range validation
 * COPYRIGHT:       Copyright 2026 LiberNT contributors
 */

#include <apitest.h>

typedef int (__cdecl *PFN_isclass)(int);

static PFN_isclass p_isalpha;
static PFN_isclass p_isdigit;
static PFN_isclass p_isupper;
static PFN_isclass p_isspace;

static BOOL Init(void)
{
    HMODULE hdll = LoadLibraryA(TEST_DLL_NAME);

    p_isalpha = (PFN_isclass)GetProcAddress(hdll, "isalpha");
    p_isdigit = (PFN_isclass)GetProcAddress(hdll, "isdigit");
    p_isupper = (PFN_isclass)GetProcAddress(hdll, "isupper");
    p_isspace = (PFN_isclass)GetProcAddress(hdll, "isspace");

    ok(p_isalpha != NULL, "Failed to load isalpha from %s\n", TEST_DLL_NAME);
    ok(p_isdigit != NULL, "Failed to load isdigit from %s\n", TEST_DLL_NAME);
    ok(p_isupper != NULL, "Failed to load isupper from %s\n", TEST_DLL_NAME);
    ok(p_isspace != NULL, "Failed to load isspace from %s\n", TEST_DLL_NAME);

    return p_isalpha != NULL && p_isdigit != NULL && p_isupper != NULL && p_isspace != NULL;
}

START_TEST(isctype)
{
    static const struct
    {
        int Input;
        int Alpha;
        int Digit;
        int Upper;
        int Space;
    } Cases[] =
    {
        { -256, 0, 0, 0, 0 },
        { -224, 0, 0, 0, 8 }, /* truncates to ' ' */
        { -208, 0, 4, 0, 0 }, /* truncates to '0' */
        { -191, 1, 0, 1, 0 }, /* truncates to 'A' */
        { -159, 2, 0, 0, 0 }, /* truncates to 'a' */
        { -2, 0, 0, 0, 0 },
        { -1, 0, 0, 0, 0 },
        { 0, 0, 0, 0, 0 },
        { ' ', 0, 0, 0, 8 },
        { '0', 0, 4, 0, 0 },
        { 'A', 1, 0, 1, 0 },
        { 'a', 2, 0, 0, 0 },
        { 0x7f, 0, 0, 0, 0 },
        { 0x100, 0, 0, 0, 0 },
        { 0x120, 0, 0, 0, 8 }, /* truncates to ' ' */
        { 0x130, 0, 4, 0, 0 }, /* truncates to '0' */
        { 0x141, 1, 0, 1, 0 }, /* truncates to 'A' */
        { 0x161, 2, 0, 0, 0 }, /* truncates to 'a' */
    };
    size_t i;

    if (!Init())
    {
        skip("Skipping tests, because ctype functions are not available\n");
        return;
    }

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        int alpha = p_isalpha(Cases[i].Input);
        int digit = p_isdigit(Cases[i].Input);
        int upper = p_isupper(Cases[i].Input);
        int space = p_isspace(Cases[i].Input);

        trace("%d -> alpha %d digit %d upper %d space %d\n",
              Cases[i].Input, alpha, digit, upper, space);
        ok_int(alpha, Cases[i].Alpha);
        ok_int(digit, Cases[i].Digit);
        ok_int(upper, Cases[i].Upper);
        ok_int(space, Cases[i].Space);
    }
}
