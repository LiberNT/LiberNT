/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the errors returned for an in-process class whose server cannot be loaded
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS

#include <windows.h>
#include <objbase.h>
#include <stdio.h>
#include <wine/test.h>

/* Every case has a class of its own, because COM remembers what it found for a class */
static void
CheckServer(const WCHAR *Path, HRESULT Expected)
{
    WCHAR Key[128], Name[39];
    IUnknown *Object;
    CLSID Class;
    HKEY ClassKey, ServerKey;
    DWORD Disposition;
    HRESULT hr;
    LSTATUS Status, ModelStatus;

    hr = CoCreateGuid(&Class);
    ok(hr == S_OK, "CoCreateGuid returned 0x%lx\n", hr);
    if (FAILED(hr))
        return;
    StringFromGUID2(&Class, Name, ARRAYSIZE(Name));
    lstrcpyW(Key, L"Software\\Classes\\CLSID\\");
    lstrcatW(Key, Name);

    Status = RegCreateKeyExW(HKEY_LOCAL_MACHINE, Key, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &ClassKey, &Disposition);
    ok(Status == ERROR_SUCCESS, "RegCreateKeyExW returned %ld\n", Status);
    if (Status != ERROR_SUCCESS)
        return;
    ok(Disposition == REG_CREATED_NEW_KEY, "The class %s exists\n", wine_dbgstr_w(Name));
    if (Disposition != REG_CREATED_NEW_KEY)
    {
        RegCloseKey(ClassKey);
        return;
    }

    Status = RegCreateKeyExW(ClassKey, L"InprocServer32", 0, NULL, 0, KEY_ALL_ACCESS, NULL, &ServerKey, NULL);
    ok(Status == ERROR_SUCCESS, "RegCreateKeyExW returned %ld\n", Status);
    if (Status == ERROR_SUCCESS)
    {
        Status = RegSetValueExW(ServerKey, NULL, 0, REG_SZ, (const BYTE *)Path, (lstrlenW(Path) + 1) * sizeof(WCHAR));
        ModelStatus = RegSetValueExW(ServerKey, L"ThreadingModel", 0, REG_SZ, (const BYTE *)L"Both", sizeof(L"Both"));
        RegCloseKey(ServerKey);
        ok(Status == ERROR_SUCCESS, "RegSetValueExW returned %ld\n", Status);
        ok(ModelStatus == ERROR_SUCCESS, "RegSetValueExW returned %ld\n", ModelStatus);

        if (Status == ERROR_SUCCESS && ModelStatus == ERROR_SUCCESS)
        {
            Object = (IUnknown *)0xdeadbeef;
            hr = CoGetClassObject(&Class, CLSCTX_INPROC_SERVER, NULL, &IID_IUnknown, (void **)&Object);
            ok(hr == Expected, "%s: CoGetClassObject returned 0x%lx\n", wine_dbgstr_w(Path), hr);
            ok(Object == NULL, "%s: got object %p\n", wine_dbgstr_w(Path), Object);
            if (SUCCEEDED(hr) && Object)
                IUnknown_Release(Object);

            Object = (IUnknown *)0xdeadbeef;
            hr = CoCreateInstance(&Class, NULL, CLSCTX_INPROC_SERVER, &IID_IUnknown, (void **)&Object);
            ok(hr == Expected, "%s: CoCreateInstance returned 0x%lx\n", wine_dbgstr_w(Path), hr);
            ok(Object == NULL, "%s: got object %p\n", wine_dbgstr_w(Path), Object);
            if (SUCCEEDED(hr) && Object)
                IUnknown_Release(Object);
        }
    }

    RegDeleteTreeW(ClassKey, NULL);
    RegCloseKey(ClassKey);
    Status = RegDeleteKeyW(HKEY_LOCAL_MACHINE, Key);
    ok(Status == ERROR_SUCCESS, "RegDeleteKeyW returned %ld\n", Status);
}

static BOOL
WriteTextFile(const WCHAR *Path)
{
    static const char Text[] = "not a library";
    DWORD Written = 0;
    HANDLE File;
    BOOL Ret;

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Ret = WriteFile(File, Text, sizeof(Text) - 1, &Written, NULL) && Written == sizeof(Text) - 1;
    CloseHandle(File);
    return Ret;
}

START_TEST(ClassLoadError)
{
    WCHAR Temp[MAX_PATH], Path[MAX_PATH];
    UINT Length;
    BOOL Ret;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(hr == S_OK, "CoInitializeEx returned 0x%lx\n", hr);
    if (FAILED(hr))
        return;

    Ret = GetTempPathW(ARRAYSIZE(Temp), Temp) && GetTempFileNameW(Temp, L"cls", 0, Path);
    ok(Ret, "No temporary file, error %lu\n", GetLastError());
    if (Ret)
    {
        Ret = WriteTextFile(Path);
        ok(Ret, "Could not write %s, error %lu\n", wine_dbgstr_w(Path), GetLastError());
        if (Ret)
            CheckServer(Path, HRESULT_FROM_WIN32(ERROR_BAD_EXE_FORMAT));

        /* The name was unique, so nothing answers to it once the file is gone */
        Ret = DeleteFileW(Path);
        ok(Ret, "Could not delete %s, error %lu\n", wine_dbgstr_w(Path), GetLastError());
        if (Ret)
        {
            CheckServer(Path, HRESULT_FROM_WIN32(ERROR_MOD_NOT_FOUND));
            CheckServer(wcsrchr(Path, L'\\') + 1, HRESULT_FROM_WIN32(ERROR_MOD_NOT_FOUND));
        }
    }

    Length = GetSystemDirectoryW(Path, ARRAYSIZE(Path));
    Ret = Length != 0 && Length + ARRAYSIZE(L"\\version.dll") <= ARRAYSIZE(Path);
    ok(Ret, "GetSystemDirectoryW returned %u\n", Length);
    if (Ret)
    {
        lstrcatW(Path, L"\\version.dll");
        CheckServer(Path, CO_E_ERRORINDLL);
    }

    CoUninitialize();
}
