/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the key specification property of certificates
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <wincrypt.h>
#include "CmsEnvelope.h"

#define ENCODING (X509_ASN_ENCODING | PKCS_7_ASN_ENCODING)

#define CheckValue(Context, Property, Error, Value) CheckValueLine(__LINE__, Context, Property, Error, Value)

static void
CheckValueLine(ULONG Line, PCCERT_CONTEXT Context, DWORD Property, DWORD Error, ULONG_PTR Value)
{
    const DWORD Expected = Property == CERT_KEY_SPEC_PROP_ID ? sizeof(DWORD) : sizeof(HCRYPTPROV);
    ULONG_PTR Data = 0;
    DWORD Size = sizeof(Data);
    BOOL Success;

    SetLastError(0xdeadbeef);
    Success = CertGetCertificateContextProperty(Context, Property, &Data, &Size);
    ok(Success == !Error, "line %lu: returned %d, error 0x%lx\n", Line, Success, GetLastError());
    if (Error)
    {
        ok(GetLastError() == Error, "line %lu: error 0x%lx, expected 0x%lx\n", Line, GetLastError(), Error);
        return;
    }
    ok(Size == Expected, "line %lu: size %lu\n", Line, Size);
    ok(Data == Value, "line %lu: value %p, expected %p\n", Line, (void *)Data, (void *)Value);
}

static void
CheckContext(ULONG Line, PCCERT_CONTEXT Context, HCRYPTPROV Provider, DWORD KeySpec)
{
    CERT_KEY_CONTEXT KeyContext;
    DWORD Size = sizeof(KeyContext);

    ZeroMemory(&KeyContext, sizeof(KeyContext));
    ok(CertGetCertificateContextProperty(Context, CERT_KEY_CONTEXT_PROP_ID, &KeyContext, &Size),
       "line %lu: no key context, error 0x%lx\n", Line, GetLastError());
    ok(KeyContext.hCryptProv == Provider, "line %lu: provider %p\n", Line, (void *)KeyContext.hCryptProv);
    ok(KeyContext.dwKeySpec == KeySpec, "line %lu: key specification %lu\n", Line, KeyContext.dwKeySpec);
}

START_TEST(CertKeySpec)
{
    CRYPT_KEY_PROV_INFO Info = { L"LiberNT", L"Provider", PROV_RSA_FULL, 0, 0, NULL, AT_SIGNATURE };
    DWORD KeySpec = AT_KEYEXCHANGE, Size;
    CERT_KEY_CONTEXT KeyContext;
    PCCERT_CONTEXT Context;
    HCRYPTPROV Provider;
    BYTE Small[2];

    Context = CertCreateCertificateContext(ENCODING, Certificate1, sizeof(Certificate1));
    ok(Context != NULL, "CertCreateCertificateContext failed, error 0x%lx\n", GetLastError());
    ok(CryptAcquireContextW(&Provider, NULL, NULL, PROV_RSA_AES, CRYPT_VERIFYCONTEXT),
       "CryptAcquireContextW failed, error 0x%lx\n", GetLastError());
    if (!Context)
        return;
    CheckValue(Context, CERT_KEY_SPEC_PROP_ID, CRYPT_E_NOT_FOUND, 0);
    ok(CertSetCertificateContextProperty(Context, CERT_KEY_SPEC_PROP_ID, 0, &KeySpec), "error 0x%lx\n",
       GetLastError());
    CheckValue(Context, CERT_KEY_SPEC_PROP_ID, 0, AT_KEYEXCHANGE);
    CheckContext(__LINE__, Context, 0, AT_KEYEXCHANGE);
    CheckValue(Context, CERT_KEY_PROV_HANDLE_PROP_ID, 0, 0);
    Size = 0;
    ok(CertGetCertificateContextProperty(Context, CERT_KEY_SPEC_PROP_ID, NULL, &Size), "error 0x%lx\n",
       GetLastError());
    ok(Size == sizeof(DWORD), "size %lu\n", Size);
    Size = sizeof(Small);
    ok(!CertGetCertificateContextProperty(Context, CERT_KEY_SPEC_PROP_ID, Small, &Size), "a small buffer worked\n");
    ok(GetLastError() == ERROR_MORE_DATA, "error 0x%lx\n", GetLastError());
    ok(Size == sizeof(DWORD), "size %lu\n", Size);

    ok(CertSetCertificateContextProperty(Context, CERT_KEY_PROV_INFO_PROP_ID, 0, &Info), "error 0x%lx\n",
       GetLastError());
    CheckValue(Context, CERT_KEY_SPEC_PROP_ID, 0, AT_KEYEXCHANGE);
    ok(CertSetCertificateContextProperty(Context, CERT_KEY_CONTEXT_PROP_ID, 0, NULL), "error 0x%lx\n",
       GetLastError());
    CheckValue(Context, CERT_KEY_SPEC_PROP_ID, 0, AT_SIGNATURE);
    CheckValue(Context, CERT_KEY_CONTEXT_PROP_ID, CRYPT_E_NOT_FOUND, 0);

    KeyContext.cbSize = sizeof(KeyContext);
    KeyContext.hCryptProv = Provider;
    KeyContext.dwKeySpec = AT_SIGNATURE;
    ok(CertSetCertificateContextProperty(Context, CERT_KEY_CONTEXT_PROP_ID, 0, &KeyContext), "error 0x%lx\n",
       GetLastError());
    ok(CertSetCertificateContextProperty(Context, CERT_KEY_SPEC_PROP_ID, 0, &KeySpec), "error 0x%lx\n",
       GetLastError());
    CheckValue(Context, CERT_KEY_SPEC_PROP_ID, 0, AT_KEYEXCHANGE);
    CheckValue(Context, CERT_KEY_PROV_HANDLE_PROP_ID, 0, Provider);
    CheckContext(__LINE__, Context, Provider, AT_KEYEXCHANGE);
    ok(CertSetCertificateContextProperty(Context, CERT_KEY_SPEC_PROP_ID, 0, NULL), "error 0x%lx\n", GetLastError());
    CheckValue(Context, CERT_KEY_SPEC_PROP_ID, 0, 0);
    CheckContext(__LINE__, Context, Provider, 0);
    ok(CryptContextAddRef(Provider, NULL, 0), "the provider was released, error 0x%lx\n", GetLastError());
    CryptReleaseContext(Provider, 0);
    CertFreeCertificateContext(Context);
}
