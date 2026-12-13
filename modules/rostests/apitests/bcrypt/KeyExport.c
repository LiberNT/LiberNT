/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test BCryptExportKey with blob types of another key family
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <bcrypt.h>

static BCRYPT_KEY_HANDLE
GenerateKey(LPCWSTR Algorithm, ULONG Bits, BCRYPT_ALG_HANDLE *Alg)
{
    BCRYPT_KEY_HANDLE Key = NULL;

    if (BCryptOpenAlgorithmProvider(Alg, Algorithm, NULL, 0))
        return NULL;
    if (BCryptGenerateKeyPair(*Alg, &Key, Bits, 0) || BCryptFinalizeKeyPair(Key, 0))
    {
        if (Key)
            BCryptDestroyKey(Key);
        BCryptCloseAlgorithmProvider(*Alg, 0);
        return NULL;
    }
    return Key;
}

static void
TestForeignBlob(BCRYPT_KEY_HANDLE Key, LPCWSTR Own, LPCWSTR Foreign, const char *Name)
{
    BYTE Buffer[4096];
    ULONG Size = 0xdeadbeef;
    NTSTATUS Status;

    Status = BCryptExportKey(Key, NULL, Own, NULL, 0, &Size, 0);
    ok(Status == STATUS_SUCCESS && Size > 0 && Size < sizeof(Buffer), "%s, own blob size: %#lx, %lu\n", Name, Status, Size);

    Size = 0xdeadbeef;
    Status = BCryptExportKey(Key, NULL, Foreign, NULL, 0, &Size, 0);
    ok(Status == STATUS_NOT_SUPPORTED, "%s, foreign blob size query: %#lx\n", Name, Status);

    Size = 0xdeadbeef;
    memset(Buffer, 0xcc, sizeof(Buffer));
    Status = BCryptExportKey(Key, NULL, Foreign, Buffer, 16, &Size, 0);
    ok(Status == STATUS_NOT_SUPPORTED, "%s, foreign blob into 16 bytes: %#lx\n", Name, Status);
    ok(Buffer[16] == 0xcc, "%s, the export wrote past the buffer\n", Name);
}

START_TEST(KeyExport)
{
    BCRYPT_ALG_HANDLE Alg;
    BCRYPT_KEY_HANDLE Key;

    Key = GenerateKey(BCRYPT_ECDSA_P256_ALGORITHM, 256, &Alg);
    ok(Key != NULL, "no P-256 key\n");
    if (Key)
    {
        TestForeignBlob(Key, BCRYPT_ECCPUBLIC_BLOB, BCRYPT_RSAPUBLIC_BLOB, "P-256 as RSA");
        TestForeignBlob(Key, BCRYPT_ECCPUBLIC_BLOB, BCRYPT_DSA_PUBLIC_BLOB, "P-256 as DSA");
        BCryptDestroyKey(Key);
        BCryptCloseAlgorithmProvider(Alg, 0);
    }

    Key = GenerateKey(BCRYPT_RSA_ALGORITHM, 1024, &Alg);
    ok(Key != NULL, "no RSA key\n");
    if (Key)
    {
        TestForeignBlob(Key, BCRYPT_RSAPUBLIC_BLOB, BCRYPT_ECCPUBLIC_BLOB, "RSA as ECC");
        TestForeignBlob(Key, BCRYPT_RSAPUBLIC_BLOB, BCRYPT_DH_PUBLIC_BLOB, "RSA as DH");
        BCryptDestroyKey(Key);
        BCryptCloseAlgorithmProvider(Alg, 0);
    }
}
