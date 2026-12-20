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

static WCHAR TestKey[96];
static WCHAR TestSubKey[128];
static WCHAR RootValue[96];

static HRESULT RegDeleteName(IWshShell3 *pShell, PCWSTR Name)
{
    BSTR Text;
    HRESULT hr;

    Text = SysAllocString(Name);
    hr = IWshShell3_RegDelete(pShell, Text);
    SysFreeString(Text);
    return hr;
}

static HRESULT RegDeletePath(IWshShell3 *pShell, PCWSTR Root, PCWSTR SubKey, PCWSTR Rest)
{
    WCHAR Name[256];

    _snwprintf(Name, ARRAYSIZE(Name), L"%ls\\%ls%ls", Root, SubKey, Rest);
    Name[ARRAYSIZE(Name) - 1] = 0;
    return RegDeleteName(pShell, Name);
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

static BOOL MakeTestNames(void)
{
    WCHAR Guid[40];
    GUID Id;

    if (FAILED(CoCreateGuid(&Id)) || !StringFromGUID2(&Id, Guid, ARRAYSIZE(Guid)))
        return FALSE;
    _snwprintf(TestKey, ARRAYSIZE(TestKey), L"Software\\LiberNTWshRegDelete%ls", Guid);
    _snwprintf(TestSubKey, ARRAYSIZE(TestSubKey), L"%ls\\Sub", TestKey);
    _snwprintf(RootValue, ARRAYSIZE(RootValue), L"LiberNTWshRegDelete%ls", Guid);
    TestKey[ARRAYSIZE(TestKey) - 1] = 0;
    TestSubKey[ARRAYSIZE(TestSubKey) - 1] = 0;
    RootValue[ARRAYSIZE(RootValue) - 1] = 0;
    return TRUE;
}

static BOOL CreateTestKey(PCWSTR SubKey)
{
    DWORD Data = 1, Disposition = 0;
    HKEY hKey;
    LSTATUS Error;

    Error = RegCreateKeyExW(HKEY_CURRENT_USER, SubKey, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &hKey, &Disposition);
    ok(Error == ERROR_SUCCESS, "RegCreateKeyExW(%ls) failed with %ld\n", SubKey, Error);
    if (Error != ERROR_SUCCESS)
        return FALSE;
    ok(Disposition == REG_CREATED_NEW_KEY, "%ls already existed\n", SubKey);
    if (Disposition != REG_CREATED_NEW_KEY)
    {
        RegCloseKey(hKey);
        return FALSE;
    }
    ok(RegSetValueExW(hKey, L"Val", 0, REG_DWORD, (const BYTE *)&Data, sizeof(Data)) == ERROR_SUCCESS, "Cannot write Val\n");
    ok(RegSetValueExW(hKey, L"Other", 0, REG_DWORD, (const BYTE *)&Data, sizeof(Data)) == ERROR_SUCCESS, "Cannot write Other\n");
    ok(RegSetValueExW(hKey, NULL, 0, REG_DWORD, (const BYTE *)&Data, sizeof(Data)) == ERROR_SUCCESS, "Cannot write the default value\n");
    RegCloseKey(hKey);
    return TRUE;
}

static void CheckDelete(IWshShell3 *pShell, PCWSTR SubKey, PCWSTR Rest, HRESULT Expected, int Line)
{
    HRESULT hr;

    hr = RegDeletePath(pShell, L"HKCU", SubKey, Rest);
    ok_(__FILE__, Line)(hr == Expected, "RegDelete(HKCU\\%ls%ls) returned 0x%08lx instead of 0x%08lx\n", SubKey, Rest, hr, Expected);
}

static LSTATUS CreateTestValue(HKEY Key, PCWSTR Name, DWORD Data)
{
    LSTATUS Error;

    Error = RegQueryValueExW(Key, Name, NULL, NULL, NULL, NULL);
    if (Error == ERROR_SUCCESS)
        return ERROR_ALREADY_EXISTS;
    if (Error != ERROR_FILE_NOT_FOUND)
        return Error;
    return RegSetKeyValueW(Key, NULL, Name, REG_DWORD, &Data, sizeof(Data));
}

static LSTATUS RemoveTestKeys(BOOL CreatedSubKey)
{
    LSTATUS Error;

    if (CreatedSubKey)
    {
        Error = RegDeleteKeyW(HKEY_CURRENT_USER, TestSubKey);
        if (Error != ERROR_SUCCESS && Error != ERROR_FILE_NOT_FOUND)
            return Error;
    }
    return RegDeleteKeyW(HKEY_CURRENT_USER, TestKey);
}

static void TestOwnership(void)
{
    DWORD Data = 0, Size = sizeof(Data);
    HKEY WriteOnly;
    LSTATUS Error;

    ok_long(RemoveTestKeys(FALSE), ERROR_ACCESS_DENIED);
    ok(KeyExists(TestSubKey), "Cleanup removed a child it did not create\n");

    Error = RegOpenKeyExW(HKEY_CURRENT_USER, TestKey, 0, KEY_SET_VALUE, &WriteOnly);
    ok_long(Error, ERROR_SUCCESS);
    if (Error != ERROR_SUCCESS)
        return;
    ok_long(CreateTestValue(WriteOnly, L"Other", 2), ERROR_ACCESS_DENIED);
    RegCloseKey(WriteOnly);

    Error = RegGetValueW(HKEY_CURRENT_USER, TestKey, L"Other", RRF_RT_REG_DWORD, NULL, &Data, &Size);
    ok_long(Error, ERROR_SUCCESS);
    ok_hex(Data, 1);
}

static void TestRootValue(IWshShell3 *pShell)
{
    LSTATUS Error;

    Error = CreateTestValue(HKEY_CURRENT_USER, RootValue, 1);
    ok_long(Error, ERROR_SUCCESS);
    if (Error != ERROR_SUCCESS)
        return;
    ok_long(CreateTestValue(HKEY_CURRENT_USER, RootValue, 2), ERROR_ALREADY_EXISTS);
    CheckDelete(pShell, RootValue, L"", S_OK, __LINE__);
    Error = RegQueryValueExW(HKEY_CURRENT_USER, RootValue, NULL, NULL, NULL, NULL);
    ok_long(Error, ERROR_FILE_NOT_FOUND);
    if (Error == ERROR_SUCCESS)
        ok_long(RegDeleteKeyValueW(HKEY_CURRENT_USER, NULL, RootValue), ERROR_SUCCESS);
}

static void TestKeys(IWshShell3 *pShell)
{
    HRESULT hr;

    hr = RegDeletePath(pShell, L"HKCU", TestKey, L"\\Val");
    ok(hr == S_OK, "Deleting a value returned 0x%08lx\n", hr);
    ok(!ValueExists(TestKey, L"Val"), "The value is still there\n");
    ok(ValueExists(TestKey, L"Other"), "Another value of the key was deleted\n");

    CheckDelete(pShell, TestKey, L"\\Val", HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), __LINE__);
    CheckDelete(pShell, TestKey, L"\\Missing\\", HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), __LINE__);
    CheckDelete(pShell, TestKey, L"\\", E_ACCESSDENIED, __LINE__);
    ok(KeyExists(TestKey), "The key with a subkey was deleted\n");
    ok(KeyExists(TestSubKey), "The subkey was deleted\n");
    ok(ValueExists(TestKey, L"Other"), "A value of the key with a subkey was deleted\n");
    CheckDelete(pShell, TestKey, L"\\Sub", HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), __LINE__);
    ok(KeyExists(TestSubKey), "A name without a trailing backslash deleted the subkey\n");

    hr = RegDeletePath(pShell, L"HKEY_CURRENT_USER", TestSubKey, L"\\");
    ok(hr == S_OK, "Deleting a key without subkeys returned 0x%08lx\n", hr);
    ok(!KeyExists(TestSubKey), "The subkey is still there\n");
    ok(KeyExists(TestKey), "The parent key was deleted\n");

    hr = RegDeletePath(pShell, L"HKCU", TestKey, L"\\");
    ok(hr == S_OK, "Deleting the key returned 0x%08lx\n", hr);
    ok(!KeyExists(TestKey), "The key is still there\n");

    CheckDelete(pShell, TestKey, L"\\", HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), __LINE__);
    hr = RegDeletePath(pShell, L"BOGUS", TestKey, L"\\Val");
    ok(hr == HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND), "RegDelete(BOGUS\\%ls\\Val) returned 0x%08lx\n", TestKey, hr);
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
    if (!MakeTestNames())
    {
        skip("Cannot make the test names\n");
        IWshShell3_Release(pShell);
        CoUninitialize();
        return;
    }

    if (CreateTestKey(TestKey))
    {
        BOOL CreatedSubKey = CreateTestKey(TestSubKey);

        if (CreatedSubKey)
        {
            TestOwnership();
            TestKeys(pShell);
        }
        if (KeyExists(TestKey))
            ok_long(RemoveTestKeys(CreatedSubKey), ERROR_SUCCESS);
    }
    TestRootValue(pShell);

    IWshShell3_Release(pShell);
    CoUninitialize();
}
