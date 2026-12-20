#include "tcstoul.h"

#ifndef TEST_STATIC_CRT
typedef unsigned long (__cdecl *PFN_strtoul)(const char *nptr, char **endptr, int base);
static PFN_strtoul p_strtoul;

static BOOL InitTargetCrt(void)
{
    HMODULE hdll = LoadLibraryA(TEST_DLL_NAME);
    p_strtoul = (PFN_strtoul)GetProcAddress(hdll, "strtoul");
    ok(p_strtoul != NULL, "Failed to load strtoul from %s\n", TEST_DLL_NAME);
    return p_strtoul != NULL;
}
#endif

START_TEST(strtoul)
{
    Test_tcstoul();

#ifndef TEST_STATIC_CRT
    if (!InitTargetCrt())
    {
        skip("Skipping target-DLL tests, because strtoul is not available\n");
        return;
    }

    {
        static const struct
        {
            const char *Input;
            unsigned long Expected;
            int ExpectedLength;
        } NegativeTests[] =
        {
            { "-1",          (unsigned long)-1, 2 },
            { "-4294967294", 2,                11 },
            { "-4294967295", 1,                11 },
            { "-4294967296", 1,                11 },
            { "-4294967297", 1,                11 },
        };
        int i;

        for (i = 0; i < ARRAYSIZE(NegativeTests); i++)
        {
            char *End = NULL;
            unsigned long Result = p_strtoul(NegativeTests[i].Input, &End, 10);
            ok_ulong(Result, NegativeTests[i].Expected);
            ok_ptr(End, NegativeTests[i].Input + NegativeTests[i].ExpectedLength);
        }
    }
#endif
}
