/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test the local machine CA store and the system store name check
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <wincrypt.h>

START_TEST(SystemStoreCa)
{
    HCERTSTORE Store;
    PCCERT_CONTEXT Cert = NULL;
    PCCRL_CONTEXT Crl = NULL;
    ULONG Certs = 0, Crls = 0;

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
        Certs++;
    while ((Crl = CertEnumCRLsInStore(Store, Crl)) != NULL)
        Crls++;
    ok(Certs != 0, "the CA store has no certificate\n");
    ok(Crls != 0, "the CA store has no CRL\n");
    CertCloseStore(Store, 0);
}
