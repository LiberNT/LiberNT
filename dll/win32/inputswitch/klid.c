/*
 * PROJECT:     LiberNT Keyboard Layout Switcher
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Keyboard layout ID of a keyboard layout handle
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "inputswitch.h"
#include <imm32_undoc.h>
#include <assert.h>

VOID
GetKLIDFromHKLAndIds(HKL hKL, const SPECIAL_ID *pSpecialIds, INT cSpecialIds, LPTSTR szKLID, SIZE_T KLIDLength)
{
    szKLID[0] = 0;

    if (IS_IME_HKL(hKL))
    {
        StringCchPrintf(szKLID, KLIDLength, _T("%08lx"), (DWORD)(DWORD_PTR)hKL);
        return;
    }

    if (IS_SPECIAL_HKL(hKL))
    {
        INT i;
        for (i = 0; i < cSpecialIds; ++i)
        {
            if (pSpecialIds[i].hKL == hKL)
            {
                StringCchCopy(szKLID, KLIDLength, pSpecialIds[i].szKLID);
                return;
            }
        }
    }
    else
    {
        StringCchPrintf(szKLID, KLIDLength, _T("%08lx"), (DWORD)HIWORD(hKL));
    }
}

VOID
GetLanguageIndicatorAbbrev(
    _In_ LANGID wLangID,
    _Out_writes_(cchBuf) LPTSTR pszBuf,
    _In_ SIZE_T cchBuf)
{
    TCHAR szTmp[16];
    LCID lcid;

    assert(pszBuf != NULL);
    assert(cchBuf >= 3);

    if (!pszBuf || cchBuf == 0)
        return;
    if (cchBuf < 3)
    {
        pszBuf[0] = 0;
        return;
    }

    lcid = MAKELCID(wLangID, SORT_DEFAULT);
    if (wLangID == 0 ||
        (GetLocaleInfo(lcid, LOCALE_SISO639LANGNAME | LOCALE_NOUSEROVERRIDE, szTmp, _countof(szTmp)) == 0 &&
         GetLocaleInfo(lcid, LOCALE_SABBREVLANGNAME | LOCALE_NOUSEROVERRIDE, szTmp, _countof(szTmp)) == 0) ||
        !szTmp[0])
    {
        pszBuf[0] = TEXT('?');
        pszBuf[1] = TEXT('?');
        pszBuf[2] = 0;
        return;
    }

    CharUpper(szTmp);
    pszBuf[0] = szTmp[0];
    pszBuf[1] = szTmp[1] ? szTmp[1] : TEXT(' ');
    pszBuf[2] = 0;
}

UINT
FilterEnabledProfiles(
    _In_reads_opt_(cIn) const KBSWITCH_PROFILE *pIn,
    _In_ UINT cIn,
    _Out_writes_(cOutMax) KBSWITCH_PROFILE *pOut,
    _In_ UINT cOutMax)
{
    UINT i, cOut = 0;

    assert(pOut != NULL || cOutMax == 0);
    if (!pIn || !pOut || cOutMax == 0)
        return 0;

    for (i = 0; i < cIn && cOut < cOutMax; ++i)
    {
        if (pIn[i].langid == 0 || (pIn[i].dwFlags & KBSWITCH_LOT_DISABLED))
            continue;
        pOut[cOut++] = pIn[i];
    }
    return cOut;
}

BOOL
ShouldShowLanguageIndicator(
    _In_ BOOL bHasProfileEnum,
    _In_ UINT cEnabledProfiles,
    _In_ UINT cLoadedLayouts)
{
    if (bHasProfileEnum && cEnabledProfiles > 0)
        return cEnabledProfiles > 1;
    return cLoadedLayouts > 1;
}
