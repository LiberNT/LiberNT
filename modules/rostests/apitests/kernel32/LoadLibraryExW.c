/*
 * Copyright 2017 Giannis Adamopoulos
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include "precomp.h"

HANDLE _CreateActCtxFromFile(LPCWSTR FileName, int line);
VOID _ActivateCtx(HANDLE h, ULONG_PTR *cookie, int line);
VOID _DeactivateCtx(ULONG_PTR cookie, int line);

typedef DWORD (WINAPI *LPGETVERSION)();

VOID _TestVesion(HANDLE dll, DWORD ExpectedVersion, int line)
{
    LPGETVERSION proc = (LPGETVERSION)GetProcAddress(dll, "GetVersion");
    DWORD version;

    ok_(__FILE__, line)(proc != NULL, "GetVersion is not exported by %p\n", dll);
    if (!proc)
        return;

    version = proc();
    ok_(__FILE__, line)(version == ExpectedVersion, "Got version %lu, expected %lu\n", version, ExpectedVersion);
}

VOID TestDllRedirection()
{
    HANDLE dll1, dll2, dll3, h;
    ULONG_PTR cookie;
    WCHAR path[MAX_PATH];

    /* Try to load the libraries without sxs */
    dll1 = LoadLibraryExW(L"kernel32test_versioned.dll",0 , 0);
    ok (dll1 != NULL, "LoadLibraryExW failed\n");
    dll2 = LoadLibraryExW(L"testdata\\kernel32test_versioned.dll",0 , 0);
    ok (dll2 != NULL, "LoadLibraryExW failed\n");

    ok (dll1 != dll2, "\n");
    _TestVesion(dll1, 1, __LINE__);
    _TestVesion(dll2, 2, __LINE__);

    FreeLibrary(dll1);
    FreeLibrary(dll2);

    dll1 = LoadLibraryExW(L"kernel32test_versioned.dll",0 , 0);
    ok (dll1 != NULL, "LoadLibraryExW failed\n");

    /* redir2dep.manifest defines an assembly with nothing but a dependency on redirtest2 assembly */
    /* redirtest2.manifest defines an assembly that contains kernel32test_versioned.dll */
    /* In win10 it is enought to load and activate redirtest2 */
    /* In win2k3 however the only way to trigger the redirection is to load and activate redir2dep */
    h = _CreateActCtxFromFile(L"testdata\\redir2dep.manifest", __LINE__);
    _ActivateCtx(h, &cookie, __LINE__);
    dll2 = LoadLibraryExW(L"kernel32test_versioned.dll",0 , 0);
    _DeactivateCtx(cookie, __LINE__);
    ok (dll2 != NULL, "LoadLibraryExW failed\n");

    ok (dll1 != dll2, "\n");
    _TestVesion(dll1, 1, __LINE__);
    _TestVesion(dll2, 2, __LINE__);

    FreeLibrary(dll1);
    FreeLibrary(dll2);

    dll1 = LoadLibraryExW(L"comctl32.dll",0 ,0);
    ok (dll1 != NULL, "LoadLibraryExW failed\n");

    h = _CreateActCtxFromFile(L"comctl32dep.manifest", __LINE__);
    _ActivateCtx(h, &cookie, __LINE__);
    dll2 = LoadLibraryExW(L"comctl32.dll",0 , 0);
    _DeactivateCtx(cookie, __LINE__);
    ok (dll2 != NULL, "LoadLibraryExW failed\n");

    ok (dll1 != dll2, "\n");

    GetSystemDirectoryW(path, MAX_PATH);
    wcscat(path, L"\\comctl32.dll");
    _ActivateCtx(h, &cookie, __LINE__);
    dll3 = LoadLibraryExW(path, 0, 0);
    _DeactivateCtx(cookie, __LINE__);
    ok(dll3 == dll1, "Expected %p for %S, got %p\n", dll1, path, dll3);
}

static VOID TestRenamedModulePath(VOID)
{
    WCHAR SystemDir[MAX_PATH], TempDir[MAX_PATH], Source[MAX_PATH], Original[MAX_PATH], Moved[MAX_PATH];
    HMODULE Module, Found;

    GetSystemDirectoryW(SystemDir, ARRAYSIZE(SystemDir));
    GetTempPathW(ARRAYSIZE(TempDir), TempDir);
    StringCchPrintfW(Source, ARRAYSIZE(Source), L"%s\\version.dll", SystemDir);
    StringCchPrintfW(Original, ARRAYSIZE(Original), L"%sldrrename_test.dll", TempDir);
    StringCchPrintfW(Moved, ARRAYSIZE(Moved), L"%sldrrename_moved.dll", TempDir);
    DeleteFileW(Original);
    DeleteFileW(Moved);

    if (!CopyFileW(Source, Original, FALSE))
    {
        skip("CopyFileW failed with error %lu\n", GetLastError());
        return;
    }

    Module = LoadLibraryW(Original);
    ok(Module != NULL, "LoadLibraryW failed with error %lu\n", GetLastError());
    if (!Module)
    {
        DeleteFileW(Original);
        return;
    }
    ok(GetModuleHandleW(Original) == Module, "GetModuleHandleW did not find the module by its path\n");

    if (!MoveFileW(Original, Moved))
    {
        skip("MoveFileW failed with error %lu\n", GetLastError());
        FreeLibrary(Module);
        DeleteFileW(Original);
        return;
    }
    ok(GetFileAttributesW(Original) == INVALID_FILE_ATTRIBUTES, "The original file still exists\n");

    SetLastError(0xdeadbeef);
    Found = GetModuleHandleW(Original);
    ok(Found == Module, "GetModuleHandleW returned %p, expected %p, error %lu\n", Found, Module, GetLastError());

    SetLastError(0xdeadbeef);
    Found = LoadLibraryW(Original);
    ok(Found == Module, "LoadLibraryW returned %p, expected %p, error %lu\n", Found, Module, GetLastError());
    if (Found)
        FreeLibrary(Found);

    ok(GetModuleHandleW(Moved) == Module, "GetModuleHandleW did not find the module by its new path\n");

    FreeLibrary(Module);
    ok(GetModuleHandleW(Original) == NULL, "The module is still loaded\n");
    DeleteFileW(Moved);
}

static VOID TestLongPathModule(VOID)
{
    static const WCHAR Part[] = L"0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF"
                                L"0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF"
                                L"0123456789ABCDEF0123456789ABCDEF";
    WCHAR SystemDir[MAX_PATH], TempDir[MAX_PATH], Source[MAX_PATH], Outer[512], Inner[512], Target[600], Name[600];
    HMODULE Module;
    DWORD Length;

    GetSystemDirectoryW(SystemDir, ARRAYSIZE(SystemDir));
    GetTempPathW(ARRAYSIZE(TempDir), TempDir);
    StringCchPrintfW(Source, ARRAYSIZE(Source), L"%s\\version.dll", SystemDir);
    StringCchPrintfW(Outer, ARRAYSIZE(Outer), L"\\\\?\\%s%s", TempDir, Part);
    StringCchPrintfW(Inner, ARRAYSIZE(Inner), L"%s\\%s", Outer, Part);
    StringCchPrintfW(Target, ARRAYSIZE(Target), L"%s\\ldrlong.dll", Inner);
    ok(wcslen(Target) > MAX_PATH, "path of %Iu characters is not long\n", wcslen(Target));
    CreateDirectoryW(Outer, NULL);
    CreateDirectoryW(Inner, NULL);
    if (!CopyFileW(Source, Target, FALSE))
    {
        skip("CopyFileW failed with error %lu\n", GetLastError());
        RemoveDirectoryW(Inner);
        RemoveDirectoryW(Outer);
        return;
    }

    SetLastError(0xdeadbeef);
    Module = LoadLibraryW(Target);
    ok(Module != NULL, "LoadLibraryW failed with error %lu\n", GetLastError());
    if (Module)
    {
        SetLastError(0xdeadbeef);
        Length = GetModuleFileNameW(Module, Name, ARRAYSIZE(Name));
        ok(Length > MAX_PATH && Length < ARRAYSIZE(Name), "GetModuleFileNameW returned %lu, error %lu\n", Length,
           GetLastError());
        ok(Length >= wcslen(L"\\ldrlong.dll") && !_wcsicmp(Name + Length - wcslen(L"\\ldrlong.dll"), L"\\ldrlong.dll"),
           "module name %ls\n", Name);

        SetLastError(0xdeadbeef);
        Length = GetModuleFileNameW(Module, Name, MAX_PATH);
        ok_long(Length, MAX_PATH);
        ok_long(GetLastError(), ERROR_INSUFFICIENT_BUFFER);
        FreeLibrary(Module);
    }

    DeleteFileW(Target);
    RemoveDirectoryW(Inner);
    RemoveDirectoryW(Outer);
}

START_TEST(LoadLibraryExW)
{
    TestRenamedModulePath();
    TestLongPathModule();
    TestDllRedirection();
}
