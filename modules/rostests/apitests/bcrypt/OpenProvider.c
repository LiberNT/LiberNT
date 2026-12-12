/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for BCryptOpenAlgorithmProvider flag validation
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <apitest.h>
#include <bcrypt.h>
#include <ntstatus.h>

static VOID CheckOpen(PCSTR What, PCWSTR Algorithm, ULONG Flags, NTSTATUS Expected)
{
    BCRYPT_ALG_HANDLE Handle = NULL;
    NTSTATUS Status;

    Status = BCryptOpenAlgorithmProvider(&Handle, Algorithm, NULL, Flags);
    ok(Status == Expected, "%s: got %#lx, expected %#lx\n", What, Status, Expected);
    if (Handle)
        BCryptCloseAlgorithmProvider(Handle, 0);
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
}
