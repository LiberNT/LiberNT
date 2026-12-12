/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Keyboard layout ID of a keyboard layout handle in the layout switcher
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include "kbswitch.h"

static void CheckLayoutId(ULONG_PTR Value, const SPECIAL_ID *pSpecialIds, INT cSpecialIds, PCWSTR pszExpected)
{
    WCHAR szKLID[CCH_LAYOUT_ID + 1];

    GetKLIDFromHKLAndIds((HKL)Value, pSpecialIds, cSpecialIds, szKLID, _countof(szKLID));
    ok(lstrcmpW(szKLID, pszExpected) == 0, "Layout ID of %08lx is '%ls', expected '%ls'\n",
       (ULONG)Value, szKLID, pszExpected);
}

START_TEST(LayoutId)
{
    static const SPECIAL_ID SpecialIds[] =
    {
        { 0x0001, (HKL)(ULONG_PTR)0xF0010409, L"00020409" },
        { 0x0002, (HKL)(ULONG_PTR)0xF0020409, L"00010409" },
    };

    CheckLayoutId(0x04090409, SpecialIds, _countof(SpecialIds), L"00000409");
    CheckLayoutId(0x08090409, SpecialIds, _countof(SpecialIds), L"00000809");
    CheckLayoutId(0x04070409, SpecialIds, _countof(SpecialIds), L"00000407");
    CheckLayoutId(0x04090809, SpecialIds, _countof(SpecialIds), L"00000409");
    CheckLayoutId(0xF0010409, SpecialIds, _countof(SpecialIds), L"00020409");
    CheckLayoutId(0xF0020409, SpecialIds, _countof(SpecialIds), L"00010409");
    CheckLayoutId(0xE0010411, SpecialIds, _countof(SpecialIds), L"e0010411");
}
