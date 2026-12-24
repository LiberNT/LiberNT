/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests opening system stores that have no registry key yet
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <wincrypt.h>
#include <winreg.h>

#define STORE_PATH L"Software\\Microsoft\\SystemCertificates"
#define SAVED_NAME L"LiberNTSavedStore"

static const struct
{
    const WCHAR *Name;
    BOOL User;
    BOOL Machine;
    BOOL UserWritable;
} Stores[] =
{
    { L"My", TRUE, TRUE, TRUE },
    { L"Request", TRUE, TRUE, TRUE },
    { L"Trust", TRUE, TRUE, FALSE },
    { L"CA", TRUE, TRUE, FALSE },
    { L"Disallowed", TRUE, TRUE, FALSE },
    { L"AuthRoot", TRUE, TRUE, FALSE },
    { L"ClientAuthIssuer", TRUE, TRUE, FALSE },
    { L"TrustedPeople", TRUE, TRUE, FALSE },
    { L"TrustedPublisher", TRUE, TRUE, FALSE },
    { L"TrustedDevices", TRUE, FALSE, FALSE },
    { L"AddressBook", FALSE, FALSE, FALSE },
    { L"SmartCardRoot", FALSE, FALSE, FALSE },
    { L"LiberNTNoSuchStore", FALSE, FALSE, FALSE }
};

static PCCERT_CONTEXT Certificate;
static LONG (WINAPI *RenameKey)(HKEY, PCWSTR, PCWSTR);

static
BOOL
KeyExists(HKEY Base, const WCHAR *Name)
{
    HKEY Key;

    if (RegOpenKeyExW(Base, Name, 0, KEY_READ, &Key) != ERROR_SUCCESS)
        return FALSE;
    RegCloseKey(Key);
    return TRUE;
}

static
VOID
CheckAdd(HCERTSTORE Store, BOOL Expected)
{
    PCCERT_CONTEXT Found;
    BOOL Result;

    SetLastError(0xdeadbeef);
    Result = CertAddCertificateContextToStore(Store, Certificate, CERT_STORE_ADD_ALWAYS, NULL);
    ok(Result == Expected, "adding returned %d, error 0x%lx\n", Result, GetLastError());
    if (!Expected)
    {
        ok(GetLastError() == E_ACCESSDENIED, "adding set error 0x%lx\n", GetLastError());
        return;
    }
    Found = CertFindCertificateInStore(Store, X509_ASN_ENCODING, 0, CERT_FIND_EXISTING, Certificate, NULL);
    ok(Found != NULL, "the certificate was not kept\n");
    if (Found)
        ok(CertDeleteCertificateFromStore(Found), "not deleted, error 0x%lx\n", GetLastError());
}

static
VOID
CheckStore(DWORD Location, ULONG Index, BOOL Expected)
{
    static const DWORD Extra[] = { 0, CERT_STORE_READONLY_FLAG, CERT_STORE_MAXIMUM_ALLOWED_FLAG };
    HCERTSTORE Store;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Extra); i++)
    {
        winetest_push_context("flags 0x%lx", Extra[i]);
        SetLastError(0xdeadbeef);
        Store = CertOpenStore(CERT_STORE_PROV_SYSTEM_W, 0, 0, Location | CERT_STORE_OPEN_EXISTING_FLAG | Extra[i],
                              Stores[Index].Name);
        ok(!!Store == Expected, "opening returned %p, error 0x%lx\n", Store, GetLastError());
        if (!Expected)
            ok(GetLastError() == ERROR_FILE_NOT_FOUND, "opening set error 0x%lx\n", GetLastError());
        if (Store)
        {
            CheckAdd(Store, Stores[Index].UserWritable && Location == CERT_SYSTEM_STORE_CURRENT_USER &&
                            Extra[i] != CERT_STORE_READONLY_FLAG);
            CertCloseStore(Store, 0);
        }
        winetest_pop_context();
    }
}

static
VOID
CheckLocation(HKEY Root, DWORD Location, BOOL Machine)
{
    BOOL Existed;
    HKEY Base;
    ULONG i;

    if (RegOpenKeyExW(Root, STORE_PATH, 0, KEY_ALL_ACCESS, &Base) != ERROR_SUCCESS)
    {
        skip("no access to the stores of location 0x%lx\n", Location);
        return;
    }
    for (i = 0; i < ARRAYSIZE(Stores); i++)
    {
        winetest_push_context("%s %ls", Machine ? "machine" : "user", Stores[i].Name);
        Existed = KeyExists(Base, Stores[i].Name);
        if (Existed && RenameKey(Base, Stores[i].Name, SAVED_NAME) != ERROR_SUCCESS)
        {
            skip("the store cannot be moved away\n");
        }
        else
        {
            CheckStore(Location, i, Machine ? Stores[i].Machine : Stores[i].User);
            RegDeleteTreeW(Base, Stores[i].Name);
            if (Existed)
                ok(RenameKey(Base, SAVED_NAME, Stores[i].Name) == ERROR_SUCCESS, "the store was not put back\n");
        }
        winetest_pop_context();
    }
    RegCloseKey(Base);
}

START_TEST(SystemStoreMissing)
{
    HCERTSTORE Source = CertOpenSystemStoreW(0, L"Root");

    RenameKey = (PVOID)GetProcAddress(GetModuleHandleW(L"advapi32.dll"), "RegRenameKey");
    Certificate = Source ? CertEnumCertificatesInStore(Source, NULL) : NULL;
    ok(Certificate != NULL, "no certificate to add\n");
    ok(RenameKey != NULL, "no RegRenameKey\n");
    if (Certificate && RenameKey)
    {
        CheckLocation(HKEY_CURRENT_USER, CERT_SYSTEM_STORE_CURRENT_USER, FALSE);
        CheckLocation(HKEY_LOCAL_MACHINE, CERT_SYSTEM_STORE_LOCAL_MACHINE, TRUE);
    }
    CertFreeCertificateContext(Certificate);
    if (Source)
        CertCloseStore(Source, 0);
}
