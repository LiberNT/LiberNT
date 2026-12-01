/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests that an AppID without DllSurrogate does not start a surrogate for a class with no server
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#define COBJMACROS
#include <wine/test.h>
#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <objbase.h>
#include <tlhelp32.h>

static const WCHAR ClassKey[] = L"Software\\Classes\\CLSID\\{0E7C4B92-58D1-4A36-9F2B-71C3E08D5A64}";
static const WCHAR AppIdKey[] = L"Software\\Classes\\AppID\\{0E7C4B92-58D1-4A36-9F2B-71C3E08D5A65}";
static const WCHAR AppId[] = L"{0E7C4B92-58D1-4A36-9F2B-71C3E08D5A65}";
static const CLSID CLSID_NoSurrogate = { 0x0e7c4b92, 0x58d1, 0x4a36, { 0x9f, 0x2b, 0x71, 0xc3, 0xe0, 0x8d, 0x5a, 0x64 } };

static BOOL SetKeyValue(PCWSTR Path, PCWSTR Name, PCWSTR Value)
{
    HKEY Key;
    LONG Error;

    Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, Path, 0, NULL, 0, KEY_SET_VALUE, NULL, &Key, NULL);
    if (Error == ERROR_SUCCESS)
    {
        Error = RegSetValueExW(Key, Name, 0, REG_SZ, (const BYTE *)Value, (DWORD)((wcslen(Value) + 1) * sizeof(WCHAR)));
        RegCloseKey(Key);
    }
    ok(Error == ERROR_SUCCESS, "could not set %ls in %ls: %ld\n", Name ? Name : L"(default)", Path, Error);
    return Error == ERROR_SUCCESS;
}

static ULONG SurrogatesStartedSince(const FILETIME *Start)
{
    PROCESSENTRY32W Entry = { sizeof(Entry) };
    FILETIME Created, Exited, Kernel, User;
    HANDLE Snapshot, Process;
    ULONG Count = 0;

    Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (Snapshot == INVALID_HANDLE_VALUE)
        return (ULONG)-1;
    if (Process32FirstW(Snapshot, &Entry))
    {
        do
        {
            if (_wcsicmp(Entry.szExeFile, L"dllhost.exe"))
                continue;
            Process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, Entry.th32ProcessID);
            if (!Process)
                continue;
            if (GetProcessTimes(Process, &Created, &Exited, &Kernel, &User) && CompareFileTime(&Created, Start) >= 0)
                Count++;
            CloseHandle(Process);
        } while (Process32NextW(Snapshot, &Entry));
    }
    CloseHandle(Snapshot);
    return Count;
}

START_TEST(nosurrogate)
{
    IClassFactory *ClassFactory;
    FILETIME Start;
    HRESULT hr;

    RegDeleteTreeW(HKEY_LOCAL_MACHINE, ClassKey);
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, AppIdKey);
    if (!SetKeyValue(ClassKey, L"AppID", AppId) || !SetKeyValue(AppIdKey, NULL, L"LiberNT no surrogate test"))
    {
        skip("the test class could not be registered\n");
        goto Done;
    }

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    GetSystemTimeAsFileTime(&Start);
    ClassFactory = (IClassFactory *)(ULONG_PTR)0xdeadbeef;
    hr = CoGetClassObject(&CLSID_NoSurrogate, CLSCTX_LOCAL_SERVER, NULL, &IID_IClassFactory, (void **)&ClassFactory);
    ok(hr == REGDB_E_CLASSNOTREG, "CoGetClassObject for an AppID without DllSurrogate returned %#lx\n", hr);
    ok(ClassFactory == NULL, "ClassFactory is %p\n", ClassFactory);
    if (SUCCEEDED(hr) && ClassFactory)
        IClassFactory_Release(ClassFactory);
    ok(SurrogatesStartedSince(&Start) == 0, "%lu surrogate processes started for an AppID without DllSurrogate\n",
       SurrogatesStartedSince(&Start));
    CoUninitialize();

Done:
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, ClassKey);
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, AppIdKey);
}
