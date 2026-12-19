/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for the key derivation functions of BCryptDeriveKey
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <ntstatus.h>
#include <bcrypt.h>

#define TLS1_0 0x0301
#define TLS1_1 0x0302
#define TLS1_2 0x0303
#define SSL3_0 0x0300
#define DTLS1_0 0xfeff
#define DTLS1_2 0xfefd

static BYTE Raw[64], Secret[64];
static ULONG SecretLength;

static
ULONG
Mac(
    _In_ PCWSTR Algorithm,
    _In_opt_ const BYTE *Key,
    _In_ ULONG KeyLength,
    _In_reads_bytes_(Length1) const BYTE *Data1,
    _In_ ULONG Length1,
    _In_reads_bytes_opt_(Length2) const BYTE *Data2,
    _In_ ULONG Length2,
    _In_reads_bytes_opt_(Length3) const BYTE *Data3,
    _In_ ULONG Length3,
    _Out_ BYTE *Output)
{
    BCRYPT_ALG_HANDLE Alg;
    BCRYPT_HASH_HANDLE Hash;
    ULONG Length = 0, Got;

    BCryptOpenAlgorithmProvider(&Alg, Algorithm, NULL, Key ? BCRYPT_ALG_HANDLE_HMAC_FLAG : 0);
    BCryptGetProperty(Alg, BCRYPT_HASH_LENGTH, (PUCHAR)&Length, sizeof(Length), &Got, 0);
    BCryptCreateHash(Alg, &Hash, NULL, 0, (PUCHAR)Key, KeyLength, 0);
    if (Length1)
        BCryptHashData(Hash, (PUCHAR)Data1, Length1, 0);
    if (Length2)
        BCryptHashData(Hash, (PUCHAR)Data2, Length2, 0);
    if (Length3)
        BCryptHashData(Hash, (PUCHAR)Data3, Length3, 0);
    BCryptFinishHash(Hash, Output, Length, 0);
    BCryptDestroyHash(Hash);
    BCryptCloseAlgorithmProvider(Alg, 0);
    return Length;
}

static
VOID
PHash(
    _In_ PCWSTR Algorithm,
    _In_ const BYTE *Key,
    _In_ ULONG KeyLength,
    _In_ const BYTE *LabelSeed,
    _In_ ULONG LabelSeedLength,
    _Out_writes_bytes_(OutputLength) BYTE *Output,
    _In_ ULONG OutputLength)
{
    BYTE A[64], Block[64];
    ULONG Length, Done;

    Length = Mac(Algorithm, Key, KeyLength, LabelSeed, LabelSeedLength, NULL, 0, NULL, 0, A);
    for (Done = 0; Done < OutputLength; Done += Length)
    {
        Mac(Algorithm, Key, KeyLength, A, Length, LabelSeed, LabelSeedLength, NULL, 0, Block);
        memcpy(Output + Done, Block, min(Length, OutputLength - Done));
        Mac(Algorithm, Key, KeyLength, A, Length, NULL, 0, NULL, 0, A);
    }
}

static
VOID
LegacyPrf(
    _In_ const BYTE *LabelSeed,
    _In_ ULONG LabelSeedLength,
    _Out_writes_bytes_(48) BYTE *Output)
{
    BYTE Md5[48], Sha1[48];
    ULONG Half = (SecretLength + 1) / 2, Index;

    PHash(BCRYPT_MD5_ALGORITHM, Secret, Half, LabelSeed, LabelSeedLength, Md5, 48);
    PHash(BCRYPT_SHA1_ALGORITHM, Secret + SecretLength - Half, Half, LabelSeed, LabelSeedLength, Sha1, 48);
    for (Index = 0; Index < 48; Index++)
        Output[Index] = Md5[Index] ^ Sha1[Index];
}

static
VOID
SetBuffer(
    _Out_ BCryptBuffer *Buffer,
    _In_ ULONG Type,
    _In_ const VOID *Data,
    _In_ ULONG Length)
{
    Buffer->BufferType = Type;
    Buffer->pvBuffer = (PVOID)Data;
    Buffer->cbBuffer = Length;
}

static
VOID
TestHashAndHmac(
    _In_ BCRYPT_SECRET_HANDLE S)
{
    static const BYTE Key[] = "hmac key", Prepend[] = "pre", Append[] = "app";
    BCryptBuffer Buffers[5];
    BCryptBufferDesc Desc = { BCRYPTBUFFER_VERSION, 0, Buffers };
    BYTE Output[128], Expected[64];
    ULONG Length, ExpectedLength;
    NTSTATUS Status;

    Status = BCryptDeriveKey(S, BCRYPT_KDF_HASH, NULL, Output, sizeof(Output), &Length, 0);
    ExpectedLength = Mac(BCRYPT_SHA1_ALGORITHM, NULL, 0, Secret, SecretLength, NULL, 0, NULL, 0, Expected);
    ok(Status == 0 && Length == 20 && !memcmp(Output, Expected, ExpectedLength), "hash: %lx %lu\n", Status, Length);

    SetBuffer(&Buffers[0], KDF_HASH_ALGORITHM, BCRYPT_SHA256_ALGORITHM, sizeof(BCRYPT_SHA256_ALGORITHM));
    SetBuffer(&Buffers[1], KDF_HMAC_KEY, Key, 8);
    SetBuffer(&Buffers[2], KDF_SECRET_PREPEND, Prepend, 3);
    SetBuffer(&Buffers[3], KDF_SECRET_APPEND, Append, 3);
    Desc.cBuffers = 4;
    Status = BCryptDeriveKey(S, BCRYPT_KDF_HASH, &Desc, Output, sizeof(Output), &Length, 0);
    Mac(BCRYPT_SHA256_ALGORITHM, NULL, 0, Prepend, 3, Secret, SecretLength, Append, 3, Expected);
    ok(Status == 0 && Length == 32 && !memcmp(Output, Expected, 32), "hash with data around: %lx %lu\n", Status,
       Length);

    Length = 0x5555;
    Status = BCryptDeriveKey(S, BCRYPT_KDF_HMAC, NULL, Output, sizeof(Output), &Length, 0);
    ok(Status == STATUS_INVALID_PARAMETER && Length == 0x5555, "HMAC without a key: %lx %lu\n", Status, Length);

    Status = BCryptDeriveKey(S, BCRYPT_KDF_HMAC, NULL, Output, sizeof(Output), &Length,
                             KDF_USE_SECRET_AS_HMAC_KEY_FLAG);
    Mac(BCRYPT_SHA1_ALGORITHM, Secret, SecretLength, Secret, SecretLength, NULL, 0, NULL, 0, Expected);
    ok(Status == 0 && Length == 20 && !memcmp(Output, Expected, 20), "HMAC keyed with the secret: %lx %lu\n", Status,
       Length);

    Desc.cBuffers = 2;
    Status = BCryptDeriveKey(S, BCRYPT_KDF_HMAC, &Desc, Output, sizeof(Output), &Length, 0);
    Mac(BCRYPT_SHA256_ALGORITHM, Key, 8, Secret, SecretLength, NULL, 0, NULL, 0, Expected);
    ok(Status == 0 && Length == 32 && !memcmp(Output, Expected, 32), "HMAC: %lx %lu\n", Status, Length);
    Length = 0x5555;
    Status = BCryptDeriveKey(S, BCRYPT_KDF_HMAC, &Desc, NULL, 0, &Length, 0);
    ok(Status == 0 && Length == 32, "HMAC size: %lx %lu\n", Status, Length);
    memset(Output, 0xcc, sizeof(Output));
    Status = BCryptDeriveKey(S, BCRYPT_KDF_HMAC, &Desc, Output, 8, &Length, 0);
    ok(Status == 0 && Length == 8 && !memcmp(Output, Expected, 8) && Output[8] == 0xcc, "HMAC into 8 bytes: %lx %lu\n",
       Status, Length);
    Status = BCryptDeriveKey(S, BCRYPT_KDF_HMAC, &Desc, Output, sizeof(Output), &Length,
                             KDF_USE_SECRET_AS_HMAC_KEY_FLAG);
    ok(Status == STATUS_INVALID_PARAMETER, "HMAC with a key and the secret as key: %lx\n", Status);

    Desc.cBuffers = 4;
    Status = BCryptDeriveKey(S, BCRYPT_KDF_HMAC, &Desc, Output, sizeof(Output), &Length, 0);
    Mac(BCRYPT_SHA256_ALGORITHM, Key, 8, Prepend, 3, Secret, SecretLength, Append, 3, Expected);
    ok(Status == 0 && Length == 32 && !memcmp(Output, Expected, 32), "HMAC with data around: %lx %lu\n", Status,
       Length);

    SetBuffer(&Buffers[4], 0x7777, Prepend, 3);
    Desc.cBuffers = 5;
    Status = BCryptDeriveKey(S, BCRYPT_KDF_HMAC, &Desc, Output, sizeof(Output), &Length, 0);
    ok(Status == 0 && Length == 32 && !memcmp(Output, Expected, 32), "HMAC with an unknown buffer: %lx\n", Status);

    Desc.cBuffers = 2;
    SetBuffer(&Buffers[0], KDF_HASH_ALGORITHM, L"BOGUS", sizeof(L"BOGUS"));
    Status = BCryptDeriveKey(S, BCRYPT_KDF_HMAC, &Desc, Output, sizeof(Output), &Length, 0);
    ok(Status == STATUS_NOT_SUPPORTED, "HMAC with an unknown hash: %lx\n", Status);
    SetBuffer(&Buffers[0], KDF_HASH_ALGORITHM, BCRYPT_MD5_ALGORITHM, sizeof(BCRYPT_MD5_ALGORITHM));
    Status = BCryptDeriveKey(S, BCRYPT_KDF_HMAC, &Desc, Output, sizeof(Output), &Length, 0);
    Mac(BCRYPT_MD5_ALGORITHM, Key, 8, Secret, SecretLength, NULL, 0, NULL, 0, Expected);
    ok(Status == 0 && Length == 16 && !memcmp(Output, Expected, 16), "HMAC-MD5: %lx %lu\n", Status, Length);
    SetBuffer(&Buffers[0], KDF_HASH_ALGORITHM, BCRYPT_SHA256_ALGORITHM, sizeof(BCRYPT_SHA256_ALGORITHM));
    SetBuffer(&Buffers[1], KDF_HMAC_KEY, Key, 0);
    Status = BCryptDeriveKey(S, BCRYPT_KDF_HMAC, &Desc, Output, sizeof(Output), &Length, 0);
    Mac(BCRYPT_SHA256_ALGORITHM, Key, 0, Secret, SecretLength, NULL, 0, NULL, 0, Expected);
    ok(Status == 0 && Length == 32 && !memcmp(Output, Expected, 32), "HMAC with an empty key: %lx %lu\n", Status,
       Length);
}

static
VOID
TestTlsPrf(
    _In_ BCRYPT_SECRET_HANDLE S)
{
    static const char Label[] = "master secret";
    static const struct
    {
        ULONG Protocol;
        BOOL Legacy;
    } Protocols[] = { { TLS1_0, TRUE }, { TLS1_1, TRUE }, { SSL3_0, TRUE }, { DTLS1_0, TRUE }, { TLS1_2, FALSE },
                      { DTLS1_2, FALSE }, { 0x1234, FALSE } };
    BCryptBuffer Buffers[4];
    BCryptBufferDesc Desc = { BCRYPTBUFFER_VERSION, 3, Buffers };
    BYTE Seed[64], LabelSeed[13 + 64], Output[128], Expected[48];
    ULONG Protocol = 0, Length, Index;
    NTSTATUS Status;

    for (Index = 0; Index < sizeof(Seed); Index++)
        Seed[Index] = (BYTE)Index;
    memcpy(LabelSeed, Label, 13);
    memcpy(LabelSeed + 13, Seed, 64);
    SetBuffer(&Buffers[0], KDF_TLS_PRF_LABEL, Label, 13);
    SetBuffer(&Buffers[1], KDF_TLS_PRF_SEED, Seed, 64);
    SetBuffer(&Buffers[2], KDF_TLS_PRF_PROTOCOL, &Protocol, sizeof(Protocol));

    Status = BCryptDeriveKey(S, BCRYPT_KDF_TLS_PRF, NULL, Output, 48, &Length, 0);
    ok(Status == STATUS_INVALID_PARAMETER, "no parameters: %lx\n", Status);

    for (Index = 0; Index < RTL_NUMBER_OF(Protocols); Index++)
    {
        Protocol = Protocols[Index].Protocol;
        if (Protocols[Index].Legacy)
            LegacyPrf(LabelSeed, sizeof(LabelSeed), Expected);
        else
            PHash(BCRYPT_SHA256_ALGORITHM, Secret, SecretLength, LabelSeed, sizeof(LabelSeed), Expected, 48);
        Length = 0x5555;
        Status = BCryptDeriveKey(S, BCRYPT_KDF_TLS_PRF, &Desc, Output, 48, &Length, 0);
        ok(Status == 0 && Length == 48 && !memcmp(Output, Expected, 48), "protocol %lx: %lx %lu\n", Protocol, Status,
           Length);
        Length = 0x5555;
        Status = BCryptDeriveKey(S, BCRYPT_KDF_TLS_PRF, &Desc, NULL, 0, &Length, 0);
        ok(Status == 0 && Length == 48, "protocol %lx size: %lx %lu\n", Protocol, Status, Length);
        Status = BCryptDeriveKey(S, BCRYPT_KDF_TLS_PRF, &Desc, Output, 47, &Length, 0);
        ok(Status == STATUS_INVALID_PARAMETER, "protocol %lx into 47 bytes: %lx\n", Protocol, Status);
        Status = BCryptDeriveKey(S, BCRYPT_KDF_TLS_PRF, &Desc, Output, 49, &Length, 0);
        ok(Status == STATUS_INVALID_PARAMETER, "protocol %lx into 49 bytes: %lx\n", Protocol, Status);
    }

    Protocol = TLS1_2;
    SetBuffer(&Buffers[3], KDF_HASH_ALGORITHM, BCRYPT_SHA384_ALGORITHM, sizeof(BCRYPT_SHA384_ALGORITHM));
    Desc.cBuffers = 4;
    PHash(BCRYPT_SHA384_ALGORITHM, Secret, SecretLength, LabelSeed, sizeof(LabelSeed), Expected, 48);
    Status = BCryptDeriveKey(S, BCRYPT_KDF_TLS_PRF, &Desc, Output, 48, &Length, 0);
    ok(Status == 0 && !memcmp(Output, Expected, 48), "TLS 1.2 with SHA-384: %lx\n", Status);

    Desc.cBuffers = 2;
    LegacyPrf(LabelSeed, sizeof(LabelSeed), Expected);
    Status = BCryptDeriveKey(S, BCRYPT_KDF_TLS_PRF, &Desc, Output, 48, &Length, 0);
    ok(Status == 0 && !memcmp(Output, Expected, 48), "no protocol: %lx\n", Status);

    Desc.cBuffers = 3;
    Buffers[2].cbBuffer = 2;
    Status = BCryptDeriveKey(S, BCRYPT_KDF_TLS_PRF, &Desc, Output, 48, &Length, 0);
    ok(Status == STATUS_INVALID_PARAMETER, "2-byte protocol: %lx\n", Status);
    Buffers[2].cbBuffer = sizeof(Protocol);
    Buffers[1].cbBuffer = 32;
    Status = BCryptDeriveKey(S, BCRYPT_KDF_TLS_PRF, &Desc, Output, 48, &Length, 0);
    ok(Status == 0 && Length == 48, "32-byte seed: %lx\n", Status);
    Buffers[1].cbBuffer = 0;
    Status = BCryptDeriveKey(S, BCRYPT_KDF_TLS_PRF, &Desc, Output, 48, &Length, 0);
    ok(Status == STATUS_INVALID_PARAMETER, "empty seed: %lx\n", Status);
    Buffers[1].cbBuffer = 64;
    Buffers[0].cbBuffer = 0;
    Status = BCryptDeriveKey(S, BCRYPT_KDF_TLS_PRF, &Desc, Output, 48, &Length, 0);
    ok(Status == 0, "empty label: %lx\n", Status);
    Desc.cBuffers = 1;
    Buffers[0].cbBuffer = 13;
    Status = BCryptDeriveKey(S, BCRYPT_KDF_TLS_PRF, &Desc, Output, 48, &Length, 0);
    ok(Status == STATUS_INVALID_PARAMETER, "label only: %lx\n", Status);
    Desc.pBuffers = &Buffers[1];
    Status = BCryptDeriveKey(S, BCRYPT_KDF_TLS_PRF, &Desc, Output, 48, &Length, 0);
    ok(Status == STATUS_INVALID_PARAMETER, "seed only: %lx\n", Status);
}

START_TEST(DeriveKey)
{
    BCRYPT_KEY_HANDLE A, B;
    BCRYPT_SECRET_HANDLE S;
    ULONG Index;
    NTSTATUS Status;

    ok(BCryptGenerateKeyPair(BCRYPT_ECDH_P256_ALG_HANDLE, &A, 256, 0) == 0, "generate A\n");
    ok(BCryptFinalizeKeyPair(A, 0) == 0, "finalize A\n");
    ok(BCryptGenerateKeyPair(BCRYPT_ECDH_P256_ALG_HANDLE, &B, 256, 0) == 0, "generate B\n");
    ok(BCryptFinalizeKeyPair(B, 0) == 0, "finalize B\n");
    Status = BCryptSecretAgreement(A, B, &S, 0);
    ok(Status == 0, "agreement: %lx\n", Status);
    if (Status)
        return;
    Status = BCryptDeriveKey(S, BCRYPT_KDF_RAW_SECRET, NULL, Raw, sizeof(Raw), &SecretLength, 0);
    ok(Status == 0 && SecretLength == 32, "raw secret: %lx %lu\n", Status, SecretLength);
    for (Index = 0; Index < SecretLength; Index++)
        Secret[Index] = Raw[SecretLength - 1 - Index];

    TestHashAndHmac(S);
    TestTlsPrf(S);

    BCryptDestroySecret(S);
    BCryptDestroyKey(A);
    BCryptDestroyKey(B);
}
