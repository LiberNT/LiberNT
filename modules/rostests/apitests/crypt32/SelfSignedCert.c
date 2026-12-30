/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the encoding of the certificates made by CertCreateSelfSignCertificate
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <wincrypt.h>

static BYTE NullData[] = {5, 0};

static VOID
CheckAlgorithm(
    _In_ PCSTR What,
    _In_ const CRYPT_ALGORITHM_IDENTIFIER *Algorithm,
    _In_ PCSTR ObjId,
    _In_ const CRYPT_OBJID_BLOB *Expected)
{
    const CRYPT_OBJID_BLOB *Parameters = &Algorithm->Parameters;

    ok(!strcmp(Algorithm->pszObjId, ObjId), "%s: %s, expected %s\n", What, Algorithm->pszObjId, ObjId);
    ok(Parameters->cbData == Expected->cbData && !memcmp(Parameters->pbData, Expected->pbData, Expected->cbData),
       "%s: %lu bytes of parameters\n", What, Parameters->cbData);
}

static VOID
TestExport(
    _In_ HCRYPTPROV Provider)
{
    CRYPT_OBJID_BLOB None = {0};
    CERT_PUBLIC_KEY_INFO *Info;
    DWORD Size = 0;
    BOOL Result;

    Result = CryptExportPublicKeyInfo(Provider, AT_SIGNATURE, X509_ASN_ENCODING, NULL, &Size);
    ok(Result, "CryptExportPublicKeyInfo failed %#lx\n", GetLastError());
    Info = LocalAlloc(LPTR, Size);
    if (Info == NULL)
        return;
    Result = CryptExportPublicKeyInfo(Provider, AT_SIGNATURE, X509_ASN_ENCODING, Info, &Size);
    ok(Result, "CryptExportPublicKeyInfo failed %#lx\n", GetLastError());
    if (Result)
        CheckAlgorithm("exported key", &Info->Algorithm, szOID_RSA_RSA, &None);
    LocalFree(Info);
}

static VOID
TestCertificate(
    _In_ HCRYPTPROV Provider,
    _In_opt_ PSTR ObjId,
    _In_opt_ const CRYPT_OBJID_BLOB *Given,
    _In_ const CRYPT_OBJID_BLOB *Expected,
    _In_ DWORD Flags)
{
    CRYPT_ALGORITHM_IDENTIFIER Algorithm = {ObjId};
    CERT_SIGNED_CONTENT_INFO *Content = NULL;
    PCCERT_CONTEXT Certificate;
    CRYPT_OBJID_BLOB Null = {sizeof(NullData), NullData};
    CERT_NAME_BLOB Name;
    BYTE NameData[64];
    DWORD Size;
    BOOL Result;

    if (Given != NULL)
        Algorithm.Parameters = *Given;
    winetest_push_context("%s flags %lu", ObjId ? ObjId : "default", Flags);
    Name.pbData = NameData;
    Name.cbData = sizeof(NameData);
    Result = CertStrToNameW(X509_ASN_ENCODING, L"CN=LiberNT", CERT_X500_NAME_STR, NULL, NameData, &Name.cbData, NULL);
    ok(Result, "CertStrToNameW failed %#lx\n", GetLastError());

    Certificate = CertCreateSelfSignCertificate(Provider, &Name, Flags | CERT_CREATE_SELFSIGN_NO_KEY_INFO, NULL,
                                                ObjId ? &Algorithm : NULL, NULL, NULL, NULL);
    ok(Certificate != NULL, "CertCreateSelfSignCertificate failed %#lx\n", GetLastError());
    if (Certificate != NULL)
    {
        ok(Certificate->pCertInfo->dwVersion == CERT_V3, "version %lu\n", Certificate->pCertInfo->dwVersion);
        CheckAlgorithm("signature", &Certificate->pCertInfo->SignatureAlgorithm, ObjId ? ObjId : szOID_RSA_SHA1RSA,
                       Expected);
        CheckAlgorithm("public key", &Certificate->pCertInfo->SubjectPublicKeyInfo.Algorithm, szOID_RSA_RSA, &Null);
        if (!(Flags & CERT_CREATE_SELFSIGN_NO_SIGN))
        {
            Result = CryptDecodeObjectEx(X509_ASN_ENCODING, X509_CERT, Certificate->pbCertEncoded,
                                         Certificate->cbCertEncoded, CRYPT_DECODE_ALLOC_FLAG, NULL, &Content, &Size);
            ok(Result, "CryptDecodeObjectEx failed %#lx\n", GetLastError());
            if (Result)
            {
                CheckAlgorithm("outer signature", &Content->SignatureAlgorithm, ObjId ? ObjId : szOID_RSA_SHA1RSA,
                               Expected);
                LocalFree(Content);
            }
            Result = CryptVerifyCertificateSignature(0, X509_ASN_ENCODING, Certificate->pbCertEncoded,
                                                     Certificate->cbCertEncoded,
                                                     &Certificate->pCertInfo->SubjectPublicKeyInfo);
            ok(Result, "CryptVerifyCertificateSignature failed %#lx\n", GetLastError());
        }
        CertFreeCertificateContext(Certificate);
    }
    winetest_pop_context();
}

static VOID
TestMissingObjId(
    _In_ HCRYPTPROV Provider)
{
    CRYPT_ALGORITHM_IDENTIFIER Algorithm = {NULL};
    CRYPT_OBJID_BLOB None = {0}, Null = {sizeof(NullData), NullData};
    PCCERT_CONTEXT Certificate;
    CERT_NAME_BLOB Name;
    BYTE NameData[64];
    BOOL Result;

    Name.pbData = NameData;
    Name.cbData = sizeof(NameData);
    Result = CertStrToNameW(X509_ASN_ENCODING, L"CN=LiberNT", CERT_X500_NAME_STR, NULL, NameData, &Name.cbData, NULL);
    ok(Result, "CertStrToNameW failed %#lx\n", GetLastError());
    if (!Result)
        return;

    SetLastError(0xdeadbeef);
    Certificate = CertCreateSelfSignCertificate(Provider, &Name, CERT_CREATE_SELFSIGN_NO_KEY_INFO, NULL, &Algorithm,
                                                NULL, NULL, NULL);
    ok(Certificate == NULL, "CertCreateSelfSignCertificate succeeded\n");
    ok(GetLastError() == (DWORD)NTE_BAD_ALGID, "error %#lx\n", GetLastError());
    if (Certificate != NULL)
        CertFreeCertificateContext(Certificate);

    Certificate = CertCreateSelfSignCertificate(Provider, &Name,
                                                CERT_CREATE_SELFSIGN_NO_SIGN | CERT_CREATE_SELFSIGN_NO_KEY_INFO, NULL,
                                                &Algorithm, NULL, NULL, NULL);
    ok(Certificate != NULL, "CertCreateSelfSignCertificate failed %#lx\n", GetLastError());
    if (Certificate != NULL)
    {
        CheckAlgorithm("missing signature", &Certificate->pCertInfo->SignatureAlgorithm, "", &None);
        CheckAlgorithm("public key", &Certificate->pCertInfo->SubjectPublicKeyInfo.Algorithm, szOID_RSA_RSA, &Null);
        CertFreeCertificateContext(Certificate);
    }
}

START_TEST(SelfSignedCert)
{
    static BYTE OtherData[] = {4, 1, 7};
    CRYPT_OBJID_BLOB None = {0}, Null = {sizeof(NullData), NullData}, Other = {sizeof(OtherData), OtherData};
    WCHAR Container[64];
    HCRYPTPROV Provider;
    HCRYPTKEY Key;
    BOOL Result;

    swprintf(Container, ARRAYSIZE(Container), L"LiberNTSelfSigned-%lu-%lu", GetCurrentProcessId(), GetTickCount());
    Result = CryptAcquireContextW(&Provider, Container, MS_ENH_RSA_AES_PROV_W, PROV_RSA_AES, CRYPT_NEWKEYSET);
    ok(Result, "CryptAcquireContextW failed %#lx\n", GetLastError());
    if (!Result)
        return;
    Result = CryptGenKey(Provider, AT_SIGNATURE, 1024 << 16, &Key);
    ok(Result, "CryptGenKey failed %#lx\n", GetLastError());
    if (Result)
    {
        TestExport(Provider);
        TestCertificate(Provider, NULL, NULL, &Null, 0);
        TestCertificate(Provider, szOID_RSA_SHA256RSA, NULL, &Null, 0);
        TestCertificate(Provider, szOID_RSA_SHA256RSA, &Null, &Null, 0);
        TestCertificate(Provider, szOID_RSA_SHA256RSA, NULL, &Null, CERT_CREATE_SELFSIGN_NO_SIGN);
        TestCertificate(Provider, szOID_RSA_SHA256RSA, &Other, &Other, CERT_CREATE_SELFSIGN_NO_SIGN);
        TestCertificate(Provider, szOID_RSA_SSA_PSS, NULL, &Null, CERT_CREATE_SELFSIGN_NO_SIGN);
        TestCertificate(Provider, szOID_ECDSA_SHA256, NULL, &None, CERT_CREATE_SELFSIGN_NO_SIGN);
        TestMissingObjId(Provider);
        CryptDestroyKey(Key);
    }
    CryptReleaseContext(Provider, 0);
    Result = CryptAcquireContextW(&Provider, Container, MS_ENH_RSA_AES_PROV_W, PROV_RSA_AES, CRYPT_DELETEKEYSET);
    ok(Result, "CryptAcquireContextW failed %#lx\n", GetLastError());
}
