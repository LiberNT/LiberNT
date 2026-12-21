/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Run a test under the built-in LiberNT theme and give the user's global theme back afterwards
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#include <libernt/lnttheme.h>

static VOID
BeginBuiltinTheme(PWSTR Saved, DWORD Size)
{
    typedef HRESULT(WINAPI * PFN_CLEAR)(VOID);
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_CLEAR pClear = Engine ? (PFN_CLEAR)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;

    if (RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL, RRF_RT_REG_SZ, NULL, Saved, &Size) !=
        ERROR_SUCCESS)
    {
        Saved[0] = 0;
        return;
    }
    ok(pClear && pClear() == S_OK, "The global theme '%ls' could not be cleared for the built-in theme\n", Saved);
}

static VOID
EndBuiltinTheme(PCWSTR Saved)
{
    typedef HRESULT(WINAPI * PFN_APPLY)(PCWSTR);
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_APPLY pApply = Engine ? (PFN_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;

    if (Saved[0])
        ok(pApply && pApply(Saved) == S_OK, "The global theme '%ls' could not be applied again\n", Saved);
}
