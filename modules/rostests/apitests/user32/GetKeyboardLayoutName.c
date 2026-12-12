/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for GetKeyboardLayoutNameW
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <winreg.h>

#define TURKISH_Q_UNDER_US L"d0010409"

START_TEST(GetKeyboardLayoutName)
{
    WCHAR Name[KL_NAMELENGTH];
    HKL Old = GetKeyboardLayout(0), Hkl;
    BOOL HadSubstitute;
    HKEY hKey;

    /* The name is the KLID in upper case, whatever case the layout was loaded with */
    Hkl = LoadKeyboardLayoutW(L"0000041f", KLF_ACTIVATE);
    ok(Hkl == (HKL)(ULONG_PTR)0x041F041F, "LoadKeyboardLayoutW returned %p, error %lu\n", Hkl, GetLastError());
    ZeroMemory(Name, sizeof(Name));
    ok(GetKeyboardLayoutNameW(Name), "GetKeyboardLayoutNameW failed, error %lu\n", GetLastError());
    ok(wcscmp(Name, L"0000041F") == 0, "Turkish Q is named %S\n", Name);

    /* A substitute layout ID loads the layout it names, under the language of the ID */
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Keyboard Layout\\Substitutes", 0, NULL, 0,
                        KEY_QUERY_VALUE | KEY_SET_VALUE, NULL, &hKey, NULL) != ERROR_SUCCESS)
    {
        ok(FALSE, "Cannot open the Substitutes key\n");
        ActivateKeyboardLayout(Old, 0);
        return;
    }
    HadSubstitute = RegQueryValueExW(hKey, TURKISH_Q_UNDER_US, NULL, NULL, NULL, NULL) == ERROR_SUCCESS;
    ok(!HadSubstitute, "Substitutes\\%S already exists\n", TURKISH_Q_UNDER_US);
    if (!HadSubstitute)
    {
        RegSetValueExW(hKey, TURKISH_Q_UNDER_US, 0, REG_SZ, (const BYTE *)L"0000041f", sizeof(L"0000041f"));
        Hkl = LoadKeyboardLayoutW(TURKISH_Q_UNDER_US, KLF_ACTIVATE | KLF_SUBSTITUTE_OK);
        ok(Hkl == (HKL)(ULONG_PTR)0x041F0409, "LoadKeyboardLayoutW returned %p, error %lu\n", Hkl, GetLastError());
        ok(GetKeyboardLayout(0) == Hkl, "Active layout is %p\n", GetKeyboardLayout(0));
        ok_hex(VkKeyScanExW(0x0131, Hkl), 'I');
        ZeroMemory(Name, sizeof(Name));
        ok(GetKeyboardLayoutNameW(Name), "GetKeyboardLayoutNameW failed, error %lu\n", GetLastError());
        ok(wcscmp(Name, L"0000041F") == 0, "Turkish Q under US English is named %S\n", Name);
        RegDeleteValueW(hKey, TURKISH_Q_UNDER_US);
    }
    RegCloseKey(hKey);

    ActivateKeyboardLayout(Old, 0);
}
