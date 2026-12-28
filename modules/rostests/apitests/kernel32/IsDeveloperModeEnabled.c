/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for IsDeveloperModeEnabled
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

typedef struct _SAVED_VALUE
{
    HKEY Key;
    LPCWSTR Path;
    DWORD Disposition;
    BOOL Existed;
    DWORD Value;
} SAVED_VALUE;

static const WCHAR ValueName[] = L"AllowDevelopmentWithoutDevLicense";

static BOOL OpenValue(SAVED_VALUE *Saved, LPCWSTR Path)
{
    DWORD Size = sizeof(Saved->Value), Type;

    Saved->Path = Path;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, Path, 0, NULL, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, NULL, &Saved->Key,
                        &Saved->Disposition) != ERROR_SUCCESS)
    {
        return FALSE;
    }
    Saved->Existed = RegQueryValueExW(Saved->Key, ValueName, NULL, &Type, (BYTE *)&Saved->Value, &Size) == ERROR_SUCCESS &&
                     Type == REG_DWORD;
    return TRUE;
}

static void PutValue(const SAVED_VALUE *Saved, int Value)
{
    const DWORD Number = (DWORD)Value;

    if (Value < 0)
        RegDeleteValueW(Saved->Key, ValueName);
    else
        RegSetValueExW(Saved->Key, ValueName, 0, REG_DWORD, (const BYTE *)&Number, sizeof(Number));
}

static void CloseValue(const SAVED_VALUE *Saved)
{
    PutValue(Saved, Saved->Existed ? (int)Saved->Value : -1);
    RegCloseKey(Saved->Key);
    if (Saved->Disposition == REG_CREATED_NEW_KEY)
        RegDeleteKeyW(HKEY_LOCAL_MACHINE, Saved->Path);
}

START_TEST(IsDeveloperModeEnabled)
{
    HRESULT (WINAPI *pIsDeveloperModeEnabled)(BOOL *);
    SAVED_VALUE Setting, Policy;
    int SettingValue, PolicyValue;
    HRESULT Result;
    BOOL Enabled;

    pIsDeveloperModeEnabled = (void *)GetProcAddress(GetModuleHandleW(L"kernelbase.dll"), "IsDeveloperModeEnabled");
    ok(pIsDeveloperModeEnabled != NULL, "IsDeveloperModeEnabled is missing\n");
    if (!pIsDeveloperModeEnabled)
        return;

    Enabled = 77;
    ok_hex(pIsDeveloperModeEnabled(&Enabled), S_OK);
    ok(Enabled == TRUE || Enabled == FALSE, "the answer is %d\n", Enabled);

    if (!OpenValue(&Setting, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\AppModelUnlock"))
    {
        skip("The setting cannot be changed\n");
        return;
    }
    if (!OpenValue(&Policy, L"SOFTWARE\\Policies\\Microsoft\\Windows\\Appx"))
    {
        CloseValue(&Setting);
        skip("The policy cannot be changed\n");
        return;
    }

    for (SettingValue = 0; SettingValue <= 2; SettingValue++)
    {
        for (PolicyValue = 0; PolicyValue <= 3; PolicyValue++)
        {
            const BOOL Expected = PolicyValue == 1 || (PolicyValue >= 2 && SettingValue == 1);

            PutValue(&Setting, SettingValue);
            PutValue(&Policy, PolicyValue);
            Enabled = 77;
            Result = pIsDeveloperModeEnabled(&Enabled);
            ok(Result == S_OK && Enabled == Expected, "setting %d, policy %d: 0x%08lx, %d\n", SettingValue, PolicyValue,
               Result, Enabled);
        }
    }
    CloseValue(&Policy);
    CloseValue(&Setting);
}
