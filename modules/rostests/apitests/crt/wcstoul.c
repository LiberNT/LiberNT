#define _UNICODE
#include "tcstoul.h"

#ifndef TEST_STATIC_CRT
typedef unsigned long (__cdecl *PFN_wcstoul)(const wchar_t *nptr, wchar_t **endptr, int base);
static PFN_wcstoul p_wcstoul;

static BOOL InitTargetCrt(void)
{
    HMODULE hdll = LoadLibraryA(TEST_DLL_NAME);
    p_wcstoul = (PFN_wcstoul)GetProcAddress(hdll, "wcstoul");
    ok(p_wcstoul != NULL, "Failed to load wcstoul from %s\n", TEST_DLL_NAME);
    return p_wcstoul != NULL;
}
#endif

START_TEST(wcstoul)
{
    Test_tcstoul();

#ifndef TEST_STATIC_CRT
    if (!InitTargetCrt())
    {
        skip("Skipping target-DLL tests, because wcstoul is not available\n");
        return;
    }

    {
        static const struct
        {
            const wchar_t *Input;
            unsigned long Expected;
            int ExpectedLength;
        } NegativeTests[] =
        {
            { L"-1",          (unsigned long)-1, 2 },
            { L"-4294967294", 2,                11 },
            { L"-4294967295", 1,                11 },
            { L"-4294967296", 1,                11 },
            { L"-4294967297", 1,                11 },
        };
        int i;

        for (i = 0; i < ARRAYSIZE(NegativeTests); i++)
        {
            wchar_t *End = NULL;
            unsigned long Result = p_wcstoul(NegativeTests[i].Input, &End, 10);
            ok_ulong(Result, NegativeTests[i].Expected);
            ok_ptr(End, NegativeTests[i].Input + NegativeTests[i].ExpectedLength);
        }
    }
#endif
}
