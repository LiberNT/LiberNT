/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Registry values and keys deleted with WshShell.RegDelete
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <ole2.h>
#include "wshom.h"

#define TEST_KEY L"Software\\LiberNTWshRegDelete"

static HRESULT RegDeleteName(IWshShell3 *pShell, PCWSTR Name)
{
    BSTR Text;
    HRESULT hr;

    Text = SysAllocString(Name);
    hr = IWshShell3_RegDelete(pShell, Text);
    SysFreeString(Text);
    return hr;
}

static BOOL KeyExists(PCWSTR SubKey)
{
    HKEY hKey;

    if (RegOpenKeyExW(HKEY_CURRENT_USER, SubKey, 0, KEY_READ, &hKey) != ERROR_SUCCESS)
        return FALSE;
    RegCloseKey(hKey);
    return TRUE;
}

static BOOL ValueExists(PCWSTR SubKey, PCWSTR Value)
{
    return RegGetValueW(HKEY_CURRENT_USER, SubKey, Value, RRF_RT_ANY, NULL, NULL, NULL) == ERROR_SUCCESS;
}

static void CreateTestKey(PCWSTR SubKey)
{
    DWORD Data = 1;
    HKEY hKey;
    LSTATUS Error;

    Error = RegCreateKeyExW(HKEY_CURRENT_USER, SubKey, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &hKey, NULL);
    ok(Error == ERROR_SUCCESS, "RegCreateKeyExW(%ls) failed with %ld\n", SubKey, Error);
    if (Error != ERROR_SUCCESS)
        return;
    RegSetValueExW(hKey, L"Val", 0, REG_DWORD, (const BYTE *)&Data, sizeof(Data));
    RegSetValueExW(hKey, L"Other", 0, REG_DWORD, (const BYTE *)&Data, sizeof(Data));
    RegSetValueExW(hKey, NULL, 0, REG_DWORD, (const BYTE *)&Data, sizeof(Data));
    RegCloseKey(hKey);
}

static void CheckDelete(IWshShell3 *pShell, PCWSTR Name, HRESULT Expected, int Line)
{
    HRESULT hr;

    hr = RegDeleteName(pShell, Name);
    ok_(__FILE__, Line)(hr == Expected, "RegDelete(%ls) returned 0x%08lx instead of 0x%08lx\n", Name, hr, Expected);
}

static void TestRootValue(IWshShell3 *pShell)
{
    DWORD Data = 1;
    LSTATUS Error;

    Error = RegSetKeyValueW(HKEY_CURRENT_USER, NULL, L"LiberNTWshRegDeleteValue", REG_DWORD, &Data, sizeof(Data));
    ok(Error == ERROR_SUCCESS, "RegSetKeyValueW failed with %ld\n", Error);
    CheckDelete(pShell, L"HKCU\\LiberNTWshRegDeleteValue", S_OK, __LINE__);
    ok(!ValueExists(NULL, L"LiberNTWshRegDeleteValue"), "The value of the root key is still there\n");
    RegDeleteKeyValueW(HKEY_CURRENT_USER, NULL, L"LiberNTWshRegDeleteValue");
}

START_TEST(WshShellRegDelete)
{
    IWshShell3 *pShell;
    HRESULT hr;

    hr = CoInitialize(NULL);
    ok(hr == S_OK, "CoInitialize returned 0x%08lx\n", hr);

    hr = CoCreateInstance(&CLSID_WshShell, NULL, CLSCTX_INPROC_SERVER, &IID_IWshShell3, (void **)&pShell);
    ok(hr == S_OK, "Creating WScript.Shell returned 0x%08lx\n", hr);
    if (FAILED(hr))
    {
        CoUninitialize();
        return;
    }

    RegDeleteTreeW(HKEY_CURRENT_USER, TEST_KEY);
    CreateTestKey(TEST_KEY);
    CreateTestKey(TEST_KEY L"\\Sub");

    hr = RegDeleteName(pShell, L"HKCU\\" TEST_KEY L"\\Val");
    ok(hr == S_OK, "Deleting a value returned 0x%08lx\n", hr);
    ok(!ValueExists(TEST_KEY, L"Val"), "The value is still there\n");
    ok(ValueExists(TEST_KEY, L"Other"), "Another value of the key was deleted\n");

    CheckDelete(pShell, L"HKCU\\" TEST_KEY L"\\Val", HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), __LINE__);
    CheckDelete(pShell, L"HKCU\\" TEST_KEY L"\\Missing\\", HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), __LINE__);
    CheckDelete(pShell, L"HKCU\\" TEST_KEY L"\\", E_ACCESSDENIED, __LINE__);
    ok(KeyExists(TEST_KEY), "The key with a subkey was deleted\n");
    ok(KeyExists(TEST_KEY L"\\Sub"), "The subkey was deleted\n");
    ok(ValueExists(TEST_KEY, L"Other"), "A value of the key with a subkey was deleted\n");
    CheckDelete(pShell, L"HKCU\\" TEST_KEY L"\\Sub", HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), __LINE__);
    ok(KeyExists(TEST_KEY L"\\Sub"), "A name without a trailing backslash deleted the subkey\n");

    hr = RegDeleteName(pShell, L"HKEY_CURRENT_USER\\" TEST_KEY L"\\Sub\\");
    ok(hr == S_OK, "Deleting a key without subkeys returned 0x%08lx\n", hr);
    ok(!KeyExists(TEST_KEY L"\\Sub"), "The subkey is still there\n");
    ok(KeyExists(TEST_KEY), "The parent key was deleted\n");

    hr = RegDeleteName(pShell, L"HKCU\\" TEST_KEY L"\\");
    ok(hr == S_OK, "Deleting the key returned 0x%08lx\n", hr);
    ok(!KeyExists(TEST_KEY), "The key is still there\n");

    CheckDelete(pShell, L"HKCU\\" TEST_KEY L"\\", HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), __LINE__);
    CheckDelete(pShell, L"BOGUS\\" TEST_KEY L"\\Val", HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND), __LINE__);
    TestRootValue(pShell);

    RegDeleteTreeW(HKEY_CURRENT_USER, TEST_KEY);
    IWshShell3_Release(pShell);
    CoUninitialize();
}
