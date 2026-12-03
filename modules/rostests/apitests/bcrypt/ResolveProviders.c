/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for BCryptResolveProviders
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <bcrypt.h>
#include <ntstatus.h>

#define PRIMITIVE_PROVIDER L"Microsoft Primitive Provider"

static VOID CheckRef(PCSTR What, const CRYPT_PROVIDER_REF *Ref, ULONG Interface, PCWSTR Function, ULONG KeyLength)
{
    ok(Ref->dwInterface == Interface, "%s: interface %lu\n", What, Ref->dwInterface);
    ok(!wcscmp(Ref->pszFunction, Function), "%s: function %ls\n", What, Ref->pszFunction);
    ok(!wcscmp(Ref->pszProvider, PRIMITIVE_PROVIDER), "%s: provider %ls\n", What, Ref->pszProvider);
    ok(Ref->pUM && !wcscmp(Ref->pUM->pszImage, L"bcryptprimitives.dll") && Ref->pUM->dwFlags == 1, "%s: user image\n",
       What);
    ok(!Ref->pKM, "%s: kernel image\n", What);
    if (KeyLength)
    {
        ok(Ref->cProperties == 1 && !wcscmp(Ref->rgpProperties[0]->pszProperty, L"KeyLength") &&
           Ref->rgpProperties[0]->cbValue == sizeof(ULONG) && *(ULONG *)Ref->rgpProperties[0]->pbValue == KeyLength,
           "%s: properties %lu\n", What, Ref->cProperties);
    }
    else
        ok(Ref->cProperties == 0, "%s: properties %lu\n", What, Ref->cProperties);
}

static VOID CheckSingle(PCSTR What, PCWSTR Context, ULONG Interface, PCWSTR Function, PCWSTR Provider, ULONG Flags,
                        PCWSTR Expected, ULONG KeyLength)
{
    PCRYPT_PROVIDER_REFS Refs = NULL;
    ULONG Size = 0;
    NTSTATUS Status;

    Status = BCryptResolveProviders(Context, Interface, Function, Provider, CRYPT_UM, Flags, &Size, &Refs);
    ok(Status == STATUS_SUCCESS && Refs && Size, "%s: %#lx\n", What, Status);
    if (Status || !Refs)
        return;
    ok(Refs->cProviders == 1, "%s: %lu providers\n", What, Refs->cProviders);
    if (Refs->cProviders >= 1)
        CheckRef(What, Refs->rgpProviders[0], Interface, Expected, KeyLength);
    BCryptFreeBuffer(Refs);
}

static VOID CheckStatus(PCSTR What, PCWSTR Context, ULONG Interface, PCWSTR Function, PCWSTR Provider, ULONG Mode,
                        ULONG Flags, NTSTATUS Expected)
{
    PCRYPT_PROVIDER_REFS Refs = NULL;
    ULONG Size = 0;
    NTSTATUS Status;

    Status = BCryptResolveProviders(Context, Interface, Function, Provider, Mode, Flags, &Size, &Refs);
    ok(Status == Expected, "%s: %#lx\n", What, Status);
    if (!Status && Refs)
        BCryptFreeBuffer(Refs);
}

START_TEST(ResolveProviders)
{
    PCRYPT_PROVIDER_REFS Refs = NULL;
    BYTE Small[16];
    ULONG Size = 0, FullSize, i;
    NTSTATUS Status;

    CheckSingle("aes", NULL, BCRYPT_CIPHER_INTERFACE, L"AES", NULL, 0, L"AES", 128);
    CheckSingle("aes in default", L"Default", BCRYPT_CIPHER_INTERFACE, L"AES", NULL, 0, L"AES", 128);
    CheckSingle("aes all providers", NULL, BCRYPT_CIPHER_INTERFACE, L"AES", NULL, CRYPT_ALL_PROVIDERS, L"AES", 128);
    CheckSingle("sha256", NULL, BCRYPT_HASH_INTERFACE, L"SHA256", NULL, 0, L"SHA256", 0);
    CheckSingle("rsa", NULL, BCRYPT_ASYMMETRIC_ENCRYPTION_INTERFACE, L"RSA", NULL, 0, L"RSA", 1024);
    CheckSingle("rng", NULL, BCRYPT_RNG_INTERFACE, L"RNG", NULL, 0, L"RNG", 0);
    CheckSingle("named provider", NULL, BCRYPT_CIPHER_INTERFACE, L"AES", PRIMITIVE_PROVIDER, 0, L"AES", 128);
    CheckSingle("first function", NULL, BCRYPT_CIPHER_INTERFACE, NULL, NULL, 0, L"AES", 128);

    Status = BCryptResolveProviders(NULL, BCRYPT_CIPHER_INTERFACE, NULL, NULL, CRYPT_UM, CRYPT_ALL_FUNCTIONS, &Size, &Refs);
    ok(Status == STATUS_SUCCESS && Refs, "all functions: %#lx\n", Status);
    if (!Status && Refs)
    {
        ok(Refs->cProviders >= 3, "all functions: %lu\n", Refs->cProviders);
        if (Refs->cProviders >= 3)
        {
            CheckRef("all functions 0", Refs->rgpProviders[0], BCRYPT_CIPHER_INTERFACE, L"AES", 128);
            CheckRef("all functions 1", Refs->rgpProviders[1], BCRYPT_CIPHER_INTERFACE, L"3DES", 128);
            CheckRef("all functions 2", Refs->rgpProviders[2], BCRYPT_CIPHER_INTERFACE, L"3DES_112", 112);
        }
        for (i = 0; i < Refs->cProviders; i++)
            ok(Refs->rgpProviders[i]->dwInterface == BCRYPT_CIPHER_INTERFACE && Refs->rgpProviders[i]->pUM,
               "all functions %lu\n", i);
        BCryptFreeBuffer(Refs);
    }

    CheckStatus("missing function", NULL, BCRYPT_CIPHER_INTERFACE, L"NOSUCH", NULL, CRYPT_UM, 0, STATUS_NOT_FOUND);
    CheckStatus("missing provider", NULL, BCRYPT_CIPHER_INTERFACE, L"AES", L"No Such Provider", CRYPT_UM, 0,
                STATUS_NOT_FOUND);
    CheckStatus("missing context", L"NoSuchContext", BCRYPT_CIPHER_INTERFACE, L"AES", NULL, CRYPT_UM, 0,
                STATUS_NOT_FOUND);
    CheckStatus("bad interface", NULL, 77, L"AES", NULL, CRYPT_UM, 0, STATUS_INVALID_PARAMETER);
    CheckStatus("any mode", NULL, BCRYPT_CIPHER_INTERFACE, L"AES", NULL, CRYPT_ANY, 0, STATUS_INVALID_PARAMETER);
    CheckStatus("bad mode", NULL, BCRYPT_CIPHER_INTERFACE, L"AES", NULL, 9, 0, STATUS_INVALID_PARAMETER);
    CheckStatus("bad flags", NULL, BCRYPT_CIPHER_INTERFACE, L"AES", NULL, CRYPT_UM, 0x100, STATUS_INVALID_PARAMETER);

    Size = 0;
    Status = BCryptResolveProviders(NULL, BCRYPT_CIPHER_INTERFACE, L"AES", NULL, CRYPT_UM, 0, &Size, NULL);
    ok(Status == STATUS_SUCCESS && Size, "no result pointer: %#lx %lu\n", Status, Size);
    FullSize = Size;
    Refs = NULL;
    Status = BCryptResolveProviders(NULL, BCRYPT_CIPHER_INTERFACE, L"AES", NULL, CRYPT_UM, 0, NULL, &Refs);
    ok(Status == STATUS_INVALID_PARAMETER, "no size: %#lx\n", Status);
    Refs = (PCRYPT_PROVIDER_REFS)Small;
    Size = sizeof(Small);
    Status = BCryptResolveProviders(NULL, BCRYPT_CIPHER_INTERFACE, L"AES", NULL, CRYPT_UM, 0, &Size, &Refs);
    ok(Status == STATUS_BUFFER_TOO_SMALL && Size == FullSize, "small buffer: %#lx %lu of %lu\n", Status, Size, FullSize);
}
