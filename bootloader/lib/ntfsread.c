/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Read access to NTFS volumes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <bl.h>
#include "ntfsread.h"

#define NR_BOOT_SIZE          512
#define NR_BOOT_OEM           0x03
#define NR_BOOT_SECTOR_SIZE   0x0B
#define NR_BOOT_CLUSTER_SIZE  0x0D
#define NR_BOOT_MFT           0x30
#define NR_BOOT_MIRROR        0x38
#define NR_BOOT_RECORD_SIZE   0x40
#define NR_BOOT_SIGNATURE     0x1FE

#define NR_BLOCK_USA_OFFSET   0x04
#define NR_BLOCK_USA_COUNT    0x06

#define NR_FILE_SEQUENCE      0x10
#define NR_FILE_ATTRIBUTES    0x14
#define NR_FILE_FLAGS         0x16
#define NR_FILE_BASE          0x20
#define NR_FILE_IN_USE        0x0001

#define NR_ATTR_TYPE          0x00
#define NR_ATTR_LENGTH        0x04
#define NR_ATTR_FORM          0x08
#define NR_ATTR_NAME_CHARS    0x09
#define NR_ATTR_NAME_OFFSET   0x0A
#define NR_ATTR_FLAGS         0x0C
#define NR_ATTR_INSTANCE      0x0E
#define NR_ATTR_VALUE_LENGTH  0x10
#define NR_ATTR_VALUE_OFFSET  0x14
#define NR_ATTR_LOWEST_VCN    0x10
#define NR_ATTR_HIGHEST_VCN   0x18
#define NR_ATTR_RUNS          0x20
#define NR_ATTR_DATA_SIZE     0x30
#define NR_ATTR_VALID_SIZE    0x38
#define NR_ATTR_MINIMUM       0x18
#define NR_ATTR_OPAQUE        0x40FF

#define NR_TYPE_LIST          0x20
#define NR_TYPE_DATA          0x80
#define NR_TYPE_INDEX_ROOT    0x90
#define NR_TYPE_INDEX_BLOCKS  0xA0
#define NR_TYPE_END           0xFFFFFFFF

#define NR_LIST_LENGTH        0x04
#define NR_LIST_NAME_CHARS    0x06
#define NR_LIST_NAME_OFFSET   0x07
#define NR_LIST_REFERENCE     0x10
#define NR_LIST_INSTANCE      0x18
#define NR_LIST_MINIMUM       0x1A
#define NR_LIST_LIMIT         0x40000

#define NR_ROOT_BLOCK_SIZE    0x08
#define NR_ROOT_BLOCK_UNITS   0x0C
#define NR_ROOT_NODE          0x10
#define NR_INDEX_VCN          0x10
#define NR_INDEX_NODE         0x18
#define NR_NODE_FIRST         0x00
#define NR_NODE_USED          0x04
#define NR_ENTRY_LENGTH       0x08
#define NR_ENTRY_KEY_LENGTH   0x0A
#define NR_ENTRY_FLAGS        0x0C
#define NR_ENTRY_KEY          0x10
#define NR_ENTRY_HAS_CHILD    0x0001
#define NR_ENTRY_LAST         0x0002
#define NR_KEY_NAME_CHARS     0x40
#define NR_KEY_NAME           0x42
#define NR_INDEX_DEPTH        32

#define NR_FIRST_SECTOR_SHIFT 9
#define NR_LAST_SECTOR_SHIFT  12
#define NR_LAST_CLUSTER_SHIFT 21
#define NR_LAST_BLOCK_SHIFT   16

#define NR_ROOT_DIRECTORY     5
#define NR_UPCASE_RECORD      10
#define NR_UPCASE_CHARS       0x10000
#define NR_UPCASE_SIZE        (NR_UPCASE_CHARS * sizeof(WCHAR))
#define NR_NUMBER(Reference)  ((Reference) & 0xFFFFFFFFFFFFULL)
#define NR_SEQUENCE(Reference) ((ULONG)((Reference) >> 48))
#define NR_HOLE               (~0ULL)
#define NR_ANY_INSTANCE       MAXULONG

typedef struct _NR_VIEW
{
    PUCHAR Base;
    ULONG Length;
    BOOLEAN Overrun;
} NR_VIEW, *PNR_VIEW;

typedef struct _NR_EXTENT
{
    ULONGLONG Vcn;
    ULONGLONG Count;
    ULONGLONG Lcn;
} NR_EXTENT, *PNR_EXTENT;

struct _NR_STREAM
{
    PNR_VOLUME Volume;
    ULONGLONG Size;
    ULONGLONG ValidSize;
    ULONGLONG Clusters;
    PUCHAR Resident;
    PNR_EXTENT Extents;
    ULONG ExtentCount;
    ULONG ExtentLimit;
    BOOLEAN Started;
};

struct _NR_VOLUME
{
    DK_DEVICE Device;
    ULONG References;
    ULONG SectorSize;
    ULONG ClusterShift;
    ULONG RecordSize;
    ULONGLONG ClusterCount;
    NR_STREAM Mft;
    PUCHAR UpCase;
    BOOLEAN UpCaseFailed;
};

typedef struct _NR_RECORD
{
    PNR_VOLUME Volume;
    ULONGLONG Number;
    NR_VIEW View;
} NR_RECORD, *PNR_RECORD;

typedef struct _NR_KEY
{
    PCWSTR Name;
    ULONG Length;
} NR_KEY, *PNR_KEY;

typedef enum _NR_SEARCH
{
    NrSearchMissing,
    NrSearchFound,
    NrSearchDescend
} NR_SEARCH;

static
ULONGLONG
NrGet(
    _Inout_ PNR_VIEW View,
    _In_ ULONG Offset,
    _In_ ULONG Width)
{
    ULONGLONG Value = 0;

    ASSERT(Width <= sizeof(Value));

    if (Offset > View->Length || Width > View->Length - Offset)
    {
        View->Overrun = TRUE;
        return 0;
    }

    while (Width-- != 0)
        Value = (Value << 8) | View->Base[Offset + Width];

    return Value;
}

static
BOOLEAN
NrSlice(
    _In_ const NR_VIEW* View,
    _In_ ULONG Offset,
    _In_ ULONG Length,
    _Out_ PNR_VIEW Part)
{
    Part->Base = NULL;
    Part->Length = 0;
    Part->Overrun = FALSE;

    if (View->Overrun || Offset > View->Length || Length > View->Length - Offset)
        return FALSE;

    Part->Base = View->Base + Offset;
    Part->Length = Length;
    return TRUE;
}

static
BOOLEAN
NrShiftOf(
    _In_ ULONGLONG Value,
    _In_ ULONG First,
    _In_ ULONG Last,
    _Out_ PULONG Shift)
{
    for (*Shift = First; *Shift <= Last; (*Shift)++)
    {
        if (Value == 1ULL << *Shift)
            return TRUE;
    }

    return FALSE;
}

static
VOID
NrFree(
    _In_opt_ PVOID Memory)
{
    if (Memory)
        FwFree(Memory);
}

/* The last two bytes of every stride are kept in the update sequence array, and a torn write leaves them different */
static
BOOLEAN
NrUnprotect(
    _In_ PNR_VOLUME Volume,
    _In_ PNR_VIEW Block,
    _In_ PCSTR Signature)
{
    ULONG Table = (ULONG)NrGet(Block, NR_BLOCK_USA_OFFSET, 2);
    ULONG Strides = (ULONG)NrGet(Block, NR_BLOCK_USA_COUNT, 2);
    ULONG Stride, Shift, Tail, i;
    NR_VIEW Saved;

    if (Block->Overrun || !RtlEqualMemory(Block->Base, Signature, 4) || Strides < 2)
        return FALSE;

    Strides--;
    Stride = Block->Length / Strides;
    if (Stride * Strides != Block->Length ||
        Stride > Volume->SectorSize ||
        !NrShiftOf(Stride, NR_FIRST_SECTOR_SHIFT, NR_LAST_SECTOR_SHIFT, &Shift) ||
        !NrSlice(Block, Table, (Strides + 1) * 2, &Saved) ||
        Table + Saved.Length > Stride - 2)
    {
        return FALSE;
    }

    for (i = 1; i <= Strides; i++)
    {
        Tail = i * Stride - 2;
        if (!RtlEqualMemory(Block->Base + Tail, Saved.Base, 2))
            return FALSE;
        RtlCopyMemory(Block->Base + Tail, Saved.Base + i * 2, 2);
    }

    return TRUE;
}

static
BOOLEAN
NrNameMatches(
    _In_ PNR_VIEW View,
    _In_ ULONG Offset,
    _In_ ULONG Chars,
    _In_ PCSTR Name)
{
    ULONG i;

    for (i = 0; i < Chars; i++)
    {
        if (Name[i] == ANSI_NULL || NrGet(View, Offset + i * 2, 2) != (UCHAR)Name[i])
            return FALSE;
    }

    return Name[Chars] == ANSI_NULL && !View->Overrun;
}

static
BOOLEAN
NrFindAttribute(
    _In_ PNR_RECORD Record,
    _In_ ULONG Type,
    _In_ PCSTR Name,
    _In_ ULONG Instance,
    _Out_ PNR_VIEW Attribute)
{
    PNR_VIEW View = &Record->View;
    ULONG Offset, Found;

    for (Offset = (ULONG)NrGet(View, NR_FILE_ATTRIBUTES, 2);; Offset += Attribute->Length)
    {
        Found = (ULONG)NrGet(View, Offset + NR_ATTR_TYPE, 4);
        if (Found == NR_TYPE_END ||
            !NrSlice(View, Offset, (ULONG)NrGet(View, Offset + NR_ATTR_LENGTH, 4), Attribute) ||
            Attribute->Length < NR_ATTR_MINIMUM)
        {
            return FALSE;
        }

        if (Found == Type &&
            (Instance == NR_ANY_INSTANCE || Instance == NrGet(Attribute, NR_ATTR_INSTANCE, 2)) &&
            NrNameMatches(Attribute,
                          (ULONG)NrGet(Attribute, NR_ATTR_NAME_OFFSET, 2),
                          (ULONG)NrGet(Attribute, NR_ATTR_NAME_CHARS, 1),
                          Name))
        {
            return TRUE;
        }
    }
}

static
VOID
NrResetStream(
    _Inout_ PNR_STREAM Stream)
{
    NrFree(Stream->Resident);
    NrFree(Stream->Extents);
    RtlZeroMemory(Stream, sizeof(*Stream));
}

static
BOOLEAN
NrAppendExtent(
    _Inout_ PNR_STREAM Stream,
    _In_ ULONGLONG Lcn,
    _In_ ULONGLONG Count)
{
    PNR_EXTENT Last = Stream->ExtentCount != 0 ? &Stream->Extents[Stream->ExtentCount - 1] : NULL;
    PNR_EXTENT Larger;
    ULONG Limit;

    if (Count == 0 || Count > ((ULONGLONG)MAXLONGLONG >> Stream->Volume->ClusterShift) - Stream->Clusters)
        return FALSE;

    if (Last && (Lcn == NR_HOLE ? Last->Lcn == NR_HOLE : Last->Lcn != NR_HOLE && Last->Lcn + Last->Count == Lcn))
    {
        Last->Count += Count;
        Stream->Clusters += Count;
        return TRUE;
    }

    if (Stream->ExtentCount == Stream->ExtentLimit)
    {
        Limit = Stream->ExtentLimit != 0 ? Stream->ExtentLimit * 2 : 8;
        Larger = FwAllocate(Limit * sizeof(*Larger));
        if (!Larger)
            return FALSE;
        if (Stream->ExtentCount != 0)
            RtlCopyMemory(Larger, Stream->Extents, Stream->ExtentCount * sizeof(*Larger));
        NrFree(Stream->Extents);
        Stream->Extents = Larger;
        Stream->ExtentLimit = Limit;
    }

    ASSERT(Stream->ExtentCount < Stream->ExtentLimit);
    ASSERT(Stream->Extents != NULL);
    Last = &Stream->Extents[Stream->ExtentCount++];
    Last->Vcn = Stream->Clusters;
    Last->Count = Count;
    Last->Lcn = Lcn;
    Stream->Clusters += Count;
    return TRUE;
}

static
BOOLEAN
NrAppendRuns(
    _Inout_ PNR_STREAM Stream,
    _In_ PNR_VIEW Attribute)
{
    ULONGLONG ClusterCount = Stream->Volume->ClusterCount;
    ULONG Offset = (ULONG)NrGet(Attribute, NR_ATTR_RUNS, 2);
    ULONGLONG Lcn = 0, Count, Step;
    ULONG Widths, CountWidth, StepWidth;

    while ((Widths = (ULONG)NrGet(Attribute, Offset, 1)) != 0)
    {
        CountWidth = Widths & 0x0F;
        StepWidth = Widths >> 4;
        if (CountWidth > 8 || StepWidth > 8)
            return FALSE;

        Count = NrGet(Attribute, Offset + 1, CountWidth);
        Step = NrGet(Attribute, Offset + 1 + CountWidth, StepWidth);
        Offset += 1 + CountWidth + StepWidth;

        if (StepWidth != 0)
        {
            if (StepWidth < 8 && (Step >> (StepWidth * 8 - 1)) != 0)
                Step |= ~0ULL << (StepWidth * 8);
            Lcn += Step;
            if (Lcn >= ClusterCount || Count > ClusterCount - Lcn)
                return FALSE;
        }

        if (Attribute->Overrun || !NrAppendExtent(Stream, StepWidth != 0 ? Lcn : NR_HOLE, Count))
            return FALSE;
    }

    return !Attribute->Overrun;
}

static
BOOLEAN
NrAppendAttribute(
    _Inout_ PNR_STREAM Stream,
    _In_ PNR_VIEW Attribute)
{
    BOOLEAN First = !Stream->Started;
    NR_VIEW Value;

    /* TODO: compressed and encrypted streams are refused */
    if ((NrGet(Attribute, NR_ATTR_FLAGS, 2) & NR_ATTR_OPAQUE) != 0)
        return FALSE;

    Stream->Started = TRUE;

    if (NrGet(Attribute, NR_ATTR_FORM, 1) == 0)
    {
        if (!First ||
            !NrSlice(Attribute,
                     (ULONG)NrGet(Attribute, NR_ATTR_VALUE_OFFSET, 2),
                     (ULONG)NrGet(Attribute, NR_ATTR_VALUE_LENGTH, 4),
                     &Value))
        {
            return FALSE;
        }

        Stream->Resident = FwAllocate(Value.Length + 1);
        if (!Stream->Resident)
            return FALSE;
        RtlCopyMemory(Stream->Resident, Value.Base, Value.Length);
        Stream->Size = Value.Length;
        Stream->ValidSize = Value.Length;
        return TRUE;
    }

    if (First)
    {
        Stream->Size = NrGet(Attribute, NR_ATTR_DATA_SIZE, 8);
        Stream->ValidSize = min(Stream->Size, NrGet(Attribute, NR_ATTR_VALID_SIZE, 8));
    }

    return !Stream->Resident &&
           First == (NrGet(Attribute, NR_ATTR_LOWEST_VCN, 8) == 0) &&
           NrGet(Attribute, NR_ATTR_LOWEST_VCN, 8) == Stream->Clusters &&
           NrAppendRuns(Stream, Attribute) &&
           NrGet(Attribute, NR_ATTR_HIGHEST_VCN, 8) + 1 == Stream->Clusters;
}

static
BOOLEAN
NrStreamIsWhole(
    _In_ const NR_STREAM* Stream)
{
    return Stream->Started &&
           (Stream->Resident || Stream->Size <= Stream->Clusters << Stream->Volume->ClusterShift);
}

BOOLEAN
NrReadStream(
    _In_ PNR_STREAM Stream,
    _In_ ULONGLONG Offset,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length)
{
    PNR_VOLUME Volume = Stream->Volume;
    PUCHAR Output = Buffer;
    ULONG Low = 0, High = Stream->ExtentCount, Middle, Chunk;
    ULONGLONG Skip, Left;
    PNR_EXTENT Extent;

    if (Offset > Stream->Size || Length > Stream->Size - Offset)
        return FALSE;

    if (Stream->Resident)
    {
        RtlCopyMemory(Output, Stream->Resident + (ULONG)Offset, Length);
        return TRUE;
    }

    Left = Offset < Stream->ValidSize ? Stream->ValidSize - Offset : 0;
    if (Left < Length)
    {
        RtlZeroMemory(Output + (ULONG)Left, Length - (ULONG)Left);
        Length = (ULONG)Left;
    }

    while (Low < High)
    {
        Middle = Low + (High - Low) / 2;
        Extent = &Stream->Extents[Middle];
        if (Extent->Vcn + Extent->Count <= Offset >> Volume->ClusterShift)
            Low = Middle + 1;
        else
            High = Middle;
    }

    for (; Length != 0; Low++)
    {
        if (Low == Stream->ExtentCount)
            return FALSE;

        Extent = &Stream->Extents[Low];
        ASSERT(Offset >= Extent->Vcn << Volume->ClusterShift);
        Skip = Offset - (Extent->Vcn << Volume->ClusterShift);
        ASSERT(Skip < Extent->Count << Volume->ClusterShift);
        Chunk = (ULONG)min((ULONGLONG)Length, (Extent->Count << Volume->ClusterShift) - Skip);

        if (Extent->Lcn == NR_HOLE)
            RtlZeroMemory(Output, Chunk);
        else if (!DkRead(&Volume->Device, (Extent->Lcn << Volume->ClusterShift) + Skip, Chunk, Output))
            return FALSE;

        Output += Chunk;
        Offset += Chunk;
        Length -= Chunk;
    }

    return TRUE;
}

static
VOID
NrFreeRecord(
    _Inout_ PNR_RECORD Record)
{
    NrFree(Record->View.Base);
    RtlZeroMemory(Record, sizeof(*Record));
}

static
BOOLEAN
NrLoadRecord(
    _In_ PNR_VOLUME Volume,
    _In_ ULONGLONG Reference,
    _Out_ PNR_RECORD Record)
{
    ULONG Sequence = NR_SEQUENCE(Reference);

    RtlZeroMemory(Record, sizeof(*Record));
    Record->Volume = Volume;
    Record->Number = NR_NUMBER(Reference);
    Record->View.Length = Volume->RecordSize;
    Record->View.Base = FwAllocate(Volume->RecordSize);

    if (Record->View.Base &&
        Record->Number < Volume->Mft.Size / Volume->RecordSize &&
        NrReadStream(&Volume->Mft, Record->Number * Volume->RecordSize, Record->View.Base, Volume->RecordSize) &&
        NrUnprotect(Volume, &Record->View, "FILE") &&
        (NrGet(&Record->View, NR_FILE_FLAGS, 2) & NR_FILE_IN_USE) != 0 &&
        (Sequence == 0 || Sequence == NrGet(&Record->View, NR_FILE_SEQUENCE, 2)))
    {
        return TRUE;
    }

    NrFreeRecord(Record);
    return FALSE;
}

static
BOOLEAN
NrAppendListed(
    _In_ PNR_RECORD Record,
    _In_ PNR_VIEW Entry,
    _In_ ULONG Type,
    _In_ PCSTR Name,
    _Inout_ PNR_STREAM Stream)
{
    ULONGLONG Reference = NrGet(Entry, NR_LIST_REFERENCE, 8);
    ULONG Instance = (ULONG)NrGet(Entry, NR_LIST_INSTANCE, 2);
    NR_RECORD Extension;
    NR_VIEW Attribute;
    BOOLEAN Success;

    if (NR_NUMBER(Reference) == Record->Number)
    {
        return NrFindAttribute(Record, Type, Name, Instance, &Attribute) &&
               NrAppendAttribute(Stream, &Attribute);
    }

    if (!NrLoadRecord(Record->Volume, Reference, &Extension))
        return FALSE;

    Success = NR_NUMBER(NrGet(&Extension.View, NR_FILE_BASE, 8)) == Record->Number &&
              NrFindAttribute(&Extension, Type, Name, Instance, &Attribute) &&
              NrAppendAttribute(Stream, &Attribute);
    NrFreeRecord(&Extension);
    return Success;
}

static
BOOLEAN
NrAppendFromList(
    _In_ PNR_RECORD Record,
    _In_ PNR_VIEW ListAttribute,
    _In_ ULONG Type,
    _In_ PCSTR Name,
    _Inout_ PNR_STREAM Stream)
{
    NR_VIEW List = {0}, Entry;
    NR_STREAM Source = {0};
    BOOLEAN Success = FALSE;
    ULONG Offset;

    Source.Volume = Record->Volume;
    if (!NrAppendAttribute(&Source, ListAttribute) || !NrStreamIsWhole(&Source) || Source.Size > NR_LIST_LIMIT)
        goto Cleanup;

    List.Length = (ULONG)Source.Size;
    List.Base = FwAllocate(List.Length + 1);
    if (!List.Base || !NrReadStream(&Source, 0, List.Base, List.Length))
        goto Cleanup;

    for (Offset = 0; Offset < List.Length; Offset += Entry.Length)
    {
        if (!NrSlice(&List, Offset, (ULONG)NrGet(&List, Offset + NR_LIST_LENGTH, 2), &Entry) ||
            Entry.Length < NR_LIST_MINIMUM)
        {
            goto Cleanup;
        }

        if (NrGet(&Entry, NR_ATTR_TYPE, 4) == Type &&
            NrNameMatches(&Entry,
                          (ULONG)NrGet(&Entry, NR_LIST_NAME_OFFSET, 1),
                          (ULONG)NrGet(&Entry, NR_LIST_NAME_CHARS, 1),
                          Name) &&
            !NrAppendListed(Record, &Entry, Type, Name, Stream))
        {
            goto Cleanup;
        }
    }

    Success = TRUE;

Cleanup:
    NrFree(List.Base);
    NrResetStream(&Source);
    return Success;
}

/* The MFT describes itself: its later parts are read through the parts already appended to the same stream */
static
BOOLEAN
NrBuildStream(
    _In_ PNR_RECORD Record,
    _In_ ULONG Type,
    _In_ PCSTR Name,
    _Inout_ PNR_STREAM Stream)
{
    NR_VIEW Attribute;
    BOOLEAN Success;

    RtlZeroMemory(Stream, sizeof(*Stream));
    Stream->Volume = Record->Volume;

    if (NrFindAttribute(Record, NR_TYPE_LIST, "", NR_ANY_INSTANCE, &Attribute))
        Success = NrAppendFromList(Record, &Attribute, Type, Name, Stream);
    else
        Success = NrFindAttribute(Record, Type, Name, NR_ANY_INSTANCE, &Attribute) &&
                  NrAppendAttribute(Stream, &Attribute);

    if (Success && NrStreamIsWhole(Stream))
        return TRUE;

    NrResetStream(Stream);
    return FALSE;
}

static
BOOLEAN
NrLoadUpCase(
    _Inout_ PNR_VOLUME Volume);

static
ULONG
NrFoldChar(
    _In_ PNR_VOLUME Volume,
    _In_ ULONG Char)
{
    if (Char < 0x80)
        return Char >= 'a' && Char <= 'z' ? Char - ('a' - 'A') : Char;

    if (!Volume->UpCase && !Volume->UpCaseFailed && !NrLoadUpCase(Volume))
        Volume->UpCaseFailed = TRUE;

    if (!Volume->UpCase)
        return Char;

    return (ULONG)Volume->UpCase[Char * sizeof(WCHAR)] |
           ((ULONG)Volume->UpCase[Char * sizeof(WCHAR) + 1] << 8);
}

static
LONG
NrCompareKey(
    _In_ PNR_VOLUME Volume,
    _In_ const NR_KEY* Key,
    _In_ PNR_VIEW Name)
{
    ULONG Chars = (ULONG)NrGet(Name, NR_KEY_NAME_CHARS, 1);
    ULONG Left, Right, i;

    for (i = 0; i < Key->Length && i < Chars; i++)
    {
        Left = NrFoldChar(Volume, Key->Name[i]);
        Right = NrFoldChar(Volume, (ULONG)NrGet(Name, NR_KEY_NAME + i * 2, 2));
        if (Left != Right)
            return Left < Right ? -1 : 1;
    }

    return (LONG)Key->Length - (LONG)Chars;
}

static
NR_SEARCH
NrSearchNode(
    _In_ PNR_VOLUME Volume,
    _In_ PNR_VIEW Block,
    _In_ ULONG NodeOffset,
    _In_ const NR_KEY* Key,
    _Out_ PULONGLONG Result)
{
    NR_VIEW Node, Entry, Name;
    ULONG Offset, Flags;
    LONG Order;

    *Result = 0;
    if (!NrSlice(Block, NodeOffset, (ULONG)NrGet(Block, NodeOffset + NR_NODE_USED, 4), &Node))
        return NrSearchMissing;

    for (Offset = (ULONG)NrGet(&Node, NR_NODE_FIRST, 4);; Offset += Entry.Length)
    {
        if (!NrSlice(&Node, Offset, (ULONG)NrGet(&Node, Offset + NR_ENTRY_LENGTH, 2), &Entry) ||
            Entry.Length < NR_ENTRY_KEY)
        {
            return NrSearchMissing;
        }

        Flags = (ULONG)NrGet(&Entry, NR_ENTRY_FLAGS, 2);
        Order = -1;
        if ((Flags & NR_ENTRY_LAST) == 0)
        {
            if (!NrSlice(&Entry, NR_ENTRY_KEY, (ULONG)NrGet(&Entry, NR_ENTRY_KEY_LENGTH, 2), &Name))
                return NrSearchMissing;
            Order = NrCompareKey(Volume, Key, &Name);
            if (Name.Overrun || Volume->UpCaseFailed)
                return NrSearchMissing;
        }

        if (Order == 0)
        {
            *Result = NrGet(&Entry, 0, 8);
            return NrSearchFound;
        }

        if (Order < 0)
        {
            if ((Flags & NR_ENTRY_HAS_CHILD) == 0 || Entry.Length < NR_ENTRY_KEY + 8)
                return NrSearchMissing;
            *Result = NrGet(&Entry, Entry.Length - 8, 8);
            return NrSearchDescend;
        }
    }
}

static
BOOLEAN
NrFindChild(
    _In_ PNR_RECORD Directory,
    _In_ const NR_KEY* Key,
    _Out_ PULONGLONG Reference)
{
    NR_STREAM Root, Blocks = {0};
    NR_VIEW View = {0}, Block = {0};
    NR_SEARCH Search = NrSearchMissing;
    ULONG BlockSize, Units, Unit, Shift, Depth;

    *Reference = 0;
    Directory->Volume->UpCaseFailed = FALSE;
    if (!NrBuildStream(Directory, NR_TYPE_INDEX_ROOT, "$I30", &Root))
        return FALSE;
    if (!Root.Resident)
        goto Cleanup;

    View.Base = Root.Resident;
    View.Length = (ULONG)Root.Size;
    BlockSize = (ULONG)NrGet(&View, NR_ROOT_BLOCK_SIZE, 4);
    Units = (ULONG)NrGet(&View, NR_ROOT_BLOCK_UNITS, 1);
    Search = NrSearchNode(Directory->Volume, &View, NR_ROOT_NODE, Key, Reference);

    if (Search != NrSearchDescend ||
        Units == 0 ||
        !NrShiftOf(BlockSize, NR_FIRST_SECTOR_SHIFT, NR_LAST_BLOCK_SHIFT, &Shift) ||
        !NrBuildStream(Directory, NR_TYPE_INDEX_BLOCKS, "$I30", &Blocks))
    {
        goto Cleanup;
    }

    Unit = BlockSize / Units;
    Block.Length = BlockSize;
    Block.Base = FwAllocate(BlockSize);

    for (Depth = 0; Search == NrSearchDescend && Depth < NR_INDEX_DEPTH; Depth++)
    {
        if (!Block.Base ||
            Unit == 0 ||
            *Reference > Blocks.Size / Unit ||
            !NrReadStream(&Blocks, *Reference * Unit, Block.Base, BlockSize) ||
            !NrUnprotect(Directory->Volume, &Block, "INDX") ||
            NrGet(&Block, NR_INDEX_VCN, 8) != *Reference)
        {
            break;
        }

        Search = NrSearchNode(Directory->Volume, &Block, NR_INDEX_NODE, Key, Reference);
    }

Cleanup:
    NrFree(Block.Base);
    NrResetStream(&Blocks);
    NrResetStream(&Root);
    return Search == NrSearchFound;
}

static
BOOLEAN
NrWalkPath(
    _In_ PNR_VOLUME Volume,
    _In_ PCWSTR Path,
    _Out_ PNR_RECORD Record)
{
    ULONGLONG Reference = NR_ROOT_DIRECTORY;
    BOOLEAN Found;
    NR_KEY Key;

    for (;;)
    {
        if (!NrLoadRecord(Volume, Reference, Record))
            return FALSE;

        while (*Path == L'\\' || *Path == L'/')
            Path++;
        if (*Path == UNICODE_NULL)
            return TRUE;

        Key.Name = Path;
        while (*Path != UNICODE_NULL && *Path != L'\\' && *Path != L'/')
            Path++;
        Key.Length = (ULONG)(Path - Key.Name);

        Found = NrFindChild(Record, &Key, &Reference);
        NrFreeRecord(Record);
        if (!Found)
            return FALSE;
    }
}

PNR_STREAM
NrOpenPathW(
    _In_ PNR_VOLUME Volume,
    _In_ PCWSTR Path,
    _Out_ PULONGLONG Size)
{
    PNR_STREAM Stream;
    NR_RECORD Record;
    BOOLEAN Success;

    *Size = 0;
    if (!NrWalkPath(Volume, Path, &Record))
        return NULL;

    Stream = FwAllocate(sizeof(*Stream));
    Success = Stream && NrBuildStream(&Record, NR_TYPE_DATA, "", Stream);
    NrFreeRecord(&Record);
    if (!Success)
    {
        NrFree(Stream);
        return NULL;
    }

    ASSERT(Volume->References != 0);
    Volume->References++;
    *Size = Stream->Size;
    return Stream;
}

PNR_STREAM
NrOpenPath(
    _In_ PNR_VOLUME Volume,
    _In_ PCSTR Path,
    _Out_ PULONGLONG Size)
{
    WCHAR WidePath[BM_PATH_CHARS];
    ULONG i;

    for (i = 0; Path[i] != ANSI_NULL; i++)
    {
        if (i >= RTL_NUMBER_OF(WidePath) - 1)
        {
            *Size = 0;
            return NULL;
        }
        WidePath[i] = (UCHAR)Path[i];
    }
    WidePath[i] = UNICODE_NULL;
    return NrOpenPathW(Volume, WidePath, Size);
}

VOID
NrCloseStream(
    _In_ PNR_STREAM Stream)
{
    PNR_VOLUME Volume = Stream->Volume;

    NrResetStream(Stream);
    NrFree(Stream);
    NrReleaseVolume(Volume);
}

static
PVOID
NrLoadStream(
    _In_ PNR_STREAM Stream,
    _Out_ PULONG Size)
{
    ULONGLONG Length = Stream->Size;
    PVOID Data = NULL;

    *Size = 0;
    if (Length != 0 && Length <= MAXULONG)
        Data = FwAllocatePages((SIZE_T)Length);

    if (Data && !NrReadStream(Stream, 0, Data, (ULONG)Length))
    {
        FwFreePages(Data, (SIZE_T)Length);
        Data = NULL;
    }

    if (Data)
        *Size = (ULONG)Length;

    NrCloseStream(Stream);
    return Data;
}

PVOID
NrLoadPath(
    _In_ PNR_VOLUME Volume,
    _In_ PCSTR Path,
    _Out_ PULONG Size)
{
    ULONGLONG Length;
    PNR_STREAM Stream;

    *Size = 0;
    Stream = NrOpenPath(Volume, Path, &Length);
    return Stream ? NrLoadStream(Stream, Size) : NULL;
}

PVOID
NrLoadPathW(
    _In_ PNR_VOLUME Volume,
    _In_ PCWSTR Path,
    _Out_ PULONG Size)
{
    PNR_STREAM Stream;
    ULONGLONG Length;

    *Size = 0;
    Stream = NrOpenPathW(Volume, Path, &Length);
    return Stream ? NrLoadStream(Stream, Size) : NULL;
}

static
BOOLEAN
NrReadGeometry(
    _Inout_ PNR_VOLUME Volume,
    _In_ PNR_VIEW Boot)
{
    ULONG SectorShift, SectorsShift, RecordShift;
    ULONG Sectors = (ULONG)NrGet(Boot, NR_BOOT_CLUSTER_SIZE, 1);
    ULONG Clusters = (ULONG)NrGet(Boot, NR_BOOT_RECORD_SIZE, 1);

    if (!RtlEqualMemory(Boot->Base + NR_BOOT_OEM, "NTFS    ", 8) ||
        NrGet(Boot, NR_BOOT_SIGNATURE, 2) != 0xAA55 ||
        !NrShiftOf(NrGet(Boot, NR_BOOT_SECTOR_SIZE, 2), NR_FIRST_SECTOR_SHIFT, NR_LAST_SECTOR_SHIFT, &SectorShift))
    {
        return FALSE;
    }

    /* Counts above 128 sectors and records smaller than a cluster are stored as negative powers of two */
    if (Sectors > 0x80)
        SectorsShift = 0x100 - Sectors;
    else if (!NrShiftOf(Sectors, 0, 7, &SectorsShift))
        return FALSE;

    Volume->SectorSize = 1UL << SectorShift;
    Volume->ClusterShift = SectorShift + SectorsShift;
    if (Volume->ClusterShift > NR_LAST_CLUSTER_SHIFT)
        return FALSE;

    if (Clusters > 0x80)
        RecordShift = 0x100 - Clusters;
    else if (NrShiftOf(Clusters, 0, 7, &RecordShift))
        RecordShift += Volume->ClusterShift;
    else
        return FALSE;

    if (RecordShift < NR_FIRST_SECTOR_SHIFT || RecordShift > NR_LAST_BLOCK_SHIFT)
        return FALSE;

    Volume->RecordSize = 1UL << RecordShift;
    Volume->ClusterCount = Volume->Device.Length >> Volume->ClusterShift;
    return TRUE;
}

static
BOOLEAN
NrLoadMft(
    _Inout_ PNR_VOLUME Volume,
    _In_ ULONGLONG Lcn)
{
    NR_RECORD Record = {0};
    BOOLEAN Success;

    if (Lcn >= Volume->ClusterCount)
        return FALSE;

    Record.Volume = Volume;
    Record.View.Length = Volume->RecordSize;
    Record.View.Base = FwAllocate(Volume->RecordSize);
    Success = Record.View.Base &&
              DkRead(&Volume->Device, Lcn << Volume->ClusterShift, Volume->RecordSize, Record.View.Base) &&
              NrUnprotect(Volume, &Record.View, "FILE") &&
              NrBuildStream(&Record, NR_TYPE_DATA, "", &Volume->Mft);
    NrFreeRecord(&Record);
    return Success;
}

static
BOOLEAN
NrLoadUpCase(
    _Inout_ PNR_VOLUME Volume)
{
    NR_RECORD Record = {0};
    NR_STREAM Stream = {0};
    BOOLEAN Success = FALSE;

    if (!NrLoadRecord(Volume, NR_UPCASE_RECORD, &Record) ||
        !NrBuildStream(&Record, NR_TYPE_DATA, "", &Stream) ||
        Stream.Size != NR_UPCASE_SIZE ||
        Stream.ValidSize != NR_UPCASE_SIZE)
    {
        goto Cleanup;
    }

    Volume->UpCase = FwAllocate(NR_UPCASE_SIZE);
    Success = Volume->UpCase && NrReadStream(&Stream, 0, Volume->UpCase, NR_UPCASE_SIZE);

Cleanup:
    NrResetStream(&Stream);
    NrFreeRecord(&Record);
    if (!Success)
    {
        NrFree(Volume->UpCase);
        Volume->UpCase = NULL;
    }
    return Success;
}

PNR_VOLUME
NrMountVolume(
    _In_ PDK_DEVICE Device)
{
    UCHAR BootSector[NR_BOOT_SIZE];
    NR_VIEW Boot = {BootSector, sizeof(BootSector), FALSE};
    PNR_VOLUME Volume;

    if (!DkRead(Device, 0, sizeof(BootSector), BootSector))
        return NULL;

    Volume = FwAllocate(sizeof(*Volume));
    if (!Volume)
        return NULL;

    RtlZeroMemory(Volume, sizeof(*Volume));
    Volume->Device = *Device;
    Volume->References = 1;

    if (NrReadGeometry(Volume, &Boot) &&
        (NrLoadMft(Volume, NrGet(&Boot, NR_BOOT_MFT, 8)) || NrLoadMft(Volume, NrGet(&Boot, NR_BOOT_MIRROR, 8))))
    {
        return Volume;
    }

    NrReleaseVolume(Volume);
    return NULL;
}

VOID
NrReleaseVolume(
    _In_ PNR_VOLUME Volume)
{
    ASSERT(Volume->References != 0);

    if (--Volume->References != 0)
        return;

    NrResetStream(&Volume->Mft);
    NrFree(Volume->UpCase);
    NrFree(Volume);
}
