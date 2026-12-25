/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a context for random numbers does not reload its libraries, and that saved keys work
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <wincrypt.h>

#define ROUNDS 10

static const WCHAR ContainerName[] = L"LntVerifyContext";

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

static VOID
TestSavedKey(VOID)
{
    BYTE Saved[512], Loaded[512];
    DWORD SavedSize = sizeof(Saved), LoadedSize = sizeof(Loaded);
    HCRYPTPROV Provider;
    HCRYPTKEY Key;
    BOOL Result;

    CryptAcquireContextW(&Provider, ContainerName, NULL, PROV_RSA_FULL, CRYPT_DELETEKEYSET);
    Result = CryptAcquireContextW(&Provider, ContainerName, NULL, PROV_RSA_FULL, CRYPT_NEWKEYSET | CRYPT_SILENT);
    ok(Result, "creating the key container failed with 0x%lx\n", GetLastError());
    if (!Result)
        return;
    Result = CryptGenKey(Provider, AT_SIGNATURE, 0, &Key);
    ok(Result, "CryptGenKey failed with 0x%lx\n", GetLastError());
    if (Result)
    {
        ok(CryptExportKey(Key, 0, PUBLICKEYBLOB, 0, Saved, &SavedSize), "CryptExportKey failed with 0x%lx\n", GetLastError());
        CryptDestroyKey(Key);
    }
    CryptReleaseContext(Provider, 0);

    Result = CryptAcquireContextW(&Provider, ContainerName, NULL, PROV_RSA_FULL, CRYPT_SILENT);
    ok(Result, "opening the key container failed with 0x%lx\n", GetLastError());
    if (Result)
    {
        Result = CryptGetUserKey(Provider, AT_SIGNATURE, &Key);
        ok(Result, "the saved key was not loaded, error 0x%lx\n", GetLastError());
        if (Result)
        {
            ok(CryptExportKey(Key, 0, PUBLICKEYBLOB, 0, Loaded, &LoadedSize), "CryptExportKey failed with 0x%lx\n", GetLastError());
            ok(LoadedSize == SavedSize && !memcmp(Loaded, Saved, SavedSize), "the loaded key differs from the saved one\n");
            CryptDestroyKey(Key);
        }
        CryptReleaseContext(Provider, 0);
    }
    ok(CryptAcquireContextW(&Provider, ContainerName, NULL, PROV_RSA_FULL, CRYPT_DELETEKEYSET),
       "deleting the key container failed with 0x%lx\n", GetLastError());
}

START_TEST(VerifyContext)
{
    TestRandom();
    TestSavedKey();
}
