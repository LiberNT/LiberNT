/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a context for random numbers does not reload its libraries, and that saved keys work
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <wincrypt.h>

#define ROUNDS 10

typedef struct _SAVED_KEY
{
    WCHAR Container[64];
    BYTE Blob[512];
    DWORD Size;
} SAVED_KEY, *PSAVED_KEY;

static VOID
TestRandom(VOID)
{
    BYTE Random[32];
    HCRYPTPROV Provider;
    DWORD Start;
    BOOL Result;
    INT i;

    ok(GetModuleHandleW(L"crypt32.dll") == NULL, "crypt32.dll is already loaded\n");
    Start = GetTickCount();
    for (i = 0; i < ROUNDS; i++)
    {
        Result = CryptAcquireContextW(&Provider, NULL, NULL, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT);
        ok(Result, "CryptAcquireContextW failed with 0x%lx\n", GetLastError());
        if (!Result)
            return;
        Result = CryptGenRandom(Provider, sizeof(Random), Random);
        ok(Result, "CryptGenRandom failed with 0x%lx\n", GetLastError());
        ok(GetModuleHandleW(L"crypt32.dll") == NULL, "round %d loaded crypt32.dll\n", i);
        Result = CryptReleaseContext(Provider, 0);
        ok(Result, "CryptReleaseContext failed with 0x%lx\n", GetLastError());
        ok(GetModuleHandleW(L"rsaenh.dll") != NULL, "round %d unloaded the provider\n", i);
    }
    trace("%d rounds took %lu ms\n", ROUNDS, GetTickCount() - Start);
}

static BOOL
ExportPublicKey(HCRYPTKEY Key, PSAVED_KEY Saved)
{
    BOOL Result;

    Saved->Size = sizeof(Saved->Blob);
    Result = CryptExportKey(Key, 0, PUBLICKEYBLOB, 0, Saved->Blob, &Saved->Size);
    ok(Result, "CryptExportKey failed with 0x%lx\n", GetLastError());
    if (!Result)
        return FALSE;
    ok(Saved->Size != 0 && Saved->Size <= sizeof(Saved->Blob), "the exported key has %lu bytes\n", Saved->Size);
    return Saved->Size != 0 && Saved->Size <= sizeof(Saved->Blob);
}

/* A name that exists belongs to someone else, so the next one is tried */
static BOOL
CreateContainer(PSAVED_KEY Saved, HCRYPTPROV *Provider)
{
    ULONG Suffix;
    DWORD Error;

    for (Suffix = 0; ; Suffix++)
    {
        _snwprintf(Saved->Container, ARRAYSIZE(Saved->Container), L"LntVerifyContext-%lu-%lu", GetCurrentProcessId(), Suffix);
        if (CryptAcquireContextW(Provider, Saved->Container, NULL, PROV_RSA_FULL, CRYPT_NEWKEYSET | CRYPT_SILENT))
            return TRUE;
        Error = GetLastError();
        if (Error != (DWORD)NTE_EXISTS)
        {
            ok(0, "creating the key container failed with 0x%lx\n", Error);
            return FALSE;
        }
    }
}

static VOID
DeleteContainer(PSAVED_KEY Saved)
{
    HCRYPTPROV Provider;

    ok(CryptAcquireContextW(&Provider, Saved->Container, NULL, PROV_RSA_FULL, CRYPT_DELETEKEYSET),
       "deleting the key container failed with 0x%lx\n", GetLastError());
}

static BOOL
CreateSavedKey(PSAVED_KEY Saved)
{
    HCRYPTPROV Provider;
    HCRYPTKEY Key;
    BOOL Result;

    if (!CreateContainer(Saved, &Provider))
        return FALSE;
    Result = CryptGenKey(Provider, AT_SIGNATURE, 0, &Key);
    ok(Result, "CryptGenKey failed with 0x%lx\n", GetLastError());
    if (Result)
    {
        Result = ExportPublicKey(Key, Saved);
        CryptDestroyKey(Key);
    }
    CryptReleaseContext(Provider, 0);
    if (!Result)
        DeleteContainer(Saved);
    return Result;
}

static VOID
CheckSavedKey(PSAVED_KEY Saved)
{
    SAVED_KEY Loaded;
    HCRYPTPROV Provider;
    HCRYPTKEY Key;
    BOOL Result;

    Result = CryptAcquireContextW(&Provider, Saved->Container, NULL, PROV_RSA_FULL, CRYPT_SILENT);
    ok(Result, "opening the key container failed with 0x%lx\n", GetLastError());
    if (!Result)
        return;
    Result = CryptGetUserKey(Provider, AT_SIGNATURE, &Key);
    ok(Result, "the saved key was not loaded, error 0x%lx\n", GetLastError());
    if (Result)
    {
        if (ExportPublicKey(Key, &Loaded))
        {
            ok(Loaded.Size == Saved->Size && !memcmp(Loaded.Blob, Saved->Blob, Saved->Size),
               "the loaded key differs from the saved one\n");
        }
        CryptDestroyKey(Key);
    }
    CryptReleaseContext(Provider, 0);
}

static VOID
TestSavedKey(VOID)
{
    SAVED_KEY Existing, Saved;

    if (!CreateSavedKey(&Existing))
        return;
    if (CreateSavedKey(&Saved))
    {
        ok(wcscmp(Saved.Container, Existing.Container) != 0, "the existing container %ls was used again\n", Saved.Container);
        CheckSavedKey(&Saved);
        DeleteContainer(&Saved);
    }
    CheckSavedKey(&Existing);
    DeleteContainer(&Existing);
}

START_TEST(VerifyContext)
{
    TestRandom();
    TestSavedKey();
}
