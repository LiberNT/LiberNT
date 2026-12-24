/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests exporting RSA keys as CryptoAPI key blobs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <ntstatus.h>
#include <wincrypt.h>
#include <bcrypt.h>

#define HEADER_SIZE (sizeof(BLOBHEADER) + sizeof(RSAPUBKEY))

static
VOID
Reverse(BYTE *Target, const BYTE *Source, ULONG Size)
{
    ULONG i;

    for (i = 0; i < Size; i++)
        Target[i] = Source[Size - 1 - i];
}

static
VOID
CheckHeader(const BYTE *Blob, BYTE Type, DWORD Magic, ULONG Bits)
{
    const BLOBHEADER *Header = (const BLOBHEADER *)Blob;
    const RSAPUBKEY *PublicKey = (const RSAPUBKEY *)(Header + 1);

    ok(Header->bType == Type, "type %u\n", Header->bType);
    ok(Header->bVersion == CUR_BLOB_VERSION, "version %u\n", Header->bVersion);
    ok(Header->reserved == 0, "reserved %u\n", Header->reserved);
    ok(Header->aiKeyAlg == CALG_RSA_KEYX, "algorithm %x\n", Header->aiKeyAlg);
    ok(PublicKey->magic == Magic, "magic %lx\n", PublicKey->magic);
    ok(PublicKey->bitlen == Bits, "%lu bits\n", PublicKey->bitlen);
    ok(PublicKey->pubexp == 65537, "exponent %lu\n", PublicKey->pubexp);
}

static
VOID
CheckValues(BCRYPT_KEY_HANDLE Key, const BYTE *Blob, BOOL Private, ULONG Bits)
{
    static BYTE Full[4096], Expected[4096];
    BCRYPT_RSAKEY_BLOB *Header = (BCRYPT_RSAKEY_BLOB *)Full;
    ULONG Size = 0, Half = Bits / 16, i;
    ULONG Lengths[] = { Bits / 8, Half, Half, Half, Half, Half, Bits / 8 };
    BYTE *Source, *Target = Expected;
    NTSTATUS Status;

    Status = BCryptExportKey(Key, NULL, BCRYPT_RSAFULLPRIVATE_BLOB, Full, sizeof(Full), &Size, 0);
    ok(Status == STATUS_SUCCESS, "full export returned 0x%lx\n", Status);
    Source = Full + sizeof(*Header) + Header->cbPublicExp;
    for (i = 0; i < (Private ? ARRAYSIZE(Lengths) : 1); i++)
    {
        Reverse(Target, Source, Lengths[i]);
        ok(!memcmp(Blob + HEADER_SIZE + (Target - Expected), Target, Lengths[i]), "value %lu differs\n", i);
        Source += Lengths[i];
        Target += Lengths[i];
    }
}

static
VOID
CheckImport(BCRYPT_ALG_HANDLE Algorithm, BYTE *Blob, ULONG BlobSize)
{
    static BYTE Again[4096];
    BCRYPT_KEY_HANDLE Key = NULL;
    ULONG Size = 0;
    NTSTATUS Status;

    Status = BCryptImportKeyPair(Algorithm, NULL, LEGACY_RSAPRIVATE_BLOB, &Key, Blob, BlobSize, 0);
    ok(Status == STATUS_SUCCESS, "import returned 0x%lx\n", Status);
    if (!Key)
        return;
    Status = BCryptExportKey(Key, NULL, LEGACY_RSAPRIVATE_BLOB, Again, sizeof(Again), &Size, 0);
    ok(Status == STATUS_SUCCESS, "second export returned 0x%lx\n", Status);
    ok(Size == BlobSize, "second size %lu\n", Size);
    ok(!memcmp(Again, Blob, BlobSize), "the second export differs\n");
    BCryptDestroyKey(Key);
}

static
VOID
CheckExport(BCRYPT_ALG_HANDLE Algorithm, BCRYPT_KEY_HANDLE Key, BOOL Private, ULONG Bits)
{
    const WCHAR *Type = Private ? LEGACY_RSAPRIVATE_BLOB : LEGACY_RSAPUBLIC_BLOB;
    ULONG Expected = HEADER_SIZE + (Private ? Bits / 8 * 9 / 2 : Bits / 8);
    static BYTE Blob[4096];
    NTSTATUS Status;
    ULONG Size;

    Size = 77;
    Status = BCryptExportKey(Key, NULL, Type, NULL, 0, &Size, 0);
    ok(Status == STATUS_SUCCESS, "size returned 0x%lx\n", Status);
    ok(Size == Expected, "size %lu, expected %lu\n", Size, Expected);
    Size = 77;
    memset(Blob, 0xcc, sizeof(Blob));
    Status = BCryptExportKey(Key, NULL, Type, Blob, Expected - 1, &Size, 0);
    ok(Status == NTE_BUFFER_TOO_SMALL, "small buffer returned 0x%lx\n", Status);
    ok(Size == Expected, "small buffer: size %lu, expected %lu\n", Size, Expected);
    ok(Blob[0] == 0xcc, "small buffer: written %x\n", Blob[0]);
    Size = 77;
    Status = BCryptExportKey(Key, NULL, Type, Blob, sizeof(Blob), &Size, 1);
    ok(Status == STATUS_INVALID_PARAMETER, "flags returned 0x%lx\n", Status);
    ok(Size == 77, "flags: size %lu\n", Size);
    Size = 77;
    Status = BCryptExportKey(Key, NULL, Type, Blob, Expected, &Size, 0);
    ok(Status == STATUS_SUCCESS, "export returned 0x%lx\n", Status);
    ok(Size == Expected, "export: size %lu, expected %lu\n", Size, Expected);
    ok(Blob[Expected] == 0xcc, "written past the end: %x\n", Blob[Expected]);
    if (Status != STATUS_SUCCESS)
        return;
    CheckHeader(Blob, Private ? PRIVATEKEYBLOB : PUBLICKEYBLOB, Private ? 0x32415352 : 0x31415352, Bits);
    CheckValues(Key, Blob, Private, Bits);
    if (Private)
        CheckImport(Algorithm, Blob, Expected);
}

static
VOID
CheckPublicKey(BCRYPT_ALG_HANDLE Algorithm, BCRYPT_KEY_HANDLE Key)
{
    static BYTE Blob[1024];
    BCRYPT_KEY_HANDLE Public = NULL;
    NTSTATUS Status;
    ULONG Size = 0;

    Status = BCryptExportKey(Key, NULL, BCRYPT_RSAPUBLIC_BLOB, Blob, sizeof(Blob), &Size, 0);
    ok(Status == STATUS_SUCCESS, "public export returned 0x%lx\n", Status);
    Status = BCryptImportKeyPair(Algorithm, NULL, BCRYPT_RSAPUBLIC_BLOB, &Public, Blob, Size, 0);
    ok(Status == STATUS_SUCCESS, "public import returned 0x%lx\n", Status);
    Size = 77;
    Status = BCryptExportKey(Public, NULL, LEGACY_RSAPRIVATE_BLOB, NULL, 0, &Size, 0);
    ok(Status == STATUS_INVALID_PARAMETER, "private export of a public key returned 0x%lx\n", Status);
    Status = BCryptExportKey(Public, NULL, LEGACY_RSAPUBLIC_BLOB, NULL, 0, &Size, 0);
    ok(Status == STATUS_SUCCESS, "public export of a public key returned 0x%lx\n", Status);
    BCryptDestroyKey(Public);
}

START_TEST(LegacyBlob)
{
    static const struct
    {
        const WCHAR *Algorithm;
        ULONG Bits;
    } Tests[] =
    {
        { BCRYPT_RSA_ALGORITHM, 1024 },
        { BCRYPT_RSA_ALGORITHM, 1536 },
        { BCRYPT_RSA_SIGN_ALGORITHM, 1024 }
    };
    BCRYPT_ALG_HANDLE Algorithm;
    BCRYPT_KEY_HANDLE Key;
    NTSTATUS Status;
    ULONG i, Size;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        winetest_push_context("%ls %lu", Tests[i].Algorithm, Tests[i].Bits);
        Algorithm = NULL;
        Key = NULL;
        Status = BCryptOpenAlgorithmProvider(&Algorithm, Tests[i].Algorithm, NULL, 0);
        ok(Status == STATUS_SUCCESS, "open returned 0x%lx\n", Status);
        Status = BCryptGenerateKeyPair(Algorithm, &Key, Tests[i].Bits, 0);
        ok(Status == STATUS_SUCCESS, "generate returned 0x%lx\n", Status);
        Size = 77;
        Status = BCryptExportKey(Key, NULL, LEGACY_RSAPUBLIC_BLOB, NULL, 0, &Size, 0);
        ok(Status == STATUS_INVALID_HANDLE, "unfinished key returned 0x%lx\n", Status);
        ok(Size == 77, "unfinished key: size %lu\n", Size);
        Status = BCryptFinalizeKeyPair(Key, 0);
        ok(Status == STATUS_SUCCESS, "finalize returned 0x%lx\n", Status);
        CheckExport(Algorithm, Key, FALSE, Tests[i].Bits);
        CheckExport(Algorithm, Key, TRUE, Tests[i].Bits);
        CheckPublicKey(Algorithm, Key);
        BCryptDestroyKey(Key);
        BCryptCloseAlgorithmProvider(Algorithm, 0);
        winetest_pop_context();
    }
}
