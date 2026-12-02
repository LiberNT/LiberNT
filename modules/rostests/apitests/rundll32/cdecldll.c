/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A rundll32 entry point that leaves its arguments on the stack
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <windef.h>
#include <winbase.h>
#include <winreg.h>

#define TEST_KEY L"Software\\LiberNT Tests\\rundll32"

static VOID
SetTestValue(
    _In_ PCWSTR Name,
    _In_ DWORD Data)
{
    HKEY Key;

    if (RegCreateKeyExW(HKEY_CURRENT_USER, TEST_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &Key, NULL) != ERROR_SUCCESS)
        return;
    RegSetValueExW(Key, Name, 0, REG_DWORD, (const BYTE *)&Data, sizeof(Data));
    RegCloseKey(Key);
}

VOID
__cdecl
CdeclEntryW(
    _In_ HWND Window,
    _In_ HINSTANCE Instance,
    _In_ PWSTR CommandLine,
    _In_ INT Show)
{
    SetTestValue(L"Cdecl", 1);
}

BOOL
WINAPI
DllMain(
    _In_ HINSTANCE Instance,
    _In_ DWORD Reason,
    _In_ PVOID Reserved)
{
    if (Reason == DLL_PROCESS_DETACH)
        SetTestValue(L"Detach", Reserved ? 2 : 1);
    return TRUE;
}
