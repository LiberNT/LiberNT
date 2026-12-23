/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test key attestation claims on software keys
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winerror.h>
#include <bcrypt.h>
#include <ncrypt.h>

#ifndef NCRYPT_CLAIM_AUTHORITY_ONLY
#define NCRYPT_CLAIM_AUTHORITY_ONLY 0x00000001
#endif
#ifndef NCRYPT_CLAIM_SUBJECT_ONLY
#define NCRYPT_CLAIM_SUBJECT_ONLY 0x00000002
#endif
#ifndef NCRYPT_CLAIM_AUTHORITY_AND_SUBJECT
#define NCRYPT_CLAIM_AUTHORITY_AND_SUBJECT 0x00000003
#endif
#ifndef NCRYPT_CLAIM_VSM_KEY_ATTESTATION_STATEMENT
#define NCRYPT_CLAIM_VSM_KEY_ATTESTATION_STATEMENT 0x00000004
#endif
#ifndef NCRYPT_CLAIM_WEB_AUTH_SUBJECT_ONLY
#define NCRYPT_CLAIM_WEB_AUTH_SUBJECT_ONLY 0x00000102
#endif
#ifndef NCRYPT_CLAIM_UNKNOWN
#define NCRYPT_CLAIM_UNKNOWN 0x00001000
#endif
#ifndef NCRYPT_CLAIM_PLATFORM
#define NCRYPT_CLAIM_PLATFORM 0x00010000
#endif

static NCRYPT_KEY_HANDLE
CreateKey(NCRYPT_PROV_HANDLE Provider, BOOL Finalize)
{
    NCRYPT_KEY_HANDLE Key = 0;

    if (NCryptCreatePersistedKey(Provider, &Key, BCRYPT_RSA_ALGORITHM, NULL, 0, 0) != ERROR_SUCCESS)
        return 0;
    if (Finalize && NCryptFinalizeKey(Key, 0) != ERROR_SUCCESS)
    {
        NCryptFreeObject(Key);
        return 0;
    }
    return Key;
}

static void
TestCreateClaim(NCRYPT_PROV_HANDLE Provider, NCRYPT_KEY_HANDLE Key, NCRYPT_KEY_HANDLE Unfinalized)
{
    static const DWORD Types[] =
    {
        NCRYPT_CLAIM_AUTHORITY_ONLY, NCRYPT_CLAIM_SUBJECT_ONLY, NCRYPT_CLAIM_AUTHORITY_AND_SUBJECT,
        NCRYPT_CLAIM_VSM_KEY_ATTESTATION_STATEMENT, NCRYPT_CLAIM_WEB_AUTH_SUBJECT_ONLY,
        NCRYPT_CLAIM_UNKNOWN, NCRYPT_CLAIM_PLATFORM, 0, 0x7fffffff,
    };
    BYTE Blob[256];
    DWORD Index, Result;
    SECURITY_STATUS Status;

    Result = 0xdeadbeef;
    Status = NCryptCreateClaim(0, 0, NCRYPT_CLAIM_SUBJECT_ONLY, NULL, NULL, 0, &Result, 0);
    ok(Status == NTE_INVALID_HANDLE, "NULL subject: 0x%lx\n", Status);

    Result = 0xdeadbeef;
    Status = NCryptCreateClaim((NCRYPT_KEY_HANDLE)Provider, 0, NCRYPT_CLAIM_SUBJECT_ONLY, NULL, NULL, 0, &Result, 0);
    ok(Status == NTE_INVALID_HANDLE, "provider as the subject: 0x%lx\n", Status);

    Result = 0xdeadbeef;
    Status = NCryptCreateClaim(Key, (NCRYPT_KEY_HANDLE)Provider, NCRYPT_CLAIM_AUTHORITY_AND_SUBJECT, NULL, NULL, 0, &Result, 0);
    ok(Status == NTE_INVALID_HANDLE, "provider as the authority: 0x%lx\n", Status);

    for (Index = 0; Index < ARRAYSIZE(Types); Index++)
    {
        Result = 0xdeadbeef;
        Status = NCryptCreateClaim(Key, 0, Types[Index], NULL, NULL, 0, &Result, 0);
        ok(Status == NTE_NOT_SUPPORTED, "type 0x%lx, size query: 0x%lx\n", Types[Index], Status);
        ok(Result == 0, "type 0x%lx, size query: result %lu\n", Types[Index], Result);

        Result = 0xdeadbeef;
        Status = NCryptCreateClaim(Key, Key, Types[Index], NULL, Blob, sizeof(Blob), &Result, 0);
        ok(Status == NTE_NOT_SUPPORTED, "type 0x%lx, key as its own authority: 0x%lx\n", Types[Index], Status);
        ok(Result == 0, "type 0x%lx, key as its own authority: result %lu\n", Types[Index], Result);
    }

    Result = 0xdeadbeef;
    Status = NCryptCreateClaim(Unfinalized, 0, NCRYPT_CLAIM_SUBJECT_ONLY, NULL, NULL, 0, &Result, 0);
    ok(Status == NTE_NOT_SUPPORTED, "unfinalized key: 0x%lx\n", Status);

    Result = 0xdeadbeef;
    Status = NCryptCreateClaim(Key, 0, NCRYPT_CLAIM_SUBJECT_ONLY, NULL, NULL, 0, &Result, NCRYPT_SILENT_FLAG);
    ok(Status == NTE_NOT_SUPPORTED, "silent flag: 0x%lx\n", Status);
}

static void
TestVerifyClaim(NCRYPT_PROV_HANDLE Provider, NCRYPT_KEY_HANDLE Key)
{
    BYTE Blob[64] = { 1, 2, 3, 4 };
    NCryptBufferDesc Output = { NCRYPTBUFFER_VERSION, 0, NULL };
    SECURITY_STATUS Status;

    Status = NCryptVerifyClaim(0, 0, NCRYPT_CLAIM_SUBJECT_ONLY, NULL, Blob, sizeof(Blob), &Output, 0);
    ok(Status == NTE_INVALID_HANDLE, "verify, NULL subject: 0x%lx\n", Status);
    Status = NCryptVerifyClaim((NCRYPT_KEY_HANDLE)Provider, 0, NCRYPT_CLAIM_SUBJECT_ONLY, NULL, Blob, sizeof(Blob), &Output, 0);
    ok(Status == NTE_INVALID_HANDLE, "verify, provider as the subject: 0x%lx\n", Status);
    Status = NCryptVerifyClaim(Key, 0, NCRYPT_CLAIM_SUBJECT_ONLY, NULL, Blob, sizeof(Blob), &Output, 0);
    ok(Status == HRESULT_FROM_NT(STATUS_INVALID_PARAMETER), "verify, malformed claim: 0x%lx\n", Status);
    Status = NCryptVerifyClaim(Key, Key, NCRYPT_CLAIM_AUTHORITY_AND_SUBJECT, NULL, Blob, sizeof(Blob), &Output, 0);
    ok(Status == HRESULT_FROM_NT(STATUS_INVALID_PARAMETER), "verify, key as its own authority: 0x%lx\n", Status);
}

START_TEST(Claims)
{
    NCRYPT_PROV_HANDLE Provider = 0;
    NCRYPT_KEY_HANDLE Key, Unfinalized;
    SECURITY_STATUS Status;

    Status = NCryptOpenStorageProvider(&Provider, MS_KEY_STORAGE_PROVIDER, 0);
    ok(Status == ERROR_SUCCESS, "NCryptOpenStorageProvider failed: 0x%lx\n", Status);
    if (Status != ERROR_SUCCESS)
        return;

    Key = CreateKey(Provider, TRUE);
    Unfinalized = CreateKey(Provider, FALSE);
    ok(Key != 0 && Unfinalized != 0, "creating the keys failed\n");
    if (Key && Unfinalized)
    {
        TestCreateClaim(Provider, Key, Unfinalized);
        TestVerifyClaim(Provider, Key);
    }
    if (Key)
        NCryptFreeObject(Key);
    if (Unfinalized)
        NCryptFreeObject(Unfinalized);
    NCryptFreeObject(Provider);
}
