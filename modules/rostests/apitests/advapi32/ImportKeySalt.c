/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the salt of imported 40-bit keys
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#include <wincrypt.h>

typedef struct _KEY_BLOB
{
    BLOBHEADER Header;
    DWORD Size;
    BYTE Key[5];
} KEY_BLOB;

static
VOID
CheckKey(HCRYPTKEY Key, DWORD SaltSize, const BYTE *Expected, DWORD ExpectedSize)
{
    BYTE Salt[32], Data[32] = "0123456789abcdef";
    static const BYTE Zero[32];
    DWORD Size = sizeof(Salt);
    BOOL Result;

    Result = CryptGetKeyParam(Key, KP_SALT, Salt, &Size, 0);
    ok(Result, "no salt, error 0x%lx\n", GetLastError());
    ok(Size == SaltSize, "salt size %lu, expected %lu\n", Size, SaltSize);
    ok(!memcmp(Salt, Zero, min(Size, sizeof(Salt))), "the salt is not zero\n");
    Size = 16;
    Result = CryptEncrypt(Key, 0, TRUE, 0, Data, &Size, sizeof(Data));
    ok(Result, "encryption failed, error 0x%lx\n", GetLastError());
    ok(Size == ExpectedSize, "size %lu, expected %lu\n", Size, ExpectedSize);
    ok(!memcmp(Data, Expected, ExpectedSize), "wrong data %02x%02x%02x%02x\n", Data[0], Data[1], Data[2], Data[3]);
}

static
VOID
CheckWrappedKey(HCRYPTPROV Provider, HCRYPTKEY Key, DWORD Flags, DWORD SaltSize, const BYTE *Expected,
                DWORD ExpectedSize)
{
    HCRYPTKEY Exchange = 0, Copy = 0;
    BYTE Blob[512];
    DWORD Size = sizeof(Blob);
    BOOL Result;

    Result = CryptGenKey(Provider, AT_KEYEXCHANGE, 1024 << 16, &Exchange);
    ok(Result, "no exchange key, error 0x%lx\n", GetLastError());
    Result = CryptExportKey(Key, Exchange, SIMPLEBLOB, 0, Blob, &Size);
    ok(Result, "export failed, error 0x%lx\n", GetLastError());
    Result = CryptImportKey(Provider, Blob, Size, Exchange, Flags, &Copy);
    ok(Result, "import failed, error 0x%lx\n", GetLastError());
    if (Result)
    {
        winetest_push_context("wrapped");
        CheckKey(Copy, SaltSize, Expected, ExpectedSize);
        winetest_pop_context();
        CryptDestroyKey(Copy);
    }
    CryptDestroyKey(Exchange);
}

START_TEST(ImportKeySalt)
{
    static const struct
    {
        const char *Name;
        ALG_ID Algorithm;
        DWORD Flags;
        DWORD SaltSize;
        DWORD Size;
        BYTE Data[24];
    } Tests[] =
    {
        { "RC2", CALG_RC2, 0, 11, 24,
          { 0x81, 0x59, 0x19, 0x8f, 0x11, 0x25, 0x23, 0x23, 0xf1, 0xaf, 0xe7, 0xe8,
            0x98, 0x5e, 0x0f, 0x64, 0x22, 0x83, 0x4c, 0xdf, 0x28, 0xd3, 0x00, 0x63 } },
        { "RC2 without salt", CALG_RC2, CRYPT_NO_SALT, 0, 24,
          { 0x97, 0x9e, 0xa9, 0x2a, 0xf2, 0xd2, 0x1e, 0x06, 0xac, 0x83, 0xc4, 0xd3,
            0x29, 0x57, 0x38, 0xb2, 0x4c, 0xf2, 0x58, 0x64, 0x9f, 0xde, 0x17, 0x79 } },
        { "RC4", CALG_RC4, 0, 11, 16,
          { 0xf7, 0x9e, 0xc9, 0x09, 0x0f, 0xd1, 0x73, 0xd4, 0x9a, 0x0a, 0xaa, 0xf6, 0x77, 0x52, 0xad, 0xc0 } },
        { "RC4 without salt", CALG_RC4, CRYPT_NO_SALT, 0, 16,
          { 0xda, 0x8e, 0x9c, 0xb3, 0xbb, 0x0f, 0x75, 0x7c, 0xa2, 0x2a, 0x8a, 0xb0, 0x3d, 0x75, 0xb0, 0xd5 } }
    };
    static const BYTE KeyBytes[] = { 0x11, 0x22, 0x33, 0x44, 0x55 };
    HCRYPTPROV Provider = 0;
    HCRYPTKEY Key;
    KEY_BLOB Blob;
    BOOL Result;
    ULONG i;

    Result = CryptAcquireContextW(&Provider, NULL, MS_STRONG_PROV_W, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT);
    ok(Result, "no provider, error 0x%lx\n", GetLastError());
    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        winetest_push_context("%s", Tests[i].Name);
        ZeroMemory(&Blob, sizeof(Blob));
        Blob.Header.bType = PLAINTEXTKEYBLOB;
        Blob.Header.bVersion = CUR_BLOB_VERSION;
        Blob.Header.aiKeyAlg = Tests[i].Algorithm;
        Blob.Size = sizeof(KeyBytes);
        CopyMemory(Blob.Key, KeyBytes, sizeof(KeyBytes));
        Key = 0;
        Result = CryptImportKey(Provider, (BYTE *)&Blob, FIELD_OFFSET(KEY_BLOB, Key) + sizeof(KeyBytes), 0,
                                Tests[i].Flags | CRYPT_EXPORTABLE, &Key);
        ok(Result, "import failed, error 0x%lx\n", GetLastError());
        if (Result)
        {
            CheckWrappedKey(Provider, Key, Tests[i].Flags, Tests[i].SaltSize, Tests[i].Data, Tests[i].Size);
            CheckKey(Key, Tests[i].SaltSize, Tests[i].Data, Tests[i].Size);
            CryptDestroyKey(Key);
        }
        winetest_pop_context();
    }
    CryptReleaseContext(Provider, 0);
}
