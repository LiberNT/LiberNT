/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for SymGetSymbolFileW/SymGetSymbolFile
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <dbghelp.h>
#include <stdio.h>

int extract_msvc_dll(char szFile[MAX_PATH], char szPath[MAX_PATH]);
void cleanup_msvc_dll(void);

typedef BOOL (WINAPI *GET_SYMBOL_FILE_A)(HANDLE, PCSTR, PCSTR, DWORD, PSTR, size_t, PSTR, size_t);
static GET_SYMBOL_FILE_A pSymGetSymbolFile;

typedef BOOL (WINAPI *GET_SYMBOL_FILE_W)(HANDLE, PCWSTR, PCWSTR, DWORD, PWSTR, size_t, PWSTR, size_t);

static GET_SYMBOL_FILE_W pSymGetSymbolFileW;

static BOOL
call_SymGetSymbolFileW(
    HANDLE hProcess,
    PCWSTR SymPath,
    PCWSTR ImageFile,
    DWORD Type,
    PWSTR SymbolFile,
    size_t cSymbolFile,
    PWSTR DbgFile,
    size_t cDbgFile,
    DWORD* ExceptionCode)
{
    BOOL Ret = FALSE;

    *ExceptionCode = 0;
    _SEH2_TRY
    {
        Ret = pSymGetSymbolFileW(hProcess, SymPath, ImageFile, Type,
                                 SymbolFile, cSymbolFile, DbgFile, cDbgFile);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        *ExceptionCode = _SEH2_GetExceptionCode();
        Ret = FALSE;
    }
    _SEH2_END;

    return Ret;
}

static BOOL wide_ends_with(PCWSTR str, PCWSTR suffix)
{
    size_t len = wcslen(str), slen = wcslen(suffix);
    return len >= slen && !wcscmp(str + len - slen, suffix);
}

static void fill_cc(PWSTR buff, size_t cch)
{
    memset(buff, 0xcc, cch * sizeof(WCHAR));
}

static void test_sfImage(PCWSTR TmpDirW, PCWSTR DllPathW)
{
    WCHAR SymbolFile[MAX_PATH * 2], DbgFile[MAX_PATH * 2];
    DWORD Exc, Err;
    BOOL Ret;

    fill_cc(SymbolFile, _countof(SymbolFile));
    fill_cc(DbgFile, _countof(DbgFile));
    SetLastError(ERROR_SUCCESS);
    Ret = call_SymGetSymbolFileW(GetCurrentProcess(), NULL, DllPathW, sfImage,
                                 SymbolFile, _countof(SymbolFile),
                                 DbgFile, _countof(DbgFile), &Exc);
    Err = GetLastError();
    ok(Exc == 0, "sfImage NULL path: exception 0x%lx\n", Exc);
    ok(Ret == FALSE, "sfImage NULL path: succeeded unexpectedly\n");
    ok(Err == ERROR_FILE_NOT_FOUND, "sfImage NULL path: error %lu\n", Err);

    fill_cc(SymbolFile, _countof(SymbolFile));
    fill_cc(DbgFile, _countof(DbgFile));
    Ret = call_SymGetSymbolFileW(GetCurrentProcess(), TmpDirW, DllPathW, sfImage,
                                 SymbolFile, _countof(SymbolFile),
                                 DbgFile, _countof(DbgFile), &Exc);
    ok(Exc == 0, "sfImage: exception 0x%lx\n", Exc);
    ok(Ret == TRUE, "sfImage: failed, error %lu\n", GetLastError());
    if (Ret)
    {
        ok(wide_ends_with(SymbolFile, L"uffs.dll"), "sfImage: SymbolFile is %ls\n", SymbolFile);
        ok(wcschr(SymbolFile, L'\\') != NULL, "sfImage: SymbolFile is not a path: %ls\n", SymbolFile);
        ok((unsigned short)DbgFile[0] == 0xcccc, "sfImage: DbgFile was written: %ls\n", DbgFile);
    }
}

static void test_relative_image(PCWSTR TmpDirW)
{
    WCHAR OldDir[MAX_PATH], SymbolW[MAX_PATH], DebugW[MAX_PATH] = L"debug";
    CHAR SymbolA[MAX_PATH] = "symbol", DebugA[MAX_PATH] = "debug";
    CHAR SearchPath[MAX_PATH + 4];
    DWORD Length, Exception, Error;
    BOOL Ret;

    Length = GetCurrentDirectoryW(_countof(OldDir), OldDir);
    if (!Length || Length >= _countof(OldDir) || !SetCurrentDirectoryW(TmpDirW))
    {
        ok(0, "Cannot enter the fixture directory, error %lu\n", GetLastError());
        return;
    }

    if (CreateDirectoryW(L"rel", NULL))
    {
        if (CopyFileW(L"uffs.dll", L"rel\\fixture.dll", TRUE))
        {
            fill_cc(SymbolW, _countof(SymbolW));
            Ret = call_SymGetSymbolFileW(GetCurrentProcess(), L"rel", L"fixture.dll", sfImage,
                                         SymbolW, _countof(SymbolW), DebugW, _countof(DebugW), &Exception);
            ok(!Exception && Ret, "Relative W lookup failed, exception %#lx\n", Exception);
            if (Ret)
            {
                ok(!memcmp(SymbolW, L"rel\\fixture.dll", sizeof(L"rel\\fixture.dll")), "Unexpected W path\n");
                ok(!memcmp(DebugW, L"debug", sizeof(L"debug")), "Wide debug output changed\n");
            }

            if (pSymGetSymbolFile)
            {
                _SEH2_TRY
                {
                    Ret = pSymGetSymbolFile(GetCurrentProcess(), "rel", "fixture.dll", sfImage,
                                            SymbolA, sizeof(SymbolA), DebugA, sizeof(DebugA));
                    ok(Ret, "Relative ANSI lookup failed\n");
                    if (Ret)
                    {
                        ok(!memcmp(SymbolA, "rel\\fixture.dll", sizeof("rel\\fixture.dll")), "Unexpected ANSI path\n");
                        ok(DebugA[0] == 0, "ANSI debug output was not cleared\n");
                    }

                    for (Length = 0; Length < MAX_PATH; Length += 2)
                        memcpy(SearchPath + Length, ".;", 2);
                    strcpy(SearchPath + MAX_PATH, "rel");
                    SymbolA[0] = 0;
                    Ret = pSymGetSymbolFile(GetCurrentProcess(), SearchPath, "fixture.dll", sfImage,
                                            SymbolA, sizeof(SymbolA), DebugA, sizeof(DebugA));
                    ok(Ret, "Long ANSI search path failed, error %lu\n", GetLastError());
                    if (Ret)
                        ok(!memcmp(SymbolA, "rel\\fixture.dll", sizeof("rel\\fixture.dll")), "Unexpected long search result\n");

                    memset(SymbolA, 'x', sizeof(SymbolA));
                    Ret = pSymGetSymbolFile(GetCurrentProcess(), "rel", "fixture.dll", sfImage,
                                            SymbolA, 3, DebugA, sizeof(DebugA));
                    ok(Ret && !SymbolA[0] && SymbolA[3] == 'x', "Incorrect short ANSI output\n");
                }
                _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
                {
                    ok(0, "ANSI lookup exception %#lx\n", _SEH2_GetExceptionCode());
                }
                _SEH2_END;
            }

            fill_cc(SymbolW, _countof(SymbolW));
            Ret = call_SymGetSymbolFileW(GetCurrentProcess(), L"rel", L"fixture.dll", sfImage,
                                         SymbolW, 3, DebugW, _countof(DebugW), &Exception);
            ok(!Exception && Ret && !SymbolW[0] && SymbolW[3] == 0xcccc, "Incorrect short wide output\n");
            ok(DeleteFileW(L"rel\\fixture.dll"), "Cannot delete fixture file\n");
        }
        else
            ok(0, "Cannot copy fixture, error %lu\n", GetLastError());

        if (CreateDirectoryW(L"rel\\fixture.dll", NULL))
        {
            SetLastError(ERROR_SUCCESS);
            Ret = call_SymGetSymbolFileW(GetCurrentProcess(), L"rel", L"fixture.dll", sfImage,
                                         SymbolW, _countof(SymbolW), DebugW, _countof(DebugW), &Exception);
            Error = GetLastError();
            ok(!Exception && !Ret, "Directory accepted or exception %#lx\n", Exception);
            ok(Error == ERROR_FILE_NOT_FOUND, "Directory lookup error %lu\n", Error);
            ok(RemoveDirectoryW(L"rel\\fixture.dll"), "Cannot remove fixture directory\n");
        }
        else
            ok(0, "Cannot create fixture directory, error %lu\n", GetLastError());

        ok(RemoveDirectoryW(L"rel"), "Cannot remove search directory\n");
    }
    else
        ok(0, "Cannot create search directory, error %lu\n", GetLastError());

    ok(SetCurrentDirectoryW(OldDir), "Cannot restore current directory\n");
}

static void test_sfPdb(PCWSTR TmpDirW, PCWSTR DllPathW)
{
    WCHAR SymbolFile[MAX_PATH * 2], DbgFile[MAX_PATH * 2];
    WCHAR Exact[MAX_PATH * 2];
    DWORD Exc;
    size_t need;
    BOOL Ret;

    fill_cc(SymbolFile, _countof(SymbolFile));
    fill_cc(DbgFile, _countof(DbgFile));
    Ret = call_SymGetSymbolFileW(GetCurrentProcess(), TmpDirW, DllPathW, sfPdb,
                                 SymbolFile, _countof(SymbolFile),
                                 DbgFile, _countof(DbgFile), &Exc);
    ok(Exc == 0, "sfPdb: exception 0x%lx\n", Exc);
    ok(Ret == TRUE, "sfPdb: failed, error %lu\n", GetLastError());
    if (!Ret)
        return;

    ok(wide_ends_with(SymbolFile, L"uffs.pdb"), "sfPdb: SymbolFile is %ls\n", SymbolFile);
    ok(wcschr(SymbolFile, L'\\') != NULL, "sfPdb: SymbolFile is not a path: %ls\n", SymbolFile);
    ok((unsigned short)DbgFile[0] == 0xcccc, "sfPdb: DbgFile was written: %ls\n", DbgFile);
    ok(GetFileAttributesW(SymbolFile) != INVALID_FILE_ATTRIBUTES,
       "sfPdb: %ls does not exist\n", SymbolFile);

    need = wcslen(SymbolFile) + 1;
    fill_cc(Exact, _countof(Exact));
    fill_cc(DbgFile, _countof(DbgFile));
    Ret = call_SymGetSymbolFileW(GetCurrentProcess(), TmpDirW, DllPathW, sfPdb,
                                 Exact, need,
                                 DbgFile, _countof(DbgFile), &Exc);
    ok(Exc == 0, "sfPdb exact buffer: exception 0x%lx\n", Exc);
    ok(Ret == TRUE, "sfPdb exact buffer: failed, error %lu\n", GetLastError());
    if (Ret)
        ok(!wcscmp(Exact, SymbolFile), "sfPdb exact buffer: got %ls\n", Exact);
}

static void test_negative(void)
{
    WCHAR SymbolFile[MAX_PATH], DbgFile[MAX_PATH];
    DWORD Exc;
    BOOL Ret;

    Ret = call_SymGetSymbolFileW(GetCurrentProcess(), NULL,
                                 L"X:\\no\\such\\image\\here.dll", sfPdb,
                                 SymbolFile, _countof(SymbolFile),
                                 DbgFile, _countof(DbgFile), &Exc);
    ok(Exc == 0, "missing image: exception 0x%lx\n", Exc);
    ok(Ret == FALSE, "missing image: succeeded unexpectedly\n");

    Ret = call_SymGetSymbolFileW(GetCurrentProcess(), NULL,
                                 L"X:\\no\\such\\image\\here.dll", sfMpd,
                                 SymbolFile, _countof(SymbolFile),
                                 DbgFile, _countof(DbgFile), &Exc);
    ok(Exc == 0, "sfMpd: exception 0x%lx\n", Exc);
    ok(Ret == FALSE, "sfMpd: succeeded unexpectedly\n");
}

START_TEST(SymGetSymbolFile)
{
    HMODULE hDbghelp;
    char szDllName[MAX_PATH], szDllPath[MAX_PATH];
    WCHAR DllPathW[MAX_PATH], TmpDirW[MAX_PATH];

    hDbghelp = LoadLibraryW(L"dbghelp.dll");
    pSymGetSymbolFile = (GET_SYMBOL_FILE_A)GetProcAddress(hDbghelp, "SymGetSymbolFile");
    ok(pSymGetSymbolFile != NULL, "SymGetSymbolFile not exported\n");
    pSymGetSymbolFileW = (GET_SYMBOL_FILE_W)GetProcAddress(hDbghelp, "SymGetSymbolFileW");
    if (!pSymGetSymbolFileW)
    {
        skip("SymGetSymbolFileW not exported\n");
        return;
    }

    if (!extract_msvc_dll(szDllName, szDllPath))
    {
        ok(0, "Failed extracting files\n");
        return;
    }

    MultiByteToWideChar(CP_ACP, 0, szDllName, -1, DllPathW, _countof(DllPathW));
    MultiByteToWideChar(CP_ACP, 0, szDllPath, -1, TmpDirW, _countof(TmpDirW));

    if (!SymInitialize(GetCurrentProcess(), NULL, FALSE))
    {
        ok(0, "SymInitialize failed: %lu\n", GetLastError());
        cleanup_msvc_dll();
        return;
    }

    test_sfImage(TmpDirW, DllPathW);
    test_relative_image(TmpDirW);
    test_sfPdb(TmpDirW, DllPathW);
    test_negative();

    SymCleanup(GetCurrentProcess());
    cleanup_msvc_dll();
}
