/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Import key blobs whose sizes do not match the key
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <stdio.h>
#include <wincrypt.h>
#include <bcrypt.h>

static void RunChild(PCSTR Test, UINT Index)
{
    char Path[MAX_PATH], CommandLine[MAX_PATH + 64];
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;

    GetModuleFileNameA(NULL, Path, _countof(Path));
    sprintf(CommandLine, "\"%s\" %s %u", Path, Test, Index);
    ok(CreateProcessA(NULL, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process),
       "Case %u: CreateProcessA failed with %lu\n", Index, GetLastError());
    winetest_wait_child_process(Process.hProcess);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
}

static void WrappedKey(ULONG Length)
{
    static UCHAR Secret[16] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16 }, Blob[4096];
    BCRYPT_ALG_HANDLE Algorithm;
    BCRYPT_KEY_HANDLE Wrap = NULL, Key = NULL;
    NTSTATUS Status;

    ok(BCryptOpenAlgorithmProvider(&Algorithm, BCRYPT_AES_ALGORITHM, NULL, 0) == 0, "No AES provider\n");
    ok(BCryptGenerateSymmetricKey(Algorithm, &Wrap, NULL, 0, Secret, sizeof(Secret), 0) == 0, "No wrapping key\n");
    Status = BCryptImportKey(Algorithm, Wrap, BCRYPT_AES_WRAP_KEY_BLOB, &Key, NULL, 0, Blob, Length, 0);
    ok(Status != 0 && !Key, "Length %lu: status 0x%08lx, key %p\n", Length, Status, Key);
    trace("Length %lu: status 0x%08lx\n", Length, Status);
    BCryptDestroyKey(Wrap);
    BCryptCloseAlgorithmProvider(Algorithm, 0);
}

static void EccKey(ULONG KeySize)
{
    BCRYPT_ALG_HANDLE Algorithm;
    BCRYPT_KEY_HANDLE Key = NULL;
    BCRYPT_ECCKEY_BLOB *Blob;
    ULONG Size = sizeof(*Blob) + 2 * KeySize, Old;
    NTSTATUS Status;
    PUCHAR Pages;

    Pages = VirtualAlloc(NULL, 0x2000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    ok(VirtualProtect(Pages + 0x1000, 0x1000, PAGE_NOACCESS, &Old), "VirtualProtect failed with %lu\n", GetLastError());
    Blob = (BCRYPT_ECCKEY_BLOB *)(Pages + 0x1000 - ((Size + 7) & ~7));
    FillMemory(Blob, Size, 1);
    Blob->dwMagic = BCRYPT_ECDH_PUBLIC_GENERIC_MAGIC;
    Blob->cbKey = KeySize;
    ok(BCryptOpenAlgorithmProvider(&Algorithm, BCRYPT_ECDH_ALGORITHM, NULL, 0) == 0, "No ECDH provider\n");
    Status = BCryptSetProperty(Algorithm, BCRYPT_ECC_CURVE_NAME, (PUCHAR)BCRYPT_ECC_CURVE_SECP256R1,
                               sizeof(BCRYPT_ECC_CURVE_SECP256R1), 0);
    ok(Status == 0, "Setting the curve returned 0x%08lx\n", Status);
    Status = BCryptImportKeyPair(Algorithm, NULL, BCRYPT_ECCPUBLIC_BLOB, &Key, (PUCHAR)Blob, Size, 0);
    ok(Status != 0 && !Key, "Size %lu: status 0x%08lx, key %p\n", KeySize, Status, Key);
    trace("Size %lu: status 0x%08lx\n", KeySize, Status);
    BCryptCloseAlgorithmProvider(Algorithm, 0);
}

START_TEST(ImportBounds)
{
    static const ULONG Lengths[] = { 24, 40, 56, 72, 1032, 4096 }, Sizes[] = { 0, 1, 8, 31, 33, 66 };
    char **Arguments;
    UINT Index;

    if (winetest_get_mainargs(&Arguments) >= 3)
    {
        Index = atoi(Arguments[2]);
        if (Index < _countof(Lengths))
            WrappedKey(Lengths[Index]);
        else
            EccKey(Sizes[Index - _countof(Lengths)]);
        return;
    }
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    for (Index = 0; Index < _countof(Lengths) + _countof(Sizes); Index++)
        RunChild("ImportBounds", Index);
}
