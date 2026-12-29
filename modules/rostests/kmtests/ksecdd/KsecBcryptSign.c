/*
 * PROJECT:     LiberNT Kernel-Mode Test Suite
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the duplication of kernel hashes and signatures with private keys
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <bcrypt.h>

NTSYSAPI PVOID NTAPI RtlFindExportedRoutineByName(_In_ PVOID ImageBase, _In_ PCSTR RoutineName);

#define TEST_TAG 'sCbK'
#define UNTOUCHED 0x1234

typedef __typeof__(&BCryptDuplicateHash) DUPLICATE_HASH;
typedef __typeof__(&BCryptSignHash) SIGN_HASH;

static DUPLICATE_HASH DuplicateHash;
static SIGN_HASH SignHash;

static
PVOID
FindProvider(VOID)
{
    PRTL_PROCESS_MODULES Modules;
    PVOID Base = NULL;
    ULONG Length = 0, Index;
    NTSTATUS Status;

    Status = ZwQuerySystemInformation(SystemModuleInformation, NULL, 0, &Length);
    while (Status == STATUS_INFO_LENGTH_MISMATCH && Length != 0)
    {
        Modules = ExAllocatePoolWithTag(PagedPool, Length, TEST_TAG);
        if (Modules == NULL)
            return NULL;
        Status = ZwQuerySystemInformation(SystemModuleInformation, Modules, Length, &Length);
        for (Index = 0; NT_SUCCESS(Status) && Index < Modules->NumberOfModules; ++Index)
        {
            PRTL_PROCESS_MODULE_INFORMATION Module = &Modules->Modules[Index];
            PCSTR Name = (PCSTR)Module->FullPathName + Module->OffsetToFileName;

            if ((!_stricmp(Name, "cng.sys") || !_stricmp(Name, "ksecdd.sys")) &&
                RtlFindExportedRoutineByName(Module->ImageBase, "BCryptCreateHash"))
            {
                Base = Module->ImageBase;
                break;
            }
        }
        ExFreePoolWithTag(Modules, TEST_TAG);
    }
    return Base;
}

static const struct
{
    BCRYPT_RSAKEY_BLOB Header;
    UCHAR Data[515];
} Rfc7515Key =
{
    { BCRYPT_RSAPRIVATE_MAGIC, 2048, 3, 256, 128, 128 },
    {
        0x01, 0x00, 0x01, 0xa1, 0xf8, 0x16, 0x0a, 0xe2, 0xe3, 0xc9, 0xb4, 0x65, 0xce, 0x8d, 0x2d, 0x65,
        0x62, 0x63, 0x36, 0x2b, 0x92, 0x7d, 0xbe, 0x29, 0xe1, 0xf0, 0x24, 0x77, 0xfc, 0x16, 0x25, 0xcc,
        0x90, 0xa1, 0x36, 0xe3, 0x8b, 0xd9, 0x34, 0x97, 0xc5, 0xb6, 0xea, 0x63, 0xdd, 0x77, 0x11, 0xe6,
        0x7c, 0x74, 0x29, 0xf9, 0x56, 0xb0, 0xfb, 0x8a, 0x8f, 0x08, 0x9a, 0xdc, 0x4b, 0x69, 0x89, 0x3c,
        0xc1, 0x33, 0x3f, 0x53, 0xed, 0xd0, 0x19, 0xb8, 0x77, 0x84, 0x25, 0x2f, 0xec, 0x91, 0x4f, 0xe4,
        0x85, 0x77, 0x69, 0x59, 0x4b, 0xea, 0x42, 0x80, 0xd3, 0x2c, 0x0f, 0x55, 0xbf, 0x62, 0x94, 0x4f,
        0x13, 0x03, 0x96, 0xbc, 0x6e, 0x9b, 0xdf, 0x6e, 0xbd, 0xd2, 0xbd, 0xa3, 0x67, 0x8e, 0xec, 0xa0,
        0xc6, 0x68, 0xf7, 0x01, 0xb3, 0x8d, 0xbf, 0xfb, 0x38, 0xc8, 0x34, 0x2c, 0xe2, 0xfe, 0x6d, 0x27,
        0xfa, 0xde, 0x4a, 0x5a, 0x48, 0x74, 0x97, 0x9d, 0xd4, 0xb9, 0xcf, 0x9a, 0xde, 0xc4, 0xc7, 0x5b,
        0x05, 0x85, 0x2c, 0x2c, 0x0f, 0x5e, 0xf8, 0xa5, 0xc1, 0x75, 0x03, 0x92, 0xf9, 0x44, 0xe8, 0xed,
        0x64, 0xc1, 0x10, 0xc6, 0xb6, 0x47, 0x60, 0x9a, 0xa4, 0x78, 0x3a, 0xeb, 0x9c, 0x6c, 0x9a, 0xd7,
        0x55, 0x31, 0x30, 0x50, 0x63, 0x8b, 0x83, 0x66, 0x5c, 0x6f, 0x6f, 0x7a, 0x82, 0xa3, 0x96, 0x70,
        0x2a, 0x1f, 0x64, 0x1b, 0x82, 0xd3, 0xeb, 0xf2, 0x39, 0x22, 0x19, 0x49, 0x1f, 0xb6, 0x86, 0x87,
        0x2c, 0x57, 0x16, 0xf5, 0x0a, 0xf8, 0x35, 0x8d, 0x9a, 0x8b, 0x9d, 0x17, 0xc3, 0x40, 0x72, 0x8f,
        0x7f, 0x87, 0xd8, 0x9a, 0x18, 0xd8, 0xfc, 0xab, 0x67, 0xad, 0x84, 0x59, 0x0c, 0x2e, 0xcf, 0x75,
        0x93, 0x39, 0x36, 0x3c, 0x07, 0x03, 0x4d, 0x6f, 0x60, 0x6f, 0x9e, 0x21, 0xe0, 0x54, 0x56, 0xca,
        0xe5, 0xe9, 0xa1, 0xe0, 0x1c, 0xc4, 0x10, 0xeb, 0x48, 0xa6, 0x65, 0x5d, 0x54, 0x46, 0x4d, 0x0a,
        0xa4, 0xbb, 0x6d, 0xa0, 0xb8, 0x72, 0xb7, 0x74, 0xa6, 0xa9, 0xd1, 0x1f, 0xfe, 0x48, 0x07, 0x78,
        0xf0, 0xdd, 0xb7, 0x31, 0x1a, 0x7e, 0x90, 0x2e, 0xf9, 0xc4, 0xb5, 0xf7, 0x54, 0x76, 0x26, 0x2b,
        0xa8, 0x17, 0x6c, 0xb3, 0x59, 0x79, 0xf0, 0x14, 0x37, 0x2a, 0x1a, 0x28, 0x29, 0xe4, 0x13, 0x6b,
        0xd0, 0x01, 0xd0, 0x7c, 0x3f, 0x3f, 0x2e, 0x4f, 0x25, 0xd4, 0xc9, 0x34, 0xf6, 0x3c, 0x71, 0x09,
        0xfb, 0xa2, 0xe6, 0x76, 0x28, 0xa0, 0xdc, 0x9a, 0x73, 0xc6, 0x05, 0x8e, 0x6d, 0xef, 0x22, 0xdc,
        0xd5, 0x09, 0x50, 0xe7, 0x11, 0xdd, 0xc1, 0x6d, 0x55, 0x86, 0xf2, 0xa7, 0xfa, 0x75, 0xea, 0x84,
        0x94, 0xc1, 0x80, 0x83, 0xe0, 0xb6, 0x57, 0x42, 0xf8, 0xa0, 0xd5, 0xe7, 0x3f, 0xb2, 0xd9, 0x70,
        0xf0, 0x19, 0x47, 0xb9, 0x03, 0xc4, 0x7e, 0x09, 0x95, 0xb6, 0x32, 0xf4, 0x53, 0x2c, 0xb1, 0xf3,
        0xc1, 0x99, 0x14, 0x5d, 0x5f, 0x3a, 0xe9, 0xc7, 0xdf, 0xee, 0xdc, 0x7a, 0x92, 0xa6, 0xb4, 0x7e,
        0x29, 0xc6, 0x1b, 0x42, 0xa0, 0x7a, 0xa9, 0x5a, 0x64, 0xfc, 0x60, 0x09, 0x99, 0xc5, 0xa7, 0xb0,
        0x1e, 0x01, 0xc0, 0x8c, 0xb6, 0x2c, 0xa7, 0x56, 0x52, 0x7b, 0xbc, 0xc5, 0x60, 0x78, 0xfb, 0x0b,
        0xab, 0xa5, 0xed, 0x38, 0xde, 0x2d, 0x07, 0x99, 0x0f, 0xf6, 0x30, 0x0f, 0xae, 0xad, 0xeb, 0x6c,
        0x03, 0x9a, 0x97, 0xbf, 0x1e, 0x50, 0x7e, 0x4e, 0x70, 0x40, 0xfa, 0x78, 0xdb, 0x82, 0x57, 0xc8,
        0xb1, 0x12, 0xed, 0x5e, 0x59, 0xc3, 0xcd, 0x09, 0x2f, 0xe5, 0xd4, 0xe5, 0xb5, 0x12, 0x75, 0xd4,
        0x12, 0x81, 0x07, 0x2a, 0x5e, 0x78, 0x5e, 0xba, 0xf3, 0xda, 0xe3, 0x70, 0x92, 0x03, 0x13, 0x3f,
        0x51, 0x59, 0xd7
    }
};

static const UCHAR Rfc7515Hash[] =
{
    0xc8, 0x8a, 0x34, 0x84, 0x7b, 0x4f, 0xfb, 0x12, 0xa9, 0x32, 0x6e, 0x54, 0x0f, 0x14, 0x4b, 0x3d,
    0xcc, 0x4d, 0x55, 0x15, 0xf1, 0x87, 0x01, 0xe7, 0xd6, 0xe0, 0xee, 0x78, 0x66, 0xc9, 0xc7, 0x05
};

static const UCHAR Sha256Prefix[] =
{
    0x30, 0x31, 0x30, 0x0d, 0x06, 0x09, 0x60, 0x86, 0x48, 0x01, 0x65, 0x03, 0x04, 0x02, 0x01, 0x05, 0x00, 0x04, 0x20
};

static const UCHAR Rfc7515Signature[] =
{
    0x70, 0x2e, 0x21, 0x89, 0x43, 0xe8, 0x8f, 0xd1, 0x1e, 0xb5, 0xd8, 0x2d, 0xbf, 0x78, 0x45, 0xf3,
    0x41, 0x06, 0xae, 0x1b, 0x81, 0xff, 0xf7, 0x73, 0x11, 0x16, 0xad, 0xd1, 0x71, 0x7d, 0x83, 0x65,
    0x6d, 0x42, 0x0a, 0xfd, 0x3c, 0x96, 0xee, 0xdd, 0x73, 0xa2, 0x66, 0x3e, 0x51, 0x66, 0x68, 0x7b,
    0x00, 0x0b, 0x87, 0x22, 0x6e, 0x01, 0x87, 0xed, 0x10, 0x73, 0xf9, 0x45, 0xe5, 0x82, 0xad, 0xfc,
    0xef, 0x16, 0xd8, 0x5a, 0x79, 0x8e, 0xe8, 0xc6, 0x6d, 0xdb, 0x3d, 0xb8, 0x97, 0x5b, 0x17, 0xd0,
    0x94, 0x02, 0xbe, 0xed, 0xd5, 0xd9, 0xd9, 0x70, 0x07, 0x10, 0x8d, 0xb2, 0x81, 0x60, 0xd5, 0xf8,
    0x04, 0x0c, 0xa7, 0x44, 0x57, 0x62, 0xb8, 0x1f, 0xbe, 0x7f, 0xf9, 0xd9, 0x2e, 0x0a, 0xe7, 0x6f,
    0x24, 0xf2, 0x5b, 0x33, 0xbb, 0xe6, 0xf4, 0x4a, 0xe6, 0x1e, 0xb1, 0x04, 0x0a, 0xcb, 0x20, 0x04,
    0x4d, 0x3e, 0xf9, 0x12, 0x8e, 0xd4, 0x01, 0x30, 0x79, 0x5b, 0xd4, 0xbd, 0x3b, 0x41, 0xee, 0xca,
    0xd0, 0x66, 0xab, 0x65, 0x19, 0x81, 0xfd, 0xe4, 0x8d, 0xf7, 0x7f, 0x37, 0x2d, 0xc3, 0x8b, 0x9f,
    0xaf, 0xdd, 0x3b, 0xef, 0xb1, 0x8b, 0x5d, 0xa3, 0xcc, 0x3c, 0x2e, 0xb0, 0x2f, 0x9e, 0x3a, 0x41,
    0xd6, 0x12, 0xca, 0xad, 0x15, 0x91, 0x12, 0x73, 0xa0, 0x5f, 0x23, 0xb9, 0xe8, 0x38, 0xfa, 0xaf,
    0x84, 0x9d, 0x69, 0x84, 0x29, 0xef, 0x5a, 0x1e, 0x88, 0x79, 0x82, 0x36, 0xc3, 0xd4, 0x0e, 0x60,
    0x45, 0x22, 0xa5, 0x44, 0xc8, 0xf2, 0x7a, 0x7a, 0x2d, 0xb8, 0x06, 0x63, 0xd1, 0x6c, 0xf7, 0xca,
    0xea, 0x56, 0xde, 0x40, 0x5c, 0xb2, 0x21, 0x5a, 0x45, 0xb2, 0xc2, 0x55, 0x66, 0xb5, 0x5a, 0xc1,
    0xa7, 0x48, 0xa0, 0x70, 0xdf, 0xc8, 0xa3, 0x2a, 0x46, 0x95, 0x43, 0xd0, 0x19, 0xee, 0xfb, 0x47
};

static
VOID
Digest(
    _In_ BCRYPT_ALG_HANDLE Algorithm,
    _In_opt_ PUCHAR Secret,
    _In_ ULONG SecretSize,
    _In_ PCSTR Text,
    _Out_writes_bytes_(Size) PUCHAR Output,
    _In_ ULONG Size)
{
    BCRYPT_HASH_HANDLE Hash = NULL;

    RtlZeroMemory(Output, Size);
    ok_eq_hex(BCryptCreateHash(Algorithm, &Hash, NULL, 0, Secret, SecretSize, 0), STATUS_SUCCESS);
    if (Hash == NULL)
        return;
    ok_eq_hex(BCryptHashData(Hash, (PUCHAR)Text, (ULONG)strlen(Text), 0), STATUS_SUCCESS);
    ok_eq_hex(BCryptFinishHash(Hash, Output, Size, 0), STATUS_SUCCESS);
    ok_eq_hex(BCryptDestroyHash(Hash), STATUS_SUCCESS);
}

static
VOID
FinishAs(
    _In_ BCRYPT_HASH_HANDLE Hash,
    _In_reads_bytes_(Size) const UCHAR *Expected,
    _In_ ULONG Size,
    _In_ PCSTR Test)
{
    UCHAR Output[64] = {0};
    NTSTATUS Status = BCryptFinishHash(Hash, Output, Size, 0);

    ok(Status == STATUS_SUCCESS, "%s: finish %08lx\n", Test, Status);
    ok(RtlCompareMemory(Output, Expected, Size) == Size, "%s: wrong digest\n", Test);
}

/* The copy goes on from where the original stood, and neither sees what the other does later */
static
VOID
TestCopies(
    _In_ BCRYPT_ALG_HANDLE Algorithm,
    _In_ ULONG SecretSize,
    _In_ ULONG Size,
    _In_ BOOLEAN Reusable,
    _In_ PCSTR Test)
{
    UCHAR Secret[32], First[64], Second[64], Empty[64], Output[64];
    BCRYPT_HASH_HANDLE Hash = NULL, Copy = NULL, Again = NULL;
    NTSTATUS Status, Expected = Reusable ? STATUS_SUCCESS : STATUS_INVALID_HANDLE;
    PUCHAR Key = SecretSize != 0 ? Secret : NULL;
    PUCHAR Object, Place;
    ULONG ObjectSize = 0, Length, Offset;

    RtlFillMemory(Secret, sizeof(Secret), 0x5c);
    Digest(Algorithm, Key, SecretSize, "abc", First, Size);
    Digest(Algorithm, Key, SecretSize, "abd", Second, Size);
    Digest(Algorithm, Key, SecretSize, "", Empty, Size);

    ok_eq_hex(BCryptCreateHash(Algorithm, &Hash, NULL, 0, Key, SecretSize, 0), STATUS_SUCCESS);
    if (Hash == NULL)
        return;
    ok_eq_hex(BCryptHashData(Hash, (PUCHAR)"ab", 2, 0), STATUS_SUCCESS);

    Status = DuplicateHash(Hash, &Copy, NULL, 0, 0);
    ok(Status == STATUS_SUCCESS, "%s: duplicate %08lx\n", Test, Status);
    if (NT_SUCCESS(Status))
    {
        ok(Copy != Hash, "%s: the copy is the original\n", Test);
        ok_eq_hex(BCryptHashData(Copy, (PUCHAR)"c", 1, 0), STATUS_SUCCESS);
        ok_eq_hex(DuplicateHash(Hash, &Again, NULL, 0, 0), STATUS_SUCCESS);
        ok_eq_hex(BCryptHashData(Hash, (PUCHAR)"d", 1, 0), STATUS_SUCCESS);
        FinishAs(Copy, First, Size, Test);
        FinishAs(Hash, Second, Size, Test);

        Status = BCryptHashData(Hash, (PUCHAR)"abc", 3, 0);
        ok(Status == Expected, "%s: data after the end %08lx\n", Test, Status);
        Status = BCryptFinishHash(Hash, Output, Size, 0);
        ok(Status == Expected, "%s: second end %08lx\n", Test, Status);
        if (NT_SUCCESS(Status))
            ok(RtlCompareMemory(Output, First, Size) == Size, "%s: wrong digest of the second round\n", Test);

        ok_eq_hex(BCryptDestroyHash(Copy), STATUS_SUCCESS);
        Copy = NULL;
        Status = DuplicateHash(Hash, &Copy, NULL, 0, 0);
        ok(Status == STATUS_SUCCESS, "%s: duplicate after the end %08lx\n", Test, Status);
        if (NT_SUCCESS(Status))
        {
            Status = BCryptFinishHash(Copy, Output, Size, 0);
            ok(Status == Expected, "%s: end of a copy made after the end %08lx\n", Test, Status);
            if (NT_SUCCESS(Status))
                ok(RtlCompareMemory(Output, Empty, Size) == Size, "%s: wrong digest of nothing\n", Test);
            ok_eq_hex(BCryptDestroyHash(Copy), STATUS_SUCCESS);
        }

        /* The key of a keyed hash lives in the object, so the copy has to have its own */
        ok_eq_hex(BCryptDestroyHash(Hash), STATUS_SUCCESS);
        Hash = NULL;
        ok_eq_hex(BCryptHashData(Again, (PUCHAR)"c", 1, 0), STATUS_SUCCESS);
        FinishAs(Again, First, Size, Test);
        ok_eq_hex(BCryptDestroyHash(Again), STATUS_SUCCESS);
    }
    if (Hash != NULL)
        ok_eq_hex(BCryptDestroyHash(Hash), STATUS_SUCCESS);

    ok_eq_hex(BCryptGetProperty(Algorithm, BCRYPT_OBJECT_LENGTH, (PUCHAR)&ObjectSize, sizeof(ObjectSize), &Length, 0), STATUS_SUCCESS);
    Object = ExAllocatePoolWithTag(NonPagedPoolNx, 2 * (ObjectSize + 32), TEST_TAG);
    if (skip(Object != NULL, "No memory\n"))
        return;

    /* An object of the reported size may start at any address */
    for (Offset = 0; Offset < 32; Offset++)
    {
        RtlFillMemory(Object, 2 * (ObjectSize + 32), 0xa5);
        Place = Object + ObjectSize + 32 + Offset;
        Hash = Copy = NULL;
        Status = BCryptCreateHash(Algorithm, &Hash, Object + Offset, ObjectSize, Key, SecretSize, 0);
        ok(Status == STATUS_SUCCESS, "%s: create at +%lu %08lx\n", Test, Offset, Status);
        if (!NT_SUCCESS(Status))
            continue;
        ok_eq_hex(BCryptHashData(Hash, (PUCHAR)"ab", 2, 0), STATUS_SUCCESS);
        Status = DuplicateHash(Hash, &Copy, Place, ObjectSize, 0);
        ok(Status == STATUS_SUCCESS, "%s: duplicate at +%lu %08lx\n", Test, Offset, Status);
        ok_eq_hex(BCryptDestroyHash(Hash), STATUS_SUCCESS);
        RtlFillMemory(Object, ObjectSize + 32, 0xa5);
        if (!NT_SUCCESS(Status))
            continue;
        ok_eq_hex(BCryptHashData(Copy, (PUCHAR)"c", 1, 0), STATUS_SUCCESS);
        FinishAs(Copy, First, Size, Test);
        ok_eq_hex(BCryptDestroyHash(Copy), STATUS_SUCCESS);
        for (Length = 0; Length < Offset && Object[ObjectSize + 32 + Length] == 0xa5; Length++);
        ok(Length == Offset, "%s: byte %lu before the object at +%lu changed\n", Test, Length, Offset);
        for (Length = Offset + ObjectSize; Length < ObjectSize + 32 && Object[ObjectSize + 32 + Length] == 0xa5; Length++);
        ok(Length == ObjectSize + 32, "%s: byte %lu behind the object at +%lu changed\n", Test, Length, Offset);
    }
    ExFreePoolWithTag(Object, TEST_TAG);
}

static
VOID
TestDuplicateParameters(VOID)
{
    UCHAR Object[64];
    BCRYPT_ALG_HANDLE Algorithm = NULL;
    BCRYPT_HASH_HANDLE Hash = NULL, Copy;

    ok_eq_hex(BCryptOpenAlgorithmProvider(&Algorithm, BCRYPT_SHA256_ALGORITHM, NULL, 0), STATUS_SUCCESS);
    ok_eq_hex(BCryptCreateHash(Algorithm, &Hash, NULL, 0, NULL, 0, 0), STATUS_SUCCESS);
    if (Hash != NULL)
    {
#define REFUSED(Handle, Place, Size, Flags, Expected) do {                          \
        Copy = (BCRYPT_HASH_HANDLE)UNTOUCHED;                                       \
        ok_eq_hex(DuplicateHash(Handle, &Copy, Place, Size, Flags), Expected);      \
        ok_eq_pointer(Copy, (BCRYPT_HASH_HANDLE)UNTOUCHED);                         \
    } while (0)
        REFUSED(NULL, NULL, 0, 0, STATUS_INVALID_HANDLE);
        REFUSED(NULL, NULL, 0, 1, STATUS_INVALID_HANDLE);
        REFUSED(Algorithm, NULL, 0, 0, STATUS_INVALID_HANDLE);
        REFUSED(Hash, NULL, 0, 1, STATUS_INVALID_PARAMETER);
        REFUSED(Hash, NULL, 0, BCRYPT_HASH_REUSABLE_FLAG, STATUS_INVALID_PARAMETER);
        REFUSED(Hash, NULL, 1, 0, STATUS_INVALID_PARAMETER);
        REFUSED(Hash, Object, 0, 0, STATUS_BUFFER_TOO_SMALL);
        REFUSED(Hash, Object, sizeof(Object), 0, STATUS_BUFFER_TOO_SMALL);
#undef REFUSED
        ok_eq_hex(DuplicateHash(Hash, NULL, NULL, 0, 0), STATUS_INVALID_PARAMETER);
        ok_eq_hex(BCryptDestroyHash(Hash), STATUS_SUCCESS);
    }
    ok_eq_hex(BCryptCloseAlgorithmProvider(Algorithm, 0), STATUS_SUCCESS);
}

static
VOID
TestDuplicate(VOID)
{
    BCRYPT_ALG_HANDLE Algorithm;

    TestDuplicateParameters();

    TestCopies(BCRYPT_SHA256_ALG_HANDLE, 0, 32, TRUE, "SHA256");
    TestCopies(BCRYPT_SHA384_ALG_HANDLE, 0, 48, TRUE, "SHA384");
    TestCopies(BCRYPT_SHA512_ALG_HANDLE, 0, 64, TRUE, "SHA512");
    TestCopies(BCRYPT_HMAC_SHA256_ALG_HANDLE, 32, 32, TRUE, "HMAC-SHA256");
    TestCopies(BCRYPT_HMAC_SHA512_ALG_HANDLE, 32, 64, TRUE, "HMAC-SHA512");
    TestCopies(BCRYPT_AES_CMAC_ALG_HANDLE, 16, 16, TRUE, "AES-CMAC");

    Algorithm = NULL;
    ok_eq_hex(BCryptOpenAlgorithmProvider(&Algorithm, BCRYPT_SHA256_ALGORITHM, NULL, 0), STATUS_SUCCESS);
    TestCopies(Algorithm, 0, 32, FALSE, "SHA256 once");
    ok_eq_hex(BCryptCloseAlgorithmProvider(Algorithm, 0), STATUS_SUCCESS);

    Algorithm = NULL;
    ok_eq_hex(BCryptOpenAlgorithmProvider(&Algorithm, BCRYPT_SHA256_ALGORITHM, NULL, BCRYPT_ALG_HANDLE_HMAC_FLAG), STATUS_SUCCESS);
    TestCopies(Algorithm, 32, 32, FALSE, "HMAC-SHA256 once");
    ok_eq_hex(BCryptCloseAlgorithmProvider(Algorithm, 0), STATUS_SUCCESS);

    Algorithm = NULL;
    ok_eq_hex(BCryptOpenAlgorithmProvider(&Algorithm, BCRYPT_SHA256_ALGORITHM, NULL, BCRYPT_HASH_REUSABLE_FLAG), STATUS_SUCCESS);
    TestCopies(Algorithm, 0, 32, TRUE, "SHA256 reusable");
    ok_eq_hex(BCryptCloseAlgorithmProvider(Algorithm, 0), STATUS_SUCCESS);
}

#define SIGN(Key, Padding, Hash, HashSize, Output, OutputSize, Flags, Expected, ExpectedSize) do {              \
        ULONG Size_ = UNTOUCHED;                                                                                \
        NTSTATUS Status_ = SignHash(Key, Padding, Hash, HashSize, Output, OutputSize, &Size_, Flags);           \
        ok(Status_ == (Expected), #Key ", " #Padding ", " #HashSize ", " #Output ", " #OutputSize               \
           ", " #Flags ": status %08lx, expected %08lx\n", Status_, (NTSTATUS)(Expected));                      \
        ok(Size_ == (ExpectedSize), #Key ", " #Padding ", " #HashSize ", " #Output ", " #OutputSize             \
           ", " #Flags ": size %lu, expected %lu\n", Size_, (ULONG)(ExpectedSize));                             \
    } while (0)

static
VOID
TestSignEcdsa(VOID)
{
    BCRYPT_KEY_HANDLE Key = NULL, Public = NULL, Agreement = NULL;
    BCRYPT_PKCS1_PADDING_INFO Pkcs1 = {BCRYPT_SHA256_ALGORITHM};
    UCHAR Hash[64], Signature[80], Other[64], Blob[128];
    ULONG Size = 0, Bit;

    RtlCopyMemory(Hash, Rfc7515Hash, 32);
    RtlCopyMemory(Hash + 32, Rfc7515Hash, 32);

    ok_eq_hex(BCryptGenerateKeyPair(BCRYPT_ECDSA_P256_ALG_HANDLE, &Key, 256, 0), STATUS_SUCCESS);
    if (Key == NULL)
        return;
    SIGN(Key, NULL, Hash, 32, Signature, 64, 0, STATUS_INVALID_PARAMETER, UNTOUCHED);
    ok_eq_hex(BCryptFinalizeKeyPair(Key, 0), STATUS_SUCCESS);
    ok_eq_hex(BCryptExportKey(Key, NULL, BCRYPT_ECCPUBLIC_BLOB, Blob, sizeof(Blob), &Size, 0), STATUS_SUCCESS);
    ok_eq_hex(BCryptImportKeyPair(BCRYPT_ECDSA_P256_ALG_HANDLE, NULL, BCRYPT_ECCPUBLIC_BLOB, &Public, Blob, Size, 0), STATUS_SUCCESS);

    SIGN(Key, NULL, Hash, 32, NULL, 0, 0, STATUS_SUCCESS, 64);
    SIGN(Key, NULL, NULL, 0, NULL, 0, 0, STATUS_INVALID_PARAMETER, UNTOUCHED);
    SIGN(Key, NULL, Hash, 32, NULL, 64, 0, STATUS_SUCCESS, 64);
    SIGN(Key, NULL, Hash, 32, Signature, 0, 0, STATUS_BUFFER_TOO_SMALL, 64);
    SIGN(Key, NULL, Hash, 32, Signature, 63, 0, STATUS_BUFFER_TOO_SMALL, 64);
    SIGN(Key, NULL, NULL, 32, Signature, 64, 0, STATUS_INVALID_PARAMETER, UNTOUCHED);
    SIGN(Public, NULL, Hash, 32, NULL, 0, 0, STATUS_INVALID_PARAMETER, UNTOUCHED);
    SIGN(Public, NULL, Hash, 32, Signature, 64, 0, STATUS_INVALID_PARAMETER, UNTOUCHED);
    SIGN(Key, &Pkcs1, Hash, 32, Signature, 64, 0, STATUS_INVALID_PARAMETER, UNTOUCHED);
    SIGN(Key, &Pkcs1, Hash, 32, Signature, 64, BCRYPT_PAD_PKCS1, STATUS_INVALID_PARAMETER, UNTOUCHED);
    SIGN(Key, NULL, Hash, 32, Signature, 64, BCRYPT_PAD_NONE, STATUS_INVALID_PARAMETER, UNTOUCHED);
    SIGN(Key, NULL, Hash, 32, Signature, 64, BCRYPT_PAD_OAEP, STATUS_INVALID_PARAMETER, UNTOUCHED);
    SIGN(Key, NULL, Hash, 32, Signature, 64, 0x20, STATUS_INVALID_PARAMETER, UNTOUCHED);
    SIGN(Key, NULL, Hash, 32, Signature, 64, MAXULONG, STATUS_INVALID_PARAMETER, UNTOUCHED);
    SIGN(Key, NULL, Hash, 32, Signature, 64, BCRYPT_PAD_PKCS1, STATUS_SUCCESS, 64);
    SIGN(Key, NULL, Hash, 32, Signature, 64, BCRYPT_PAD_PSS, STATUS_SUCCESS, 64);
    SIGN(Key, NULL, Hash, 0, Signature, 64, 0, STATUS_SUCCESS, 64);
    ok_eq_hex(SignHash(Key, NULL, Hash, 32, Signature, 64, NULL, 0), STATUS_INVALID_PARAMETER);

    for (Size = 20; Size <= 64; Size += 22)
    {
        RtlFillMemory(Signature, sizeof(Signature), 0xa5);
        SIGN(Key, NULL, Hash, Size, Signature, sizeof(Signature), 0, STATUS_SUCCESS, 64);
        for (Bit = 64; Bit < sizeof(Signature) && Signature[Bit] == 0xa5; Bit++);
        ok(Bit == sizeof(Signature), "byte %lu behind the signature changed\n", Bit);
        ok_eq_hex(BCryptVerifySignature(Public, NULL, Hash, Size, Signature, 64, 0), STATUS_SUCCESS);
        Hash[0] ^= 1;
        ok_eq_hex(BCryptVerifySignature(Public, NULL, Hash, Size, Signature, 64, 0), STATUS_INVALID_SIGNATURE);
        Hash[0] ^= 1;
    }
    SIGN(Key, NULL, Hash, 32, Signature, 64, 0, STATUS_SUCCESS, 64);
    SIGN(Key, NULL, Hash, 32, Other, 64, 0, STATUS_SUCCESS, 64);
    ok(RtlCompareMemory(Signature, Other, 64) != 64, "Two signatures share their random number\n");

    ok_eq_hex(BCryptGenerateKeyPair(BCRYPT_ECDH_P256_ALG_HANDLE, &Agreement, 256, 0), STATUS_SUCCESS);
    ok_eq_hex(BCryptFinalizeKeyPair(Agreement, 0), STATUS_SUCCESS);
    SIGN(Agreement, NULL, Hash, 32, Signature, 64, 0, STATUS_NOT_SUPPORTED, UNTOUCHED);

    ok_eq_hex(BCryptDestroyKey(Agreement), STATUS_SUCCESS);
    ok_eq_hex(BCryptDestroyKey(Public), STATUS_SUCCESS);
    ok_eq_hex(BCryptDestroyKey(Key), STATUS_SUCCESS);
}

static
VOID
TestSignRsa(
    _In_ BCRYPT_ALG_HANDLE Algorithm)
{
    BCRYPT_KEY_HANDLE Key = NULL, Public = NULL;
    BCRYPT_PKCS1_PADDING_INFO Pkcs1 = {BCRYPT_SHA256_ALGORITHM}, Raw = {NULL}, Unknown = {L"unknown"};
    BCRYPT_PSS_PADDING_INFO Pss = {BCRYPT_SHA256_ALGORITHM, 32}, NoSalt = {BCRYPT_SHA256_ALGORITHM, 0};
    BCRYPT_PSS_PADDING_INFO LongSalt = {BCRYPT_SHA256_ALGORITHM, 223}, PssUnknown = {L"unknown", 32}, PssRaw = {NULL, 32};
    PUCHAR Buffer, Signature, Hash;
    ULONG Size = 0, Byte, Largest;

    Buffer = ExAllocatePoolWithTag(NonPagedPoolNx, 1024, TEST_TAG);
    if (skip(Buffer != NULL, "No memory\n"))
        return;
    RtlZeroMemory(Buffer, 1024);
    Signature = Buffer;
    Hash = Buffer + 512;
    RtlCopyMemory(Hash, Rfc7515Hash, sizeof(Rfc7515Hash));

    ok_eq_hex(BCryptImportKeyPair(Algorithm, NULL, BCRYPT_RSAPRIVATE_BLOB, &Key, (PUCHAR)&Rfc7515Key,
                                  sizeof(Rfc7515Key.Header) + sizeof(Rfc7515Key.Data), 0), STATUS_SUCCESS);
    if (Key == NULL)
    {
        ExFreePoolWithTag(Buffer, TEST_TAG);
        return;
    }
    ok_eq_hex(BCryptExportKey(Key, NULL, BCRYPT_RSAPUBLIC_BLOB, Signature, 512, &Size, 0), STATUS_SUCCESS);
    ok_eq_hex(BCryptImportKeyPair(Algorithm, NULL, BCRYPT_RSAPUBLIC_BLOB, &Public, Signature, Size, 0), STATUS_SUCCESS);

    /* This padding has no random part, so the signature is the published one */
    RtlFillMemory(Signature, 512, 0xa5);
    SIGN(Key, &Pkcs1, Hash, 32, Signature, 272, BCRYPT_PAD_PKCS1, STATUS_SUCCESS, 256);
    ok_eq_size(RtlCompareMemory(Signature, Rfc7515Signature, 256), 256);
    for (Byte = 256; Byte < 512 && Signature[Byte] == 0xa5; Byte++);
    ok(Byte == 512, "byte %lu behind the signature changed\n", Byte);

    SIGN(Key, &Pkcs1, Hash, 32, NULL, 0, BCRYPT_PAD_PKCS1, STATUS_SUCCESS, 256);
    SIGN(Key, &Pkcs1, NULL, 0, NULL, 0, BCRYPT_PAD_PKCS1, STATUS_SUCCESS, 256);
    SIGN(Key, &Pkcs1, Hash, 32, Signature, 0, BCRYPT_PAD_PKCS1, STATUS_BUFFER_TOO_SMALL, 256);
    SIGN(Key, &Pkcs1, Hash, 32, Signature, 255, BCRYPT_PAD_PKCS1, STATUS_BUFFER_TOO_SMALL, 256);
    SIGN(Key, &Unknown, Hash, 32, Signature, 255, BCRYPT_PAD_PKCS1, STATUS_BUFFER_TOO_SMALL, 256);
    SIGN(Key, &Unknown, Hash, 32, Signature, 256, BCRYPT_PAD_PKCS1, STATUS_NOT_SUPPORTED, 256);
    SIGN(Key, NULL, Hash, 32, Signature, 256, BCRYPT_PAD_PKCS1, STATUS_INVALID_PARAMETER, 256);
    SIGN(Key, NULL, Hash, 32, NULL, 0, BCRYPT_PAD_PKCS1, STATUS_SUCCESS, 256);
    SIGN(Key, &Pkcs1, NULL, 32, Signature, 256, BCRYPT_PAD_PKCS1, STATUS_INVALID_PARAMETER, 256);
    SIGN(Key, &Pkcs1, Hash, 0, Signature, 256, BCRYPT_PAD_PKCS1, STATUS_INVALID_PARAMETER, 256);
    SIGN(Key, &Pkcs1, Hash, 31, Signature, 256, BCRYPT_PAD_PKCS1, STATUS_INVALID_PARAMETER, 256);
    SIGN(Key, &Pkcs1, Hash, 33, Signature, 256, BCRYPT_PAD_PKCS1, STATUS_INVALID_PARAMETER, 256);
    SIGN(Key, &Raw, Hash, 0, Signature, 256, BCRYPT_PAD_PKCS1, STATUS_SUCCESS, 256);
    /* Without an algorithm the caller brings the whole encoding */
    for (Largest = 0; Largest < 245; Largest++)
    {
        if (!NT_SUCCESS(SignHash(Key, &Raw, Hash, Largest + 1, Signature, 256, &Size, BCRYPT_PAD_PKCS1)))
            break;
    }
    ok_eq_ulong(Largest, 128);
    SIGN(Key, &Raw, Hash, Largest + 1, Signature, 256, BCRYPT_PAD_PKCS1, STATUS_INVALID_PARAMETER, 256);
    RtlCopyMemory(Hash + 256, Sha256Prefix, sizeof(Sha256Prefix));
    RtlCopyMemory(Hash + 256 + sizeof(Sha256Prefix), Rfc7515Hash, sizeof(Rfc7515Hash));
    SIGN(Key, &Raw, Hash + 256, 51, Signature, 256, BCRYPT_PAD_PKCS1, STATUS_SUCCESS, 256);
    ok_eq_size(RtlCompareMemory(Signature, Rfc7515Signature, 256), 256);
    SIGN(Public, &Pkcs1, Hash, 32, NULL, 0, BCRYPT_PAD_PKCS1, STATUS_SUCCESS, 256);
    SIGN(Public, &Pkcs1, Hash, 32, Signature, 256, BCRYPT_PAD_PKCS1, STATUS_INVALID_PARAMETER, 256);

    SIGN(Key, &Pss, Hash, 32, NULL, 0, BCRYPT_PAD_PSS, STATUS_SUCCESS, 256);
    SIGN(Key, &Pss, Hash, 32, Signature, 255, BCRYPT_PAD_PSS, STATUS_BUFFER_TOO_SMALL, 256);
    SIGN(Key, NULL, Hash, 32, Signature, 256, BCRYPT_PAD_PSS, STATUS_INVALID_PARAMETER, 256);
    SIGN(Key, &PssUnknown, Hash, 32, Signature, 256, BCRYPT_PAD_PSS, STATUS_INVALID_PARAMETER, 256);
    SIGN(Key, &PssRaw, Hash, 32, Signature, 256, BCRYPT_PAD_PSS, STATUS_INVALID_PARAMETER, 256);
    SIGN(Key, &LongSalt, Hash, 32, Signature, 256, BCRYPT_PAD_PSS, STATUS_INVALID_PARAMETER, 256);
    SIGN(Key, &Pss, Hash, 0, Signature, 256, BCRYPT_PAD_PSS, STATUS_SUCCESS, 256);
    SIGN(Key, &Pss, Hash, 256, Signature, 256, BCRYPT_PAD_PSS, STATUS_SUCCESS, 256);
    SIGN(Public, &Pss, Hash, 32, Signature, 256, BCRYPT_PAD_PSS, STATUS_INVALID_PARAMETER, 256);

    SIGN(Key, &Pss, Hash, 32, Signature, 256, BCRYPT_PAD_PSS, STATUS_SUCCESS, 256);
    ok_eq_hex(BCryptVerifySignature(Public, &Pss, Hash, 32, Signature, 256, BCRYPT_PAD_PSS), STATUS_SUCCESS);
    Hash[31] ^= 1;
    ok_eq_hex(BCryptVerifySignature(Public, &Pss, Hash, 32, Signature, 256, BCRYPT_PAD_PSS), STATUS_INVALID_SIGNATURE);
    Hash[31] ^= 1;
    SIGN(Key, &NoSalt, Hash, 32, Signature, 256, BCRYPT_PAD_PSS, STATUS_SUCCESS, 256);
    ok_eq_hex(BCryptVerifySignature(Public, &NoSalt, Hash, 32, Signature, 256, BCRYPT_PAD_PSS), STATUS_SUCCESS);

    /* With both paddings named the older one is used */
    RtlZeroMemory(Signature, 256);
    SIGN(Key, &Pss, Hash, 32, Signature, 256, BCRYPT_PAD_PKCS1 | BCRYPT_PAD_PSS, STATUS_SUCCESS, 256);
    ok_eq_size(RtlCompareMemory(Signature, Rfc7515Signature, 256), 256);

    SIGN(Key, &Pkcs1, Hash, 32, Signature, 256, 0, STATUS_INVALID_PARAMETER, 0);
    SIGN(Key, NULL, Hash, 32, Signature, 256, 0, STATUS_INVALID_PARAMETER, 0);
    SIGN(Key, NULL, Hash, 256, Signature, 256, BCRYPT_PAD_NONE, STATUS_INVALID_PARAMETER, 0);
    SIGN(Key, &Pkcs1, Hash, 32, Signature, 256, BCRYPT_PAD_OAEP, STATUS_INVALID_PARAMETER, 0);
    SIGN(Key, &Pkcs1, Hash, 32, Signature, 256, BCRYPT_PAD_PKCS1_OPTIONAL_HASH_OID, STATUS_INVALID_PARAMETER, 0);
    SIGN(Key, &Pkcs1, Hash, 32, Signature, 256, 0x20, STATUS_INVALID_PARAMETER, 0);
    SIGN(Key, &Pkcs1, Hash, 32, Signature, 256, MAXULONG, STATUS_INVALID_PARAMETER, 0);
    ok_eq_hex(SignHash(Key, &Pkcs1, Hash, 32, Signature, 256, NULL, BCRYPT_PAD_PKCS1), STATUS_INVALID_PARAMETER);

    ok_eq_hex(BCryptDestroyKey(Public), STATUS_SUCCESS);
    ok_eq_hex(BCryptDestroyKey(Key), STATUS_SUCCESS);
    ExFreePoolWithTag(Buffer, TEST_TAG);
}

static
VOID
TestSign(VOID)
{
    BCRYPT_ALG_HANDLE Algorithm = NULL;
    BCRYPT_KEY_HANDLE Symmetric = NULL;
    UCHAR Hash[32] = {0}, Signature[64];

    ok_eq_hex(BCryptOpenAlgorithmProvider(&Algorithm, BCRYPT_SHA256_ALGORITHM, NULL, 0), STATUS_SUCCESS);
    SIGN(NULL, NULL, Hash, 32, Signature, 64, 0, STATUS_INVALID_HANDLE, UNTOUCHED);
    SIGN(Algorithm, NULL, Hash, 32, Signature, 64, 0, STATUS_INVALID_HANDLE, UNTOUCHED);
    ok_eq_hex(BCryptCloseAlgorithmProvider(Algorithm, 0), STATUS_SUCCESS);

    ok_eq_hex(BCryptGenerateSymmetricKey(BCRYPT_AES_CBC_ALG_HANDLE, &Symmetric, NULL, 0, Hash, 16, 0), STATUS_SUCCESS);
    if (Symmetric != NULL)
    {
        SIGN(Symmetric, NULL, Hash, 32, Signature, 64, 0, STATUS_NOT_SUPPORTED, UNTOUCHED);
        ok_eq_hex(BCryptDestroyKey(Symmetric), STATUS_SUCCESS);
    }

    TestSignEcdsa();
    TestSignRsa(BCRYPT_RSA_ALG_HANDLE);
    TestSignRsa(BCRYPT_RSA_SIGN_ALG_HANDLE);
}

START_TEST(KsecBcryptSign)
{
    PVOID Base = FindProvider();

    if (Base != NULL)
    {
        DuplicateHash = (DUPLICATE_HASH)RtlFindExportedRoutineByName(Base, "BCryptDuplicateHash");
        SignHash = (SIGN_HASH)RtlFindExportedRoutineByName(Base, "BCryptSignHash");
    }

    ok(DuplicateHash != NULL, "BCryptDuplicateHash is missing\n");
    ok(SignHash != NULL, "BCryptSignHash is missing\n");
    if (DuplicateHash != NULL)
        TestDuplicate();
    if (SignHash != NULL)
        TestSign();
}
