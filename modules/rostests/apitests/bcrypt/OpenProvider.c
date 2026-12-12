/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for BCryptOpenAlgorithmProvider flag validation
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <apitest.h>
#include <bcrypt.h>
#include <ntstatus.h>

static const UCHAR Sha1Empty[] =
{
    0xda, 0x39, 0xa3, 0xee, 0x5e, 0x6b, 0x4b, 0x0d,
    0x32, 0x55, 0xbf, 0xef, 0x95, 0x60, 0x18, 0x90,
    0xaf, 0xd8, 0x07, 0x09
};

static const UCHAR Sha1Abc[] =
{
    0xa9, 0x99, 0x3e, 0x36, 0x47, 0x06, 0x81, 0x6a,
    0xba, 0x3e, 0x25, 0x71, 0x78, 0x50, 0xc2, 0x6c,
    0x9c, 0xd0, 0xd8, 0x9d
};

static const UCHAR HmacSha1Empty[] =
{
    0xf4, 0x2b, 0xb0, 0xee, 0xb0, 0x18, 0xeb, 0xbd,
    0x45, 0x97, 0xae, 0x72, 0x13, 0x71, 0x1e, 0xc6,
    0x07, 0x60, 0x84, 0x3f
};

static const UCHAR HmacSha1Abc[] =
{
    0x4f, 0xd0, 0xb2, 0x15, 0x27, 0x6e, 0xf1, 0x2f,
    0x2b, 0x3e, 0x4c, 0x8e, 0xca, 0xc2, 0x81, 0x14,
    0x98, 0xb6, 0x56, 0xfc
};

static VOID CheckOpen(PCSTR What, PCWSTR Algorithm, ULONG Flags, NTSTATUS Expected)
{
    BCRYPT_ALG_HANDLE Handle = NULL;
    NTSTATUS Status;

    Status = BCryptOpenAlgorithmProvider(&Handle, Algorithm, NULL, Flags);
    ok(Status == Expected, "%s: got %#lx, expected %#lx\n", What, Status, Expected);
    if (Handle)
        BCryptCloseAlgorithmProvider(Handle, 0);
}

static VOID CheckSha1Properties(VOID)
{
    BCRYPT_ALG_HANDLE Handle = NULL;
    ULONG Value = 0, ResultSize = 0;
    NTSTATUS Status;

    Status = BCryptOpenAlgorithmProvider(&Handle, BCRYPT_SHA1_ALGORITHM, NULL, 0);
    ok(Status == STATUS_SUCCESS, "sha1-properties open: %#lx\n", Status);
    if (Status != STATUS_SUCCESS)
        return;

    Status = BCryptGetProperty(Handle, BCRYPT_HASH_LENGTH,
                               (PUCHAR)&Value, sizeof(Value), &ResultSize, 0);
    ok(Status == STATUS_SUCCESS, "sha1 hash length query: %#lx\n", Status);
    ok(ResultSize == sizeof(Value), "sha1 hash length result size: %lu\n", ResultSize);
    ok(Value == 20, "sha1 hash length: %lu\n", Value);

    Value = 0;
    ResultSize = 0;
    Status = BCryptGetProperty(Handle, BCRYPT_HASH_BLOCK_LENGTH,
                               (PUCHAR)&Value, sizeof(Value), &ResultSize, 0);
    ok(Status == STATUS_SUCCESS, "sha1 block length query: %#lx\n", Status);
    ok(ResultSize == sizeof(Value), "sha1 block length result size: %lu\n", ResultSize);
    ok(Value == 64, "sha1 block length: %lu\n", Value);

    BCryptCloseAlgorithmProvider(Handle, 0);
}

static VOID CheckSha1Hash(PCSTR What,
                          ULONG Flags,
                          const UCHAR *Secret,
                          ULONG SecretSize,
                          const UCHAR *Input,
                          ULONG InputSize,
                          const UCHAR *Expected)
{
    BCRYPT_ALG_HANDLE Algorithm = NULL;
    BCRYPT_HASH_HANDLE Hash = NULL;
    UCHAR Output[20];
    NTSTATUS Status;

    Status = BCryptOpenAlgorithmProvider(&Algorithm, BCRYPT_SHA1_ALGORITHM, NULL, Flags);
    ok(Status == STATUS_SUCCESS, "%s open: %#lx\n", What, Status);
    if (Status != STATUS_SUCCESS)
        return;

    Status = BCryptCreateHash(Algorithm, &Hash, NULL, 0,
                              (PUCHAR)Secret, SecretSize, 0);
    ok(Status == STATUS_SUCCESS, "%s create: %#lx\n", What, Status);
    if (Status == STATUS_SUCCESS)
    {
        Status = BCryptHashData(Hash, (PUCHAR)Input, InputSize, 0);
        ok(Status == STATUS_SUCCESS, "%s append: %#lx\n", What, Status);
        if (Status == STATUS_SUCCESS)
        {
            memset(Output, 0xcc, sizeof(Output));
            Status = BCryptFinishHash(Hash, Output, sizeof(Output), 0);
            ok(Status == STATUS_SUCCESS, "%s finish: %#lx\n", What, Status);
            if (Status == STATUS_SUCCESS)
                ok(!memcmp(Output, Expected, sizeof(Output)), "%s digest differs\n", What);
        }
        BCryptDestroyHash(Hash);
    }

    BCryptCloseAlgorithmProvider(Algorithm, 0);
}

START_TEST(OpenProvider)
{
    /*
     * Windows 11 user-mode baseline (measured 2026-12-07, black-box):
     *   RNG f=0 -> success; RNG f=1/8/0x20/9 -> STATUS_INVALID_PARAMETER
     *   SHA256 f=1 -> STATUS_INVALID_PARAMETER
     * BCRYPT_PROV_DISPATCH is a kernel-mode-only flag and is rejected by
     * bcrypt.dll; hash-only flags are rejected for non-hash algorithms.
     */
    CheckOpen("rng-none", BCRYPT_RNG_ALGORITHM, 0, STATUS_SUCCESS);
    CheckOpen("rng-prov-dispatch", BCRYPT_RNG_ALGORITHM, BCRYPT_PROV_DISPATCH, STATUS_INVALID_PARAMETER);
    CheckOpen("rng-hmac", BCRYPT_RNG_ALGORITHM, BCRYPT_ALG_HANDLE_HMAC_FLAG, STATUS_INVALID_PARAMETER);
    CheckOpen("rng-reusable", BCRYPT_RNG_ALGORITHM, BCRYPT_HASH_REUSABLE_FLAG, STATUS_INVALID_PARAMETER);
    CheckOpen("sha-none", BCRYPT_SHA256_ALGORITHM, 0, STATUS_SUCCESS);
    CheckOpen("sha-prov-dispatch", BCRYPT_SHA256_ALGORITHM, BCRYPT_PROV_DISPATCH, STATUS_INVALID_PARAMETER);
    CheckOpen("sha-hmac", BCRYPT_SHA256_ALGORITHM, BCRYPT_ALG_HANDLE_HMAC_FLAG, STATUS_SUCCESS);
    CheckOpen("sha-reusable", BCRYPT_SHA256_ALGORITHM, BCRYPT_HASH_REUSABLE_FLAG, STATUS_SUCCESS);

    CheckOpen("sha1-none", BCRYPT_SHA1_ALGORITHM, 0, STATUS_SUCCESS);
    CheckOpen("sha1-hmac-open", BCRYPT_SHA1_ALGORITHM, BCRYPT_ALG_HANDLE_HMAC_FLAG, STATUS_SUCCESS);
    CheckSha1Properties();
    CheckSha1Hash("sha1-empty", 0, NULL, 0, (const UCHAR *)"", 0, Sha1Empty);
    CheckSha1Hash("sha1-abc", 0, NULL, 0, (const UCHAR *)"abc", 3, Sha1Abc);
    CheckSha1Hash("hmac-sha1-empty", BCRYPT_ALG_HANDLE_HMAC_FLAG,
                  (const UCHAR *)"key", 3, (const UCHAR *)"", 0, HmacSha1Empty);
    CheckSha1Hash("hmac-sha1-abc", BCRYPT_ALG_HANDLE_HMAC_FLAG,
                  (const UCHAR *)"key", 3, (const UCHAR *)"abc", 3, HmacSha1Abc);
}
