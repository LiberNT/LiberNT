/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test enveloped message decryption and decoding, PKCS #8 key transfer, async parameters, CTL subject lookup and OID function enumeration
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <wincrypt.h>
#include <bcrypt.h>

#define CONTAINER L"LiberNTMessageKeysTest"
#define ENCODING (X509_ASN_ENCODING | PKCS_7_ASN_ENCODING)

static const BYTE Content[] = "LiberNT enveloped content";
static void
TestAsyncHandles(void)
{
    HCRYPTASYNC Async = (HCRYPTASYNC)0xdeadbeef;
    BOOL Ret;

    SetLastError(0xdeadbeef);
    Ret = CryptCreateAsyncHandle(0, &Async);
    ok(!Ret && GetLastError() == ERROR_CALL_NOT_IMPLEMENTED, "CryptCreateAsyncHandle: %d, %lu\n", Ret, GetLastError());

}

static void
TestPkcs8(HCRYPTPROV Prov)
{
    CRYPT_PKCS8_IMPORT_PARAMS Params;
    CRYPT_PRIVATE_KEY_INFO *Info = NULL;
    CERT_PUBLIC_KEY_INFO *Original = NULL, *Imported = NULL;
    HCRYPTPROV ImportedProv = 0;
    BYTE *Blob = NULL;
    DWORD Size = 0, InfoSize = 0, OriginalSize = 0, ImportedSize = 0;
    BOOL Ret;

    Ret = CryptExportPKCS8(Prov, AT_KEYEXCHANGE, szOID_RSA_RSA, 0, NULL, NULL, &Size);
    ok(Ret && Size > 100, "size query: %d, %lu, %#lx\n", Ret, Size, GetLastError());
    if (!Ret) return;
    Blob = HeapAlloc(GetProcessHeap(), 0, Size);
    Ret = CryptExportPKCS8(Prov, AT_KEYEXCHANGE, szOID_RSA_RSA, 0, NULL, Blob, &Size);
    ok(Ret && Blob[0] == 0x30, "export: %d, first byte %#x\n", Ret, Blob[0]);

    Ret = CryptDecodeObjectEx(X509_ASN_ENCODING, PKCS_PRIVATE_KEY_INFO, Blob, Size, CRYPT_DECODE_ALLOC_FLAG, NULL, &Info, &InfoSize);
    ok(Ret, "decoding PKCS_PRIVATE_KEY_INFO failed: %#lx\n", GetLastError());
    if (Ret)
    {
        ok(Info->Version == 0, "version %lu\n", Info->Version);
        ok(Info->Algorithm.pszObjId && !strcmp(Info->Algorithm.pszObjId, szOID_RSA_RSA), "algorithm %s\n", Info->Algorithm.pszObjId);
        ok(Info->PrivateKey.cbData > 100 && Info->PrivateKey.pbData[0] == 0x30, "private key %lu bytes\n", Info->PrivateKey.cbData);
        ok(Info->pAttributes && Info->pAttributes->cAttr == 1 && !strcmp(Info->pAttributes->rgAttr[0].pszObjId, szOID_KEY_USAGE) &&
           Info->pAttributes->rgAttr[0].cValue == 1 && Info->pAttributes->rgAttr[0].rgValue[0].cbData == 4 &&
           !memcmp(Info->pAttributes->rgAttr[0].rgValue[0].pbData, "\x03\x02\x00\x10", 4),
           "attributes %p, %lu\n", Info->pAttributes, Info->pAttributes ? Info->pAttributes->cAttr : 0);
        LocalFree(Info);
    }

    SetLastError(0xdeadbeef);
    Ret = CryptExportPKCS8(Prov, AT_KEYEXCHANGE, (LPSTR)szOID_ECC_PUBLIC_KEY, 0, NULL, NULL, &InfoSize);
    ok(!Ret, "exporting as an EC key succeeded\n");
    ok(GetLastError() == ERROR_UNSUPPORTED_TYPE, "EC export error %#lx\n", GetLastError());

    ZeroMemory(&Params, sizeof(Params));
    Params.PrivateKey.cbData = Size;
    Params.PrivateKey.pbData = Blob;
    Ret = CryptImportPKCS8(Params, CRYPT_EXPORTABLE, &ImportedProv, NULL);
    ok(Ret && ImportedProv, "CryptImportPKCS8: %d, %#lx\n", Ret, GetLastError());
    if (Ret && ImportedProv)
    {
        if (CryptExportPublicKeyInfo(Prov, AT_KEYEXCHANGE, X509_ASN_ENCODING, NULL, &OriginalSize) &&
            (Original = HeapAlloc(GetProcessHeap(), 0, OriginalSize)) &&
            CryptExportPublicKeyInfo(Prov, AT_KEYEXCHANGE, X509_ASN_ENCODING, Original, &OriginalSize) &&
            CryptExportPublicKeyInfo(ImportedProv, AT_KEYEXCHANGE, X509_ASN_ENCODING, NULL, &ImportedSize) &&
            (Imported = HeapAlloc(GetProcessHeap(), 0, ImportedSize)) &&
            CryptExportPublicKeyInfo(ImportedProv, AT_KEYEXCHANGE, X509_ASN_ENCODING, Imported, &ImportedSize))
        {
            ok(Original->PublicKey.cbData == Imported->PublicKey.cbData &&
               !memcmp(Original->PublicKey.pbData, Imported->PublicKey.pbData, Original->PublicKey.cbData),
               "the imported key has a different public key\n");
        }
        else
            ok(0, "exporting the public keys failed: %#lx\n", GetLastError());
        HeapFree(GetProcessHeap(), 0, Original);
        HeapFree(GetProcessHeap(), 0, Imported);
        CryptReleaseContext(ImportedProv, 0);
    }

    Params.PrivateKey.cbData = 3;
    ImportedProv = 0;
    SetLastError(0xdeadbeef);
    Ret = CryptImportPKCS8(Params, 0, &ImportedProv, NULL);
    ok(!Ret, "a truncated blob imported\n");
    HeapFree(GetProcessHeap(), 0, Blob);
}

static PCCERT_CONTEXT
CreateCert(HCRYPTPROV Prov)
{
    CRYPT_KEY_PROV_INFO KeyInfo;
    CERT_NAME_BLOB Subject = { 0 };
    BYTE Name[256];
    DWORD Size = sizeof(Name);

    if (!CertStrToNameW(X509_ASN_ENCODING, L"CN=LiberNT message test", CERT_X500_NAME_STR, NULL, Name, &Size, NULL))
        return NULL;
    Subject.cbData = Size;
    Subject.pbData = Name;
    ZeroMemory(&KeyInfo, sizeof(KeyInfo));
    KeyInfo.pwszContainerName = CONTAINER;
    KeyInfo.pwszProvName = MS_ENHANCED_PROV_W;
    KeyInfo.dwProvType = PROV_RSA_FULL;
    KeyInfo.dwKeySpec = AT_KEYEXCHANGE;
    return CertCreateSelfSignCertificate(Prov, &Subject, 0, &KeyInfo, NULL, NULL, NULL, NULL);
}

static void
TestMessages(PCCERT_CONTEXT Cert)
{
    HCERTSTORE Store = CertOpenStore(CERT_STORE_PROV_MEMORY, 0, 0, 0, NULL);
    HCERTSTORE Empty = CertOpenStore(CERT_STORE_PROV_MEMORY, 0, 0, 0, NULL);
    CRYPT_ENCRYPT_MESSAGE_PARA EncryptPara;
    CRYPT_DECRYPT_MESSAGE_PARA DecryptPara;
    CRYPT_SIGN_MESSAGE_PARA SignPara;
    CRYPT_VERIFY_MESSAGE_PARA VerifyPara;
    PCCERT_CONTEXT Xchg = NULL, Signer = NULL;
    const BYTE *Data[1] = { Content };
    DWORD DataSize[1] = { sizeof(Content) };
    BYTE Enveloped[4096], Signed[4096], Both[8192], Out[512];
    DWORD EnvelopedSize = sizeof(Enveloped), SignedSize = sizeof(Signed), BothSize = sizeof(Both), OutSize;
    DWORD MsgType, InnerType;
    BOOL Ret;

    CertAddCertificateContextToStore(Store, Cert, CERT_STORE_ADD_ALWAYS, NULL);

    ZeroMemory(&EncryptPara, sizeof(EncryptPara));
    EncryptPara.cbSize = sizeof(EncryptPara);
    EncryptPara.dwMsgEncodingType = ENCODING;
    EncryptPara.ContentEncryptionAlgorithm.pszObjId = szOID_RSA_RC4;
    Ret = CryptEncryptMessage(&EncryptPara, 1, &Cert, Content, sizeof(Content), Enveloped, &EnvelopedSize);
    ok(Ret, "CryptEncryptMessage failed: %#lx\n", GetLastError());
    if (!Ret) goto done;

    ZeroMemory(&DecryptPara, sizeof(DecryptPara));
    DecryptPara.cbSize = sizeof(DecryptPara);
    DecryptPara.dwMsgAndCertEncodingType = ENCODING;
    DecryptPara.cCertStore = 1;
    DecryptPara.rghCertStore = &Store;

    OutSize = 0;
    Ret = CryptDecryptMessage(&DecryptPara, Enveloped, EnvelopedSize, NULL, &OutSize, NULL);
    ok(Ret && OutSize >= sizeof(Content), "size query: %d, %lu, %#lx\n", Ret, OutSize, GetLastError());
    OutSize = sizeof(Out);
    Ret = CryptDecryptMessage(&DecryptPara, Enveloped, EnvelopedSize, Out, &OutSize, &Xchg);
    ok(Ret && OutSize == sizeof(Content) && !memcmp(Out, Content, sizeof(Content)), "decrypt: %d, %lu, %#lx\n", Ret, OutSize, GetLastError());
    ok(Xchg != NULL && CertCompareCertificate(X509_ASN_ENCODING, Xchg->pCertInfo, Cert->pCertInfo), "exchange certificate %p\n", Xchg);
    if (Xchg) CertFreeCertificateContext(Xchg);

    DecryptPara.rghCertStore = &Empty;
    OutSize = sizeof(Out);
    SetLastError(0xdeadbeef);
    Ret = CryptDecryptMessage(&DecryptPara, Enveloped, EnvelopedSize, Out, &OutSize, &Xchg);
    ok(!Ret && GetLastError() == CRYPT_E_NO_DECRYPT_CERT && Xchg == NULL && OutSize == 0, "no key: %d, %#lx, %p, %lu\n", Ret, GetLastError(), Xchg, OutSize);
    DecryptPara.rghCertStore = &Store;
    DecryptPara.cbSize = 4;
    SetLastError(0xdeadbeef);
    Ret = CryptDecryptMessage(&DecryptPara, Enveloped, EnvelopedSize, Out, &OutSize, NULL);
    ok(!Ret && GetLastError() == E_INVALIDARG, "bad cbSize: %d, %#lx\n", Ret, GetLastError());
    DecryptPara.cbSize = sizeof(DecryptPara);

    ZeroMemory(&SignPara, sizeof(SignPara));
    SignPara.cbSize = sizeof(SignPara);
    SignPara.dwMsgEncodingType = ENCODING;
    SignPara.pSigningCert = Cert;
    SignPara.HashAlgorithm.pszObjId = szOID_OIWSEC_sha1;
    SignPara.cMsgCert = 1;
    SignPara.rgpMsgCert = &Cert;
    Ret = CryptSignMessage(&SignPara, FALSE, 1, Data, DataSize, Signed, &SignedSize);
    ok(Ret, "CryptSignMessage failed: %#lx\n", GetLastError());

    OutSize = sizeof(Out);
    SetLastError(0xdeadbeef);
    Ret = CryptDecryptMessage(&DecryptPara, Signed, SignedSize, Out, &OutSize, NULL);
    ok(!Ret && GetLastError() == CRYPT_E_UNEXPECTED_MSG_TYPE, "decrypting a signed message: %d, %#lx\n", Ret, GetLastError());

    ZeroMemory(&VerifyPara, sizeof(VerifyPara));
    VerifyPara.cbSize = sizeof(VerifyPara);
    VerifyPara.dwMsgAndCertEncodingType = ENCODING;

    OutSize = sizeof(Out);
    MsgType = InnerType = 0xdead;
    Ret = CryptDecodeMessage(CMSG_ALL_FLAGS, NULL, &VerifyPara, 0, Signed, SignedSize, 0, &MsgType, &InnerType, Out, &OutSize, NULL, &Signer);
    ok(Ret && MsgType == CMSG_SIGNED && InnerType == CMSG_DATA, "decode signed: %d, type %lu, inner %lu, %#lx\n", Ret, MsgType, InnerType, GetLastError());
    ok(Ret && OutSize == sizeof(Content) && !memcmp(Out, Content, sizeof(Content)), "decoded signed content\n");
    ok(Signer != NULL, "no signer certificate\n");
    if (Signer) CertFreeCertificateContext(Signer);
    SetLastError(0xdeadbeef);
    OutSize = sizeof(Out);
    Ret = CryptDecodeMessage(CMSG_ENVELOPED_FLAG, &DecryptPara, &VerifyPara, 0, Signed, SignedSize, 0, &MsgType, NULL, Out, &OutSize, NULL, NULL);
    ok(!Ret && GetLastError() == CRYPT_E_UNEXPECTED_MSG_TYPE && MsgType == CMSG_SIGNED, "type filter: %d, %#lx, %lu\n", Ret, GetLastError(), MsgType);
    OutSize = sizeof(Out);
    Ret = CryptDecodeMessage(CMSG_ENVELOPED_FLAG, &DecryptPara, NULL, 0, Enveloped, EnvelopedSize, 0, &MsgType, &InnerType, Out, &OutSize, &Xchg, NULL);
    ok(Ret && MsgType == CMSG_ENVELOPED && OutSize == sizeof(Content) && !memcmp(Out, Content, sizeof(Content)), "decode enveloped: %d, %lu, %#lx\n", Ret, MsgType, GetLastError());
    if (Xchg) CertFreeCertificateContext(Xchg);
    Xchg = NULL;

    Ret = CryptSignAndEncryptMessage(&SignPara, &EncryptPara, 1, &Cert, Content, sizeof(Content), Both, &BothSize);
    ok(Ret, "CryptSignAndEncryptMessage failed: %#lx\n", GetLastError());
    if (Ret)
    {
        OutSize = sizeof(Out);
        Ret = CryptDecryptAndVerifyMessageSignature(&DecryptPara, &VerifyPara, 0, Both, BothSize, Out, &OutSize, &Xchg, &Signer);
        ok(Ret && OutSize == sizeof(Content) && !memcmp(Out, Content, sizeof(Content)), "decrypt and verify: %d, %lu, %#lx\n", Ret, OutSize, GetLastError());
        ok(Xchg != NULL && Signer != NULL, "certificates %p %p\n", Xchg, Signer);
        if (Xchg) CertFreeCertificateContext(Xchg);
        if (Signer) CertFreeCertificateContext(Signer);
        OutSize = sizeof(Out);
        MsgType = InnerType = 0;
        Ret = CryptDecodeMessage(CMSG_ENVELOPED_FLAG, &DecryptPara, NULL, 0, Both, BothSize, 0, &MsgType, &InnerType, Out, &OutSize, NULL, NULL);
        ok(InnerType == CMSG_DATA, "the inner content of a signed and enveloped message: %d, %lu\n", Ret, InnerType);
        ok(!Ret && GetLastError() == ERROR_MORE_DATA && OutSize > sizeof(Out),
           "decoding the signed and enveloped message: %d, %#lx, %lu\n", Ret, GetLastError(), OutSize);
    }
    OutSize = sizeof(Out);
    SetLastError(0xdeadbeef);
    Ret = CryptDecryptAndVerifyMessageSignature(&DecryptPara, &VerifyPara, 0, Enveloped, EnvelopedSize, Out, &OutSize, NULL, NULL);
    ok(!Ret && GetLastError() == CRYPT_E_ASN1_BADTAG, "verifying an unsigned inner message: %d, %#lx\n", Ret, GetLastError());

done:
    CertCloseStore(Store, 0);
    CertCloseStore(Empty, 0);
}

static void
TestCtl(PCCERT_CONTEXT Cert)
{
    CMSG_SIGNED_ENCODE_INFO SignInfo = { sizeof(SignInfo) };
    CTL_INFO Info;
    CTL_ENTRY Entry;
    CTL_ANY_SUBJECT_INFO Any;
    char *Usage = szOID_PKIX_KP_SERVER_AUTH;
    BYTE Hash[20], Encoded[1024], Other[20] = { 1 };
    DWORD HashSize = sizeof(Hash), EncodedSize = sizeof(Encoded);
    PCCTL_CONTEXT Ctl;
    PCTL_ENTRY Found;

    if (!CertGetCertificateContextProperty(Cert, CERT_SHA1_HASH_PROP_ID, Hash, &HashSize)) return;
    ZeroMemory(&Info, sizeof(Info));
    ZeroMemory(&Entry, sizeof(Entry));
    Info.dwVersion = CTL_V1;
    Info.SubjectUsage.cUsageIdentifier = 1;
    Info.SubjectUsage.rgpszUsageIdentifier = &Usage;
    GetSystemTimeAsFileTime(&Info.ThisUpdate);
    Info.SubjectAlgorithm.pszObjId = szOID_OIWSEC_sha1;
    Entry.SubjectIdentifier.cbData = HashSize;
    Entry.SubjectIdentifier.pbData = Hash;
    Info.cCTLEntry = 1;
    Info.rgCTLEntry = &Entry;
    if (!CryptMsgEncodeAndSignCTL(ENCODING, &Info, &SignInfo, 0, Encoded, &EncodedSize))
    {
        skip("CryptMsgEncodeAndSignCTL failed: %#lx\n", GetLastError());
        return;
    }
    Ctl = CertCreateCTLContext(ENCODING, Encoded, EncodedSize);
    ok(Ctl != NULL, "CertCreateCTLContext failed: %#lx\n", GetLastError());
    if (!Ctl) return;

    Found = CertFindSubjectInCTL(ENCODING, CTL_CERT_SUBJECT_TYPE, (void *)Cert, Ctl, 0);
    ok(Found != NULL && Found->SubjectIdentifier.cbData == HashSize && !memcmp(Found->SubjectIdentifier.pbData, Hash, HashSize),
       "the certificate was not found in the CTL\n");
    ZeroMemory(&Any, sizeof(Any));
    Any.SubjectAlgorithm.pszObjId = szOID_OIWSEC_sha1;
    Any.SubjectIdentifier.cbData = HashSize;
    Any.SubjectIdentifier.pbData = Hash;
    ok(CertFindSubjectInCTL(ENCODING, CTL_ANY_SUBJECT_TYPE, &Any, Ctl, 0) != NULL, "the identifier was not found\n");
    Any.SubjectIdentifier.pbData = Other;
    SetLastError(0xdeadbeef);
    ok(CertFindSubjectInCTL(ENCODING, CTL_ANY_SUBJECT_TYPE, &Any, Ctl, 0) == NULL, "a missing identifier was found\n");
    trace("missing subject error %#lx\n", GetLastError());
    Any.SubjectIdentifier.pbData = Hash;
    Any.SubjectAlgorithm.pszObjId = szOID_RSA_MD5;
    ok(CertFindSubjectInCTL(ENCODING, CTL_ANY_SUBJECT_TYPE, &Any, Ctl, 0) == NULL, "a subject of another algorithm was found\n");
    CertFreeCTLContext(Ctl);
}

static LONG EnumCalls;

static BOOL WINAPI
EnumCallback(DWORD Encoding, LPCSTR Func, LPCSTR Oid, DWORD Count, const DWORD Types[], LPCWSTR const Names[],
             const BYTE * const Datas[], const DWORD Sizes[], void *Arg)
{
    DWORD i;

    InterlockedIncrement(&EnumCalls);
    if (Arg == (void *)1)
    {
        for (i = 0; i < Count; i++)
            if (!lstrcmpiW(Names[i], L"Dll") && Types[i] == REG_SZ && !lstrcmpiW((LPCWSTR)Datas[i], L"lntoidtest.dll"))
                InterlockedExchangeAdd(&EnumCalls, 100);
        return TRUE;
    }
    return FALSE;
}

static void
TestEnumOidFunction(void)
{
    BOOL Ret;

    if (!CryptRegisterOIDFunction(X509_ASN_ENCODING, "LiberNTTestFunc", "1.3.6.1.4.1.99999.1", L"lntoidtest.dll", "TestEntry"))
    {
        skip("CryptRegisterOIDFunction failed: %lu\n", GetLastError());
        return;
    }
    EnumCalls = 0;
    Ret = CryptEnumOIDFunction(X509_ASN_ENCODING, "LiberNTTestFunc", "1.3.6.1.4.1.99999.1", 0, (void *)1, EnumCallback);
    ok(Ret && EnumCalls == 101, "enumerating the registered function: %d, %ld\n", Ret, EnumCalls);
    EnumCalls = 0;
    Ret = CryptEnumOIDFunction(CRYPT_MATCH_ANY_ENCODING_TYPE, "LiberNTTestFunc", NULL, 0, (void *)1, EnumCallback);
    ok(Ret && EnumCalls == 101, "any encoding and OID: %d, %ld\n", Ret, EnumCalls);
    EnumCalls = 0;
    Ret = CryptEnumOIDFunction(X509_ASN_ENCODING, "LiberNTTestFunc", NULL, 0, NULL, EnumCallback);
    ok(Ret && EnumCalls == 1, "a callback returning FALSE: %d, %ld\n", Ret, EnumCalls);
    EnumCalls = 0;
    Ret = CryptEnumOIDFunction(X509_ASN_ENCODING, "LiberNTNoSuchFunc", NULL, 0, (void *)1, EnumCallback);
    ok(Ret && EnumCalls == 0, "an unregistered function: %d, %ld\n", Ret, EnumCalls);
    CryptUnregisterOIDFunction(X509_ASN_ENCODING, "LiberNTTestFunc", "1.3.6.1.4.1.99999.1");
}

static void
TestBCryptExport(void)
{
    BCRYPT_ALG_HANDLE Alg;
    BCRYPT_KEY_HANDLE Key = NULL, Imported = NULL;
    CERT_PUBLIC_KEY_INFO *Info;
    DWORD Size = 0;
    BOOL Ret;

    if (!BCryptOpenAlgorithmProvider(&Alg, BCRYPT_RSA_ALGORITHM, NULL, 0))
    {
        if (!BCryptGenerateKeyPair(Alg, &Key, 1024, 0) && !BCryptFinalizeKeyPair(Key, 0))
        {
            Ret = CryptExportPublicKeyInfoFromBCryptKeyHandle(Key, X509_ASN_ENCODING, NULL, 0, NULL, NULL, &Size);
            ok(Ret && Size > sizeof(CERT_PUBLIC_KEY_INFO), "RSA size query: %d, %lu, %#lx\n", Ret, Size, GetLastError());
            Info = HeapAlloc(GetProcessHeap(), 0, Size);
            Ret = CryptExportPublicKeyInfoFromBCryptKeyHandle(Key, X509_ASN_ENCODING, NULL, 0, NULL, Info, &Size);
            ok(Ret && !strcmp(Info->Algorithm.pszObjId, szOID_RSA_RSA), "RSA export: %d %s\n", Ret, Ret ? Info->Algorithm.pszObjId : "");
            if (Ret)
            {
                ok(CryptImportPublicKeyInfoEx2(X509_ASN_ENCODING, Info, 0, NULL, &Imported), "importing the exported RSA key failed: %#lx\n", GetLastError());
                if (Imported) BCryptDestroyKey(Imported);
                Imported = NULL;
            }
            Size = 4;
            SetLastError(0xdeadbeef);
            Ret = CryptExportPublicKeyInfoFromBCryptKeyHandle(Key, X509_ASN_ENCODING, NULL, 0, NULL, Info, &Size);
            ok(!Ret && GetLastError() == ERROR_MORE_DATA && Size > 4, "small buffer: %d, %lu, %lu\n", Ret, GetLastError(), Size);
            HeapFree(GetProcessHeap(), 0, Info);
            BCryptDestroyKey(Key);
            Key = NULL;
        }
        BCryptCloseAlgorithmProvider(Alg, 0);
    }

    if (!BCryptOpenAlgorithmProvider(&Alg, BCRYPT_ECDSA_P256_ALGORITHM, NULL, 0))
    {
        if (!BCryptGenerateKeyPair(Alg, &Key, 256, 0) && !BCryptFinalizeKeyPair(Key, 0))
        {
            Size = 0;
            Ret = CryptExportPublicKeyInfoFromBCryptKeyHandle(Key, X509_ASN_ENCODING, NULL, 0, NULL, NULL, &Size);
            ok(Ret, "ECC size query failed: %#lx\n", GetLastError());
            Info = HeapAlloc(GetProcessHeap(), 0, Size);
            Ret = CryptExportPublicKeyInfoFromBCryptKeyHandle(Key, X509_ASN_ENCODING, NULL, 0, NULL, Info, &Size);
            ok(Ret && !strcmp(Info->Algorithm.pszObjId, szOID_ECC_PUBLIC_KEY), "ECC export: %d\n", Ret);
            if (Ret)
            {
                ok(Info->PublicKey.cbData == 65 && Info->PublicKey.pbData[0] == 0x04, "ECC point %lu bytes, first %#x\n",
                   Info->PublicKey.cbData, Info->PublicKey.pbData[0]);
                ok(CryptImportPublicKeyInfoEx2(X509_ASN_ENCODING, Info, 0, NULL, &Imported), "importing the exported ECC key failed: %#lx\n", GetLastError());
                if (Imported) BCryptDestroyKey(Imported);
            }
            HeapFree(GetProcessHeap(), 0, Info);
            BCryptDestroyKey(Key);
        }
        BCryptCloseAlgorithmProvider(Alg, 0);
    }
    SetLastError(0xdeadbeef);
    ok(!CryptExportPublicKeyInfoFromBCryptKeyHandle(NULL, X509_ASN_ENCODING, NULL, 0, NULL, NULL, &Size), "a NULL key was exported\n");
}

static void
TestKeySignatures(HCRYPTPROV Prov)
{
    CRYPT_KEY_SIGN_MESSAGE_PARA SignPara;
    CRYPT_KEY_VERIFY_MESSAGE_PARA VerifyPara;
    CERT_PUBLIC_KEY_INFO *Public = NULL;
    BYTE Signed[2048], Out[256];
    DWORD SignedSize = sizeof(Signed), OutSize, PublicSize = 0;
    BOOL Ret;

    ZeroMemory(&SignPara, sizeof(SignPara));
    SignPara.cbSize = sizeof(SignPara);
    SignPara.dwMsgAndCertEncodingType = ENCODING;
    SignPara.hCryptProv = Prov;
    SignPara.dwKeySpec = AT_KEYEXCHANGE;
    SignPara.HashAlgorithm.pszObjId = szOID_NIST_sha256;
    SignPara.PubKeyAlgorithm.pszObjId = szOID_RSA_RSA;
    Ret = CryptSignMessageWithKey(&SignPara, Content, sizeof(Content), Signed, &SignedSize);
    ok(Ret && SignedSize > sizeof(Content), "CryptSignMessageWithKey: %d, %lu, %#lx\n", Ret, SignedSize, GetLastError());
    if (!Ret) return;

    if (!CryptExportPublicKeyInfo(Prov, AT_KEYEXCHANGE, X509_ASN_ENCODING, NULL, &PublicSize)) return;
    Public = HeapAlloc(GetProcessHeap(), 0, PublicSize);
    CryptExportPublicKeyInfo(Prov, AT_KEYEXCHANGE, X509_ASN_ENCODING, Public, &PublicSize);

    ZeroMemory(&VerifyPara, sizeof(VerifyPara));
    VerifyPara.cbSize = sizeof(VerifyPara);
    VerifyPara.dwMsgEncodingType = ENCODING;
    OutSize = sizeof(Out);
    Ret = CryptVerifyMessageSignatureWithKey(&VerifyPara, Public, Signed, SignedSize, Out, &OutSize);
    ok(Ret && OutSize == sizeof(Content) && !memcmp(Out, Content, sizeof(Content)), "verify: %d, %lu, %#lx\n", Ret, OutSize, GetLastError());
    OutSize = sizeof(Out);
    Ret = CryptVerifyMessageSignatureWithKey(&VerifyPara, NULL, Signed, SignedSize, Out, &OutSize);
    ok(Ret && OutSize == sizeof(Content), "decode without a key: %d, %lu, %#lx\n", Ret, OutSize, GetLastError());
    Signed[SignedSize - 3] ^= 0x55;
    OutSize = sizeof(Out);
    SetLastError(0xdeadbeef);
    Ret = CryptVerifyMessageSignatureWithKey(&VerifyPara, Public, Signed, SignedSize, Out, &OutSize);
    ok(!Ret && OutSize == 0, "a corrupted signature verified: %d, %#lx\n", Ret, GetLastError());
    VerifyPara.cbSize = 0;
    SetLastError(0xdeadbeef);
    Ret = CryptVerifyMessageSignatureWithKey(&VerifyPara, Public, Signed, SignedSize, Out, &OutSize);
    ok(!Ret && GetLastError() == E_INVALIDARG, "bad cbSize: %d, %#lx\n", Ret, GetLastError());
    HeapFree(GetProcessHeap(), 0, Public);
}

START_TEST(MessageKeys)
{
    HCRYPTPROV Prov = 0;
    HCRYPTKEY Key = 0;
    PCCERT_CONTEXT Cert;

    TestAsyncHandles();
    TestEnumOidFunction();
    TestBCryptExport();

    CryptAcquireContextW(&Prov, CONTAINER, MS_ENHANCED_PROV_W, PROV_RSA_FULL, CRYPT_DELETEKEYSET);
    Prov = 0;
    if (!CryptAcquireContextW(&Prov, CONTAINER, MS_ENHANCED_PROV_W, PROV_RSA_FULL, CRYPT_NEWKEYSET))
    {
        skip("no key container: %#lx\n", GetLastError());
        return;
    }
    ok(CryptGenKey(Prov, AT_KEYEXCHANGE, CRYPT_EXPORTABLE | (1024 << 16), &Key), "CryptGenKey failed: %#lx\n", GetLastError());
    if (Key) CryptDestroyKey(Key);

    trace("%s\n", "TestPkcs8");
    TestPkcs8(Prov);
    TestKeySignatures(Prov);
    Cert = CreateCert(Prov);
    ok(Cert != NULL, "CertCreateSelfSignCertificate failed: %#lx\n", GetLastError());
    if (Cert)
    {
        TestMessages(Cert);
        TestCtl(Cert);
        CertFreeCertificateContext(Cert);
    }
    CryptReleaseContext(Prov, 0);
    CryptAcquireContextW(&Prov, CONTAINER, MS_ENHANCED_PROV_W, PROV_RSA_FULL, CRYPT_DELETEKEYSET);
}
