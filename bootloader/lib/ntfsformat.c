/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Writable NTFS volumes: making an empty volume in memory
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <bl.h>
#include <ntfsbl.h>
#include "ntfsvol.h"

#define NV_FORMAT_SECTOR      512
#define NV_FORMAT_CLUSTER     4096
#define NV_FORMAT_RECORD      1024
#define NV_FORMAT_RECORDS     64
#define NV_FORMAT_SMALLEST    (8ULL * 1024 * 1024)
#define NV_LOG_SMALLEST       (2ULL * 1024 * 1024)
#define NV_LOG_LARGEST        (64ULL * 1024 * 1024)
#define NV_BOOT_CLUSTERS      2
#define NV_LABEL_CHARS        32

#define NV_SYSTEM_FLAGS       (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)
#define NV_READ_ACCESS        0x00120089
#define NV_WRITE_ACCESS       0x0012019F
#define NV_FULL_ACCESS        0x001F01FF
#define NV_ACE_PASSED_ON      0x03

#define NV_QUOTA_DEFAULT      1
#define NV_QUOTA_FIRST        0x100
#define NV_QUOTA_BYTES        48

typedef struct _NV_UPCASE_RANGE
{
    USHORT First;
    UCHAR Count;
    UCHAR Step;
    USHORT Distance;
} NV_UPCASE_RANGE;

typedef struct _NV_DEFINITION
{
    PCSTR Name;
    ULONG Type;
    ULONG Flags;
    ULONGLONG Smallest;
    ULONGLONG Largest;
} NV_DEFINITION;

typedef struct _NV_FORMAT
{
    PNV_VOLUME Volume;
    PNV_FILE Root;
    PNV_FILE Extend;
    PNV_FILE Open[NV_RECORD_FIRST_USER];
    ULONG OpenCount;
    ULONG ReadOnlyId;
    ULONG WritableId;
    ULONG RootId;
} NV_FORMAT, *PNV_FORMAT;

/* First character, how many, how far apart, and what to add modulo 65536 */
static const NV_UPCASE_RANGE NvUpCaseRanges[] =
{
    {0x0061, 26, 1, 0xFFE0}, {0x00E0, 23, 1, 0xFFE0}, {0x00F8, 7, 1, 0xFFE0}, {0x00FF, 1, 1, 0x0079},
    {0x0101, 24, 2, 0xFFFF}, {0x0133, 3, 2, 0xFFFF}, {0x013A, 8, 2, 0xFFFF}, {0x014B, 23, 2, 0xFFFF},
    {0x017A, 3, 2, 0xFFFF}, {0x0180, 1, 1, 0x00C3}, {0x0183, 2, 2, 0xFFFF}, {0x0188, 1, 1, 0xFFFF},
    {0x018C, 1, 1, 0xFFFF}, {0x0192, 1, 1, 0xFFFF}, {0x0195, 1, 1, 0x0061}, {0x0199, 1, 1, 0xFFFF},
    {0x019A, 1, 1, 0x00A3}, {0x019E, 1, 1, 0x0082}, {0x01A1, 3, 2, 0xFFFF}, {0x01A8, 1, 1, 0xFFFF},
    {0x01AD, 1, 1, 0xFFFF}, {0x01B0, 1, 1, 0xFFFF}, {0x01B4, 2, 2, 0xFFFF}, {0x01B9, 1, 1, 0xFFFF},
    {0x01BD, 1, 1, 0xFFFF}, {0x01BF, 1, 1, 0x0038}, {0x01C6, 1, 1, 0xFFFE}, {0x01C9, 1, 1, 0xFFFE},
    {0x01CC, 1, 1, 0xFFFE}, {0x01CE, 8, 2, 0xFFFF}, {0x01DD, 1, 1, 0xFFB1}, {0x01DF, 9, 2, 0xFFFF},
    {0x01F3, 1, 1, 0xFFFE}, {0x01F5, 1, 1, 0xFFFF}, {0x01F9, 20, 2, 0xFFFF}, {0x0223, 9, 2, 0xFFFF},
    {0x023C, 1, 1, 0xFFFF}, {0x0242, 1, 1, 0xFFFF}, {0x0247, 5, 2, 0xFFFF}, {0x0250, 1, 1, 0x2A1F},
    {0x0251, 1, 1, 0x2A1C}, {0x0253, 1, 1, 0xFF2E}, {0x0254, 1, 1, 0xFF32}, {0x0256, 2, 1, 0xFF33},
    {0x0259, 1, 1, 0xFF36}, {0x025B, 1, 1, 0xFF35}, {0x0260, 1, 1, 0xFF33}, {0x0263, 1, 1, 0xFF31},
    {0x0268, 1, 1, 0xFF2F}, {0x0269, 1, 1, 0xFF2D}, {0x026B, 1, 1, 0x29F7}, {0x026F, 1, 1, 0xFF2D},
    {0x0271, 1, 1, 0x29FD}, {0x0272, 1, 1, 0xFF2B}, {0x0275, 1, 1, 0xFF2A}, {0x027D, 1, 1, 0x29E7},
    {0x0280, 1, 1, 0xFF26}, {0x0283, 1, 1, 0xFF26}, {0x0288, 1, 1, 0xFF26}, {0x0289, 1, 1, 0xFFBB},
    {0x028A, 2, 1, 0xFF27}, {0x028C, 1, 1, 0xFFB9}, {0x0292, 1, 1, 0xFF25}, {0x0371, 2, 2, 0xFFFF},
    {0x0377, 1, 1, 0xFFFF}, {0x037B, 3, 1, 0x0082}, {0x03AC, 1, 1, 0xFFDA}, {0x03AD, 3, 1, 0xFFDB},
    {0x03B1, 17, 1, 0xFFE0}, {0x03C3, 9, 1, 0xFFE0}, {0x03CC, 1, 1, 0xFFC0}, {0x03CD, 2, 1, 0xFFC1},
    {0x03D7, 1, 1, 0xFFF8}, {0x03D9, 12, 2, 0xFFFF}, {0x03F2, 1, 1, 0x0007}, {0x03F8, 1, 1, 0xFFFF},
    {0x03FB, 1, 1, 0xFFFF}, {0x0430, 32, 1, 0xFFE0}, {0x0450, 16, 1, 0xFFB0}, {0x0461, 17, 2, 0xFFFF},
    {0x048B, 27, 2, 0xFFFF}, {0x04C2, 7, 2, 0xFFFF}, {0x04CF, 1, 1, 0xFFF1}, {0x04D1, 42, 2, 0xFFFF},
    {0x0561, 38, 1, 0xFFD0}, {0x1D79, 1, 1, 0x8A04}, {0x1D7D, 1, 1, 0x0EE6}, {0x1E01, 75, 2, 0xFFFF},
    {0x1EA1, 48, 2, 0xFFFF}, {0x1F00, 8, 1, 0x0008}, {0x1F10, 6, 1, 0x0008}, {0x1F20, 8, 1, 0x0008},
    {0x1F30, 8, 1, 0x0008}, {0x1F40, 6, 1, 0x0008}, {0x1F51, 4, 2, 0x0008}, {0x1F60, 8, 1, 0x0008},
    {0x1F70, 2, 1, 0x004A}, {0x1F72, 4, 1, 0x0056}, {0x1F76, 2, 1, 0x0064}, {0x1F78, 2, 1, 0x0080},
    {0x1F7A, 2, 1, 0x0070}, {0x1F7C, 2, 1, 0x007E}, {0x1F80, 8, 1, 0x0008}, {0x1F90, 8, 1, 0x0008},
    {0x1FA0, 8, 1, 0x0008}, {0x1FB0, 2, 1, 0x0008}, {0x1FB3, 1, 1, 0x0009}, {0x1FC3, 1, 1, 0x0009},
    {0x1FD0, 2, 1, 0x0008}, {0x1FE0, 2, 1, 0x0008}, {0x1FE5, 1, 1, 0x0007}, {0x1FF3, 1, 1, 0x0009},
    {0x214E, 1, 1, 0xFFE4}, {0x2170, 16, 1, 0xFFF0}, {0x2184, 1, 1, 0xFFFF}, {0x24D0, 26, 1, 0xFFE6},
    {0x2C30, 47, 1, 0xFFD0}, {0x2C61, 1, 1, 0xFFFF}, {0x2C65, 1, 1, 0xD5D5}, {0x2C66, 1, 1, 0xD5D8},
    {0x2C68, 3, 2, 0xFFFF}, {0x2C73, 1, 1, 0xFFFF}, {0x2C76, 1, 1, 0xFFFF}, {0x2C81, 50, 2, 0xFFFF},
    {0x2D00, 38, 1, 0xE3A0}, {0xA641, 16, 2, 0xFFFF}, {0xA663, 6, 2, 0xFFFF}, {0xA681, 12, 2, 0xFFFF},
    {0xA723, 7, 2, 0xFFFF}, {0xA733, 31, 2, 0xFFFF}, {0xA77A, 2, 2, 0xFFFF}, {0xA77F, 5, 2, 0xFFFF},
    {0xA78C, 1, 1, 0xFFFF}, {0xFF41, 26, 1, 0xFFE0}
};

static const NV_DEFINITION NvDefinitions[] =
{
    {"$STANDARD_INFORMATION", NV_TYPE_STANDARD, 0x40, 48, 72},
    {"$ATTRIBUTE_LIST", NV_TYPE_LIST, 0x80, 0, ~0ULL},
    {"$FILE_NAME", NV_TYPE_NAME, 0x42, 68, 578},
    {"$OBJECT_ID", NV_TYPE_OBJECT_ID, 0x40, 0, 256},
    {"$SECURITY_DESCRIPTOR", NV_TYPE_SECURITY, 0x80, 0, ~0ULL},
    {"$VOLUME_NAME", NV_TYPE_VOLUME_NAME, 0x40, 2, 256},
    {"$VOLUME_INFORMATION", NV_TYPE_VOLUME_INFO, 0x40, 12, 12},
    {"$DATA", NV_TYPE_DATA, 0, 0, ~0ULL},
    {"$INDEX_ROOT", NV_TYPE_ROOT, 0x40, 0, ~0ULL},
    {"$INDEX_ALLOCATION", NV_TYPE_BLOCKS, 0x80, 0, ~0ULL},
    {"$BITMAP", NV_TYPE_BITMAP, 0x80, 0, ~0ULL},
    {"$REPARSE_POINT", NV_TYPE_REPARSE, 0x80, 0, 16384},
    {"$EA_INFORMATION", 0xD0, 0x40, 8, 8},
    {"$EA", NV_TYPE_EA, 0, 0, 65536},
    {"$LOGGED_UTILITY_STREAM", NV_TYPE_LOGGED, 0x80, 0, 65536}
};

VOID
NvFillUpCase(
    _Out_writes_(NV_UPCASE_CHARS) PWCHAR Table)
{
    ULONG i, j, Char;

    for (i = 0; i < NV_UPCASE_CHARS; i++)
        Table[i] = (WCHAR)i;
    for (i = 0; i < RTL_NUMBER_OF(NvUpCaseRanges); i++)
    {
        for (j = 0; j < NvUpCaseRanges[i].Count; j++)
        {
            Char = NvUpCaseRanges[i].First + j * NvUpCaseRanges[i].Step;
            Table[Char] = (WCHAR)(Char + NvUpCaseRanges[i].Distance);
        }
    }
}

static
PNV_FILE
NvStartSystemFile(
    _Inout_ PNV_FORMAT Format,
    _In_ ULONG Number,
    _In_ ULONG Flags,
    _In_ ULONG SecurityId)
{
    UCHAR Standard[NV_STANDARD_BYTES] = {0};
    PNV_FILE File;
    ULONG i;

    ASSERT(Format->OpenCount < RTL_NUMBER_OF(Format->Open));

    File = NvNewFile(Format->Volume,
                     NV_REFERENCE(Number, Number == 0 || Number >= NV_RECORD_FIRST_USER ? 1 : Number),
                     Flags);
    if (!File)
        return NULL;
    Format->Open[Format->OpenCount++] = File;

    for (i = 0; i < 4; i++)
        NvPut(Standard + i * 8, 8, Format->Volume->Time);
    NvPut(Standard + NV_STANDARD_FLAGS, 4, NV_SYSTEM_FLAGS | ((Flags & NV_FILE_VIEW) ? NV_DUP_VIEW : 0));
    NvPut(Standard + NV_STANDARD_SECURITY, 4, SecurityId);
    return NvAddAttr(File, NV_TYPE_STANDARD, NULL, Standard, sizeof(Standard)) ? File : NULL;
}

static
NTSTATUS
NvFinishSystemFile(
    _In_opt_ PNV_FILE File,
    _In_ PNV_FILE Parent,
    _In_ PCSTR Name,
    _In_ ULONG Space)
{
    UCHAR Key[NV_NAME_FIXED + 32] = {0};
    ULONG Chars = 0;
    PNV_ATTR Attr;
    PNV_TREE Tree;
    NTSTATUS Status;

    if (!File)
        return STATUS_NO_MEMORY;

    for (; Name[Chars] != ANSI_NULL; Chars++)
        NvPut(Key + NV_NAME_FIXED + Chars * 2, 2, (UCHAR)Name[Chars]);
    ASSERT(Chars <= 16);
    Key[NV_NAME_LENGTH] = (UCHAR)Chars;
    Key[NV_NAME_SPACE] = (UCHAR)Space;
    NvPut(Key, 8, NV_REFERENCE(Parent->Number, Parent->Sequence));
    NvDescribe(File, Key);
    Attr = NvAddAttr(File, NV_TYPE_NAME, NULL, Key, NV_NAME_FIXED + Chars * 2);
    if (!Attr)
        return STATUS_NO_MEMORY;
    Attr->Indexed = TRUE;
    File->Links = 1;

    Status = NvStoreFile(File);
    if (NT_SUCCESS(Status))
        Status = NvTreeOpen(Parent, "$I30", &Tree);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = NvTreeInsert(Tree,
                          NV_REFERENCE(File->Number, File->Sequence),
                          Key,
                          NV_NAME_FIXED + Chars * 2,
                          NULL,
                          0);
    if (NT_SUCCESS(Status))
        Status = NvTreeCommit(Tree);
    NvTreeClose(Tree);
    return Status;
}

static
PNV_ATTR
NvAddPlaced(
    _In_opt_ PNV_FILE File,
    _In_ ULONG Type,
    _In_opt_ PCSTR Name,
    _In_ ULONGLONG Lcn,
    _In_ ULONGLONG Clusters,
    _In_ ULONGLONG Size,
    _In_ ULONGLONG ValidSize)
{
    PNV_ATTR Attr = File ? NvAddAttr(File, Type, Name, NULL, 0) : NULL;

    if (!Attr)
        return NULL;
    NvFree(Attr->Value);
    Attr->Value = NULL;
    Attr->Resident = FALSE;
    Attr->DataSize = Size;
    Attr->ValidSize = ValidSize;
    return NT_SUCCESS(NvAppendRun(&Attr->Runs, Lcn, Clusters)) ? Attr : NULL;
}

static
VOID
NvWriteBootSectors(
    _In_ PNV_VOLUME Volume,
    _Out_ PUCHAR Base,
    _In_ ULONGLONG Size,
    _In_ ULONG HiddenSectors)
{
    ULONGLONG Serial = Volume->Time * 0x9E3779B97F4A7C15ULL;

    Base[0] = 0xEB;
    Base[1] = 0x52;
    Base[2] = 0x90;
    RtlCopyMemory(Base + 3, "NTFS    ", 8);
    NvPut(Base + 0x0B, 2, NV_FORMAT_SECTOR);
    Base[0x0D] = NV_FORMAT_CLUSTER / NV_FORMAT_SECTOR;
    Base[0x15] = 0xF8;
    NvPut(Base + 0x18, 2, 63);
    NvPut(Base + 0x1A, 2, 255);
    NvPut(Base + 0x1C, 4, HiddenSectors);
    NvPut(Base + 0x24, 4, 0x00800080);
    NvPut(Base + 0x28, 8, Size / NV_FORMAT_SECTOR - 1);
    NvPut(Base + 0x30, 8, Volume->MftLcn);
    NvPut(Base + 0x38, 8, Volume->MirrorLcn);
    NvPut(Base + 0x40, 4, 0xF6);
    NvPut(Base + 0x44, 4, 1);
    NvPut(Base + 0x48, 8, Serial ^ (Serial >> 29));

    /* The jump lands here: halt, and again after an interrupt */
    Base[0x54] = 0xF4;
    Base[0x55] = 0xEB;
    Base[0x56] = 0xFD;
    NvPut(Base + 0x1FE, 2, 0xAA55);
    RtlCopyMemory(Base + Size - NV_FORMAT_SECTOR, Base, NV_FORMAT_SECTOR);
}

static
NTSTATUS
NvMakeSecurity(
    _Inout_ PNV_FORMAT Format)
{
    PNV_FILE Secure = NvStartSystemFile(Format,
                                        NV_RECORD_SECURE,
                                        NV_FILE_VIEW,
                                        NV_FIRST_SECURITY_ID + 1);
    UCHAR Aces[64], Descriptor[160];
    ULONG Length, Access, i;
    PULONG Ids[2] = {&Format->ReadOnlyId, &Format->WritableId};
    NTSTATUS Status;

    if (!Secure || !NvAddAttr(Secure, NV_TYPE_DATA, "$SDS", NULL, 0))
        return STATUS_NO_MEMORY;
    Status = NvTreeCreate(Secure, "$SDH", 0, 0x12);
    if (NT_SUCCESS(Status))
        Status = NvTreeCreate(Secure, "$SII", 0, 0x10);

    for (i = 0; NT_SUCCESS(Status) && i < RTL_NUMBER_OF(Ids); i++)
    {
        Access = i == 0 ? NV_READ_ACCESS : NV_WRITE_ACCESS;
        Length = NvPutAce(Aces, 0, Access, NV_ACCOUNT_SYSTEM);
        Length += NvPutAce(Aces + Length, 0, Access, NV_ACCOUNT_ADMINISTRATORS);
        Length = NvBuildSecurity(Descriptor, sizeof(Descriptor), Aces, Length, 2, 0, TRUE);
        Status = NvAddSecurity(Format->Volume, Descriptor, Length, Ids[i]);
    }
    if (NT_SUCCESS(Status))
    {
        Length = NvPutAce(Aces, NV_ACE_PASSED_ON, NV_FULL_ACCESS, NV_ACCOUNT_EVERYONE);
        Length = NvBuildSecurity(Descriptor, sizeof(Descriptor), Aces, Length, 1, 0, FALSE);
        Status = NvAddSecurity(Format->Volume, Descriptor, Length, &Format->RootId);
    }
    ASSERT(!NT_SUCCESS(Status) || Format->WritableId == NV_FIRST_SECURITY_ID + 1);
    return Status;
}

static
NTSTATUS
NvMakeQuota(
    _Inout_ PNV_FORMAT Format)
{
    static const UCHAR Administrators[16] = {1, 2, 0, 0, 0, 0, 0, 5, 32, 0, 0, 0, 0x20, 2, 0, 0};
    PNV_FILE File = NvStartSystemFile(Format,
                                      NV_RECORD_FIRST_USER,
                                      NV_FILE_VIEW | NV_FILE_SYSTEM,
                                      Format->WritableId);
    UCHAR Owners[88] = {0}, Entry[NV_QUOTA_BYTES + sizeof(Administrators)] = {0}, Key[4];
    PNV_TREE Tree = NULL;
    NTSTATUS Status;

    if (!File)
        return STATUS_NO_MEMORY;

    /* One owner, the administrators, in an index sorted by SID */
    NvPut(Owners + 0x04, 4, 0x11);
    NvPut(Owners + 0x08, 4, Format->Volume->IndexSize);
    Owners[0x0C] = 1;
    NvPut(Owners + 0x10, 4, 0x10);
    NvPut(Owners + 0x14, 4, sizeof(Owners) - 0x10);
    NvPut(Owners + 0x18, 4, sizeof(Owners) - 0x10);
    NvPut(Owners + 0x20, 2, 0x20);
    NvPut(Owners + 0x22, 2, 4);
    NvPut(Owners + 0x28, 2, 0x28);
    NvPut(Owners + 0x2A, 2, sizeof(Administrators));
    RtlCopyMemory(Owners + 0x30, Administrators, sizeof(Administrators));
    NvPut(Owners + 0x40, 4, NV_QUOTA_FIRST);
    NvPut(Owners + 0x50, 2, 0x10);
    NvPut(Owners + 0x54, 2, 2);
    if (!NvAddAttr(File, NV_TYPE_ROOT, "$O", Owners, sizeof(Owners)))
        return STATUS_NO_MEMORY;

    NvPut(Entry, 4, 2);
    NvPut(Entry + 4, 4, 1);
    NvPut(Entry + 16, 8, Format->Volume->Time);
    NvPut(Entry + 24, 8, ~0ULL);
    NvPut(Entry + 32, 8, ~0ULL);
    RtlCopyMemory(Entry + NV_QUOTA_BYTES, Administrators, sizeof(Administrators));

    Status = NvTreeCreate(File, "$Q", 0, 0x10);
    if (NT_SUCCESS(Status))
        Status = NvTreeOpen(File, "$Q", &Tree);
    if (NT_SUCCESS(Status))
    {
        NvPut(Key, 4, NV_QUOTA_DEFAULT);
        Status = NvTreeInsert(Tree, 0, Key, sizeof(Key), Entry, NV_QUOTA_BYTES);
    }
    if (NT_SUCCESS(Status))
    {
        NvPut(Key, 4, NV_QUOTA_FIRST);
        Status = NvTreeInsert(Tree, 0, Key, sizeof(Key), Entry, sizeof(Entry));
    }
    if (NT_SUCCESS(Status))
        Status = NvTreeCommit(Tree);
    NvTreeClose(Tree);
    return NT_SUCCESS(Status) ? NvFinishSystemFile(File, Format->Extend, "$Quota", NV_SPACE_POSIX) : Status;
}

static
NTSTATUS
NvMakeViewFile(
    _Inout_ PNV_FORMAT Format,
    _In_ ULONG Number,
    _In_ PCSTR Name,
    _In_ PCSTR Index)
{
    PNV_FILE File = NvStartSystemFile(Format, Number, NV_FILE_VIEW | NV_FILE_SYSTEM, Format->WritableId);
    NTSTATUS Status = File ? NvTreeCreate(File, Index, 0, 0x13) : STATUS_NO_MEMORY;

    return NT_SUCCESS(Status) ? NvFinishSystemFile(File, Format->Extend, Name, NV_SPACE_POSIX) : Status;
}

static
NTSTATUS
NvMakeVolumeFile(
    _Inout_ PNV_FORMAT Format,
    _In_ PCWSTR Label)
{
    PNV_FILE File = NvStartSystemFile(Format, NV_RECORD_VOLUME, 0, Format->WritableId);
    UCHAR Info[12] = {0}, Text[NV_LABEL_CHARS * 2];
    ULONG Chars = 0;

    for (; Label && Label[Chars] != UNICODE_NULL; Chars++)
    {
        if (Chars == NV_LABEL_CHARS)
            return STATUS_INVALID_VOLUME_LABEL;
        NvPut(Text + Chars * 2, 2, Label[Chars]);
    }
    Info[8] = 3;
    Info[9] = 1;
    if (!File ||
        !NvAddAttr(File, NV_TYPE_VOLUME_NAME, NULL, Text, Chars * 2) ||
        !NvAddAttr(File, NV_TYPE_VOLUME_INFO, NULL, Info, sizeof(Info)) ||
        !NvAddAttr(File, NV_TYPE_DATA, NULL, NULL, 0))
    {
        return STATUS_NO_MEMORY;
    }
    return NvFinishSystemFile(File, Format->Root, "$Volume", NV_SPACE_BOTH);
}

static
ULONG
NvPutDefinitions(
    _Out_ PUCHAR Target)
{
    ULONG i, j;

    for (i = 0; i < RTL_NUMBER_OF(NvDefinitions); i++, Target += 160)
    {
        for (j = 0; NvDefinitions[i].Name[j] != ANSI_NULL; j++)
            NvPut(Target + j * 2, 2, (UCHAR)NvDefinitions[i].Name[j]);
        NvPut(Target + 128, 4, NvDefinitions[i].Type);
        NvPut(Target + 140, 4, NvDefinitions[i].Flags);
        NvPut(Target + 144, 8, NvDefinitions[i].Smallest);
        NvPut(Target + 152, 8, NvDefinitions[i].Largest);
    }
    return (RTL_NUMBER_OF(NvDefinitions) + 1) * 160;
}

static
NTSTATUS
NvMakeVolume(
    _Inout_ PNV_FORMAT Format,
    _Inout_ PUCHAR Base,
    _In_ ULONGLONG Size,
    _In_ ULONG HiddenSectors,
    _In_ PCWSTR Label)
{
    PNV_VOLUME Volume = Format->Volume;
    ULONGLONG LogBytes = min(max(NV_ALIGN(Size / 256, NV_FORMAT_CLUSTER), NV_LOG_SMALLEST), NV_LOG_LARGEST);
    ULONG BitmapBytes = (ULONG)NV_ALIGN((Volume->ClusterCount + 7) / 8, 8);
    ULONGLONG BitmapClusters = NV_ALIGN(BitmapBytes, NV_FORMAT_CLUSTER) / NV_FORMAT_CLUSTER;
    ULONGLONG UpCaseClusters = NV_UPCASE_CHARS * 2 / NV_FORMAT_CLUSTER;
    ULONGLONG MftBytes = NV_FORMAT_RECORDS * NV_FORMAT_RECORD;
    ULONGLONG MftBits, Definitions, UpCase, Bitmap, Log, Cluster;
    PNV_FILE File;
    ULONG Length, i;
    NTSTATUS Status;

    Volume->MirrorLcn = NV_BOOT_CLUSTERS;
    MftBits = Volume->MirrorLcn + 1;
    Definitions = MftBits + 1;
    UpCase = Definitions + 1;
    Bitmap = UpCase + UpCaseClusters;
    Log = Bitmap + BitmapClusters;
    Volume->MftLcn = Log + LogBytes / NV_FORMAT_CLUSTER;
    Cluster = Volume->MftLcn + MftBytes / NV_FORMAT_CLUSTER;
    if (Cluster + Volume->ClusterCount / 4 > Volume->ClusterCount)
        return STATUS_INVALID_PARAMETER;

    RtlZeroMemory(Base, (SIZE_T)(Log * NV_FORMAT_CLUSTER));
    RtlFillMemory(Base + Log * NV_FORMAT_CLUSTER, (SIZE_T)LogBytes, 0xFF);

    /* The two files the volume layer itself stands on */
    File = NvStartSystemFile(Format, NV_RECORD_BITMAP, 0, NV_FIRST_SECURITY_ID);
    Volume->Bitmap = File;
    if (!NvAddPlaced(File, NV_TYPE_DATA, NULL, Bitmap, BitmapClusters, BitmapBytes, BitmapBytes))
        return STATUS_NO_MEMORY;
    for (i = (ULONG)Volume->ClusterCount; i < BitmapBytes * 8; i++)
        Base[Bitmap * NV_FORMAT_CLUSTER + i / 8] |= (UCHAR)(1 << (i % 8));
    Status = NvMarkClusters(Volume, 0, Cluster, TRUE);
    if (!NT_SUCCESS(Status))
        return Status;

    File = NvStartSystemFile(Format, NV_RECORD_MFT, 0, NV_FIRST_SECURITY_ID);
    Volume->Mft = File;
    Volume->MftData = NvAddPlaced(File, NV_TYPE_DATA, NULL, Volume->MftLcn,
                                  MftBytes / NV_FORMAT_CLUSTER, MftBytes, MftBytes);
    if (!Volume->MftData ||
        !NvAddPlaced(File, NV_TYPE_BITMAP, NULL, MftBits, 1, NV_FORMAT_RECORDS / 8, NV_FORMAT_RECORDS / 8))
    {
        return STATUS_NO_MEMORY;
    }
    NvPut(Base + MftBits * NV_FORMAT_CLUSTER, 8, 0xFFFF | (7ULL << NV_RECORD_FIRST_USER));
    Status = NvLoadMftBits(Volume);
    if (NT_SUCCESS(Status))
        Status = NvWriteBlankRecords(Volume, 0, NV_FORMAT_RECORDS);
    if (!NT_SUCCESS(Status))
        return Status;
    Volume->NextRecord = NV_RECORD_FIRST_USER;
    Volume->NextCluster = Cluster + Volume->ClusterCount / 8;
    Volume->Writable = TRUE;

    Status = NvMakeSecurity(Format);
    if (!NT_SUCCESS(Status))
        return Status;

    Format->Root = NvStartSystemFile(Format, NV_RECORD_ROOT, NV_FILE_DIRECTORY, Format->RootId);
    if (!Format->Root || !NT_SUCCESS(NvTreeCreate(Format->Root, "$I30", NV_TYPE_NAME, 1)))
        return STATUS_NO_MEMORY;
    Status = NvFinishSystemFile(Format->Root, Format->Root, ".", NV_SPACE_BOTH);

    if (NT_SUCCESS(Status))
        Status = NvFinishSystemFile(Volume->Mft, Format->Root, "$MFT", NV_SPACE_BOTH);
    if (NT_SUCCESS(Status))
        Status = NvFinishSystemFile(Volume->Bitmap, Format->Root, "$Bitmap", NV_SPACE_BOTH);
    if (NT_SUCCESS(Status))
        Status = NvFinishSystemFile(Format->Open[2], Format->Root, "$Secure", NV_SPACE_BOTH);
    if (!NT_SUCCESS(Status))
        return Status;

    File = NvStartSystemFile(Format, NV_RECORD_MIRROR, 0, Format->ReadOnlyId);
    if (!NvAddPlaced(File, NV_TYPE_DATA, NULL, Volume->MirrorLcn, 1, NV_FORMAT_CLUSTER, NV_FORMAT_CLUSTER))
        return STATUS_NO_MEMORY;
    Status = NvFinishSystemFile(File, Format->Root, "$MFTMirr", NV_SPACE_BOTH);
    if (!NT_SUCCESS(Status))
        return Status;

    File = NvStartSystemFile(Format, NV_RECORD_LOG, 0, Format->ReadOnlyId);
    if (!NvAddPlaced(File, NV_TYPE_DATA, NULL, Log, LogBytes / NV_FORMAT_CLUSTER, LogBytes, LogBytes))
        return STATUS_NO_MEMORY;
    Status = NvFinishSystemFile(File, Format->Root, "$LogFile", NV_SPACE_BOTH);
    if (NT_SUCCESS(Status))
        Status = NvMakeVolumeFile(Format, Label);
    if (!NT_SUCCESS(Status))
        return Status;

    Length = NvPutDefinitions(Base + Definitions * NV_FORMAT_CLUSTER);
    File = NvStartSystemFile(Format, NV_RECORD_ATTRDEF, 0, Format->ReadOnlyId);
    if (!NvAddPlaced(File, NV_TYPE_DATA, NULL, Definitions, 1, Length, Length))
        return STATUS_NO_MEMORY;
    Status = NvFinishSystemFile(File, Format->Root, "$AttrDef", NV_SPACE_BOTH);
    if (!NT_SUCCESS(Status))
        return Status;

    File = NvStartSystemFile(Format, NV_RECORD_BOOT, 0, Format->ReadOnlyId);
    Length = NV_BOOT_CLUSTERS * NV_FORMAT_CLUSTER;
    if (!NvAddPlaced(File, NV_TYPE_DATA, NULL, 0, NV_BOOT_CLUSTERS, Length, Length))
        return STATUS_NO_MEMORY;
    Status = NvFinishSystemFile(File, Format->Root, "$Boot", NV_SPACE_BOTH);
    if (!NT_SUCCESS(Status))
        return Status;

    File = NvStartSystemFile(Format, NV_RECORD_BAD, 0, Format->ReadOnlyId);
    if (!File || !NvAddAttr(File, NV_TYPE_DATA, NULL, NULL, 0) ||
        !NvAddPlaced(File, NV_TYPE_DATA, "$Bad", NV_HOLE, Volume->ClusterCount,
                     Volume->ClusterCount * NV_FORMAT_CLUSTER, 0))
    {
        return STATUS_NO_MEMORY;
    }
    Status = NvFinishSystemFile(File, Format->Root, "$BadClus", NV_SPACE_BOTH);
    if (!NT_SUCCESS(Status))
        return Status;

    for (i = 0; i < NV_UPCASE_CHARS; i++)
        NvPut(Base + UpCase * NV_FORMAT_CLUSTER + i * 2, 2, Volume->UpCase[i]);
    File = NvStartSystemFile(Format, NV_RECORD_UPCASE, 0, Format->ReadOnlyId);
    if (!NvAddPlaced(File, NV_TYPE_DATA, NULL, UpCase, UpCaseClusters, NV_UPCASE_CHARS * 2, NV_UPCASE_CHARS * 2))
        return STATUS_NO_MEMORY;
    Status = NvFinishSystemFile(File, Format->Root, "$UpCase", NV_SPACE_BOTH);
    if (!NT_SUCCESS(Status))
        return Status;

    for (i = NV_RECORD_EXTEND + 1; i < NV_RECORD_SPARE; i++)
    {
        File = NvStartSystemFile(Format, i, 0, Format->WritableId);
        if (!File || !NvAddAttr(File, NV_TYPE_DATA, NULL, NULL, 0))
            return STATUS_NO_MEMORY;
        Status = NvStoreFile(File);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    Format->Extend = NvStartSystemFile(Format, NV_RECORD_EXTEND, NV_FILE_DIRECTORY, Format->WritableId);
    if (!Format->Extend || !NT_SUCCESS(NvTreeCreate(Format->Extend, "$I30", NV_TYPE_NAME, 1)))
        return STATUS_NO_MEMORY;
    Status = NvFinishSystemFile(Format->Extend, Format->Root, "$Extend", NV_SPACE_BOTH);
    if (NT_SUCCESS(Status))
        Status = NvMakeQuota(Format);
    if (NT_SUCCESS(Status))
        Status = NvMakeViewFile(Format, NV_RECORD_FIRST_USER + 1, "$ObjId", "$O");
    if (NT_SUCCESS(Status))
        Status = NvMakeViewFile(Format, NV_RECORD_FIRST_USER + 2, "$Reparse", "$R");

    /* Last, so that a volume that was given up halfway is no volume at all */
    if (NT_SUCCESS(Status))
        NvWriteBootSectors(Volume, Base, Size, HiddenSectors);
    return Status;
}

NTSTATUS
NtfsBlFormatMemory(
    _Out_writes_bytes_all_(Size) PVOID Memory,
    _In_ ULONGLONG Size,
    _In_ ULONG HiddenSectors,
    _In_ PCWSTR Label)
{
    PNV_FORMAT Format;
    PNV_VOLUME Volume;
    NTSTATUS Status;

    if (Size < NV_FORMAT_SMALLEST || Size % NV_FORMAT_CLUSTER != 0 || Size / NV_FORMAT_CLUSTER > MAXULONG)
        return STATUS_INVALID_PARAMETER;

    Format = NvAllocate(sizeof(*Format));
    Volume = NvAllocate(sizeof(*Volume));
    if (!Format || !Volume)
    {
        NvFree(Volume);
        NvFree(Format);
        return STATUS_NO_MEMORY;
    }

    Format->Volume = Volume;
    Volume->Device.Memory = Memory;
    Volume->Device.Length = Size;
    Volume->Device.BlockSize = NV_FORMAT_SECTOR;
    Volume->SectorSize = NV_FORMAT_SECTOR;
    Volume->ClusterSize = NV_FORMAT_CLUSTER;
    Volume->ClusterShift = 12;
    Volume->RecordSize = NV_FORMAT_RECORD;
    Volume->IndexSize = 4096;
    Volume->Stride = 512;
    Volume->ClusterCount = Size / NV_FORMAT_CLUSTER - 1;
    Volume->Failure = STATUS_SUCCESS;
    Volume->Time = NvReadClock();
    Volume->Window = NvAllocate(NV_WINDOW_BYTES);
    Volume->UpCase = NvAllocate(NV_UPCASE_CHARS * sizeof(WCHAR));

    if (Volume->Time == 0)
    {
        Status = STATUS_UNSUCCESSFUL;
    }
    else if (!Volume->Window || !Volume->UpCase)
    {
        Status = STATUS_NO_MEMORY;
    }
    else
    {
        NvFillUpCase(Volume->UpCase);
        Status = NvMakeVolume(Format, Memory, Size, HiddenSectors, Label);
    }

    /* The files belong to the list of open files, and the volume closes that */
    Volume->Bitmap = NULL;
    Volume->Mft = NULL;
    NvCloseVolume(Volume);
    NvFree(Format);
    return Status;
}
