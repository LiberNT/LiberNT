/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests system stores whose registry keys the caller can read but not write
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <wincrypt.h>
#include <aclapi.h>

#define STORE_KEY L"Software\\Microsoft\\SystemCertificates\\"

typedef struct _DENIED_KEY
{
    HKEY Key;
    PSECURITY_DESCRIPTOR Saved;
} DENIED_KEY;

static BOOL DenyAccess(HKEY Root, PCWSTR Path, REGSAM Access, DENIED_KEY *Denied)
{
    SID_IDENTIFIER_AUTHORITY World = { SECURITY_WORLD_SID_AUTHORITY };
    EXPLICIT_ACCESSW Deny = { 0 };
    PACL OldDacl, NewDacl = NULL;
    SECURITY_DESCRIPTOR Sd;
    PSID Everyone = NULL;
    DWORD Error;
    HKEY Key;

    Denied->Key = NULL;
    Denied->Saved = NULL;
    Error = RegCreateKeyExW(Root, Path, 0, NULL, 0, READ_CONTROL | WRITE_DAC, NULL, &Key, NULL);
    ok(Error == ERROR_SUCCESS, "opening %ls failed %lu\n", Path, Error);
    if (Error != ERROR_SUCCESS)
        return FALSE;
    Error = GetSecurityInfo(Key, SE_REGISTRY_KEY, DACL_SECURITY_INFORMATION, NULL, NULL, &OldDacl, NULL, &Denied->Saved);
    ok(Error == ERROR_SUCCESS, "GetSecurityInfo failed %lu\n", Error);
    if (Error == ERROR_SUCCESS && !AllocateAndInitializeSid(&World, 1, SECURITY_WORLD_RID, 0, 0, 0, 0, 0, 0, 0, &Everyone))
        Error = GetLastError();
    if (Error == ERROR_SUCCESS)
    {
        Deny.grfAccessPermissions = Access;
        Deny.grfAccessMode = DENY_ACCESS;
        Deny.grfInheritance = NO_INHERITANCE;
        Deny.Trustee.TrusteeForm = TRUSTEE_IS_SID;
        Deny.Trustee.ptstrName = Everyone;
        Error = SetEntriesInAclW(1, &Deny, OldDacl, &NewDacl);
        ok(Error == ERROR_SUCCESS, "SetEntriesInAclW failed %lu\n", Error);
    }
    if (Error == ERROR_SUCCESS)
    {
        InitializeSecurityDescriptor(&Sd, SECURITY_DESCRIPTOR_REVISION);
        SetSecurityDescriptorDacl(&Sd, TRUE, NewDacl, FALSE);
        Error = RegSetKeySecurity(Key, DACL_SECURITY_INFORMATION, &Sd);
        ok(Error == ERROR_SUCCESS, "RegSetKeySecurity failed %lu\n", Error);
    }
    if (NewDacl)
        LocalFree(NewDacl);
    if (Everyone)
        FreeSid(Everyone);
    if (Error != ERROR_SUCCESS)
    {
        if (Denied->Saved)
            LocalFree(Denied->Saved);
        Denied->Saved = NULL;
        RegCloseKey(Key);
        return FALSE;
    }
    Denied->Key = Key;
    return TRUE;
}

static void RestoreAccess(DENIED_KEY *Denied)
{
    ok_dec(RegSetKeySecurity(Denied->Key, DACL_SECURITY_INFORMATION, Denied->Saved), ERROR_SUCCESS);
    LocalFree(Denied->Saved);
    RegCloseKey(Denied->Key);
}

static BOOL StoreHasCertificate(HCERTSTORE Store, PCCERT_CONTEXT Certificate)
{
    PCCERT_CONTEXT Found;

    Found = CertFindCertificateInStore(Store, X509_ASN_ENCODING, 0, CERT_FIND_EXISTING, Certificate, NULL);
    if (Found)
        CertFreeCertificateContext(Found);
    return Found != NULL;
}

static PCCERT_CONTEXT GetMachineRootCertificate(void)
{
    PCCERT_CONTEXT Machine;
    HCERTSTORE Store;

    Store = CertOpenStore(CERT_STORE_PROV_SYSTEM_W, 0, 0,
                          CERT_SYSTEM_STORE_LOCAL_MACHINE | CERT_STORE_READONLY_FLAG, L"Root");
    ok(Store != NULL, "machine Root did not open read-only, error %lu\n", GetLastError());
    if (!Store)
        return NULL;
    Machine = CertEnumCertificatesInStore(Store, NULL);
    CertCloseStore(Store, 0);
    return Machine;
}

static void TestChainWithUnreadableUserRoot(PCCERT_CONTEXT Machine)
{
    CERT_CHAIN_PARA Para = { sizeof(Para) };
    PCCERT_CHAIN_CONTEXT Chain = NULL;
    DENIED_KEY Denied;
    BOOL Result;

    if (!DenyAccess(HKEY_CURRENT_USER, STORE_KEY L"Root", KEY_QUERY_VALUE, &Denied))
        return;

    SetLastError(0xdeadbeef);
    Result = CertGetCertificateChain(NULL, Machine, NULL, NULL, &Para, 0, NULL, &Chain);
    ok(!Result, "CertGetCertificateChain succeeded without the current user Root\n");
    ok(Chain == NULL, "got a chain without the current user Root\n");
    if (Chain)
        CertFreeCertificateChain(Chain);

    RestoreAccess(&Denied);
}

static void TestChainWithReadOnlyUserRoot(PCCERT_CONTEXT Machine)
{
    CERT_CHAIN_PARA Para = { sizeof(Para) };
    PCCERT_CHAIN_CONTEXT Chain = NULL;
    DENIED_KEY Denied;
    BOOL Result;

    if (!DenyAccess(HKEY_CURRENT_USER, STORE_KEY L"Root", KEY_SET_VALUE, &Denied))
        return;

    SetLastError(0xdeadbeef);
    Result = CertGetCertificateChain(NULL, Machine, NULL, NULL, &Para, 0, NULL, &Chain);
    ok(Result, "CertGetCertificateChain failed with %lu\n", GetLastError());
    if (Chain)
    {
        ok_hex(Chain->TrustStatus.dwErrorStatus & (CERT_TRUST_IS_UNTRUSTED_ROOT | CERT_TRUST_IS_PARTIAL_CHAIN), 0);
        CertFreeCertificateChain(Chain);
    }

    RestoreAccess(&Denied);
}

static void TestUserStoreWithReadOnlyMachineStore(PCCERT_CONTEXT Machine)
{
    PCCERT_CONTEXT Added = NULL;
    DENIED_KEY Denied;
    HCERTSTORE Store;

    Store = CertOpenStore(CERT_STORE_PROV_SYSTEM_W, 0, 0, CERT_SYSTEM_STORE_LOCAL_MACHINE, L"CA");
    ok(Store != NULL, "machine CA did not open, error %lu\n", GetLastError());
    if (!Store)
        return;
    if (!StoreHasCertificate(Store, Machine))
        ok(CertAddCertificateContextToStore(Store, Machine, CERT_STORE_ADD_NEW, &Added),
           "adding to the machine CA failed with %lu\n", GetLastError());
    CertCloseStore(Store, 0);

    if (DenyAccess(HKEY_LOCAL_MACHINE, STORE_KEY L"CA", KEY_SET_VALUE, &Denied))
    {
        SetLastError(0xdeadbeef);
        Store = CertOpenStore(CERT_STORE_PROV_SYSTEM_W, 0, 0, CERT_SYSTEM_STORE_LOCAL_MACHINE, L"CA");
        ok(Store == NULL, "machine CA opened for writing\n");
        ok_dec(GetLastError(), ERROR_ACCESS_DENIED);
        if (Store)
            CertCloseStore(Store, 0);

        Store = CertOpenStore(CERT_STORE_PROV_SYSTEM_W, 0, 0,
                              CERT_SYSTEM_STORE_LOCAL_MACHINE | CERT_STORE_OPEN_EXISTING_FLAG, L"CA");
        ok(Store != NULL, "existing machine CA did not open, error %lu\n", GetLastError());
        if (Store)
        {
            ok(StoreHasCertificate(Store, Machine), "existing machine CA lacks the machine certificate\n");
            CertCloseStore(Store, 0);
        }

        SetLastError(0xdeadbeef);
        Store = CertOpenStore(CERT_STORE_PROV_SYSTEM_W, 0, 0, CERT_SYSTEM_STORE_CURRENT_USER, L"CA");
        ok(Store != NULL, "current user CA did not open, error %lu\n", GetLastError());
        if (Store)
        {
            ok(StoreHasCertificate(Store, Machine), "current user CA lacks the machine certificate\n");
            CertCloseStore(Store, 0);
        }

        RestoreAccess(&Denied);
    }

    if (Added)
        ok(CertDeleteCertificateFromStore(Added), "removing from the machine CA failed with %lu\n", GetLastError());
}

START_TEST(SystemStoreReadOnly)
{
    PCCERT_CONTEXT Machine;

    Machine = GetMachineRootCertificate();
    if (!Machine)
    {
        skip("the machine Root store holds no certificate\n");
        return;
    }

    /* The first chain built in the process creates the default chain engine */
    TestChainWithUnreadableUserRoot(Machine);
    TestChainWithReadOnlyUserRoot(Machine);
    TestUserStoreWithReadOnlyMachineStore(Machine);

    CertFreeCertificateContext(Machine);
}
