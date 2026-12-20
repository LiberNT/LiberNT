/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for the registry keys of service system stores and for what unregistering a store leaves
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <wincrypt.h>
#include <sddl.h>

#define STORE_NAME L"LiberNTTestStore"
#define SERVICE_NAME L"LiberNTTestService"

static BOOL KeyExists(HKEY Root, PCWSTR Path)
{
    HKEY Key;

    if (RegOpenKeyExW(Root, Path, 0, KEY_READ, &Key) != ERROR_SUCCESS)
        return FALSE;
    RegCloseKey(Key);
    return TRUE;
}

static BOOL GetOwnSid(PWSTR Buffer, DWORD Count)
{
    BYTE Data[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    TOKEN_USER *User = (TOKEN_USER *)Data;
    HANDLE Token;
    PWSTR Sid;
    DWORD Size;
    BOOL Ret = FALSE;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token))
        return FALSE;
    if (GetTokenInformation(Token, TokenUser, User, sizeof(Data), &Size) && ConvertSidToStringSidW(User->User.Sid, &Sid))
    {
        Ret = (DWORD)lstrlenW(Sid) < Count;
        if (Ret)
            lstrcpyW(Buffer, Sid);
        LocalFree(Sid);
    }
    CloseHandle(Token);
    return Ret;
}

static BOOL WINAPI CountStore(const void *Store, DWORD Flags, PCERT_SYSTEM_STORE_INFO Info, void *Reserved, void *Arg)
{
    if (!lstrcmpiW((PCWSTR)Store, STORE_NAME))
        ++*(ULONG *)Arg;
    return TRUE;
}

static void TestLocation(DWORD Location, PCWSTR Name, HKEY Root, PCWSTR Path, BOOL Enumerated)
{
    HCERTSTORE Store;
    ULONG Found = 0;
    BOOL Ret;

    winetest_push_context("location %#lx", Location);

    RegDeleteTreeW(Root, Path);
    SetLastError(0xdeadbeef);
    Ret = CertRegisterSystemStore(Name, Location, NULL, NULL);
    if (!Ret && GetLastError() == ERROR_ACCESS_DENIED)
    {
        skip("Registering the store needs more rights\n");
        winetest_pop_context();
        return;
    }
    ok(Ret, "CertRegisterSystemStore failed, error %#lx\n", GetLastError());
    ok(KeyExists(Root, Path), "The store key %ls does not exist\n", Path);

    Store = CertOpenStore(CERT_STORE_PROV_SYSTEM_W, 0, 0, Location | CERT_STORE_OPEN_EXISTING_FLAG, Name);
    ok(Store != NULL, "CertOpenStore failed, error %#lx\n", GetLastError());
    if (Store)
        CertCloseStore(Store, 0);

    if (Enumerated)
    {
        Ret = CertEnumSystemStore(Location, NULL, &Found, CountStore);
        ok(Ret, "CertEnumSystemStore failed, error %#lx\n", GetLastError());
        ok(Found == 1, "The store was enumerated %lu times\n", Found);
    }

    Ret = CertUnregisterSystemStore(Name, Location);
    ok(Ret, "CertUnregisterSystemStore failed, error %#lx\n", GetLastError());
    ok(!KeyExists(Root, Path), "The store key %ls is still there\n", Path);

    SetLastError(0xdeadbeef);
    Store = CertOpenStore(CERT_STORE_PROV_SYSTEM_W, 0, 0, Location | CERT_STORE_OPEN_EXISTING_FLAG, Name);
    ok(Store == NULL, "The unregistered store still opens\n");
    if (Store)
        CertCloseStore(Store, 0);
    Ret = CertUnregisterSystemStore(Name, Location);
    ok(!Ret, "Unregistering twice succeeded\n");

    RegDeleteTreeW(Root, Path);
    winetest_pop_context();
}

START_TEST(SystemStoreService)
{
    WCHAR Sid[128], Path[512];
    BOOL Ret;

    TestLocation(CERT_SYSTEM_STORE_CURRENT_USER, STORE_NAME, HKEY_CURRENT_USER,
                 L"Software\\Microsoft\\SystemCertificates\\" STORE_NAME, TRUE);
    TestLocation(CERT_SYSTEM_STORE_LOCAL_MACHINE, STORE_NAME, HKEY_LOCAL_MACHINE,
                 L"Software\\Microsoft\\SystemCertificates\\" STORE_NAME, TRUE);
    TestLocation(CERT_SYSTEM_STORE_LOCAL_MACHINE_ENTERPRISE, STORE_NAME, HKEY_LOCAL_MACHINE,
                 L"Software\\Microsoft\\EnterpriseCertificates\\" STORE_NAME, FALSE);

    ok(GetOwnSid(Sid, ARRAYSIZE(Sid)), "No SID for the process, error %lu\n", GetLastError());
    lstrcpyW(Path, L"Software\\Microsoft\\Cryptography\\Services\\");
    lstrcatW(Path, Sid);
    lstrcatW(Path, L"\\SystemCertificates\\" STORE_NAME);
    TestLocation(CERT_SYSTEM_STORE_CURRENT_SERVICE, STORE_NAME, HKEY_LOCAL_MACHINE, Path, TRUE);

    TestLocation(CERT_SYSTEM_STORE_SERVICES, SERVICE_NAME L"\\" STORE_NAME, HKEY_LOCAL_MACHINE,
                 L"Software\\Microsoft\\Cryptography\\Services\\" SERVICE_NAME L"\\SystemCertificates\\" STORE_NAME, FALSE);
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, L"Software\\Microsoft\\Cryptography\\Services\\" SERVICE_NAME);

    SetLastError(0xdeadbeef);
    Ret = CertRegisterSystemStore(STORE_NAME, CERT_SYSTEM_STORE_SERVICES, NULL, NULL);
    ok(!Ret && GetLastError() == E_INVALIDARG, "A services store without a service: %d, error %#lx\n", Ret, GetLastError());
}
