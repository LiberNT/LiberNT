/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test signatures with keys of a key storage provider
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <wincrypt.h>
#include <ncrypt.h>
#include "CmsEnvelope.h"

#define ENCODING (X509_ASN_ENCODING | PKCS_7_ASN_ENCODING)

static const BYTE Content[] = "content of a signed message";

static void
TestPublicKey(NCRYPT_KEY_HANDLE Key, PCCERT_CONTEXT Certificate)
{
    const CERT_PUBLIC_KEY_INFO *Expected = &Certificate->pCertInfo->SubjectPublicKeyInfo;
    CERT_PUBLIC_KEY_INFO *Info;
    DWORD Size = 0, Small;

    ok(CryptExportPublicKeyInfo(Key, 0, X509_ASN_ENCODING, NULL, &Size), "no size, error 0x%lx\n", GetLastError());
    ok(Size > sizeof(*Info), "size %lu\n", Size);
    if (Size <= sizeof(*Info))
        return;
    Info = malloc(Size);
    Small = Size - 1;
    ok(!CryptExportPublicKeyInfo(Key, 0, X509_ASN_ENCODING, Info, &Small), "a small buffer worked\n");
    ok(GetLastError() == ERROR_MORE_DATA, "error 0x%lx\n", GetLastError());
    ok(Small == Size, "size %lu, expected %lu\n", Small, Size);
    ok(CryptExportPublicKeyInfo(Key, 0, X509_ASN_ENCODING, Info, &Size), "error 0x%lx\n", GetLastError());
    ok(!strcmp(Info->Algorithm.pszObjId, szOID_RSA_RSA), "algorithm %s\n", Info->Algorithm.pszObjId);
    ok(Info->Algorithm.Parameters.cbData == 0, "%lu bytes of parameters\n", Info->Algorithm.Parameters.cbData);
    ok(CertComparePublicKeyInfo(X509_ASN_ENCODING, Info, (CERT_PUBLIC_KEY_INFO *)Expected), "another public key\n");
    free(Info);
}

static void
TestCertificate(NCRYPT_KEY_HANDLE Key)
{
    static char *const Algorithms[] = { szOID_RSA_SHA1RSA, szOID_RSA_SHA256RSA, szOID_RSA_SHA384RSA, szOID_RSA_SHA512RSA };
    static const DWORD KeySpecs[] = { 0, CERT_NCRYPT_KEY_SPEC };
    CRYPT_KEY_PROV_INFO Info = { L"LntNoContainer", MS_KEY_STORAGE_PROVIDER };
    CRYPT_ALGORITHM_IDENTIFIER Algorithm = { NULL };
    BYTE NameData[64];
    CERT_NAME_BLOB Name = { sizeof(NameData), NameData };
    PCCERT_CONTEXT Certificate;
    ULONG i, j;

    ok(CertStrToNameW(X509_ASN_ENCODING, L"CN=LntStoredKey", CERT_X500_NAME_STR, NULL, NameData, &Name.cbData, NULL),
       "error 0x%lx\n", GetLastError());
    for (i = 0; i < ARRAYSIZE(Algorithms); i++)
    {
        for (j = 0; j < ARRAYSIZE(KeySpecs); j++)
        {
            Algorithm.pszObjId = Algorithms[i];
            Info.dwKeySpec = KeySpecs[j];
            Certificate = CertCreateSelfSignCertificate(Key, &Name, 0, &Info, &Algorithm, NULL, NULL, NULL);
            ok(Certificate != NULL, "%s: error 0x%lx\n", Algorithms[i], GetLastError());
            if (!Certificate)
                continue;
            ok(!strcmp(Certificate->pCertInfo->SignatureAlgorithm.pszObjId, Algorithms[i]), "%s: algorithm %s\n",
               Algorithms[i], Certificate->pCertInfo->SignatureAlgorithm.pszObjId);
            ok(CryptVerifyCertificateSignatureEx(0, X509_ASN_ENCODING, CRYPT_VERIFY_CERT_SIGN_SUBJECT_CERT,
                                                 (void *)Certificate, CRYPT_VERIFY_CERT_SIGN_ISSUER_CERT,
                                                 (void *)Certificate, 0, NULL),
               "%s: wrong signature, error 0x%lx\n", Algorithms[i], GetLastError());
            CertFreeCertificateContext(Certificate);
        }
    }
}

static void
CheckMessage(const char *Name, const BYTE *Data, DWORD Size, PCCERT_CONTEXT Certificate)
{
    HCRYPTMSG Message = CryptMsgOpenToDecode(ENCODING, 0, 0, 0, NULL, NULL);

    ok(CryptMsgUpdate(Message, Data, Size, TRUE), "%s: CryptMsgUpdate failed, error 0x%lx\n", Name, GetLastError());
    ok(CryptMsgControl(Message, 0, CMSG_CTRL_VERIFY_SIGNATURE, Certificate->pCertInfo),
       "%s: wrong signature, error 0x%lx\n", Name, GetLastError());
    CryptMsgClose(Message);
}

static void
TestMessage(NCRYPT_KEY_HANDLE Key, PCCERT_CONTEXT Certificate)
{
    static char *const Hashes[] = { szOID_RSA_MD5, szOID_OIWSEC_sha1, szOID_NIST_sha256, szOID_NIST_sha384, szOID_NIST_sha512 };
    static const DWORD KeySpecs[] = { 0, CERT_NCRYPT_KEY_SPEC };
    static BYTE Value[] = { 0x04, 0x01, 0x41 };
    CRYPT_ATTR_BLOB AttributeValue = { sizeof(Value), Value };
    CRYPT_ATTRIBUTE Attribute = { "1.2.3.4", 1, &AttributeValue };
    CMSG_SIGNER_ENCODE_INFO Signer = { sizeof(Signer) };
    CMSG_SIGNED_ENCODE_INFO Info = { sizeof(Info), 1, &Signer };
    HCRYPTMSG Message;
    char Name[64];
    BYTE Data[2048];
    DWORD Size;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Hashes) * 4; i++)
    {
        sprintf(Name, "%s, case %lu", Hashes[i / 4], i % 4);
        Signer.pCertInfo = Certificate->pCertInfo;
        Signer.hCryptProv = Key;
        Signer.dwKeySpec = KeySpecs[i & 1];
        Signer.HashAlgorithm.pszObjId = Hashes[i / 4];
        Signer.cAuthAttr = (i & 2) ? 1 : 0;
        Signer.rgAuthAttr = &Attribute;
        Message = CryptMsgOpenToEncode(ENCODING, 0, CMSG_SIGNED, &Info, NULL, NULL);
        ok(Message != NULL, "%s: CryptMsgOpenToEncode failed, error 0x%lx\n", Name, GetLastError());
        if (!Message)
            continue;
        ok(CryptMsgUpdate(Message, Content, sizeof(Content), TRUE), "%s: CryptMsgUpdate failed, error 0x%lx\n", Name,
           GetLastError());
        Size = sizeof(Data);
        ok(CryptMsgGetParam(Message, CMSG_CONTENT_PARAM, 0, Data, &Size), "%s: no message, error 0x%lx\n", Name,
           GetLastError());
        CryptMsgClose(Message);
        CheckMessage(Name, Data, Size, Certificate);
    }
}

static void
TestRelease(NCRYPT_PROV_HANDLE Storage, PCCERT_CONTEXT Certificate)
{
    CMSG_SIGNER_ENCODE_INFO Signer = { sizeof(Signer) };
    CMSG_SIGNED_ENCODE_INFO Info = { sizeof(Info), 1, &Signer };
    NCRYPT_KEY_HANDLE Key;
    HCRYPTMSG Message;
    SECURITY_STATUS Status;

    Status = NCryptImportKey(Storage, 0, LEGACY_RSAPRIVATE_BLOB, NULL, &Key, (BYTE *)PrivateKey1, sizeof(PrivateKey1),
                             0);
    ok(Status == ERROR_SUCCESS, "NCryptImportKey returned 0x%lx\n", Status);
    if (Status != ERROR_SUCCESS)
        return;
    Signer.pCertInfo = Certificate->pCertInfo;
    Signer.hCryptProv = Key;
    Signer.dwKeySpec = CERT_NCRYPT_KEY_SPEC;
    Signer.HashAlgorithm.pszObjId = szOID_NIST_sha256;
    Message = CryptMsgOpenToEncode(ENCODING, CMSG_CRYPT_RELEASE_CONTEXT_FLAG, CMSG_SIGNED, &Info, NULL, NULL);
    ok(Message != NULL, "CryptMsgOpenToEncode failed, error 0x%lx\n", GetLastError());
    ok(NCryptIsKeyHandle(Key), "the key was closed too early\n");
    if (Message)
        CryptMsgClose(Message);
}

START_TEST(StoredKeySign)
{
    NCRYPT_PROV_HANDLE Storage;
    NCRYPT_KEY_HANDLE Key;
    PCCERT_CONTEXT Certificate;
    SECURITY_STATUS Status;

    Certificate = CertCreateCertificateContext(ENCODING, Certificate1, sizeof(Certificate1));
    ok(Certificate != NULL, "CertCreateCertificateContext failed, error 0x%lx\n", GetLastError());
    Status = NCryptOpenStorageProvider(&Storage, MS_KEY_STORAGE_PROVIDER, 0);
    ok(Status == ERROR_SUCCESS, "NCryptOpenStorageProvider returned 0x%lx\n", Status);
    Status = NCryptImportKey(Storage, 0, LEGACY_RSAPRIVATE_BLOB, NULL, &Key, (BYTE *)PrivateKey1, sizeof(PrivateKey1),
                             0);
    ok(Status == ERROR_SUCCESS, "NCryptImportKey returned 0x%lx\n", Status);
    if (!Certificate || Status != ERROR_SUCCESS)
        return;
    TestPublicKey(Key, Certificate);
    TestCertificate(Key);
    TestMessage(Key, Certificate);
    TestRelease(Storage, Certificate);
    NCryptFreeObject(Key);
    NCryptFreeObject(Storage);
    CertFreeCertificateContext(Certificate);
}
