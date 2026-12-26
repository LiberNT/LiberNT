/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the byte order of Curve25519 keys and secrets
 * COPYRIGHT:   Copyright 2026 Rivaldo Freitas de Carvalho <rivaldo.freitas.106@gmail.com>
 */

#include <apitest.h>
#include <ntstatus.h>
#include <bcrypt.h>

static const BYTE PublicX1[32] =
{
    0xff, 0x98, 0x31, 0x55, 0x64, 0xa2, 0xbf, 0x10,
    0xdb, 0x2e, 0xd6, 0x0d, 0xfe, 0x07, 0xec, 0xa2,
    0x85, 0x4d, 0xc3, 0x61, 0xcd, 0xbb, 0x3a, 0xf7,
    0xdc, 0x64, 0xa2, 0xc2, 0x58, 0xcd, 0xdb, 0x33
};

static const BYTE PrivateD1[32] =
{
    0x98, 0x65, 0xa9, 0x99, 0xc6, 0xfb, 0x6f, 0x9e,
    0x5e, 0x5a, 0x5c, 0x82, 0xbf, 0x0c, 0x6c, 0x2a,
    0x3c, 0x0c, 0xa9, 0xa8, 0xb4, 0xc7, 0xfe, 0x15,
    0x28, 0xc2, 0x47, 0xa8, 0xba, 0xe2, 0x92, 0x4e
};

static const BYTE PublicX2[32] =
{
    0xcb, 0xa9, 0x50, 0xf0, 0x78, 0x2b, 0x2b, 0xe3,
    0x73, 0xd0, 0x08, 0x10, 0x59, 0x63, 0xdd, 0x5e,
    0x93, 0x14, 0x19, 0xc6, 0xe9, 0xb8, 0x74, 0x38,
    0x88, 0xca, 0x07, 0xf1, 0x99, 0x93, 0x6e, 0x47
};

static const BYTE SecretRaw[32] =
{
    0x2d, 0x4d, 0xe3, 0x28, 0x8a, 0x00, 0xc5, 0xc5,
    0xd5, 0x86, 0x9b, 0xdb, 0xb7, 0x58, 0xb7, 0xee,
    0x5a, 0xcb, 0xbd, 0x2a, 0x4d, 0xb8, 0x31, 0x87,
    0x52, 0x40, 0x21, 0xb4, 0xae, 0xfa, 0xd5, 0xd1
};

static const BYTE SecretSha256[32] =
{
    0x23, 0x98, 0x67, 0xbf, 0xac, 0x53, 0xbd, 0x90,
    0x60, 0x1e, 0x8b, 0x9c, 0x0e, 0x68, 0x45, 0x84,
    0xe5, 0x90, 0x3a, 0x6a, 0x8f, 0xac, 0x27, 0x88,
    0xa0, 0x51, 0x39, 0xf3, 0xec, 0x72, 0x4c, 0x9b
};

static
BCRYPT_KEY_HANDLE
ImportKey(
    _In_ BCRYPT_ALG_HANDLE Alg,
    _In_ LPCWSTR BlobType,
    _In_ ULONG Magic,
    _In_reads_bytes_(32) const BYTE *X,
    _In_reads_bytes_opt_(32) const BYTE *D)
{
    BYTE Blob[sizeof(BCRYPT_ECCKEY_BLOB) + 96] = {0};
    PBCRYPT_ECCKEY_BLOB EccBlob = (PBCRYPT_ECCKEY_BLOB)Blob;
    BCRYPT_KEY_HANDLE Key = NULL;
    ULONG Length = 0;
    NTSTATUS Status;

    EccBlob->dwMagic = Magic;
    EccBlob->cbKey = 32;
    memcpy((BYTE *)(EccBlob + 1), X, 32);
    if (D)
        memcpy((BYTE *)(EccBlob + 1) + 64, D, 32);

    Length = sizeof(BCRYPT_ECCKEY_BLOB) + (D ? 96 : 64);
    Status = BCryptImportKeyPair(Alg, NULL, BlobType, &Key, Blob, Length, 0);
    ok(Status == STATUS_SUCCESS, "import key pair: %#lx\n", Status);
    return Status == STATUS_SUCCESS ? Key : NULL;
}

START_TEST(Curve25519)
{
    BCRYPT_ALG_HANDLE Alg = NULL;
    BCRYPT_KEY_HANDLE Private = NULL;
    BCRYPT_KEY_HANDLE Public = NULL;
    BCRYPT_SECRET_HANDLE Secret = NULL;
    BYTE Buffer[sizeof(BCRYPT_ECCKEY_BLOB) + 96] = {0};
    BYTE Output[32] = {0};
    PBCRYPT_ECCKEY_BLOB EccBlob = (PBCRYPT_ECCKEY_BLOB)Buffer;
    BCryptBuffer KdfBuffer = {0};
    BCryptBufferDesc Desc = {0};
    ULONG Length = 0;
    NTSTATUS Status;

    Status = BCryptOpenAlgorithmProvider(&Alg, BCRYPT_ECDH_ALGORITHM, NULL, 0);
    ok(Status == STATUS_SUCCESS, "open algorithm provider: %#lx\n", Status);
    if (Status != STATUS_SUCCESS)
    {
        skip("Curve25519 is not available\n");
        return;
    }

    Status = BCryptSetProperty(Alg, BCRYPT_ECC_CURVE_NAME, (PUCHAR)BCRYPT_ECC_CURVE_25519,
                               sizeof(BCRYPT_ECC_CURVE_25519), 0);
    ok(Status == STATUS_SUCCESS, "set Curve25519: %#lx\n", Status);
    if (Status != STATUS_SUCCESS)
    {
        BCryptCloseAlgorithmProvider(Alg, 0);
        skip("Curve25519 is not available\n");
        return;
    }

    Private = ImportKey(Alg, BCRYPT_ECCPRIVATE_BLOB,
                        BCRYPT_ECDH_PRIVATE_GENERIC_MAGIC, PublicX1, PrivateD1);
    Public = ImportKey(Alg, BCRYPT_ECCPUBLIC_BLOB,
                       BCRYPT_ECDH_PUBLIC_GENERIC_MAGIC, PublicX2, NULL);

    if (Private && Public)
    {
        memset(Buffer, 0, sizeof(Buffer));
        Length = 0;
        Status = BCryptExportKey(Private, NULL, BCRYPT_ECCPRIVATE_BLOB,
                                 Buffer, sizeof(Buffer), &Length, 0);
        ok(Status == STATUS_SUCCESS, "export private key: %#lx\n", Status);
        ok(Length == sizeof(BCRYPT_ECCKEY_BLOB) + 96, "private blob length: %lu\n", Length);
        ok(memcmp((BYTE *)(EccBlob + 1), PublicX1, 32) == 0, "private X byte order\n");
        ok(memcmp((BYTE *)(EccBlob + 1) + 64, PrivateD1, 32) == 0, "private d byte order\n");

        memset(Buffer, 0, sizeof(Buffer));
        Length = 0;
        Status = BCryptExportKey(Public, NULL, BCRYPT_ECCPUBLIC_BLOB,
                                 Buffer, sizeof(Buffer), &Length, 0);
        ok(Status == STATUS_SUCCESS, "export public key: %#lx\n", Status);
        ok(Length == sizeof(BCRYPT_ECCKEY_BLOB) + 64, "public blob length: %lu\n", Length);
        ok(memcmp((BYTE *)(EccBlob + 1), PublicX2, 32) == 0, "public X byte order\n");

        Status = BCryptSecretAgreement(Private, Public, &Secret, 0);
        ok(Status == STATUS_SUCCESS, "secret agreement: %#lx\n", Status);
        if (Status == STATUS_SUCCESS)
        {
            memset(Output, 0, sizeof(Output));
            Length = 0;
            Status = BCryptDeriveKey(Secret, BCRYPT_KDF_RAW_SECRET, NULL,
                                     Output, sizeof(Output), &Length, 0);
            ok(Status == STATUS_SUCCESS, "raw key derivation: %#lx\n", Status);
            ok(Length == 32, "raw secret length: %lu\n", Length);
            ok(memcmp(Output, SecretRaw, 32) == 0, "raw secret byte order\n");

            KdfBuffer.BufferType = KDF_HASH_ALGORITHM;
            KdfBuffer.cbBuffer = sizeof(BCRYPT_SHA256_ALGORITHM);
            KdfBuffer.pvBuffer = (PVOID)BCRYPT_SHA256_ALGORITHM;
            Desc.ulVersion = BCRYPTBUFFER_VERSION;
            Desc.cBuffers = 1;
            Desc.pBuffers = &KdfBuffer;

            memset(Output, 0, sizeof(Output));
            Length = 0;
            Status = BCryptDeriveKey(Secret, BCRYPT_KDF_HASH, &Desc,
                                     Output, sizeof(Output), &Length, 0);
            ok(Status == STATUS_SUCCESS, "hashed key derivation: %#lx\n", Status);
            ok(Length == 32, "hashed secret length: %lu\n", Length);
            ok(memcmp(Output, SecretSha256, 32) == 0, "hashed secret byte order\n");
            BCryptDestroySecret(Secret);
        }
    }

    if (Private)
        BCryptDestroyKey(Private);
    if (Public)
        BCryptDestroyKey(Public);
    BCryptCloseAlgorithmProvider(Alg, 0);
}
