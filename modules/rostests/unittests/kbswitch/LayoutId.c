/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Keyboard layout ID of a keyboard layout handle in the layout switcher
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include "kbswitch.h"
#include <libernt/inputlayout.h>

static void CheckLayoutId(ULONG_PTR Value, const SPECIAL_ID *pSpecialIds, INT cSpecialIds, PCWSTR pszExpected)
{
    WCHAR szKLID[CCH_LAYOUT_ID + 1];

    GetKLIDFromHKLAndIds((HKL)Value, pSpecialIds, cSpecialIds, szKLID, _countof(szKLID));
    ok(lstrcmpW(szKLID, pszExpected) == 0, "Layout ID of %08lx is '%ls', expected '%ls'\n",
       (ULONG)Value, szKLID, pszExpected);
}

static VOID
TestShownLayouts(VOID)
{
    static const WCHAR s_szRoot[] = L"Software\\LiberNTLayoutTest";
    static const struct
    {
        PCWSTR pszLanguage;
        PCWSTR pszEntry;
    } s_Entries[] =
    {
        { L"ja", L"0411:{03B5835F-F03C-411B-9CE2-AA23E1171E36}{A76C93D9-5523-4E90-AAFA-4DB112F9AC76}" },
        { L"de-DE", L"0407:00010407" },
        { L"fr-FR", NULL },
    };
    WCHAR szKey[MAX_PATH];
    DWORD dwOne = 1;
    HKEY hRoot, hKey;
    UINT i;

    RegDeleteTreeW(HKEY_CURRENT_USER, s_szRoot);
    ok_long(RegCreateKeyExW(HKEY_CURRENT_USER, s_szRoot, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &hRoot, NULL), 0);
    ok_int(IsLayoutShownToUser(hRoot, L"0411:00000411"), TRUE);
    for (i = 0; i < _countof(s_Entries); ++i)
    {
        StringCchPrintfW(szKey, _countof(szKey), L"Control Panel\\International\\User Profile\\%s",
                         s_Entries[i].pszLanguage);
        ok_long(RegCreateKeyExW(hRoot, szKey, 0, NULL, 0, KEY_SET_VALUE, NULL, &hKey, NULL), 0);
        if (s_Entries[i].pszEntry)
            RegSetValueExW(hKey, s_Entries[i].pszEntry, 0, REG_DWORD, (const BYTE *)&dwOne, sizeof(dwOne));
        RegCloseKey(hKey);
    }
    ok_int(IsLayoutShownToUser(hRoot, L"0411:00000411"), FALSE);
    ok_int(IsLayoutShownToUser(hRoot, L"0407:00000407"), FALSE);
    ok_int(IsLayoutShownToUser(hRoot, L"0407:00010407"), TRUE);
    ok_int(IsLayoutShownToUser(hRoot, L"0409:00000409"), TRUE);
    ok_int(IsLayoutShownToUser(hRoot, L"040c:0000040c"), TRUE);
    RegCloseKey(hRoot);
    RegDeleteTreeW(HKEY_CURRENT_USER, s_szRoot);
}

START_TEST(LayoutId)
{
    static const SPECIAL_ID SpecialIds[] =
    {
        { 0x0001, (HKL)(ULONG_PTR)0xF0010409, L"00020409" },
        { 0x0002, (HKL)(ULONG_PTR)0xF0020409, L"00010409" },
    };

    static const HKL Layouts[] =
    {
        (HKL)0x04090409, (HKL)(ULONG_PTR)0xF0020409, (HKL)0x04070409, (HKL)0x04070407,
    };

    ok_int(FindInputLayout(Layouts, 4, 0x0409, 0x00010409), 1);
    ok_int(FindInputLayout(Layouts, 4, 0x0409, 0x00000409), 0);
    ok_int(FindInputLayout(Layouts, 4, 0x0409, 0x00000407), 2);
    ok_int(FindInputLayout(Layouts, 4, 0x0407, 0x00000407), 3);
    ok_int(FindInputLayout(Layouts, 4, 0x0409, 0x00020409), 4);
    ok_int(FindInputLayout(Layouts, 4, 0x0409, 0), 0);
    ok_int(FindInputLayout(Layouts, 4, 0x0411, 0), 4);

    CheckLayoutId(0x04090409, SpecialIds, _countof(SpecialIds), L"00000409");
    CheckLayoutId(0x08090409, SpecialIds, _countof(SpecialIds), L"00000809");
    CheckLayoutId(0x04070409, SpecialIds, _countof(SpecialIds), L"00000407");
    CheckLayoutId(0x04090809, SpecialIds, _countof(SpecialIds), L"00000409");
    CheckLayoutId(0xF0010409, SpecialIds, _countof(SpecialIds), L"00020409");
    CheckLayoutId(0xF0020409, SpecialIds, _countof(SpecialIds), L"00010409");
    CheckLayoutId(0xE0010411, SpecialIds, _countof(SpecialIds), L"e0010411");

    {
        WCHAR szAbbrev[4];

        CheckLayoutId(0x04090804, SpecialIds, _countof(SpecialIds), L"00000409");
        GetLanguageIndicatorAbbrev(LOWORD(0x04090804), szAbbrev, _countof(szAbbrev));
        ok_wstr(szAbbrev, L"ZH");

        GetLanguageIndicatorAbbrev(LOWORD(0x04090411), szAbbrev, _countof(szAbbrev));
        ok_wstr(szAbbrev, L"JA");

        GetLanguageIndicatorAbbrev(LOWORD(0x04090412), szAbbrev, _countof(szAbbrev));
        ok_wstr(szAbbrev, L"KO");

        GetLanguageIndicatorAbbrev(LOWORD(0x0409040C), szAbbrev, _countof(szAbbrev));
        ok_wstr(szAbbrev, L"FR");

        GetLanguageIndicatorAbbrev(LOWORD(0x04090409), szAbbrev, _countof(szAbbrev));
        ok_wstr(szAbbrev, L"EN");

        GetLanguageIndicatorAbbrev(0, szAbbrev, _countof(szAbbrev));
        ok_wstr(szAbbrev, L"??");
    }

    {
        KBSWITCH_PROFILE raw[3] = { 0 };
        KBSWITCH_PROFILE filtered[3] = { 0 };
        UINT cEnabled;

        raw[0].dwProfileType = 2;
        raw[0].langid = 0x0804;
        raw[0].dwSubstituteLayout = 0x00000409;
        raw[0].dwFlags = KBSWITCH_LOT_DEFAULT;
        StringCchCopyW(raw[0].szId, _countof(raw[0].szId), L"0804:00000409");

        raw[1].dwProfileType = 1;
        raw[1].langid = 0x0411;
        raw[1].dwFlags = KBSWITCH_LOT_DISABLED;
        StringCchCopyW(raw[1].szId, _countof(raw[1].szId),
                       L"0411:{03B5835F-F03C-411B-9CE2-AA23E1171E36}{A76C93D9-5523-4E90-AAFA-4DB112F9AC76}");

        raw[2].dwProfileType = 2;
        raw[2].langid = 0x0409;
        raw[2].dwFlags = 0;
        StringCchCopyW(raw[2].szId, _countof(raw[2].szId), L"0409:00000409");

        cEnabled = FilterEnabledProfiles(raw, 2, filtered, _countof(filtered));
        ok_int(cEnabled, 1);
        ok_wstr(filtered[0].szId, L"0804:00000409");
        ok_int(ShouldShowLanguageIndicator(TRUE, cEnabled, 1), FALSE);
        ok_int(ShouldShowLanguageIndicator(TRUE, cEnabled, 2), FALSE);

        cEnabled = FilterEnabledProfiles(raw, 3, filtered, _countof(filtered));
        ok_int(cEnabled, 2);
        ok_wstr(filtered[0].szId, L"0804:00000409");
        ok_wstr(filtered[1].szId, L"0409:00000409");
        ok_int(ShouldShowLanguageIndicator(TRUE, cEnabled, 1), TRUE);
        ok_int(ShouldShowLanguageIndicator(TRUE, cEnabled, 2), TRUE);

        ok_int(ShouldShowLanguageIndicator(TRUE, 0, 1), FALSE);
        ok_int(ShouldShowLanguageIndicator(TRUE, 0, 2), TRUE);
        ok_int(ShouldShowLanguageIndicator(FALSE, 0, 1), FALSE);
        ok_int(ShouldShowLanguageIndicator(FALSE, 0, 2), TRUE);
    }

    TestShownLayouts();
}
