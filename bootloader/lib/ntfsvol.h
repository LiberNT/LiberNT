/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Writable NTFS volumes: internal interface
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define NV_TYPE_STANDARD      0x10
#define NV_TYPE_LIST          0x20
#define NV_TYPE_NAME          0x30
#define NV_TYPE_OBJECT_ID     0x40
#define NV_TYPE_SECURITY      0x50
#define NV_TYPE_VOLUME_NAME   0x60
#define NV_TYPE_VOLUME_INFO   0x70
#define NV_TYPE_DATA          0x80
#define NV_TYPE_ROOT          0x90
#define NV_TYPE_BLOCKS        0xA0
#define NV_TYPE_BITMAP        0xB0
#define NV_TYPE_REPARSE       0xC0
#define NV_TYPE_EA            0xE0
#define NV_TYPE_LOGGED        0x100
#define NV_TYPE_END           0xFFFFFFFF

#define NV_FLAG_COMPRESSED    0x00FF
#define NV_FLAG_ENCRYPTED     0x4000
#define NV_FLAG_SPARSE        0x8000

#define NV_FILE_IN_USE        0x0001
#define NV_FILE_DIRECTORY     0x0002
#define NV_FILE_SYSTEM        0x0004
#define NV_FILE_VIEW          0x0008

#define NV_RECORD_MFT         0
#define NV_RECORD_MIRROR      1
#define NV_RECORD_LOG         2
#define NV_RECORD_VOLUME      3
#define NV_RECORD_ATTRDEF     4
#define NV_RECORD_ROOT        5
#define NV_RECORD_BITMAP      6
#define NV_RECORD_BOOT        7
#define NV_RECORD_BAD         8
#define NV_RECORD_SECURE      9
#define NV_RECORD_UPCASE      10
#define NV_RECORD_EXTEND      11
#define NV_RECORD_SPARE       16
#define NV_RECORD_FIRST_USER  24

#define NV_MIRROR_RECORDS     4
#define NV_FIRST_SECURITY_ID  0x100
#define NV_NAME_CHARS         255
#define NV_NAME_FIXED         0x42
#define NV_NAME_BYTES         (NV_NAME_FIXED + NV_NAME_CHARS * 2)
#define NV_UPCASE_CHARS       0x10000

#define NV_STANDARD_BYTES     72
#define NV_STANDARD_CREATED   0
#define NV_STANDARD_WRITTEN   8
#define NV_STANDARD_CHANGED   16
#define NV_STANDARD_ACCESSED  24
#define NV_STANDARD_FLAGS     32
#define NV_STANDARD_SECURITY  52

#define NV_NAME_PARENT        0
#define NV_NAME_TIMES         8
#define NV_NAME_ALLOCATED     40
#define NV_NAME_SIZE          48
#define NV_NAME_FLAGS         56
#define NV_NAME_TAG           60
#define NV_NAME_LENGTH        64
#define NV_NAME_SPACE         65

#define NV_SPACE_POSIX        0
#define NV_SPACE_LONG         1
#define NV_SPACE_SHORT        2
#define NV_SPACE_BOTH         3

#define NV_DUP_DIRECTORY      0x10000000
#define NV_DUP_VIEW           0x20000000

#define NV_HOLE               (~0ULL)
#define NV_NUMBER(Reference)  ((Reference) & 0xFFFFFFFFFFFFULL)
#define NV_REFERENCE(Number, Sequence) ((ULONGLONG)(Number) | ((ULONGLONG)(Sequence) << 48))
#define NV_WINDOW_BYTES       0x10000
#define NV_ALIGN(Value, Unit) (((Value) + (Unit) - 1) / (Unit) * (Unit))

typedef struct _NV_VOLUME NV_VOLUME, *PNV_VOLUME;
typedef struct _NV_FILE NV_FILE, *PNV_FILE;
typedef struct _NV_ATTR NV_ATTR, *PNV_ATTR;

typedef struct _NV_RUN
{
    ULONGLONG Lcn;
    ULONGLONG Count;
} NV_RUN, *PNV_RUN;

typedef struct _NV_RUNS
{
    PNV_RUN Run;
    ULONG Count;
    ULONG Limit;
    ULONGLONG Clusters;
} NV_RUNS, *PNV_RUNS;

/* One whole attribute, however many records its description is spread over on the disk */
struct _NV_ATTR
{
    PNV_ATTR Next;
    ULONG Type;
    ULONG Flags;
    ULONG NameChars;
    ULONG Instance;
    ULONGLONG Home;
    ULONGLONG LowestVcn;
    BOOLEAN Resident;
    BOOLEAN Indexed;
    UCHAR Unit;
    PUCHAR Value;
    ULONG ValueLength;
    NV_RUNS Runs;
    ULONGLONG DataSize;
    ULONGLONG ValidSize;
    WCHAR Name[1];
};

struct _NV_FILE
{
    PNV_FILE Next;
    PNV_VOLUME Volume;
    ULONG References;
    BOOLEAN Listed;
    ULONGLONG Number;
    ULONG Sequence;
    ULONG Links;
    ULONG Flags;
    ULONGLONG Lsn;
    PNV_ATTR Attributes;
    PULONGLONG Extensions;
    ULONG ExtensionCount;
    NV_RUNS ListRuns;
    PUCHAR Decoded;
    ULONG DecodedLength;
    ULONGLONG DecodedUnit;
    PUCHAR Backing;
    ULONGLONG BackingSize;
};

struct _NV_VOLUME
{
    DK_DEVICE Device;
    ULONG SectorSize;
    ULONG ClusterShift;
    ULONG ClusterSize;
    ULONG RecordSize;
    ULONG IndexSize;
    ULONG Stride;
    ULONGLONG ClusterCount;
    ULONGLONG MftLcn;
    ULONGLONG MirrorLcn;
    ULONGLONG Time;
    PNV_FILE Files;
    PNV_FILE Mft;
    PNV_ATTR MftData;
    PUCHAR MftBits;
    ULONG MftBitBytes;
    ULONG NextRecord;
    PNV_FILE Bitmap;
    PUCHAR Window;
    ULONGLONG WindowStart;
    ULONG WindowLength;
    ULONGLONG NextCluster;
    PWCHAR UpCase;
    NTSTATUS Failure;
    BOOLEAN Writable;
    BOOLEAN Written;
    USHORT Update;
    ULONGLONG InheritParent;
    ULONG InheritId[2];
    PVOID Backing;
};

typedef struct _NV_TREE NV_TREE, *PNV_TREE;

ULONGLONG
NvGet(
    _In_ const UCHAR* Source,
    _In_ ULONG Width);

VOID
NvPut(
    _Out_ PUCHAR Target,
    _In_ ULONG Width,
    _In_ ULONGLONG Value);

PVOID
NvAllocate(
    _In_ SIZE_T Size);

VOID
NvFree(
    _In_opt_ PVOID Memory);

BOOLEAN
NvShiftOf(
    _In_ ULONGLONG Value,
    _Out_ PULONG Shift);

VOID
NvProtect(
    _In_ PNV_VOLUME Volume,
    _Inout_ PUCHAR Block,
    _In_ ULONG Length);

BOOLEAN
NvUnprotect(
    _In_ PNV_VOLUME Volume,
    _Inout_ PUCHAR Block,
    _In_ ULONG Length,
    _In_ PCSTR Signature);

NTSTATUS
NvAppendRun(
    _Inout_ PNV_RUNS Runs,
    _In_ ULONGLONG Lcn,
    _In_ ULONGLONG Count);

VOID
NvClearRuns(
    _Inout_ PNV_RUNS Runs);

NTSTATUS
NvTransfer(
    _In_ PNV_VOLUME Volume,
    _In_ const NV_RUNS* Runs,
    _In_ ULONGLONG Offset,
    _Inout_ PUCHAR Buffer,
    _In_ ULONG Length,
    _In_ BOOLEAN Write);

NTSTATUS
NvZeroRange(
    _In_ PNV_VOLUME Volume,
    _In_ const NV_RUNS* Runs,
    _In_ ULONGLONG Offset,
    _In_ ULONGLONG Length);

NTSTATUS
NvClaimClusters(
    _In_ PNV_VOLUME Volume,
    _In_ ULONGLONG Count,
    _In_ ULONGLONG Hint,
    _Inout_ PNV_RUNS Runs);

NTSTATUS
NvMarkClusters(
    _In_ PNV_VOLUME Volume,
    _In_ ULONGLONG Lcn,
    _In_ ULONGLONG Count,
    _In_ BOOLEAN Used);

VOID
NvReleaseRuns(
    _In_ PNV_VOLUME Volume,
    _Inout_ PNV_RUNS Runs,
    _In_ ULONGLONG Keep);

NTSTATUS
NvCountFree(
    _In_ PNV_VOLUME Volume,
    _Out_ PULONGLONG Free);

NTSTATUS
NvWriteBlankRecords(
    _In_ PNV_VOLUME Volume,
    _In_ ULONGLONG First,
    _In_ ULONGLONG Count);

NTSTATUS
NvClaimRecord(
    _In_ PNV_VOLUME Volume,
    _In_ BOOLEAN ForMft,
    _Out_ PULONGLONG Reference);

NTSTATUS
NvReleaseRecord(
    _In_ PNV_VOLUME Volume,
    _In_ ULONGLONG Reference);

NTSTATUS
NvOpenFile(
    _In_ PNV_VOLUME Volume,
    _In_ ULONGLONG Reference,
    _Out_ PNV_FILE* File);

PNV_FILE
NvNewFile(
    _In_ PNV_VOLUME Volume,
    _In_ ULONGLONG Reference,
    _In_ ULONG Flags);

VOID
NvCloseFile(
    _In_opt_ PNV_FILE File);

VOID
NvForgetFile(
    _In_ PNV_FILE File);

NTSTATUS
NvStoreFile(
    _In_ PNV_FILE File);

BOOLEAN
NvFitsOneRecord(
    _In_ PNV_FILE File,
    _In_ ULONG Extra);

PNV_ATTR
NvFindAttr(
    _In_ PNV_FILE File,
    _In_ ULONG Type,
    _In_opt_ PCSTR Name);

PNV_ATTR
NvAddAttr(
    _In_ PNV_FILE File,
    _In_ ULONG Type,
    _In_opt_ PCSTR Name,
    _In_reads_bytes_opt_(Length) const VOID* Value,
    _In_ ULONG Length);

VOID
NvRemoveAttr(
    _In_ PNV_FILE File,
    _In_ PNV_ATTR Attr);

NTSTATUS
NvReadAttr(
    _In_ PNV_FILE File,
    _In_ PNV_ATTR Attr,
    _In_ ULONGLONG Offset,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length);

NTSTATUS
NvWriteAttr(
    _In_ PNV_FILE File,
    _In_ PNV_ATTR Attr,
    _In_ ULONGLONG Offset,
    _In_reads_bytes_(Length) const VOID* Buffer,
    _In_ ULONG Length);

NTSTATUS
NvSetValue(
    _In_ PNV_FILE File,
    _In_ PNV_ATTR Attr,
    _In_reads_bytes_(Length) const VOID* Value,
    _In_ ULONG Length);

NTSTATUS
NvOpenVolume(
    _In_ PDK_DEVICE Device,
    _Out_ PNV_VOLUME* Volume);

VOID
NvCloseVolume(
    _In_ PNV_VOLUME Volume);

NTSTATUS
NvBeginWrite(
    _In_ PNV_VOLUME Volume);

NTSTATUS
NvLoadMftBits(
    _In_ PNV_VOLUME Volume);

NTSTATUS
NvTreeOpen(
    _In_ PNV_FILE File,
    _In_ PCSTR Name,
    _Out_ PNV_TREE* Tree);

VOID
NvTreeClose(
    _In_opt_ PNV_TREE Tree);

/* The returned entry lives until the tree changes or closes; with Exact unset a name also matches in another case */
PUCHAR
NvTreeFind(
    _In_ PNV_TREE Tree,
    _In_ const UCHAR* Key,
    _In_ ULONG KeyLength,
    _In_ BOOLEAN Exact);

PUCHAR
NvTreeAtLeast(
    _In_ PNV_TREE Tree,
    _In_ const UCHAR* Key,
    _In_ ULONG KeyLength);

PUCHAR
NvTreeLast(
    _In_ PNV_TREE Tree);

NTSTATUS
NvTreeStatus(
    _In_ PNV_TREE Tree);

BOOLEAN
NvTreeIsEmpty(
    _In_ PNV_TREE Tree);

NTSTATUS
NvTreeInsert(
    _In_ PNV_TREE Tree,
    _In_ ULONGLONG Head,
    _In_reads_bytes_(KeyLength) const UCHAR* Key,
    _In_ ULONG KeyLength,
    _In_reads_bytes_opt_(DataLength) const UCHAR* Data,
    _In_ ULONG DataLength);

NTSTATUS
NvTreeRemove(
    _In_ PNV_TREE Tree,
    _In_ const UCHAR* Key,
    _In_ ULONG KeyLength);

VOID
NvTreeTouch(
    _In_ PNV_TREE Tree);

NTSTATUS
NvTreeCommit(
    _In_ PNV_TREE Tree);

NTSTATUS
NvTreeCreate(
    _In_ PNV_FILE File,
    _In_ PCSTR Name,
    _In_ ULONG KeyType,
    _In_ ULONG Rule);

NTSTATUS
NvReadCompressed(
    _In_ PNV_FILE File,
    _In_ PNV_ATTR Attr,
    _In_ ULONGLONG Offset,
    _Out_writes_bytes_(Length) PUCHAR Buffer,
    _In_ ULONG Length);

BOOLEAN
NvIsBacked(
    _In_ PNV_FILE File);

NTSTATUS
NvReadBacked(
    _In_ PNV_FILE File,
    _In_ ULONGLONG Offset,
    _Out_writes_bytes_(Length) PUCHAR Buffer,
    _In_ ULONG Length);

VOID
NvCloseBacking(
    _In_ PNV_VOLUME Volume);

NTSTATUS
NvInheritSecurity(
    _In_ PNV_VOLUME Volume,
    _In_ PNV_FILE Parent,
    _In_ BOOLEAN IsDirectory,
    _Out_ PULONG Id);

NTSTATUS
NvAddSecurity(
    _In_ PNV_VOLUME Volume,
    _In_reads_bytes_(Length) const UCHAR* Descriptor,
    _In_ ULONG Length,
    _Out_ PULONG Id);

ULONG
NvBuildSecurity(
    _Out_writes_bytes_(Limit) PUCHAR Target,
    _In_ ULONG Limit,
    _In_reads_bytes_(AceLength) const UCHAR* Aces,
    _In_ ULONG AceLength,
    _In_ ULONG AceCount,
    _In_ ULONG Control,
    _In_ BOOLEAN OwnedBySystem);

ULONG
NvPutAce(
    _Out_ PUCHAR Target,
    _In_ ULONG Flags,
    _In_ ULONG Access,
    _In_ ULONG Account);

#define NV_ACCOUNT_EVERYONE       0
#define NV_ACCOUNT_SYSTEM         1
#define NV_ACCOUNT_ADMINISTRATORS 2

/* Fills in the size, dates and flags that the folder entry of a file repeats */
VOID
NvDescribe(
    _In_ PNV_FILE File,
    _Inout_ PUCHAR Name);

VOID
NvFillUpCase(
    _Out_writes_(NV_UPCASE_CHARS) PWCHAR Table);

ULONGLONG
NvReadClock(VOID);

NTSTATUS
NvLookup(
    _In_ PNV_VOLUME Volume,
    _In_ PCSTR Path,
    _Out_ PNV_FILE* File);
