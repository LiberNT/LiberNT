/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for SymGetSymbolFileW/SymGetSymbolFile
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 *
 * Expectations are black-boxed against Windows 11 (10.0.26300): the search
 * consults only the debug record path and the effective symbol path, never
 * the image directory implicitly; on success SymbolFile receives the fully
 * qualified path of the located file and DbgFile is not written at all -
 * the Microsoft documentation implies the opposite outputs, but the observed
 * behavior is what consumers (e.g. DynamoRIO drsyms) rely on.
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

static void fill_cc(PWSTR buff, size_t cch)
{
    memset(buff, 0xcc, cch * sizeof(WCHAR));
}

static void test_sfImage(PCWSTR TmpDirW, PCWSTR DllPathW)
{
    WCHAR SymbolFile[MAX_PATH * 2], DbgFile[MAX_PATH * 2];
    DWORD Exc, Err;
    BOOL Ret;

    /* NULL path: uffs.dll is not in the default symbol path, so the search
     * must fail even though the image itself exists (Windows 11: ERROR_FILE_NOT_FOUND) */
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

    /* Explicit path containing the image: found, full path in SymbolFile,
     * empty DbgFile */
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

    /* Boundary: a buffer exactly large enough for the reported string */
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

    /* Nonexistent image file must fail without an exception */
    Ret = call_SymGetSymbolFileW(GetCurrentProcess(), NULL,
                                 L"X:\\no\\such\\image\\here.dll", sfPdb,
                                 SymbolFile, _countof(SymbolFile),
                                 DbgFile, _countof(DbgFile), &Exc);
    ok(Exc == 0, "missing image: exception 0x%lx\n", Exc);
    ok(Ret == FALSE, "missing image: succeeded unexpectedly\n");

    /* sfMpd is reserved and must be rejected */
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
    test_sfPdb(TmpDirW, DllPathW);
    test_negative();

    SymCleanup(GetCurrentProcess());
    cleanup_msvc_dll();
}
