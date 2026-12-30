/*
 * PROJECT:         LiberNT API tests
 * LICENSE:         LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:         Tests for tolower and toupper integer input handling
 * COPYRIGHT:       Copyright 2026 LiberNT contributors
 */

#include <apitest.h>

typedef int (__cdecl *PFN_caseconv)(int);
typedef char *(__cdecl *PFN_setlocale)(int, const char *);

static PFN_caseconv p_tolower;
static PFN_caseconv p_toupper;
static PFN_setlocale p_setlocale;

static int ExpectedLower(int pass, int c)
{
    if (pass != 0)
        c = (unsigned char)c;
    return c >= 'A' && c <= 'Z' ? c + 0x20 : c;
}

static int ExpectedUpper(int pass, int c)
{
    if (pass != 0)
    {
        c = (unsigned char)c;
        if (c == 0xff)
            return 0x9f;
    }
    return c >= 'a' && c <= 'z' ? c - 0x20 : c;
}

START_TEST(caseconv_input)
{
    static const int Inputs[] =
    {
        -256, -255, -208, -191, -160, -159, -129, -1,
        0, '0', 'A', 'Z', '[', '`', 'a', 'z', 0x7f, 0x80, 0xff,
        256, 257, 287, 288, 321, 353, 384, 511, 512
    };
    HMODULE hdll;
    size_t i;
    int pass;

    hdll = LoadLibraryA(TEST_DLL_NAME);
    p_tolower = (PFN_caseconv)GetProcAddress(hdll, "tolower");
    p_toupper = (PFN_caseconv)GetProcAddress(hdll, "toupper");
    p_setlocale = (PFN_setlocale)GetProcAddress(hdll, "setlocale");
    ok(p_tolower != NULL, "Failed to load tolower from %s\n", TEST_DLL_NAME);
    ok(p_toupper != NULL, "Failed to load toupper from %s\n", TEST_DLL_NAME);
    if (!p_tolower || !p_toupper)
    {
        skip("Case conversion functions are unavailable\n");
        return;
    }

    for (pass = 0; pass < 2; pass++)
    {
        for (i = 0; i < ARRAYSIZE(Inputs); i++)
        {
            int input = Inputs[i];
            int lower = p_tolower(input);
            int upper = p_toupper(input);

            trace("%d/%d -> lower %d upper %d\n", pass, input, lower, upper);
            ok_int(lower, ExpectedLower(pass, input));
            ok_int(upper, ExpectedUpper(pass, input));
        }

        if (pass == 0)
        {
            if (!p_setlocale)
            {
                skip("setlocale is unavailable\n");
                break;
            }
            ok(p_setlocale(0, "English") != NULL, "setlocale(LC_ALL, English) failed\n");
        }
    }

    if (p_setlocale)
        p_setlocale(0, "C");
}
