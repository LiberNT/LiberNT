/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which module COM takes from the server value of an in-process class
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS

#include <windows.h>
#include <objbase.h>
#include <stdio.h>
#include <wine/test.h>

#define TEXT_OF(Text) Text, sizeof(Text)
#define NO_CLASS CLASS_E_CLASSNOTAVAILABLE
#define NO_MODULE HRESULT_FROM_WIN32(ERROR_MOD_NOT_FOUND)

static const struct
{
    PCSTR Name;
    DWORD Type;
    PCWSTR Value;
    DWORD Size;
    HRESULT Expected;
} ServerValues[] =
{
    { "no value", REG_SZ, NULL, 0, REGDB_E_CLASSNOTREG },
    { "empty", REG_SZ, TEXT_OF(L""), REGDB_E_CLASSNOTREG },
    { "size 0", REG_SZ, L"", 0, REGDB_E_CLASSNOTREG },
    { "empty to expand", REG_EXPAND_SZ, TEXT_OF(L""), REGDB_E_CLASSNOTREG },
    { "blanks", REG_SZ, TEXT_OF(L"   "), REGDB_E_CLASSNOTREG },
    { "empty quotes", REG_SZ, TEXT_OF(L"\"\""), REGDB_E_CLASSNOTREG },
    { "number", REG_DWORD, L"ab", 4, REGDB_E_CLASSNOTREG },
    { "binary", REG_BINARY, TEXT_OF(L"oleaut32.dll"), REGDB_E_CLASSNOTREG },
    { "several strings", REG_MULTI_SZ, TEXT_OF(L"oleaut32.dll\0"), REGDB_E_CLASSNOTREG },
    { "name", REG_SZ, TEXT_OF(L"oleaut32.dll"), NO_CLASS },
    { "without its end", REG_SZ, L"oleaut32.dll", 12 * sizeof(WCHAR), NO_CLASS },
    { "to expand", REG_EXPAND_SZ, TEXT_OF(L"%SystemRoot%\\System32\\oleaut32.dll"), NO_CLASS },
    { "quoted, to expand", REG_EXPAND_SZ, TEXT_OF(L"\"%SystemRoot%\\System32\\oleaut32.dll\""), NO_CLASS },
    { "variable that stays", REG_SZ, TEXT_OF(L"%SystemRoot%\\System32\\oleaut32.dll"), NO_MODULE },
    { "quoted", REG_SZ, TEXT_OF(L"\"oleaut32.dll\""), NO_CLASS },
    { "blanks around", REG_SZ, TEXT_OF(L"  oleaut32.dll "), NO_CLASS },
    { "blanks around quotes", REG_SZ, TEXT_OF(L" \"oleaut32.dll\"  "), NO_CLASS },
    { "open quote", REG_SZ, TEXT_OF(L"\"oleaut32.dll"), NO_CLASS },
    { "closing quote", REG_SZ, TEXT_OF(L"oleaut32.dll\""), NO_MODULE },
    { "text after the quotes", REG_SZ, TEXT_OF(L"\"oleaut32.dll\" -x"), NO_MODULE },
    { "text before the quotes", REG_SZ, TEXT_OF(L"x\"oleaut32.dll\""), NO_MODULE },
};

/* Every case has a class of its own, because COM remembers what it found for a class */
static void
CheckValue(PCSTR Name, DWORD Type, PCWSTR Value, DWORD Size, HRESULT Expected)
{
    WCHAR Key[128], Text[39];
    IUnknown *Object;
    HKEY ServerKey;
    LSTATUS Status;
    CLSID Class;
    HRESULT hr;

    hr = CoCreateGuid(&Class);
    ok(hr == S_OK, "CoCreateGuid returned 0x%lx\n", hr);
    StringFromGUID2(&Class, Text, ARRAYSIZE(Text));
    lstrcpyW(Key, L"Software\\Classes\\CLSID\\");
    lstrcatW(Key, Text);
    lstrcatW(Key, L"\\InprocServer32");

    Status = RegCreateKeyExW(HKEY_LOCAL_MACHINE, Key, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &ServerKey, NULL);
    ok(Status == ERROR_SUCCESS, "%s: RegCreateKeyExW returned %ld\n", Name, Status);
    if (Status == ERROR_SUCCESS)
    {
        if (Value)
            Status = RegSetValueExW(ServerKey, NULL, 0, Type, (const BYTE *)Value, Size);
        ok(Status == ERROR_SUCCESS, "%s: RegSetValueExW returned %ld\n", Name, Status);
        RegCloseKey(ServerKey);

        Object = (IUnknown *)0xdeadbeef;
        hr = CoCreateInstance(&Class, NULL, CLSCTX_INPROC_SERVER, &IID_IUnknown, (void **)&Object);
        ok(hr == Expected, "%s: CoCreateInstance returned 0x%lx\n", Name, hr);
        ok(Object == NULL, "%s: got object %p\n", Name, Object);
        hr = CoGetClassObject(&Class, CLSCTX_INPROC_SERVER, NULL, &IID_IUnknown, (void **)&Object);
        ok(hr == Expected, "%s: CoGetClassObject returned 0x%lx\n", Name, hr);
    }

    Key[lstrlenW(Key) - lstrlenW(L"\\InprocServer32")] = UNICODE_NULL;
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, Key);
}

static void
CheckLength(UINT Length)
{
    WCHAR Path[1001];
    char Name[40];
    UINT i;

    for (i = 0; i < Length; i++)
        Path[i] = L'q';
    Path[Length] = UNICODE_NULL;
    sprintf(Name, "missing name of %u", Length);
    CheckValue(Name, REG_SZ, Path, (Length + 1) * sizeof(WCHAR), NO_MODULE);

    GetSystemDirectoryW(Path, MAX_PATH);
    lstrcatW(Path, L"\\");
    while (lstrlenW(Path) + lstrlenW(L"oleaut32.dll") < Length)
        lstrcatW(Path, L".\\");
    lstrcatW(Path, L"oleaut32.dll");
    sprintf(Name, "existing path of %u", (UINT)lstrlenW(Path));
    CheckValue(Name, REG_SZ, Path, (lstrlenW(Path) + 1) * sizeof(WCHAR), NO_CLASS);
}

/* A class without a threading model is asked in this thread first and then in a thread of COM */
START_TEST(ClassServerPath)
{
    static const DWORD Apartments[] = { COINIT_APARTMENTTHREADED, COINIT_MULTITHREADED };
    static const UINT Lengths[] = { 250, 258, 260, 300, 990 };
    HRESULT hr;
    UINT i, k;

    for (k = 0; k < ARRAYSIZE(Apartments); k++)
    {
        hr = CoInitializeEx(NULL, Apartments[k]);
        ok(hr == S_OK, "CoInitializeEx returned 0x%lx\n", hr);
        if (FAILED(hr))
            continue;
        for (i = 0; i < ARRAYSIZE(ServerValues); i++)
            CheckValue(ServerValues[i].Name, ServerValues[i].Type, ServerValues[i].Value, ServerValues[i].Size, ServerValues[i].Expected);
        for (i = 0; i < ARRAYSIZE(Lengths); i++)
            CheckLength(Lengths[i]);
        CoUninitialize();
    }
}
