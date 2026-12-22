/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the keyboard layout Setup writes for the installed system
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <winreg.h>
#include <strsafe.h>

#define TEST_KEY L"Software\\LiberNTSetupTest\\KeyboardLayoutRegistry"

/* The setup library's root key table (registry.c); index 3 is HKEY_USERS */
typedef struct _TEST_ROOT_KEY
{
    PCWSTR Name;
    PCWSTR MountPoint;
    HANDLE Handle;
} TEST_ROOT_KEY;

extern TEST_ROOT_KEY RootKeys[];

static BOOL
ReadLayoutValue(
    _In_ HKEY hUsers,
    _In_ PCWSTR SubKey,
    _In_ PCWSTR ValueName,
    _Out_writes_(cchValue) PWSTR Value,
    _In_ DWORD cchValue)
{
    DWORD cbValue = cchValue * sizeof(WCHAR);

    *Value = UNICODE_NULL;
    return RegGetValueW(hUsers, SubKey, ValueName, RRF_RT_REG_SZ, NULL, Value, &cbValue) == ERROR_SUCCESS;
}

typedef struct _TEST_PRELOAD
{
    PCWSTR Preload;
    PCWSTR Substitute;
} TEST_PRELOAD;

/* Writes the layouts as UpdateRegistry does, then checks .DEFAULT\Keyboard Layout against Expected */
static VOID
TestLayoutRegistry(
    _In_ PCWSTR LayoutId,
    _In_ PCWSTR LanguageId,
    _In_reads_(ExpectedCount) const TEST_PRELOAD *Expected,
    _In_ ULONG ExpectedCount)
{
    WCHAR Name[8], Preload[16], Substitute[16];
    HANDLE SavedRoot = RootKeys[3].Handle;
    BOOLEAN Written;
    HKEY hUsers, hDefault;
    ULONG Index;

    RegDeleteTreeW(HKEY_CURRENT_USER, TEST_KEY);
    if (RegCreateKeyExW(HKEY_CURRENT_USER, TEST_KEY, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &hUsers, NULL) != ERROR_SUCCESS)
    {
        ok(FALSE, "Cannot create the test key\n");
        return;
    }
    if (RegCreateKeyExW(hUsers, L".DEFAULT", 0, NULL, 0, KEY_ALL_ACCESS, NULL, &hDefault, NULL) != ERROR_SUCCESS)
    {
        ok(FALSE, "Cannot create the test .DEFAULT key\n");
        RegCloseKey(hUsers);
        return;
    }
    RegCloseKey(hDefault);

    RootKeys[3].Handle = (HANDLE)hUsers;
    Written = AddKeyboardLayouts(LanguageId);
    ok(Written, "AddKeyboardLayouts(%S) failed\n", LanguageId);
    if (Written)
    {
        Written = ProcessKeyboardLayoutRegistry(LayoutId, LanguageId);
        ok(Written, "ProcessKeyboardLayoutRegistry(%S, %S) failed\n", LayoutId, LanguageId);
    }
    RootKeys[3].Handle = SavedRoot;

    for (Index = 0; Written && Index <= ExpectedCount; Index++)
    {
        StringCchPrintfW(Name, ARRAYSIZE(Name), L"%lu", Index + 1);
        if (!ReadLayoutValue(hUsers, L".DEFAULT\\Keyboard Layout\\Preload", Name, Preload, ARRAYSIZE(Preload)))
        {
            ok(Index == ExpectedCount, "%S with %S: Preload\\%S missing\n", LanguageId, LayoutId, Name);
            continue;
        }
        if (Index == ExpectedCount)
        {
            ok(FALSE, "%S with %S: extra Preload\\%S = %S\n", LanguageId, LayoutId, Name, Preload);
            continue;
        }
        ok(!_wcsicmp(Preload, Expected[Index].Preload), "%S with %S: Preload\\%S = %S, expected %S\n",
           LanguageId, LayoutId, Name, Preload, Expected[Index].Preload);
        if (ReadLayoutValue(hUsers, L".DEFAULT\\Keyboard Layout\\Substitutes", Preload, Substitute, ARRAYSIZE(Substitute)))
        {
            ok(Expected[Index].Substitute && !_wcsicmp(Substitute, Expected[Index].Substitute),
               "%S with %S: Substitutes\\%S = %S, expected %S\n", LanguageId, LayoutId, Preload, Substitute,
               Expected[Index].Substitute ? Expected[Index].Substitute : L"none");
        }
        else
        {
            ok(Expected[Index].Substitute == NULL, "%S with %S: Substitutes\\%S missing, expected %S\n",
               LanguageId, LayoutId, Preload, Expected[Index].Substitute);
        }
    }

    RegCloseKey(hUsers);
    RegDeleteTreeW(HKEY_CURRENT_USER, TEST_KEY);
}

START_TEST(KeyboardLayoutRegistry)
{
    static const TEST_PRELOAD UsWithUs[] = { { L"00000409", NULL } };
    /* The layout of another language comes first under the chosen language, as InputLocale 0409:0000041f gives */
    static const TEST_PRELOAD UsWithTurkishQ[] = { { L"d0010409", L"0000041f" }, { L"00000409", NULL } };
    static const TEST_PRELOAD TurkishWithTurkishQ[] =
        { { L"0000041f", NULL }, { L"d001041f", L"0001041f" }, { L"00000409", NULL } };
    static const TEST_PRELOAD TurkishWithTurkishF[] =
        { { L"d001041f", L"0001041f" }, { L"0000041f", NULL }, { L"00000409", NULL } };
    static const TEST_PRELOAD ZhWithGerman[] =
        { { L"00000407", NULL }, { L"00000409", NULL } };

    TestLayoutRegistry(L"00000409", L"00000409", UsWithUs, ARRAYSIZE(UsWithUs));
    TestLayoutRegistry(L"0000041F", L"00000409", UsWithTurkishQ, ARRAYSIZE(UsWithTurkishQ));
    TestLayoutRegistry(L"0000041F", L"0000041F", TurkishWithTurkishQ, ARRAYSIZE(TurkishWithTurkishQ));
    TestLayoutRegistry(L"0001041F", L"0000041F", TurkishWithTurkishF, ARRAYSIZE(TurkishWithTurkishF));
    TestLayoutRegistry(L"00000409", L"00000804", UsWithUs, ARRAYSIZE(UsWithUs));
    TestLayoutRegistry(L"00000409", L"00000404", UsWithUs, ARRAYSIZE(UsWithUs));
    TestLayoutRegistry(L"00000407", L"00000804", ZhWithGerman, ARRAYSIZE(ZhWithGerman));
}
