/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for the msvcr120 _set_FMA3_enable export
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <intrin.h>

typedef int (__cdecl *PSET_FMA3_ENABLE)(int Flag);

static BOOL
Fma3Usable(VOID)
{
#if defined(_M_AMD64) && !defined(_M_ARM64EC)
    int Info[4];

    __cpuid(Info, 1);
    return (Info[2] & (1 << 12)) != 0 && IsProcessorFeaturePresent(PF_AVX_INSTRUCTIONS_AVAILABLE);
#else
    return FALSE;
#endif
}

START_TEST(_set_FMA3_enable)
{
    HMODULE Crt;
    PSET_FMA3_ENABLE SetFma3;
    BOOL Usable = Fma3Usable();

    Crt = LoadLibraryW(L"msvcr120.dll");
    if (Crt == NULL)
    {
        skip("msvcr120.dll is not available\n");
        return;
    }

    SetFma3 = (PSET_FMA3_ENABLE)GetProcAddress(Crt, "_set_FMA3_enable");
#if defined(_M_AMD64) && !defined(_M_ARM64EC)
    ok(SetFma3 != NULL, "_set_FMA3_enable is not exported\n");
#endif
    if (SetFma3 == NULL)
    {
        skip("_set_FMA3_enable is not exported\n");
        FreeLibrary(Crt);
        return;
    }

    trace("FMA3 usable: %d\n", Usable);
    ok_int(SetFma3(1) != 0, Usable);
    ok_int(SetFma3(1) != 0, Usable);
    ok_int(SetFma3(0), 0);
    ok_int(SetFma3(0), 0);
    ok_int(SetFma3(1) != 0, Usable);

    FreeLibrary(Crt);
}
