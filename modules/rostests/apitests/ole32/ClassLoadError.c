/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the errors returned for an in-process class whose server cannot be loaded
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <windows.h>
#include <objbase.h>
#include <stdio.h>
#include <wine/test.h>

static const CLSID TestClass = { 0x7d2c1a5e, 0x3f60, 0x4b1d, { 0x9a, 0x11, 0x52, 0x7e, 0x08, 0xc4, 0x6b, 0x93 } };
static const WCHAR ClassKey[] = L"Software\\Classes\\CLSID\\{7D2C1A5E-3F60-4B1D-9A11-527E08C46B93}";

static void
CheckServer(const WCHAR *Path, HRESULT Expected)
{
    WCHAR Key[128];
    IUnknown *Object;
    HRESULT hr;
    LSTATUS Status;

    lstrcpyW(Key, ClassKey);
    lstrcatW(Key, L"\\InprocServer32");
    Status = RegSetKeyValueW(HKEY_LOCAL_MACHINE, Key, NULL, REG_SZ, Path, (lstrlenW(Path) + 1) * sizeof(WCHAR));
    ok(Status == ERROR_SUCCESS, "RegSetKeyValueW returned %ld\n", Status);
    Status = RegSetKeyValueW(HKEY_LOCAL_MACHINE, Key, L"ThreadingModel", REG_SZ, L"Both", sizeof(L"Both"));
    ok(Status == ERROR_SUCCESS, "RegSetKeyValueW returned %ld\n", Status);

    Object = (IUnknown *)0xdeadbeef;
    hr = CoGetClassObject(&TestClass, CLSCTX_INPROC_SERVER, NULL, &IID_IUnknown, (void **)&Object);
    ok(hr == Expected, "%s: CoGetClassObject returned 0x%lx\n", wine_dbgstr_w(Path), hr);
    ok(Object == NULL, "%s: got object %p\n", wine_dbgstr_w(Path), Object);

    Object = (IUnknown *)0xdeadbeef;
    hr = CoCreateInstance(&TestClass, NULL, CLSCTX_INPROC_SERVER, &IID_IUnknown, (void **)&Object);
    ok(hr == Expected, "%s: CoCreateInstance returned 0x%lx\n", wine_dbgstr_w(Path), hr);
    ok(Object == NULL, "%s: got object %p\n", wine_dbgstr_w(Path), Object);
}

START_TEST(ClassLoadError)
{
    WCHAR System[MAX_PATH], Path[MAX_PATH], Text[MAX_PATH];
    DWORD Written;
    HANDLE File;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(hr == S_OK, "CoInitializeEx returned 0x%lx\n", hr);

    GetSystemDirectoryW(System, ARRAYSIZE(System));

    lstrcpyW(Path, System);
    lstrcatW(Path, L"\\no_such_server.dll");
    CheckServer(Path, HRESULT_FROM_WIN32(ERROR_MOD_NOT_FOUND));
    CheckServer(L"no_such_server.dll", HRESULT_FROM_WIN32(ERROR_MOD_NOT_FOUND));

    GetTempPathW(ARRAYSIZE(Path), Path);
    GetTempFileNameW(Path, L"cls", 0, Text);
    File = CreateFileW(Text, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed with %lu\n", GetLastError());
    WriteFile(File, "not a library", 13, &Written, NULL);
    CloseHandle(File);
    CheckServer(Text, HRESULT_FROM_WIN32(ERROR_BAD_EXE_FORMAT));
    DeleteFileW(Text);

    lstrcpyW(Path, System);
    lstrcatW(Path, L"\\version.dll");
    CheckServer(Path, CO_E_ERRORINDLL);

    RegDeleteTreeW(HKEY_LOCAL_MACHINE, ClassKey);
    CoUninitialize();
}
