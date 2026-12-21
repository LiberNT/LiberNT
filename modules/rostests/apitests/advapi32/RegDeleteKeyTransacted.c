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
typedef LONG (WINAPI *FN_RegCreateKeyTransactedW)(HKEY, LPCWSTR, DWORD, LPWSTR, DWORD, REGSAM, const LPSECURITY_ATTRIBUTES, PHKEY, LPDWORD, HANDLE, PVOID);
typedef LONG (WINAPI *FN_RegOpenKeyTransactedW)(HKEY, LPCWSTR, DWORD, REGSAM, PHKEY, HANDLE, PVOID);

static FN_RegDeleteKeyTransactedW pRegDeleteKeyTransactedW;
static FN_RegDeleteKeyTransactedA pRegDeleteKeyTransactedA;
static FN_CreateTransaction pCreateTransaction;
static FN_CommitTransaction pCommitTransaction;
static FN_RollbackTransaction pRollbackTransaction;
static FN_RegCreateKeyTransactedW pRegCreateKeyTransactedW;
static FN_RegOpenKeyTransactedW pRegOpenKeyTransactedW;

static WCHAR TestKeyName[64];
static WCHAR ViewKeyName[96];
static WCHAR ViewKey32Name[96];

static LONG
OpenKeyError(HKEY hParent, LPCWSTR SubKey, REGSAM View)
{
    HKEY hKey;
    LONG Error = RegOpenKeyExW(hParent, SubKey, 0, KEY_READ | View, &hKey);
    if (Error == ERROR_SUCCESS)
        RegCloseKey(hKey);
    return Error;
}

static BOOL
KeyExists(HKEY hParent, LPCWSTR SubKey)
{
    return OpenKeyError(hParent, SubKey, 0) == ERROR_SUCCESS;
}

static HKEY
CreateTestKey(LPCWSTR Child)
{
    HKEY hParent, hChild;
    DWORD Disposition = 0;
    LONG Error;

    Error = RegCreateKeyExW(HKEY_CURRENT_USER, TestKeyName, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &hParent, &Disposition);
    ok(Error == ERROR_SUCCESS, "RegCreateKeyExW parent: error %ld\n", Error);
    if (Error != ERROR_SUCCESS)
        return NULL;
    ok(Disposition == REG_CREATED_NEW_KEY, "the test key already existed, disposition %lu\n", Disposition);
    if (Disposition != REG_CREATED_NEW_KEY)
    {
        RegCloseKey(hParent);
        skip("the test key is not owned by this run\n");
        return NULL;
    }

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
    RegDeleteKeyW(HKEY_CURRENT_USER, TestKeyName);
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
    ok(KeyExists(HKEY_CURRENT_USER, TestKeyName), "NULL subkey deleted the parent\n");

    Error = pRegDeleteKeyTransactedW(hParent, L"LiberNTNoSuchKeyVx", 0, 0, hTransaction, NULL);
    ok(Error == ERROR_FILE_NOT_FOUND, "missing key: error %ld\n", Error);

    Error = pRegDeleteKeyTransactedW((HKEY)(ULONG_PTR)0xdead0, L"Child", 0, 0, hTransaction, NULL);
    ok(Error == ERROR_INVALID_HANDLE, "invalid parent key: error %ld\n", Error);

    Error = pRegDeleteKeyTransactedW(HKEY_CURRENT_USER, TestKeyName, 0, 0, hTransaction, NULL);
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
        Error = OpenKeyError(hParent, L"Child", 0);
        ok(Error == ERROR_FILE_NOT_FOUND, "after the commit: error %ld\n", Error);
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

static BOOL
KeyExistsInView(LPCWSTR SubKey, REGSAM View)
{
    return OpenKeyError(HKEY_CURRENT_USER, SubKey, View) == ERROR_SUCCESS;
}

static BOOL
CreateKeyInView(LPCWSTR SubKey, REGSAM View)
{
    HKEY hKey;
    DWORD Disposition = 0;
    LONG Error = RegCreateKeyExW(HKEY_CURRENT_USER, SubKey, 0, NULL, 0, KEY_ALL_ACCESS | View, NULL, &hKey, &Disposition);
    ok(Error == ERROR_SUCCESS, "RegCreateKeyExW view 0x%lx: error %ld\n", View, Error);
    if (Error != ERROR_SUCCESS)
        return FALSE;
    RegCloseKey(hKey);
    ok(Disposition == REG_CREATED_NEW_KEY, "view 0x%lx: the test key already existed, disposition %lu\n", View, Disposition);
    if (Disposition != REG_CREATED_NEW_KEY)
    {
        skip("the view test key is not owned by this run\n");
        return FALSE;
    }
    return TRUE;
}

static void
DeleteInViewTransacted(REGSAM DeleteView, REGSAM OtherView)
{
    HANDLE hTransaction;
    LONG Error;

    hTransaction = pCreateTransaction(NULL, NULL, 0, 0, 0, 0, NULL);
    ok(hTransaction != INVALID_HANDLE_VALUE, "CreateTransaction failed, error %lu\n", GetLastError());
    if (hTransaction == INVALID_HANDLE_VALUE)
        return;

    Error = pRegDeleteKeyTransactedW(HKEY_CURRENT_USER, ViewKeyName, DeleteView, 0, hTransaction, NULL);
    ok(Error == ERROR_SUCCESS, "view 0x%lx: error %ld\n", DeleteView, Error);
    ok(KeyExistsInView(ViewKeyName, DeleteView), "view 0x%lx: the key is gone before the commit\n", DeleteView);

    ok(pCommitTransaction(hTransaction), "CommitTransaction failed, error %lu\n", GetLastError());
    Error = OpenKeyError(HKEY_CURRENT_USER, ViewKeyName, DeleteView);
    ok(Error == ERROR_FILE_NOT_FOUND, "view 0x%lx: after the commit: error %ld\n", DeleteView, Error);
    ok(KeyExistsInView(ViewKeyName, OtherView), "view 0x%lx: the key of the other view is gone\n", DeleteView);
    CloseHandle(hTransaction);
}

static void
Test_RegistryView(void)
{
    BOOL IsWow64 = FALSE;

    if (sizeof(PVOID) != 8 && (!IsWow64Process(GetCurrentProcess(), &IsWow64) || !IsWow64))
    {
        skip("the registry has a single view on a 32-bit system\n");
        return;
    }

    if (!CreateKeyInView(ViewKeyName, KEY_WOW64_64KEY))
        return;
    if (!CreateKeyInView(ViewKey32Name, KEY_WOW64_64KEY))
    {
        RegDeleteKeyExW(HKEY_CURRENT_USER, ViewKeyName, KEY_WOW64_64KEY, 0);
        return;
    }
    ok(KeyExistsInView(ViewKeyName, KEY_WOW64_32KEY), "the Wow6432Node key is not the 32-bit view\n");

    DeleteInViewTransacted(KEY_WOW64_64KEY, KEY_WOW64_32KEY);

    if (CreateKeyInView(ViewKeyName, KEY_WOW64_64KEY))
        DeleteInViewTransacted(KEY_WOW64_32KEY, KEY_WOW64_64KEY);

    RegDeleteKeyExW(HKEY_CURRENT_USER, ViewKeyName, KEY_WOW64_64KEY, 0);

    RegDeleteKeyExW(HKEY_CURRENT_USER, ViewKey32Name, KEY_WOW64_64KEY, 0);
}

static LONG
OpenTransactedError(LPCWSTR SubKey, HANDLE hTransaction)
{
    HKEY hKey;
    LONG Error = pRegOpenKeyTransactedW(HKEY_CURRENT_USER, SubKey, 0, KEY_READ | KEY_WOW64_64KEY, &hKey, hTransaction, NULL);
    if (Error == ERROR_SUCCESS)
        RegCloseKey(hKey);
    return Error;
}

static BOOL
CreateKeyTransacted(LPCWSTR SubKey, HANDLE hTransaction)
{
    HKEY hKey;
    DWORD Disposition = 0;
    LONG Error = pRegCreateKeyTransactedW(HKEY_CURRENT_USER, SubKey, 0, NULL, 0, KEY_ALL_ACCESS | KEY_WOW64_64KEY, NULL, &hKey, &Disposition, hTransaction, NULL);
    ok(Error == ERROR_SUCCESS, "RegCreateKeyTransactedW: error %ld\n", Error);
    if (Error != ERROR_SUCCESS)
        return FALSE;
    RegCloseKey(hKey);
    ok(Disposition == REG_CREATED_NEW_KEY, "the transacted test key already existed, disposition %lu\n", Disposition);
    if (Disposition != REG_CREATED_NEW_KEY)
    {
        skip("the transacted test key is not owned by this run\n");
        return FALSE;
    }
    return TRUE;
}

static void
DeleteCreatedInTransaction(REGSAM DeleteView, LPCWSTR DeletedPath, LPCWSTR KeptPath, REGSAM KeptView)
{
    HANDLE hTransaction;
    LONG Error;

    hTransaction = pCreateTransaction(NULL, NULL, 0, 0, 0, 0, NULL);
    ok(hTransaction != INVALID_HANDLE_VALUE, "CreateTransaction failed, error %lu\n", GetLastError());
    if (hTransaction == INVALID_HANDLE_VALUE)
        return;

    if (!CreateKeyTransacted(ViewKeyName, hTransaction))
        goto Abort;
    if (!CreateKeyTransacted(ViewKey32Name, hTransaction))
        goto Abort;

    Error = pRegDeleteKeyTransactedW(HKEY_CURRENT_USER, ViewKeyName, DeleteView, 0, hTransaction, NULL);
    ok(Error == ERROR_SUCCESS, "created in the transaction, view 0x%lx: error %ld\n", DeleteView, Error);
    Error = OpenTransactedError(DeletedPath, hTransaction);
    ok(Error == ERROR_FILE_NOT_FOUND, "created in the transaction, view 0x%lx: the deleted key opens in the transaction, error %ld\n", DeleteView, Error);
    Error = OpenTransactedError(KeptPath, hTransaction);
    ok(Error == ERROR_SUCCESS, "created in the transaction, view 0x%lx: the key of the other view is gone, error %ld\n", DeleteView, Error);

    ok(pCommitTransaction(hTransaction), "CommitTransaction failed, error %lu\n", GetLastError());
    Error = OpenKeyError(HKEY_CURRENT_USER, ViewKeyName, DeleteView);
    ok(Error == ERROR_FILE_NOT_FOUND, "created in the transaction, view 0x%lx: after the commit: error %ld\n", DeleteView, Error);
    ok(KeyExistsInView(ViewKeyName, KeptView), "created in the transaction, view 0x%lx: the key of the other view is gone after the commit\n", DeleteView);
    RegDeleteKeyExW(HKEY_CURRENT_USER, KeptPath, KEY_WOW64_64KEY, 0);
    CloseHandle(hTransaction);
    return;

Abort:
    ok(pRollbackTransaction(hTransaction), "RollbackTransaction failed, error %lu\n", GetLastError());
    CloseHandle(hTransaction);
}

static void
DeleteThrough64BitParent(BOOL CreateInTransaction, BOOL Commit)
{
    static const WCHAR ParentName[] = L"Software\\Classes\\CLSID";
    LPCWSTR ChildName = ViewKeyName + ARRAYSIZE(ParentName);
    HANDLE hTransaction;
    HKEY hParent;
    LONG Error;

    hTransaction = pCreateTransaction(NULL, NULL, 0, 0, 0, 0, NULL);
    ok(hTransaction != INVALID_HANDLE_VALUE, "CreateTransaction failed, error %lu\n", GetLastError());
    if (hTransaction == INVALID_HANDLE_VALUE)
        return;

    if (CreateInTransaction)
    {
        if (!CreateKeyTransacted(ViewKeyName, hTransaction) || !CreateKeyTransacted(ViewKey32Name, hTransaction))
            goto Abort;
    }
    else
    {
        if (!CreateKeyInView(ViewKeyName, KEY_WOW64_64KEY))
            goto Abort;
        if (!CreateKeyInView(ViewKey32Name, KEY_WOW64_64KEY))
        {
            RegDeleteKeyExW(HKEY_CURRENT_USER, ViewKeyName, KEY_WOW64_64KEY, 0);
            goto Abort;
        }
    }

    Error = RegOpenKeyExW(HKEY_CURRENT_USER, ParentName, 0, KEY_READ | KEY_WOW64_64KEY, &hParent);
    ok(Error == ERROR_SUCCESS, "64-bit parent: error %ld\n", Error);
    if (Error == ERROR_SUCCESS)
    {
        Error = pRegDeleteKeyTransactedW(hParent, ChildName, KEY_WOW64_32KEY, 0, hTransaction, NULL);
        ok(Error == ERROR_SUCCESS, "64-bit parent, created %d: error %ld\n", CreateInTransaction, Error);
        RegCloseKey(hParent);
    }

    Error = OpenTransactedError(ViewKey32Name, hTransaction);
    ok(Error == ERROR_FILE_NOT_FOUND, "64-bit parent, created %d: the 32-bit key in the transaction: error %ld\n", CreateInTransaction, Error);
    Error = OpenTransactedError(ViewKeyName, hTransaction);
    ok(Error == ERROR_SUCCESS, "64-bit parent, created %d: the 64-bit key in the transaction: error %ld\n", CreateInTransaction, Error);
    Error = OpenKeyError(HKEY_CURRENT_USER, ViewKey32Name, KEY_WOW64_64KEY);
    ok(Error == (CreateInTransaction ? ERROR_FILE_NOT_FOUND : ERROR_SUCCESS),
       "64-bit parent, created %d: the 32-bit key outside the transaction: error %ld\n", CreateInTransaction, Error);

    if (Commit)
        ok(pCommitTransaction(hTransaction), "CommitTransaction failed, error %lu\n", GetLastError());
    else
        ok(pRollbackTransaction(hTransaction), "RollbackTransaction failed, error %lu\n", GetLastError());

    Error = OpenKeyError(HKEY_CURRENT_USER, ViewKey32Name, KEY_WOW64_64KEY);
    ok(Error == (Commit ? ERROR_FILE_NOT_FOUND : ERROR_SUCCESS),
       "64-bit parent, created %d, commit %d: the 32-bit key: error %ld\n", CreateInTransaction, Commit, Error);
    Error = OpenKeyError(HKEY_CURRENT_USER, ViewKeyName, KEY_WOW64_64KEY);
    ok(Error == ERROR_SUCCESS, "64-bit parent, created %d, commit %d: the 64-bit key: error %ld\n", CreateInTransaction, Commit, Error);

    RegDeleteKeyExW(HKEY_CURRENT_USER, ViewKeyName, KEY_WOW64_64KEY, 0);
    RegDeleteKeyExW(HKEY_CURRENT_USER, ViewKey32Name, KEY_WOW64_64KEY, 0);
    CloseHandle(hTransaction);
    return;

Abort:
    ok(pRollbackTransaction(hTransaction), "RollbackTransaction failed, error %lu\n", GetLastError());
    CloseHandle(hTransaction);
}

static void
Test_CreatedInTransaction(void)
{
    BOOL IsWow64 = FALSE;

    if (sizeof(PVOID) != 8 && (!IsWow64Process(GetCurrentProcess(), &IsWow64) || !IsWow64))
    {
        skip("the registry has a single view on a 32-bit system\n");
        return;
    }
    if (!pRegCreateKeyTransactedW || !pRegOpenKeyTransactedW)
    {
        skip("the transacted registry functions are missing\n");
        return;
    }

    DeleteCreatedInTransaction(KEY_WOW64_64KEY, ViewKeyName, ViewKey32Name, KEY_WOW64_32KEY);
    DeleteCreatedInTransaction(KEY_WOW64_32KEY, ViewKey32Name, ViewKeyName, KEY_WOW64_64KEY);

    DeleteThrough64BitParent(FALSE, FALSE);
    DeleteThrough64BitParent(FALSE, TRUE);
    DeleteThrough64BitParent(TRUE, TRUE);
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
        Error = OpenKeyError(hParent, L"Child", 0);
        ok(Error == ERROR_FILE_NOT_FOUND, "ANSI: after the commit: error %ld\n", Error);
        CloseHandle(hTransaction);
    }

    DeleteTestKey(hParent);
}

START_TEST(RegDeleteKeyTransacted)
{
    HMODULE hAdvapi32 = GetModuleHandleW(L"advapi32.dll");
    HMODULE hKtm = LoadLibraryW(L"ktmw32.dll");
    HANDLE hTransaction;
    ULONG RunId = GetCurrentProcessId() ^ GetTickCount();

    _snwprintf(TestKeyName, ARRAYSIZE(TestKeyName), L"Software\\LiberNTTxDeleteTest%08lx", RunId);
    _snwprintf(ViewKeyName, ARRAYSIZE(ViewKeyName), L"Software\\Classes\\CLSID\\{6E1C4F2A-9B7D-4C3E-8A51-2F0D%08lX}", RunId);
    _snwprintf(ViewKey32Name, ARRAYSIZE(ViewKey32Name), L"Software\\Classes\\Wow6432Node\\CLSID\\{6E1C4F2A-9B7D-4C3E-8A51-2F0D%08lX}", RunId);

    pRegDeleteKeyTransactedW = (FN_RegDeleteKeyTransactedW)GetProcAddress(hAdvapi32, "RegDeleteKeyTransactedW");
    pRegDeleteKeyTransactedA = (FN_RegDeleteKeyTransactedA)GetProcAddress(hAdvapi32, "RegDeleteKeyTransactedA");
    pRegCreateKeyTransactedW = (FN_RegCreateKeyTransactedW)GetProcAddress(hAdvapi32, "RegCreateKeyTransactedW");
    pRegOpenKeyTransactedW = (FN_RegOpenKeyTransactedW)GetProcAddress(hAdvapi32, "RegOpenKeyTransactedW");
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
    Test_RegistryView();
    Test_CreatedInTransaction();
    Test_Ansi();
}
