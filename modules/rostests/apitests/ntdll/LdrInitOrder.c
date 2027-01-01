/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a DLL loaded from a process attach has its pending imports initialized first
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <strsafe.h>

static const struct
{
    PCWSTR Name;
    UINT Id;
} s_Dlls[] =
{
    { L"ldrinit_a.dll", 106 },
    { L"ldrinit_x.dll", 107 },
    { L"ldrinit_b.dll", 108 },
    { L"ldrinit_c.dll", 109 },
    { L"ldrinit_exe.exe", 110 },
};

static WCHAR s_Dir[MAX_PATH];
static BOOL s_DirCreated;

static BOOL ExtractDll(PCWSTR Name, UINT Id)
{
    WCHAR Path[MAX_PATH];
    DWORD Written;
    HRSRC Resource;
    HGLOBAL Data;
    HANDLE File;
    BOOL Result;

    Resource = FindResourceW(NULL, (PCWSTR)(ULONG_PTR)Id, (PCWSTR)(ULONG_PTR)10);
    if (!Resource || !(Data = LoadResource(NULL, Resource)))
        return FALSE;
    StringCchPrintfW(Path, _countof(Path), L"%s\\%s", s_Dir, Name);
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Result = WriteFile(File, LockResource(Data), SizeofResource(NULL, Resource), &Written, NULL);
    CloseHandle(File);
    return Result;
}

static VOID Cleanup(VOID)
{
    WCHAR Path[MAX_PATH];
    UINT i;

    if (!s_DirCreated)
        return;
    for (i = 0; i < _countof(s_Dlls); i++)
    {
        StringCchPrintfW(Path, _countof(Path), L"%s\\%s", s_Dir, s_Dlls[i].Name);
        DeleteFileW(Path);
    }
    RemoveDirectoryW(s_Dir);
    s_DirCreated = FALSE;
}

static BOOL CreateOwnDirectory(VOID)
{
    WCHAR Temp[MAX_PATH];
    DWORD Length;
    UINT i;

    Length = GetTempPathW(_countof(Temp), Temp);
    if (Length == 0 || Length >= _countof(Temp))
        return FALSE;
    for (i = 0; i < 100; i++)
    {
        if (FAILED(StringCchPrintfW(s_Dir, _countof(s_Dir), L"%sldrinit%lu-%u", Temp, GetCurrentProcessId(), i)))
            return FALSE;
        if (CreateDirectoryW(s_Dir, NULL))
        {
            s_DirCreated = TRUE;
            return TRUE;
        }
        if (GetLastError() != ERROR_ALREADY_EXISTS)
            return FALSE;
    }
    return FALSE;
}

static DWORD RunStaticImporter(VOID)
{
    STARTUPINFOW StartupInfo = { sizeof(StartupInfo) };
    PROCESS_INFORMATION ProcessInfo;
    WCHAR Path[MAX_PATH];
    DWORD Code = MAXDWORD;

    StringCchPrintfW(Path, _countof(Path), L"%s\\ldrinit_exe.exe", s_Dir);
    SetEnvironmentVariableW(L"LDRINIT_ORDER", NULL);
    if (!CreateProcessW(Path, NULL, NULL, NULL, FALSE, 0, NULL, s_Dir, &StartupInfo, &ProcessInfo))
        return MAXDWORD;
    WaitForSingleObject(ProcessInfo.hProcess, INFINITE);
    GetExitCodeProcess(ProcessInfo.hProcess, &Code);
    CloseHandle(ProcessInfo.hThread);
    CloseHandle(ProcessInfo.hProcess);
    return Code;
}

static VOID TestPendingImport(PCWSTR Path)
{
    WCHAR Order[32];
    HMODULE A;
    DWORD Error;
    UINT i;

    SetEnvironmentVariableW(L"LDRINIT_LOAD", L"ldrinit_c.dll");
    SetEnvironmentVariableW(L"LDRINIT_ORDER", NULL);
    A = LoadLibraryExW(Path, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
    ok(A != NULL, "LoadLibraryExW failed with %lu\n", GetLastError());
    Order[0] = UNICODE_NULL;
    GetEnvironmentVariableW(L"LDRINIT_ORDER", Order, _countof(Order));
    ok(!wcscmp(Order, L"XCxA"), "Initialization order is %ls, expected XCxA\n", Order);
    if (A)
        ok_int(FreeLibrary(A), TRUE);
    for (i = 0; i < _countof(s_Dlls); i++)
        ok(GetModuleHandleW(s_Dlls[i].Name) == NULL, "%ls is still loaded\n", s_Dlls[i].Name);

    ok_hex(RunStaticImporter(), 0x02000000 | 'X' | ('C' << 8) | ('x' << 16));

    SetEnvironmentVariableW(L"LDRINIT_FAIL_C", L"1");
    SetEnvironmentVariableW(L"LDRINIT_ORDER", NULL);
    SetLastError(0xdeadbeef);
    A = LoadLibraryExW(Path, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
    Error = GetLastError();
    ok(A == NULL, "The load succeeded although ldrinit_c.dll failed its process attach\n");
    ok_long(Error, ERROR_DLL_INIT_FAILED);
    Order[0] = UNICODE_NULL;
    GetEnvironmentVariableW(L"LDRINIT_ORDER", Order, _countof(Order));
    ok(!wcscmp(Order, L"XCn"), "Initialization order is %ls, expected XCn\n", Order);
    if (A)
        FreeLibrary(A);
    for (i = 0; i < _countof(s_Dlls); i++)
        ok(GetModuleHandleW(s_Dlls[i].Name) == NULL, "%ls is loaded after the failed load\n", s_Dlls[i].Name);
    SetEnvironmentVariableW(L"LDRINIT_FAIL_C", NULL);

    SetEnvironmentVariableW(L"LDRINIT_LOAD", L"ldrinit_a.dll");
    SetEnvironmentVariableW(L"LDRINIT_ORDER", NULL);
    A = LoadLibraryExW(Path, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
    ok(A != NULL, "LoadLibraryExW failed with %lu\n", GetLastError());
    Order[0] = UNICODE_NULL;
    GetEnvironmentVariableW(L"LDRINIT_ORDER", Order, _countof(Order));
    ok(!wcscmp(Order, L"XCxA"), "Initialization order is %ls, expected XCxA\n", Order);
    if (A)
        ok_int(FreeLibrary(A), TRUE);
    for (i = 0; i < _countof(s_Dlls); i++)
        ok(GetModuleHandleW(s_Dlls[i].Name) == NULL, "%ls is still loaded\n", s_Dlls[i].Name);
    SetEnvironmentVariableW(L"LDRINIT_LOAD", NULL);
}

START_TEST(LdrInitOrder)
{
    BOOL (WINAPI *pLdrInitAReady)(VOID);
    BOOL (WINAPI *pLdrInitBSawC)(VOID);
    BOOL (WINAPI *pLdrInitCReserved)(VOID);
    WCHAR Path[MAX_PATH], Order[32];
    HMODULE A, B, C;
    DWORD Length, Error;
    UINT i;

    if (!CreateOwnDirectory())
    {
        skip("Cannot create a directory for the test DLLs, error %lu\n", GetLastError());
        return;
    }
    for (i = 0; i < _countof(s_Dlls); i++)
    {
        if (!ExtractDll(s_Dlls[i].Name, s_Dlls[i].Id))
        {
            skip("Cannot extract %ls to %ls\n", s_Dlls[i].Name, s_Dir);
            Cleanup();
            return;
        }
    }

    StringCchPrintfW(Path, _countof(Path), L"%s\\ldrinit_a.dll", s_Dir);
    SetEnvironmentVariableW(L"LDRINIT_ORDER", NULL);
    SetEnvironmentVariableW(L"LDRINIT_FAIL_C", L"1");
    SetLastError(0xdeadbeef);
    A = LoadLibraryExW(Path, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
    Error = GetLastError();
    ok(A == NULL, "The load succeeded although ldrinit_c.dll failed its process attach\n");
    ok_long(Error, ERROR_DLL_INIT_FAILED);
    Order[0] = UNICODE_NULL;
    GetEnvironmentVariableW(L"LDRINIT_ORDER", Order, _countof(Order));
    ok(!wcscmp(Order, L"XC"), "Initialization order is %ls, expected XC\n", Order);
    for (i = 0; i < _countof(s_Dlls); i++)
        ok(GetModuleHandleW(s_Dlls[i].Name) == NULL, "%ls is loaded after the failed load\n", s_Dlls[i].Name);
    if (A)
        FreeLibrary(A);

    SetEnvironmentVariableW(L"LDRINIT_FAIL_C", NULL);
    SetEnvironmentVariableW(L"LDRINIT_ORDER", NULL);
    A = LoadLibraryExW(Path, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
    ok(A != NULL, "LoadLibraryExW failed with %lu\n", GetLastError());
    if (!A)
    {
        Cleanup();
        return;
    }

    Order[0] = UNICODE_NULL;
    Length = GetEnvironmentVariableW(L"LDRINIT_ORDER", Order, _countof(Order));
    ok_long(Length, 4);
    ok(!wcscmp(Order, L"XCBA"), "Initialization order is %ls, expected XCBA\n", Order);

    pLdrInitAReady = (PVOID)GetProcAddress(A, "LdrInitAReady");
    ok(pLdrInitAReady != NULL, "LdrInitAReady is missing\n");
    if (pLdrInitAReady)
        ok_int(pLdrInitAReady(), TRUE);

    C = GetModuleHandleW(L"ldrinit_c.dll");
    ok(C != NULL, "ldrinit_c.dll is not loaded\n");
    if (C)
    {
        pLdrInitCReserved = (PVOID)GetProcAddress(C, "LdrInitCReserved");
        ok(pLdrInitCReserved != NULL, "LdrInitCReserved is missing\n");
        if (pLdrInitCReserved)
            ok_int(pLdrInitCReserved(), FALSE);
    }

    B = GetModuleHandleW(L"ldrinit_b.dll");
    ok(B != NULL, "ldrinit_b.dll is not loaded\n");
    if (B)
    {
        pLdrInitBSawC = (PVOID)GetProcAddress(B, "LdrInitBSawC");
        ok(pLdrInitBSawC != NULL, "LdrInitBSawC is missing\n");
        if (pLdrInitBSawC)
            ok_int(pLdrInitBSawC(), TRUE);
        ok_int(FreeLibrary(B), TRUE);
    }
    ok(GetModuleHandleW(L"ldrinit_b.dll") == NULL, "ldrinit_b.dll is still loaded\n");
    ok(GetModuleHandleW(L"ldrinit_c.dll") != NULL, "ldrinit_c.dll was unloaded with ldrinit_b.dll\n");

    ok_int(FreeLibrary(A), TRUE);
    for (i = 0; i < _countof(s_Dlls); i++)
        ok(GetModuleHandleW(s_Dlls[i].Name) == NULL, "%ls is still loaded\n", s_Dlls[i].Name);

    ok_hex(RunStaticImporter(), 0x03000000 | 'X' | ('C' << 8) | ('B' << 16));

    TestPendingImport(Path);

    Cleanup();
}
