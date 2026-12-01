/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test the local machine CA store and the system store name check
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <wincrypt.h>
#include <wchar.h>

static BOOL NameContains(PCERT_NAME_BLOB Name, PCWSTR Needle)
{
    WCHAR Text[1024];
    DWORD Length;

    Length = CertNameToStrW(X509_ASN_ENCODING, Name, CERT_X500_NAME_STR, Text, ARRAYSIZE(Text));
    return Length != 0 && Length <= ARRAYSIZE(Text) && wcsstr(Text, Needle) != NULL;
}

START_TEST(SystemStoreCa)
{
    HCERTSTORE Store;
    PCCERT_CONTEXT Cert = NULL;
    PCCRL_CONTEXT Crl = NULL;
    ULONG Certs = 0, Crls = 0;
    BOOL InternationalServerCa = FALSE;
    BOOL CommercialSoftwarePublishersCa = FALSE;
    BOOL Class3PrimaryCrl = FALSE;

    SetLastError(0xdeadbeef);
    Store = CertOpenStore(CERT_STORE_PROV_SYSTEM_W, 0, 0, CERT_SYSTEM_STORE_LOCAL_MACHINE, L"");
    ok(Store == NULL, "an empty name opened a store\n");
    ok(GetLastError() == E_INVALIDARG, "empty name: error %lx\n", GetLastError());
    if (Store)
        CertCloseStore(Store, 0);

    Store = CertOpenStore(CERT_STORE_PROV_SYSTEM_W, 0, 0, CERT_SYSTEM_STORE_LOCAL_MACHINE | CERT_STORE_READONLY_FLAG, L"CA");
    ok(Store != NULL, "CA: error %lu\n", GetLastError());
    if (!Store)
        return;
    while ((Cert = CertEnumCertificatesInStore(Store, Cert)) != NULL)
    {
        Certs++;
        if (NameContains(&Cert->pCertInfo->Subject, L"VeriSign International Server CA - Class 3"))
            InternationalServerCa = TRUE;
        if (NameContains(&Cert->pCertInfo->Subject, L"VeriSign Commercial Software Publishers CA"))
            CommercialSoftwarePublishersCa = TRUE;
    }
    while ((Crl = CertEnumCRLsInStore(Store, Crl)) != NULL)
    {
        Crls++;
        if (NameContains(&Crl->pCrlInfo->Issuer, L"Class 3 Public Primary Certification Authority"))
            Class3PrimaryCrl = TRUE;
    }
    ok(Certs == 2, "the shipped CA store has %lu certificates, expected 2\n", Certs);
    ok(Crls == 1, "the shipped CA store has %lu CRLs, expected 1\n", Crls);
    ok(InternationalServerCa, "the VeriSign International Server CA certificate is missing\n");
    ok(CommercialSoftwarePublishersCa, "the VeriSign Commercial Software Publishers CA certificate is missing\n");
    ok(Class3PrimaryCrl, "the Class 3 Public Primary Certification Authority CRL is missing\n");
    CertCloseStore(Store, 0);
}
