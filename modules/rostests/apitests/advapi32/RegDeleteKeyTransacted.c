/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for RegDeleteKeyTransactedA/W
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#ifndef ERROR_INVALID_TRANSACTION
#define ERROR_INVALID_TRANSACTION 6700
#endif

typedef LONG (WINAPI *FN_RegDeleteKeyTransactedW)(HKEY, LPCWSTR, REGSAM, DWORD, HANDLE, PVOID);
typedef LONG (WINAPI *FN_RegDeleteKeyTransactedA)(HKEY, LPCSTR, REGSAM, DWORD, HANDLE, PVOID);
typedef HANDLE (WINAPI *FN_CreateTransaction)(LPSECURITY_ATTRIBUTES, LPGUID, DWORD, DWORD, DWORD, DWORD, LPWSTR);
typedef BOOL (WINAPI *FN_CommitTransaction)(HANDLE);
typedef BOOL (WINAPI *FN_RollbackTransaction)(HANDLE);

static FN_RegDeleteKeyTransactedW pRegDeleteKeyTransactedW;
static FN_RegDeleteKeyTransactedA pRegDeleteKeyTransactedA;
static FN_CreateTransaction pCreateTransaction;
static FN_CommitTransaction pCommitTransaction;
static FN_RollbackTransaction pRollbackTransaction;

#define TEST_KEY L"Software\\LiberNTTxDeleteTest"

static BOOL
KeyExists(HKEY hParent, LPCWSTR SubKey)
{
    HKEY hKey;
    LONG Error = RegOpenKeyExW(hParent, SubKey, 0, KEY_READ, &hKey);
    if (Error == ERROR_SUCCESS)
        RegCloseKey(hKey);
    return Error == ERROR_SUCCESS;
}

static HKEY
CreateTestKey(LPCWSTR Child)
{
    HKEY hParent, hChild;
    LONG Error;

    Error = RegCreateKeyExW(HKEY_CURRENT_USER, TEST_KEY, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &hParent, NULL);
    ok(Error == ERROR_SUCCESS, "RegCreateKeyExW parent: error %ld\n", Error);
    if (Error != ERROR_SUCCESS)
        return NULL;

    Error = RegCreateKeyExW(hParent, Child, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &hChild, NULL);
    ok(Error == ERROR_SUCCESS, "RegCreateKeyExW child: error %ld\n", Error);
    if (Error == ERROR_SUCCESS)
        RegCloseKey(hChild);
    return hParent;
}

static void
DeleteTestKey(HKEY hParent)
{
    RegDeleteKeyW(hParent, L"Child");
    RegCloseKey(hParent);
    RegDeleteKeyW(HKEY_CURRENT_USER, TEST_KEY);
}

static void
Test_Parameters(HANDLE hTransaction)
{
    HKEY hParent;
    LONG Error;

    hParent = CreateTestKey(L"Child");
    if (!hParent)
        return;

    Error = pRegDeleteKeyTransactedW(hParent, L"Child", 0, 0, NULL, NULL);
    ok(Error == ERROR_INVALID_TRANSACTION, "NULL transaction: error %ld\n", Error);
    ok(KeyExists(hParent, L"Child"), "NULL transaction deleted the key\n");

    Error = pRegDeleteKeyTransactedW(hParent, L"Child", 0, 0, INVALID_HANDLE_VALUE, NULL);
    ok(Error == ERROR_INVALID_TRANSACTION, "invalid transaction: error %ld\n", Error);
    ok(KeyExists(hParent, L"Child"), "invalid transaction deleted the key\n");

    Error = pRegDeleteKeyTransactedW(hParent, L"Child", 0, 0, hTransaction, (PVOID)1);
    ok(Error == ERROR_INVALID_PARAMETER, "extended parameter: error %ld\n", Error);
    ok(KeyExists(hParent, L"Child"), "extended parameter deleted the key\n");

    Error = pRegDeleteKeyTransactedW(hParent, NULL, 0, 0, hTransaction, NULL);
    ok(Error == ERROR_INVALID_PARAMETER, "NULL subkey: error %ld\n", Error);
    ok(KeyExists(HKEY_CURRENT_USER, TEST_KEY), "NULL subkey deleted the parent\n");

    Error = pRegDeleteKeyTransactedW(hParent, L"LiberNTNoSuchKeyVx", 0, 0, hTransaction, NULL);
    ok(Error == ERROR_FILE_NOT_FOUND, "missing key: error %ld\n", Error);

    Error = pRegDeleteKeyTransactedW((HKEY)(ULONG_PTR)0xdead0, L"Child", 0, 0, hTransaction, NULL);
    ok(Error == ERROR_INVALID_HANDLE, "invalid parent key: error %ld\n", Error);

    Error = pRegDeleteKeyTransactedW(HKEY_CURRENT_USER, TEST_KEY, 0, 0, hTransaction, NULL);
    ok(Error == ERROR_ACCESS_DENIED, "key with a subkey: error %ld\n", Error);

    DeleteTestKey(hParent);
}

static void
Test_Commit(void)
{
    HANDLE hTransaction;
    HKEY hParent;
    LONG Error;

    hParent = CreateTestKey(L"Child");
    if (!hParent)
        return;

    hTransaction = pCreateTransaction(NULL, NULL, 0, 0, 0, 0, NULL);
    ok(hTransaction != INVALID_HANDLE_VALUE, "CreateTransaction failed, error %lu\n", GetLastError());
    if (hTransaction != INVALID_HANDLE_VALUE)
    {
        Error = pRegDeleteKeyTransactedW(hParent, L"Child", 0, 0, hTransaction, NULL);
        ok(Error == ERROR_SUCCESS, "transacted delete: error %ld\n", Error);
        ok(KeyExists(hParent, L"Child"), "the key is gone before the commit\n");

        ok(pCommitTransaction(hTransaction), "CommitTransaction failed, error %lu\n", GetLastError());
        ok(!KeyExists(hParent, L"Child"), "the key is still there after the commit\n");
        CloseHandle(hTransaction);
    }

    DeleteTestKey(hParent);
}

static void
Test_Rollback(void)
{
    HANDLE hTransaction;
    HKEY hParent;
    LONG Error;

    hParent = CreateTestKey(L"Child");
    if (!hParent)
        return;

    hTransaction = pCreateTransaction(NULL, NULL, 0, 0, 0, 0, NULL);
    ok(hTransaction != INVALID_HANDLE_VALUE, "CreateTransaction failed, error %lu\n", GetLastError());
    if (hTransaction != INVALID_HANDLE_VALUE)
    {
        Error = pRegDeleteKeyTransactedW(hParent, L"Child", KEY_WOW64_64KEY, 0, hTransaction, NULL);
        ok(Error == ERROR_SUCCESS, "transacted delete: error %ld\n", Error);

        ok(pRollbackTransaction(hTransaction), "RollbackTransaction failed, error %lu\n", GetLastError());
        ok(KeyExists(hParent, L"Child"), "the key is gone after the rollback\n");
        CloseHandle(hTransaction);
    }

    DeleteTestKey(hParent);
}

static void
Test_Ansi(void)
{
    HANDLE hTransaction;
    HKEY hParent;
    LONG Error;

    if (!pRegDeleteKeyTransactedA)
        return;

    hParent = CreateTestKey(L"Child");
    if (!hParent)
        return;

    hTransaction = pCreateTransaction(NULL, NULL, 0, 0, 0, 0, NULL);
    ok(hTransaction != INVALID_HANDLE_VALUE, "CreateTransaction failed, error %lu\n", GetLastError());
    if (hTransaction != INVALID_HANDLE_VALUE)
    {
        Error = pRegDeleteKeyTransactedA(hParent, "LiberNTNoSuchKeyVx", 0, 0, hTransaction, NULL);
        ok(Error == ERROR_FILE_NOT_FOUND, "ANSI missing key: error %ld\n", Error);

        Error = pRegDeleteKeyTransactedA(hParent, NULL, 0, 0, hTransaction, NULL);
        ok(Error == ERROR_INVALID_PARAMETER, "ANSI NULL subkey: error %ld\n", Error);

        Error = pRegDeleteKeyTransactedA(hParent, "Child", 0, 0, hTransaction, NULL);
        ok(Error == ERROR_SUCCESS, "ANSI transacted delete: error %ld\n", Error);

        ok(pCommitTransaction(hTransaction), "CommitTransaction failed, error %lu\n", GetLastError());
        ok(!KeyExists(hParent, L"Child"), "ANSI: the key is still there after the commit\n");
        CloseHandle(hTransaction);
    }

    DeleteTestKey(hParent);
}

START_TEST(RegDeleteKeyTransacted)
{
    HMODULE hAdvapi32 = GetModuleHandleW(L"advapi32.dll");
    HMODULE hKtm = LoadLibraryW(L"ktmw32.dll");
    HANDLE hTransaction;

    pRegDeleteKeyTransactedW = (FN_RegDeleteKeyTransactedW)GetProcAddress(hAdvapi32, "RegDeleteKeyTransactedW");
    pRegDeleteKeyTransactedA = (FN_RegDeleteKeyTransactedA)GetProcAddress(hAdvapi32, "RegDeleteKeyTransactedA");
    ok(pRegDeleteKeyTransactedW != NULL, "advapi32!RegDeleteKeyTransactedW is missing\n");
    ok(pRegDeleteKeyTransactedA != NULL, "advapi32!RegDeleteKeyTransactedA is missing\n");
    ok(hKtm != NULL, "ktmw32.dll failed to load, error %lu\n", GetLastError());
    if (!pRegDeleteKeyTransactedW || !hKtm)
        return;

    pCreateTransaction = (FN_CreateTransaction)GetProcAddress(hKtm, "CreateTransaction");
    pCommitTransaction = (FN_CommitTransaction)GetProcAddress(hKtm, "CommitTransaction");
    pRollbackTransaction = (FN_RollbackTransaction)GetProcAddress(hKtm, "RollbackTransaction");
    ok(pCreateTransaction && pCommitTransaction && pRollbackTransaction, "ktmw32 transaction functions are missing\n");
    if (!pCreateTransaction || !pCommitTransaction || !pRollbackTransaction)
        return;

    hTransaction = pCreateTransaction(NULL, NULL, 0, 0, 0, 0, NULL);
    ok(hTransaction != INVALID_HANDLE_VALUE, "CreateTransaction failed, error %lu\n", GetLastError());
    if (hTransaction != INVALID_HANDLE_VALUE)
    {
        Test_Parameters(hTransaction);
        CloseHandle(hTransaction);
    }

    Test_Commit();
    Test_Rollback();
    Test_Ansi();
}
