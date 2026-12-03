/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for NCryptSecretAgreement and NCryptDeriveKey
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <ncrypt.h>
#include <bcrypt.h>

#define UNTOUCHED ((NCRYPT_SECRET_HANDLE)0x5555)

static
NCRYPT_KEY_HANDLE
CreateKey(
    _In_ NCRYPT_PROV_HANDLE Provider,
    _In_ PCWSTR Algorithm,
    _In_ BOOL Exportable)
{
    NCRYPT_KEY_HANDLE Key = 0;
    DWORD Policy = NCRYPT_ALLOW_PLAINTEXT_EXPORT_FLAG;
    SECURITY_STATUS Status;

    Status = NCryptCreatePersistedKey(Provider, &Key, Algorithm, NULL, 0, 0);
    ok(Status == ERROR_SUCCESS, "%ls: create %lx\n", Algorithm, Status);
    if (Status != ERROR_SUCCESS)
        return 0;
    if (Exportable)
    {
        Status = NCryptSetProperty(Key, NCRYPT_EXPORT_POLICY_PROPERTY, (PBYTE)&Policy, sizeof(Policy), 0);
        ok(Status == ERROR_SUCCESS, "%ls: export policy %lx\n", Algorithm, Status);
    }
    Status = NCryptFinalizeKey(Key, 0);
    ok(Status == ERROR_SUCCESS, "%ls: finalize %lx\n", Algorithm, Status);
    return Status == ERROR_SUCCESS ? Key : 0;
}

static
NCRYPT_KEY_HANDLE
ImportPublic(
    _In_ NCRYPT_PROV_HANDLE Provider,
    _In_ NCRYPT_KEY_HANDLE Key)
{
    NCRYPT_KEY_HANDLE Public = 0;
    BYTE Blob[256];
    DWORD Size = 0;
    SECURITY_STATUS Status;

    Status = NCryptExportKey(Key, 0, BCRYPT_ECCPUBLIC_BLOB, NULL, Blob, sizeof(Blob), &Size, 0);
    ok(Status == ERROR_SUCCESS, "export public %lx\n", Status);
    Status = NCryptImportKey(Provider, 0, BCRYPT_ECCPUBLIC_BLOB, NULL, &Public, Blob, Size, 0);
    ok(Status == ERROR_SUCCESS, "import public %lx\n", Status);
    return Public;
}

static
VOID
TestCurve(
    _In_ NCRYPT_PROV_HANDLE Provider,
    _In_ PCWSTR Algorithm,
    _In_ PCWSTR BcryptAlgorithm,
    _In_ ULONG SecretSize)
{
    NCRYPT_KEY_HANDLE A, B, APublic, BPublic;
    NCRYPT_SECRET_HANDLE SecretA = 0, SecretB = 0;
    BYTE Raw[80], Other[80], Blob[256];
    DWORD Size, OtherSize, BlobSize;
    BCryptBuffer Buffer;
    BCryptBufferDesc Desc;
    SECURITY_STATUS Status;

    A = CreateKey(Provider, Algorithm, TRUE);
    B = CreateKey(Provider, Algorithm, FALSE);
    if (!A || !B)
        return;
    APublic = ImportPublic(Provider, A);
    BPublic = ImportPublic(Provider, B);

    Status = NCryptSecretAgreement(A, BPublic, &SecretA, 0);
    ok(Status == ERROR_SUCCESS, "%ls: agreement %lx\n", Algorithm, Status);
    Status = NCryptSecretAgreement(B, APublic, &SecretB, NCRYPT_SILENT_FLAG);
    ok(Status == ERROR_SUCCESS, "%ls: agreement with the silent flag %lx\n", Algorithm, Status);
    if (!SecretA || !SecretB)
        return;

    Size = 0x5555;
    Status = NCryptDeriveKey(SecretA, BCRYPT_KDF_RAW_SECRET, NULL, NULL, 0, &Size, 0);
    ok(Status == ERROR_SUCCESS && Size == SecretSize, "%ls: raw size %lx %lu\n", Algorithm, Status, Size);
    Status = NCryptDeriveKey(SecretA, BCRYPT_KDF_RAW_SECRET, NULL, Raw, sizeof(Raw), &Size, 0);
    ok(Status == ERROR_SUCCESS && Size == SecretSize, "%ls: raw %lx %lu\n", Algorithm, Status, Size);
    Status = NCryptDeriveKey(SecretB, BCRYPT_KDF_RAW_SECRET, NULL, Other, sizeof(Other), &OtherSize, 0);
    ok(Status == ERROR_SUCCESS && OtherSize == Size && !memcmp(Raw, Other, Size), "%ls: raw secrets differ\n",
       Algorithm);
    memset(Other, 0xcc, sizeof(Other));
    Status = NCryptDeriveKey(SecretA, BCRYPT_KDF_RAW_SECRET, NULL, Other, 8, &OtherSize, 0);
    ok(Status == ERROR_SUCCESS && OtherSize == 8, "%ls: raw into 8 bytes %lx %lu\n", Algorithm, Status, OtherSize);
    ok(!memcmp(Other, Raw + Size - 8, 8) && Other[8] == 0xcc, "%ls: raw into 8 bytes is not the tail\n", Algorithm);

    Status = NCryptDeriveKey(SecretA, BCRYPT_KDF_HASH, NULL, Raw, sizeof(Raw), &Size, 0);
    ok(Status == ERROR_SUCCESS && Size == 20, "%ls: hash %lx %lu\n", Algorithm, Status, Size);
    Status = NCryptDeriveKey(SecretB, BCRYPT_KDF_HASH, NULL, Other, sizeof(Other), &OtherSize, 0);
    ok(Status == ERROR_SUCCESS && OtherSize == Size && !memcmp(Raw, Other, Size), "%ls: hashes differ\n", Algorithm);
    Buffer.BufferType = KDF_HASH_ALGORITHM;
    Buffer.pvBuffer = (PVOID)BCRYPT_SHA256_ALGORITHM;
    Buffer.cbBuffer = sizeof(BCRYPT_SHA256_ALGORITHM);
    Desc.ulVersion = BCRYPTBUFFER_VERSION;
    Desc.cBuffers = 1;
    Desc.pBuffers = &Buffer;
    Status = NCryptDeriveKey(SecretA, BCRYPT_KDF_HASH, &Desc, Raw, sizeof(Raw), &Size, 0x1);
    ok(Status == ERROR_SUCCESS && Size == 32, "%ls: SHA-256 hash %lx %lu\n", Algorithm, Status, Size);
    Status = NCryptDeriveKey(SecretB, BCRYPT_KDF_HASH, &Desc, Other, sizeof(Other), &OtherSize, 0);
    ok(Status == ERROR_SUCCESS && OtherSize == Size && !memcmp(Raw, Other, Size), "%ls: SHA-256 hashes differ\n",
       Algorithm);

    Status = NCryptExportKey(A, 0, BCRYPT_ECCPRIVATE_BLOB, NULL, Blob, sizeof(Blob), &BlobSize, 0);
    ok(Status == ERROR_SUCCESS, "%ls: private export %lx\n", Algorithm, Status);
    Status = NCryptExportKey(B, 0, BCRYPT_ECCPRIVATE_BLOB, NULL, Blob, sizeof(Blob), &BlobSize, 0);
    ok(Status == NTE_NOT_SUPPORTED, "%ls: private export without the policy %lx\n", Algorithm, Status);
    Status = NCryptExportKey(A, 0, BCRYPT_ECCPRIVATE_BLOB, NULL, Blob, sizeof(Blob), &BlobSize, 0);
    if (Status == ERROR_SUCCESS)
    {
        BCRYPT_ALG_HANDLE Alg;
        BCRYPT_KEY_HANDLE BcryptA, BcryptB;
        BCRYPT_SECRET_HANDLE BcryptSecret;
        BYTE PublicBlob[256];
        DWORD PublicSize;

        NCryptDeriveKey(SecretA, BCRYPT_KDF_RAW_SECRET, NULL, Raw, sizeof(Raw), &Size, 0);
        ok(BCryptOpenAlgorithmProvider(&Alg, BcryptAlgorithm, NULL, 0) == 0, "open %ls\n", BcryptAlgorithm);
        ok(BCryptImportKeyPair(Alg, NULL, BCRYPT_ECCPRIVATE_BLOB, &BcryptA, Blob, BlobSize, 0) == 0, "import A\n");
        NCryptExportKey(B, 0, BCRYPT_ECCPUBLIC_BLOB, NULL, PublicBlob, sizeof(PublicBlob), &PublicSize, 0);
        ok(BCryptImportKeyPair(Alg, NULL, BCRYPT_ECCPUBLIC_BLOB, &BcryptB, PublicBlob, PublicSize, 0) == 0,
           "import B\n");
        ok(BCryptSecretAgreement(BcryptA, BcryptB, &BcryptSecret, 0) == 0, "bcrypt agreement\n");
        ok(BCryptDeriveKey(BcryptSecret, BCRYPT_KDF_RAW_SECRET, NULL, Other, sizeof(Other), &OtherSize, 0) == 0,
           "bcrypt raw\n");
        ok(OtherSize == Size && !memcmp(Raw, Other, Size), "%ls: the bcrypt raw secret differs\n", Algorithm);
        BCryptDestroySecret(BcryptSecret);
        BCryptDestroyKey(BcryptA);
        BCryptDestroyKey(BcryptB);
        BCryptCloseAlgorithmProvider(Alg, 0);
    }

    ok(NCryptFreeObject(SecretA) == ERROR_SUCCESS, "%ls: free\n", Algorithm);
    ok(NCryptFreeObject(SecretB) == ERROR_SUCCESS, "%ls: free\n", Algorithm);
    NCryptFreeObject(APublic);
    NCryptFreeObject(BPublic);
    NCryptFreeObject(A);
    NCryptFreeObject(B);
}

START_TEST(SecretAgreement)
{
    NCRYPT_PROV_HANDLE Provider = 0;
    NCRYPT_KEY_HANDLE A, B, BPublic, Rsa;
    NCRYPT_SECRET_HANDLE Secret, Other;
    BYTE Output[64];
    DWORD Size;
    SECURITY_STATUS Status;

    Status = NCryptOpenStorageProvider(&Provider, MS_KEY_STORAGE_PROVIDER, 0);
    ok(Status == ERROR_SUCCESS, "open %lx\n", Status);
    if (Status != ERROR_SUCCESS)
        return;

    TestCurve(Provider, NCRYPT_ECDH_P256_ALGORITHM, BCRYPT_ECDH_P256_ALGORITHM, 32);
    TestCurve(Provider, NCRYPT_ECDH_P384_ALGORITHM, BCRYPT_ECDH_P384_ALGORITHM, 48);

    A = CreateKey(Provider, NCRYPT_ECDH_P256_ALGORITHM, FALSE);
    B = CreateKey(Provider, NCRYPT_ECDH_P256_ALGORITHM, FALSE);
    Rsa = CreateKey(Provider, NCRYPT_RSA_ALGORITHM, FALSE);
    if (!A || !B || !Rsa)
        return;
    BPublic = ImportPublic(Provider, B);

    Secret = UNTOUCHED;
    Status = NCryptSecretAgreement(A, B, &Secret, 0);
    ok(Status == ERROR_SUCCESS, "two private keys: %lx\n", Status);
    if (Status == ERROR_SUCCESS)
        NCryptFreeObject(Secret);
    Secret = UNTOUCHED;
    Status = NCryptSecretAgreement(BPublic, A, &Secret, 0);
    ok(Status == NTE_NO_KEY, "public key as the private one: %lx\n", Status);
    ok(Secret == UNTOUCHED, "public key as the private one: %Ix\n", (UINT_PTR)Secret);
    Status = NCryptSecretAgreement(0, BPublic, &Secret, 0);
    ok(Status == NTE_INVALID_HANDLE, "no private key: %lx\n", Status);
    Status = NCryptSecretAgreement(A, 0, &Secret, 0);
    ok(Status == NTE_INVALID_HANDLE, "no public key: %lx\n", Status);
    Status = NCryptSecretAgreement(A, BPublic, &Secret, 0x1);
    ok(Status == NTE_BAD_FLAGS, "flag 1: %lx\n", Status);
    Status = NCryptSecretAgreement(Rsa, BPublic, &Secret, 0);
    ok(Status == NTE_BAD_ALGID, "RSA key: %lx\n", Status);
    ok(Secret == UNTOUCHED, "failed agreements: %Ix\n", (UINT_PTR)Secret);

    Secret = 0;
    Status = NCryptSecretAgreement(A, BPublic, &Secret, 0);
    ok(Status == ERROR_SUCCESS, "agreement: %lx\n", Status);
    if (Status == ERROR_SUCCESS)
    {
        BCryptBuffer Buffer;
        BCryptBufferDesc Desc;

        Buffer.BufferType = KDF_HASH_ALGORITHM;
        Buffer.pvBuffer = (PVOID)BCRYPT_SHA256_ALGORITHM;
        Buffer.cbBuffer = sizeof(BCRYPT_SHA256_ALGORITHM);
        Desc.ulVersion = BCRYPTBUFFER_VERSION;
        Desc.cBuffers = 1;
        Desc.pBuffers = &Buffer;
        Status = NCryptDeriveKey(Secret, BCRYPT_KDF_HMAC, &Desc, Output, sizeof(Output), &Size, 0);
        ok(Status == NTE_INVALID_PARAMETER, "HMAC without a key: %lx\n", Status);
        Status = NCryptDeriveKey(Secret, BCRYPT_KDF_TLS_PRF, NULL, Output, sizeof(Output), &Size, 0);
        ok(Status == NTE_INVALID_PARAMETER, "TLS PRF without parameters: %lx\n", Status);
        Status = NCryptDeriveKey(Secret, L"BOGUS", NULL, Output, sizeof(Output), &Size, 0);
        ok(Status == NTE_NOT_SUPPORTED, "unknown KDF: %lx\n", Status);
        Status = NCryptDeriveKey(Secret, NULL, NULL, Output, sizeof(Output), &Size, 0);
        ok(Status == HRESULT_FROM_WIN32(RPC_X_NULL_REF_POINTER), "no KDF: %lx\n", Status);
        Status = NCryptDeriveKey(Secret, BCRYPT_KDF_RAW_SECRET, NULL, Output, sizeof(Output), NULL, 0);
        ok(Status == HRESULT_FROM_WIN32(RPC_X_NULL_REF_POINTER), "no length: %lx\n", Status);
        Status = NCryptDeriveKey(0, BCRYPT_KDF_RAW_SECRET, NULL, Output, sizeof(Output), &Size, 0);
        ok(Status == NTE_INVALID_HANDLE, "no secret: %lx\n", Status);
        Status = NCryptDeriveKey((NCRYPT_SECRET_HANDLE)A, BCRYPT_KDF_RAW_SECRET, NULL, Output, sizeof(Output), &Size,
                                 0);
        ok(Status == NTE_INVALID_HANDLE, "key as a secret: %lx\n", Status);
        Status = NCryptDeriveKey(Secret, BCRYPT_KDF_RAW_SECRET, NULL, Output, sizeof(Output), &Size,
                                 KDF_USE_SECRET_AS_HMAC_KEY_FLAG);
        ok(Status == ERROR_SUCCESS, "HMAC key flag: %lx\n", Status);
        Other = Secret;
        ok(NCryptFreeObject(Other) == ERROR_SUCCESS, "free\n");
    }
    NCryptFreeObject(BPublic);
    NCryptFreeObject(A);
    NCryptFreeObject(B);
    NCryptFreeObject(Rsa);
    NCryptFreeObject(Provider);
}
