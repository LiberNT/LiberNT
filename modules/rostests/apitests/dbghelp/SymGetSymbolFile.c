/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for SymGetSymbolFileW/SymGetSymbolFile
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <apitest.h>
#include <windows.h>
#include <dbghelp.h>
#include <stdio.h>

int extract_msvc_dll(char szFile[MAX_PATH], char szPath[MAX_PATH]);
void cleanup_msvc_dll(void);

typedef BOOL (WINAPI *GET_SYMBOL_FILE_W)(HANDLE, PCWSTR, PCWSTR, DWORD, PWSTR, size_t, PWSTR, size_t);

static GET_SYMBOL_FILE_W pSymGetSymbolFileW;

/*
 * On a dbghelp where SymGetSymbolFileW is still an unimplemented spec stub,
 * the call raises a noncontinuable exception instead of returning. Catch it
 * so the test reports a deterministic failure instead of crashing the binary.
 */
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

static void test_sfImage(PCWSTR DllPathW)
{
    WCHAR SymbolFile[MAX_PATH * 2], DbgFile[MAX_PATH * 2];
    DWORD Exc;
    BOOL Ret;

    memset(SymbolFile, 0xcc, sizeof(SymbolFile));
    memset(DbgFile, 0xcc, sizeof(DbgFile));
    Ret = call_SymGetSymbolFileW(GetCurrentProcess(), NULL, DllPathW, sfImage,
                                 SymbolFile, _countof(SymbolFile),
                                 DbgFile, _countof(DbgFile), &Exc);
    ok(Exc == 0, "sfImage: exception 0x%lx\n", Exc);
    ok(Ret == TRUE, "sfImage: failed, error %lu\n", GetLastError());
    if (Ret)
    {
        ok(!wcscmp(SymbolFile, L"uffs.dll"), "sfImage: SymbolFile is %ls\n", SymbolFile);
        ok(wide_ends_with(DbgFile, L"uffs.dll"), "sfImage: DbgFile is %ls\n", DbgFile);
        ok(GetFileAttributesW(DbgFile) != INVALID_FILE_ATTRIBUTES,
           "sfImage: DbgFile %ls does not exist\n", DbgFile);
    }
}

static void test_sfPdb(PCWSTR TmpDirW, PCWSTR DllPathW)
{
    WCHAR SymbolFile[MAX_PATH * 2], DbgFile[MAX_PATH * 2];
    DWORD Exc;
    BOOL Ret;

    memset(SymbolFile, 0xcc, sizeof(SymbolFile));
    memset(DbgFile, 0xcc, sizeof(DbgFile));
    Ret = call_SymGetSymbolFileW(GetCurrentProcess(), TmpDirW, DllPathW, sfPdb,
                                 SymbolFile, _countof(SymbolFile),
                                 DbgFile, _countof(DbgFile), &Exc);
    ok(Exc == 0, "sfPdb: exception 0x%lx\n", Exc);
    ok(Ret == TRUE, "sfPdb: failed, error %lu\n", GetLastError());
    if (Ret)
    {
        ok(!wcscmp(SymbolFile, L"uffs.pdb"), "sfPdb: SymbolFile is %ls\n", SymbolFile);
        ok(wide_ends_with(DbgFile, L"uffs.pdb"), "sfPdb: DbgFile is %ls\n", DbgFile);
        ok(GetFileAttributesW(DbgFile) != INVALID_FILE_ATTRIBUTES,
           "sfPdb: DbgFile %ls does not exist\n", DbgFile);
    }

    /* Boundary: a buffer exactly large enough for the file name must still work */
    memset(SymbolFile, 0xcc, sizeof(SymbolFile));
    memset(DbgFile, 0xcc, sizeof(DbgFile));
    Ret = call_SymGetSymbolFileW(GetCurrentProcess(), TmpDirW, DllPathW, sfPdb,
                                 SymbolFile, wcslen(L"uffs.pdb") + 1,
                                 DbgFile, _countof(DbgFile), &Exc);
    ok(Exc == 0, "sfPdb exact buffer: exception 0x%lx\n", Exc);
    ok(Ret == TRUE, "sfPdb exact buffer: failed, error %lu\n", GetLastError());
    if (Ret)
        ok(!wcscmp(SymbolFile, L"uffs.pdb"), "sfPdb exact buffer: SymbolFile is %ls\n", SymbolFile);
}

static void test_negative(void)
{
    WCHAR SymbolFile[MAX_PATH], DbgFile[MAX_PATH];
    DWORD Exc;
    BOOL Ret;

    /* Nonexistent image file must fail without an exception */
    Ret = call_SymGetSymbolFileW(GetCurrentProcess(), NULL,
                                 L"X:\\no\\such\\image\\here.dll", sfPdb,
                                 SymbolFile, _countof(SymbolFile),
                                 DbgFile, _countof(DbgFile), &Exc);
    ok(Exc == 0, "missing image: exception 0x%lx\n", Exc);
    ok(Ret == FALSE, "missing image: succeeded unexpectedly\n");
}

START_TEST(SymGetSymbolFile)
{
    HMODULE hDbghelp;
    char szDllName[MAX_PATH], szDllPath[MAX_PATH];
    WCHAR DllPathW[MAX_PATH], TmpDirW[MAX_PATH];

    hDbghelp = LoadLibraryW(L"dbghelp.dll");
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

    test_sfImage(DllPathW);
    test_sfPdb(TmpDirW, DllPathW);
    test_negative();

    SymCleanup(GetCurrentProcess());
    cleanup_msvc_dll();
}
