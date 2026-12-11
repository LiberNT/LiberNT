/*
 * PROJECT:     LiberNT Keyboard Layout Switcher
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Keyboard layout ID of a keyboard layout handle
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "kbswitch.h"
#include <imm32_undoc.h>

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
