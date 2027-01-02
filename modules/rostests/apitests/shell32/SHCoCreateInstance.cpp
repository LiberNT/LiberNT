/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test what SHCoCreateInstance answers for a class that cannot be created
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelltest.h"
#include <strsafe.h>
#include <shellutils.h>

#define CLASSES L"Software\\Classes\\CLSID\\"

typedef struct FAILED_CLASS
{
    PCSTR Name;
    PCWSTR SubKey;
    PCWSTR Server;
    BOOL WithoutCom;
    HRESULT Expected;
} FAILED_CLASS;

static const FAILED_CLASS Cases[] =
{
    { "not registered", NULL, NULL, FALSE, REGDB_E_CLASSNOTREG },
    { "no server", L"", L"Test", FALSE, REGDB_E_CLASSNOTREG },
    { "empty server", L"\\InprocServer32", L"", FALSE, REGDB_E_CLASSNOTREG },
    { "missing server", L"\\InprocServer32", L"C:\\none\\none.dll", FALSE, HRESULT_FROM_WIN32(ERROR_MOD_NOT_FOUND) },
    { "server without the class", L"\\InprocServer32", L"oleaut32.dll", FALSE, CLASS_E_CLASSNOTAVAILABLE },
    { "other process", L"\\LocalServer32", L"C:\\none\\none.exe", FALSE, REGDB_E_CLASSNOTREG },
    { "without COM, missing server", L"\\InprocServer32", L"C:\\none\\none.dll", TRUE, HRESULT_FROM_WIN32(ERROR_MOD_NOT_FOUND) },
    { "without COM, no class object", L"\\InprocServer32", L"kernel32.dll", TRUE, CO_E_ERRORINDLL },
    { "without COM, empty server", L"\\InprocServer32", L"", TRUE, REGDB_E_CLASSNOTREG },
};

/* The shell gives the answer of COM, also for a class that it loads by itself */
static void TestClass(UINT Index, const FAILED_CLASS *Case)
{
    WCHAR Text[39], Key[200];
    IUnknown *Object;
    CLSID Class;
    HRESULT hr;

    StringCchPrintfW(Text, _countof(Text), L"{6E2B6D27-6A1C-4B5F-8B0E-5B1D3C1F7B%02X}", Index);
    CLSIDFromString(Text, &Class);
    if (Case->SubKey)
    {
        StringCchPrintfW(Key, _countof(Key), CLASSES L"%s%s", Text, Case->SubKey);
        RegSetKeyValueW(HKEY_LOCAL_MACHINE, Key, NULL, REG_SZ, Case->Server, (DWORD)(wcslen(Case->Server) + 1) * sizeof(WCHAR));
        if (Case->WithoutCom)
            RegSetKeyValueW(HKEY_LOCAL_MACHINE, Key, L"LoadWithoutCOM", REG_SZ, L"", sizeof(WCHAR));
    }

    Object = (IUnknown *)(ULONG_PTR)1;
    hr = SHCoCreateInstance(NULL, &Class, NULL, IID_PPV_ARG(IUnknown, &Object));
    ok(hr == Case->Expected, "%s: %lx\n", Case->Name, hr);
    ok(!Object, "%s: pointer %p\n", Case->Name, Object);
    hr = SHCoCreateInstance(Text, NULL, NULL, IID_PPV_ARG(IUnknown, &Object));
    ok(hr == Case->Expected, "%s, by text: %lx\n", Case->Name, hr);
    hr = CoCreateInstance(Class, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IUnknown, &Object));
    ok(hr == Case->Expected, "%s, by COM: %lx\n", Case->Name, hr);

    StringCchPrintfW(Key, _countof(Key), CLASSES L"%s", Text);
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, Key);
}

/* The shell has room for a path of 259 characters, COM has no such limit */
static void TestLongServer(UINT Length, HRESULT Expected)
{
    WCHAR Text[39], Key[200], Server[1001];
    IUnknown *Object;
    CLSID Class;
    HRESULT hr;

    for (UINT i = 0; i < Length; i++)
        Server[i] = L'q';
    Server[Length] = UNICODE_NULL;
    CoCreateGuid(&Class);
    StringFromGUID2(Class, Text, _countof(Text));
    StringCchPrintfW(Key, _countof(Key), CLASSES L"%s\\InprocServer32", Text);
    RegSetKeyValueW(HKEY_LOCAL_MACHINE, Key, NULL, REG_SZ, Server, (Length + 1) * sizeof(WCHAR));
    hr = SHCoCreateInstance(NULL, &Class, NULL, IID_PPV_ARG(IUnknown, &Object));
    ok(hr == Expected, "%u characters: %lx\n", Length, hr);
    hr = CoCreateInstance(Class, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IUnknown, &Object));
    ok(hr == HRESULT_FROM_WIN32(ERROR_MOD_NOT_FOUND), "%u characters, by COM: %lx\n", Length, hr);
    StringCchPrintfW(Key, _countof(Key), CLASSES L"%s", Text);
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, Key);
}

START_TEST(SHCoCreateInstance)
{
    ok_hr(CoInitialize(NULL), S_OK);
    for (UINT i = 0; i < _countof(Cases); i++)
        TestClass(i, &Cases[i]);
    TestLongServer(259, HRESULT_FROM_WIN32(ERROR_MOD_NOT_FOUND));
    TestLongServer(260, HRESULT_FROM_WIN32(ERROR_MORE_DATA));
    TestLongServer(1000, HRESULT_FROM_WIN32(ERROR_MORE_DATA));
    CoUninitialize();
}
