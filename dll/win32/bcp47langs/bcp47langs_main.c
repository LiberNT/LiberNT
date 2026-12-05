/*
 * PROJECT:     LiberNT bcp47langs.dll
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     BCP-47 language tag services
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#include <windef.h>
#include <winbase.h>
#include <winerror.h>

#define NDEBUG
#include <debug.h>

BOOL
WINAPI
DllMain(HINSTANCE hinstDLL, DWORD dwReason, LPVOID lpvReserved)
{
    switch (dwReason)
    {
        case DLL_PROCESS_ATTACH:
            DisableThreadLibraryCalls(hinstDLL);
            break;
    }
    return TRUE;
}

HRESULT
WINAPI
Bcp47GetNlsForm(PVOID Arg1, PVOID Arg2)
{
    UNREFERENCED_PARAMETER(Arg1);
    UNREFERENCED_PARAMETER(Arg2);

    DPRINT1("Bcp47GetNlsForm: stub\n");
    return E_NOTIMPL;
}

HRESULT
WINAPI
GetUserLanguagesForUser(PVOID Arg1, PVOID Arg2, PVOID Arg3)
{
    UNREFERENCED_PARAMETER(Arg1);
    UNREFERENCED_PARAMETER(Arg2);
    UNREFERENCED_PARAMETER(Arg3);

    DPRINT1("GetUserLanguagesForUser: stub\n");
    return E_NOTIMPL;
}

HRESULT
WINAPI
SqmLanguageProfileData(VOID)
{

    DPRINT1("SqmLanguageProfileData: stub\n");
    return E_NOTIMPL;
}

/* Public symbols: GetApplicationLanguages@12; the Windows App SDK framework imports it. */
HRESULT
WINAPI
GetApplicationLanguages(PVOID Arg1, PVOID Arg2, PVOID Arg3)
{
    UNREFERENCED_PARAMETER(Arg1);
    UNREFERENCED_PARAMETER(Arg2);
    UNREFERENCED_PARAMETER(Arg3);

    /* TODO: return the languages of the calling application; the parameters are undocumented */
    DPRINT1("GetApplicationLanguages: stub\n");
    return E_NOTIMPL;
}

/* Public symbols: GetFontFallbackLanguageList@16; the Windows App SDK framework imports it. */
HRESULT
WINAPI
GetFontFallbackLanguageList(PVOID Arg1, PVOID Arg2, PVOID Arg3, PVOID Arg4)
{
    UNREFERENCED_PARAMETER(Arg1);
    UNREFERENCED_PARAMETER(Arg2);
    UNREFERENCED_PARAMETER(Arg3);
    UNREFERENCED_PARAMETER(Arg4);

    /* TODO: return the font fallback order of a language list; the parameters are undocumented */
    DPRINT1("GetFontFallbackLanguageList: stub\n");
    return E_NOTIMPL;
}

/* Public symbols: LanguageListAsMuiForm@16; the Windows App SDK framework imports it. */
HRESULT
WINAPI
LanguageListAsMuiForm(PVOID Arg1, PVOID Arg2, PVOID Arg3, PVOID Arg4)
{
    UNREFERENCED_PARAMETER(Arg1);
    UNREFERENCED_PARAMETER(Arg2);
    UNREFERENCED_PARAMETER(Arg3);
    UNREFERENCED_PARAMETER(Arg4);

    /* TODO: return a language list in MUI form; the parameters are undocumented */
    DPRINT1("LanguageListAsMuiForm: stub\n");
    return E_NOTIMPL;
}
