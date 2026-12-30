/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Registry hives held in memory
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <bl.h>
#include "hive.h"

#define RG_SIGN2(a, b)       ((USHORT)((a) | ((b) << 8)))
#define RG_SIGN4(a, b, c, d) ((ULONG)RG_SIGN2(a, b) | ((ULONG)RG_SIGN2(c, d) << 16))

#define RG_BASE_SIGNATURE RG_SIGN4('r', 'e', 'g', 'f')
#define RG_BIN_SIGNATURE  RG_SIGN4('h', 'b', 'i', 'n')
#define RG_LOG_SIGNATURE  RG_SIGN4('H', 'v', 'L', 'E')

#define RG_KEY       RG_SIGN2('n', 'k')
#define RG_VALUE_TAG RG_SIGN2('v', 'k')
#define RG_SECURITY  RG_SIGN2('s', 'k')
#define RG_LEAF      RG_SIGN2('l', 'i')
#define RG_LEAF_HINT RG_SIGN2('l', 'f')
#define RG_LEAF_HASH RG_SIGN2('l', 'h')
#define RG_ROOT      RG_SIGN2('r', 'i')
#define RG_BIG       RG_SIGN2('d', 'b')

#define RG_BIN_HEADER    0x20
#define RG_BIN_UNIT      0x1000
#define RG_CELL_UNIT     8
#define RG_SMALL_DATA    0x80000000UL
#define RG_SEGMENT       16344
#define RG_BIG_MINOR     4
#define RG_NAME_IS_ASCII 0x20
#define RG_VALUE_ASCII   0x01
#define RG_MAX_DEPTH     512
#define RG_CHECKED_BYTES 0x1FC

#define RG_LOG_START  0x200
#define RG_LOG_UNIT   0x200
#define RG_LOG_HEADER 0x28
#define RG_LOG_SEED0  0x7A4E55C5UL
#define RG_LOG_SEED1  0x82EF4D88UL

typedef struct _RG_NK
{
    USHORT Signature;
    USHORT Flags;
    ULONG LastWrite[2];
    ULONG Access;
    ULONG Parent;
    ULONG KeyCount[2];
    ULONG KeyList[2];
    ULONG ValueCount;
    ULONG ValueList;
    ULONG Security;
    ULONG Class;
    ULONG Longest[5];
    USHORT NameLength;
    USHORT ClassLength;
    UCHAR Name[ANYSIZE_ARRAY];
} RG_NK, *PRG_NK;

typedef struct _RG_VK
{
    USHORT Signature;
    USHORT NameLength;
    ULONG DataLength;
    ULONG Data;
    ULONG Type;
    USHORT Flags;
    USHORT Spare;
    UCHAR Name[ANYSIZE_ARRAY];
} RG_VK, *PRG_VK;

typedef struct _RG_LIST
{
    USHORT Signature;
    USHORT Count;
    ULONG Item[ANYSIZE_ARRAY];
} RG_LIST, *PRG_LIST;

typedef struct _RG_SK
{
    USHORT Signature;
    USHORT Reserved;
    ULONG Next;
    ULONG Previous;
    ULONG References;
    ULONG Length;
    UCHAR Descriptor[ANYSIZE_ARRAY];
} RG_SK, *PRG_SK;

typedef struct _RG_LOG_ENTRY
{
    ULONG Signature;
    ULONG Size;
    ULONG Flags;
    ULONG Sequence;
    ULONG Length;
    ULONG Pages;
    ULONG DataHash[2];
    ULONG HeaderHash[2];
} RG_LOG_ENTRY, *PRG_LOG_ENTRY;

C_ASSERT(FIELD_OFFSET(RG_NK, Parent) == 0x10);
C_ASSERT(FIELD_OFFSET(RG_NK, KeyList) == 0x1C);
C_ASSERT(FIELD_OFFSET(RG_NK, ValueCount) == 0x24);
C_ASSERT(FIELD_OFFSET(RG_NK, Security) == 0x2C);
C_ASSERT(FIELD_OFFSET(RG_NK, NameLength) == 0x48);
C_ASSERT(FIELD_OFFSET(RG_NK, Name) == 0x4C);
C_ASSERT(FIELD_OFFSET(RG_VK, Type) == 0x0C);
C_ASSERT(FIELD_OFFSET(RG_VK, Name) == 0x14);
C_ASSERT(FIELD_OFFSET(RG_LIST, Item) == 0x04);
C_ASSERT(FIELD_OFFSET(RG_SK, References) == 0x0C);
C_ASSERT(FIELD_OFFSET(RG_SK, Descriptor) == 0x14);
C_ASSERT(sizeof(RG_LOG_ENTRY) == RG_LOG_HEADER);

typedef struct _RG_CHECK
{
    PRG_HIVE Hive;
    PULONG Unused;
} RG_CHECK, *PRG_CHECK;

typedef struct _RG_STEP
{
    ULONG Key;
    ULONG Next;
} RG_STEP, *PRG_STEP;

static
ULONG
RgCheckSum(
    _In_ const RG_BASE* Base)
{
    const ULONG* Word = (const ULONG*)Base;
    ULONG Sum = 0;
    ULONG i;

    for (i = 0; i < RG_CHECKED_BYTES / sizeof(ULONG); i++)
        Sum ^= Word[i];

    if (Sum == 0)
        return 1;
    return Sum == 0xFFFFFFFF ? 0xFFFFFFFE : Sum;
}

static
PVOID
RgCell(
    _In_ PRG_HIVE Hive,
    _In_ ULONG Cell,
    _In_ ULONG Needed,
    _Out_opt_ PULONG Room)
{
    LONG Size;

    if (Cell % RG_CELL_UNIT != 0 || Cell < RG_BIN_HEADER || Cell > Hive->Length - RG_CELL_UNIT)
        return NULL;

    Size = *(PLONG)(Hive->Bins + Cell);
    if (Size >= 0 || (ULONG)Size == RG_SMALL_DATA || (ULONG)-Size > Hive->Length - Cell)
        return NULL;
    if ((ULONG)-Size < sizeof(LONG) || Needed > (ULONG)-Size - sizeof(LONG))
        return NULL;

    if (Room)
        *Room = (ULONG)-Size - sizeof(LONG);
    return Hive->Bins + Cell + sizeof(LONG);
}

static
PRG_NK
RgKey(
    _In_ PRG_HIVE Hive,
    _In_ ULONG Key)
{
    ULONG Room;
    PRG_NK Node = RgCell(Hive, Key, FIELD_OFFSET(RG_NK, Name), &Room);

    if (!Node ||
        Node->Signature != RG_KEY ||
        Node->NameLength == 0 ||
        Node->NameLength > Room - FIELD_OFFSET(RG_NK, Name) ||
        (!(Node->Flags & RG_NAME_IS_ASCII) && Node->NameLength % sizeof(WCHAR) != 0))
    {
        return NULL;
    }

    return Node;
}

static
PRG_VK
RgValueRecord(
    _In_ PRG_HIVE Hive,
    _In_ ULONG Cell)
{
    ULONG Room;
    PRG_VK Value = RgCell(Hive, Cell, FIELD_OFFSET(RG_VK, Name), &Room);

    if (!Value ||
        Value->Signature != RG_VALUE_TAG ||
        Value->NameLength > Room - FIELD_OFFSET(RG_VK, Name) ||
        (!(Value->Flags & RG_VALUE_ASCII) && Value->NameLength % sizeof(WCHAR) != 0))
    {
        return NULL;
    }

    return Value;
}

static
ULONG
RgStride(
    _In_ USHORT Signature)
{
    if (Signature == RG_LEAF || Signature == RG_ROOT)
        return 1;
    return (Signature == RG_LEAF_HINT || Signature == RG_LEAF_HASH) ? 2 : 0;
}

static
PRG_LIST
RgList(
    _In_ PRG_HIVE Hive,
    _In_ ULONG Cell,
    _Out_ PULONG Stride)
{
    ULONG Room;
    PRG_LIST List = RgCell(Hive, Cell, FIELD_OFFSET(RG_LIST, Item), &Room);

    if (!List)
        return NULL;

    *Stride = RgStride(List->Signature);
    if (*Stride == 0 ||
        List->Count == 0 ||
        List->Count > (Room - FIELD_OFFSET(RG_LIST, Item)) / (*Stride * sizeof(ULONG)))
    {
        return NULL;
    }

    return List;
}

static
BOOLEAN
RgIsBig(
    _In_ PRG_HIVE Hive,
    _In_ ULONG DataLength)
{
    return Hive->Base->Minor >= RG_BIG_MINOR && !(DataLength & RG_SMALL_DATA) && DataLength > RG_SEGMENT;
}

static
WCHAR
RgUpper(
    _In_ WCHAR Char)
{
    if ((Char >= 'a' && Char <= 'z') || (Char >= 0xE0 && Char <= 0xFE && Char != 0xF7))
        return Char - 0x20;
    return Char;
}

static
BOOLEAN
RgNameIs(
    _In_reads_bytes_(Bytes) const UCHAR* Stored,
    _In_ ULONG Bytes,
    _In_ BOOLEAN Ascii,
    _In_ PCWSTR Name)
{
    ULONG Chars = Ascii ? Bytes : Bytes / sizeof(WCHAR);
    ULONG i;

    for (i = 0; i < Chars && Name[i] != UNICODE_NULL; i++)
    {
        if (RgUpper(Ascii ? Stored[i] : ((const WCHAR*)Stored)[i]) != RgUpper(Name[i]))
            return FALSE;
    }

    return i == Chars && Name[i] == UNICODE_NULL;
}

/* Every cell that starts inside a bin and is in use gets a bit; a reference takes the bit away */
static
BOOLEAN
RgMapCells(
    _In_ PRG_CHECK Check)
{
    PRG_HIVE Hive = Check->Hive;
    ULONG Bin, BinSize, Cell, Size;
    PULONG Header;
    LONG Raw;

    for (Bin = 0; Bin < Hive->Length; Bin += BinSize)
    {
        Header = (PULONG)(Hive->Bins + Bin);
        BinSize = Header[2];
        if (Header[0] != RG_BIN_SIGNATURE ||
            Header[1] != Bin ||
            BinSize == 0 ||
            BinSize % RG_BIN_UNIT != 0 ||
            BinSize > Hive->Length - Bin)
        {
            return FALSE;
        }

        for (Cell = Bin + RG_BIN_HEADER; Cell < Bin + BinSize; Cell += Size)
        {
            Raw = *(PLONG)(Hive->Bins + Cell);
            if (Raw == 0 || (ULONG)Raw == RG_SMALL_DATA)
                return FALSE;

            Size = Raw < 0 ? (ULONG)-Raw : (ULONG)Raw;
            if (Size % RG_CELL_UNIT != 0 || Size > Bin + BinSize - Cell)
                return FALSE;
            if (Raw < 0)
                Check->Unused[Cell / RG_CELL_UNIT / 32] |= 1UL << (Cell / RG_CELL_UNIT % 32);
        }
        ASSERT(Cell == Bin + BinSize);
    }

    ASSERT(Bin == Hive->Length);
    return TRUE;
}

static
BOOLEAN
RgTake(
    _In_ PRG_CHECK Check,
    _In_ ULONG Cell)
{
    ULONG Bit = Cell / RG_CELL_UNIT;

    if (Cell % RG_CELL_UNIT != 0 ||
        Cell >= Check->Hive->Length ||
        !(Check->Unused[Bit / 32] & (1UL << (Bit % 32))))
    {
        return FALSE;
    }

    Check->Unused[Bit / 32] &= ~(1UL << (Bit % 32));
    return TRUE;
}

static
BOOLEAN
RgCheckValue(
    _In_ PRG_CHECK Check,
    _In_ ULONG Cell)
{
    PRG_HIVE Hive = Check->Hive;
    PRG_VK Value;
    PRG_LIST Big;
    PULONG Segments;
    ULONG Length, Left, i;

    if (!RgTake(Check, Cell))
        return FALSE;
    Value = RgValueRecord(Hive, Cell);
    if (!Value)
        return FALSE;

    Length = Value->DataLength;
    if (Length & RG_SMALL_DATA)
        return (Length & ~RG_SMALL_DATA) <= sizeof(ULONG);
    if (Length == 0)
        return TRUE;
    if (!RgTake(Check, Value->Data))
        return FALSE;
    if (!RgIsBig(Hive, Length))
        return RgCell(Hive, Value->Data, Length, NULL) != NULL;

    Big = RgCell(Hive, Value->Data, FIELD_OFFSET(RG_LIST, Item) + sizeof(ULONG), NULL);
    if (!Big ||
        Big->Signature != RG_BIG ||
        Big->Count != (Length - 1) / RG_SEGMENT + 1 ||
        !RgTake(Check, Big->Item[0]))
    {
        return FALSE;
    }

    Segments = RgCell(Hive, Big->Item[0], Big->Count * sizeof(ULONG), NULL);
    if (!Segments)
        return FALSE;

    for (i = 0, Left = Length; i < Big->Count; i++, Left -= min(Left, RG_SEGMENT))
    {
        if (!RgTake(Check, Segments[i]) || !RgCell(Hive, Segments[i], min(Left, RG_SEGMENT), NULL))
            return FALSE;
    }

    ASSERT(Left == 0);
    return TRUE;
}

static
BOOLEAN
RgCheckKeyList(
    _In_ PRG_CHECK Check,
    _In_ ULONG Cell,
    _In_ ULONG Expected)
{
    PRG_LIST List, Leaf;
    ULONG Stride, LeafStride, Total, i;

    if (Expected == 0)
        return TRUE;
    if (!RgTake(Check, Cell))
        return FALSE;
    List = RgList(Check->Hive, Cell, &Stride);
    if (!List)
        return FALSE;
    if (List->Signature != RG_ROOT)
        return List->Count == Expected;

    for (i = 0, Total = 0; i < List->Count; i++)
    {
        if (!RgTake(Check, List->Item[i]))
            return FALSE;
        Leaf = RgList(Check->Hive, List->Item[i], &LeafStride);
        if (!Leaf || Leaf->Signature == RG_ROOT)
            return FALSE;
        Total += Leaf->Count;
    }

    return Total == Expected;
}

static
BOOLEAN
RgCheckKey(
    _In_ PRG_CHECK Check,
    _In_ ULONG Key,
    _In_ ULONG Parent)
{
    PRG_HIVE Hive = Check->Hive;
    PRG_NK Node;
    PULONG Values;
    ULONG i;

    if (!RgTake(Check, Key))
        return FALSE;
    Node = RgKey(Hive, Key);
    if (!Node || (Parent != RG_NONE && Node->Parent != Parent))
        return FALSE;

    /* Volatile keys live in the memory of the system that made them */
    Node->KeyCount[1] = 0;
    Node->KeyList[1] = RG_NONE;

    if (!RgCheckKeyList(Check, Node->KeyList[0], Node->KeyCount[0]))
        return FALSE;

    if (Node->ClassLength != 0 && Node->Class != RG_NONE &&
        (!RgTake(Check, Node->Class) || !RgCell(Hive, Node->Class, Node->ClassLength, NULL)))
    {
        return FALSE;
    }

    if (Node->ValueCount == 0)
        return TRUE;
    if (Node->ValueCount > Hive->Length / sizeof(ULONG) || !RgTake(Check, Node->ValueList))
        return FALSE;
    Values = RgCell(Hive, Node->ValueList, Node->ValueCount * sizeof(ULONG), NULL);
    if (!Values)
        return FALSE;

    for (i = 0; i < Node->ValueCount; i++)
    {
        if (!RgCheckValue(Check, Values[i]))
            return FALSE;
    }

    return TRUE;
}

static
BOOLEAN
RgCheckTree(
    _In_ PRG_CHECK Check,
    _Out_writes_(RG_MAX_DEPTH) PRG_STEP Path)
{
    PRG_HIVE Hive = Check->Hive;
    ULONG Depth = 1;
    ULONG Child;

    if (!RgCheckKey(Check, Hive->Base->RootCell, RG_NONE))
        return FALSE;
    Path[0].Key = Hive->Base->RootCell;
    Path[0].Next = 0;

    while (Depth != 0)
    {
        ASSERT(Depth <= RG_MAX_DEPTH);
        Child = RgKeyAt(Hive, Path[Depth - 1].Key, Path[Depth - 1].Next);
        if (Child == RG_NONE)
        {
            if (Path[Depth - 1].Next != RgKey(Hive, Path[Depth - 1].Key)->KeyCount[0])
                return FALSE;
            Depth--;
            continue;
        }

        Path[Depth - 1].Next++;
        if (Depth == RG_MAX_DEPTH || !RgCheckKey(Check, Child, Path[Depth - 1].Key))
            return FALSE;
        Path[Depth].Key = Child;
        Path[Depth].Next = 0;
        Depth++;
    }

    return TRUE;
}

BOOLEAN
RgOpen(
    _Out_ PRG_HIVE Hive,
    _Inout_updates_bytes_(Size) PVOID Image,
    _In_ ULONG Size)
{
    PRG_BASE Base = Image;
    RG_CHECK Check;
    PRG_STEP Path;
    PUCHAR Work;
    ULONG MapBytes;
    BOOLEAN Valid;

    RtlZeroMemory(Hive, sizeof(*Hive));

    if (Size < RG_BASE_SIZE + RG_BIN_UNIT ||
        Base->Signature != RG_BASE_SIGNATURE ||
        Base->CheckSum != RgCheckSum(Base) ||
        Base->Major != 1 ||
        Base->Type != 0 ||
        Base->Format != 1 ||
        Base->Length < RG_BIN_UNIT ||
        Base->Length % RG_BIN_UNIT != 0 ||
        Base->Length > Size - RG_BASE_SIZE ||
        Base->Length > RG_SMALL_DATA)
    {
        return FALSE;
    }

    Hive->Base = Base;
    Hive->Bins = (PUCHAR)Image + RG_BASE_SIZE;
    Hive->Length = Base->Length;

    MapBytes = Hive->Length / RG_CELL_UNIT / 8;
    ASSERT(MapBytes % sizeof(ULONG) == 0);
    Work = FwAllocate((SIZE_T)MapBytes + RG_MAX_DEPTH * sizeof(RG_STEP));
    if (!Work)
        return FALSE;

    RtlZeroMemory(Work, (SIZE_T)MapBytes);
    Check.Hive = Hive;
    Check.Unused = (PULONG)Work;
    Path = (PRG_STEP)(Work + (SIZE_T)MapBytes);
    Valid = RgMapCells(&Check) && RgCheckTree(&Check, Path);
    FwFree(Work);

    if (!Valid)
        RtlZeroMemory(Hive, sizeof(*Hive));
    return Valid;
}

ULONG
RgKeyAt(
    _In_ PRG_HIVE Hive,
    _In_ ULONG Key,
    _In_ ULONG Index)
{
    PRG_NK Node = RgKey(Hive, Key);
    PRG_LIST List, Leaf;
    ULONG Stride, i;

    if (!Node || Index >= Node->KeyCount[0])
        return RG_NONE;

    List = RgList(Hive, Node->KeyList[0], &Stride);
    if (!List)
        return RG_NONE;
    if (List->Signature != RG_ROOT)
        return Index < List->Count ? List->Item[Index * Stride] : RG_NONE;

    for (i = 0; i < List->Count; i++)
    {
        Leaf = RgList(Hive, List->Item[i], &Stride);
        if (!Leaf || Leaf->Signature == RG_ROOT)
            return RG_NONE;
        if (Index < Leaf->Count)
            return Leaf->Item[Index * Stride];
        Index -= Leaf->Count;
    }

    return RG_NONE;
}

ULONG
RgFindKey(
    _In_ PRG_HIVE Hive,
    _In_ ULONG Key,
    _In_ PCWSTR Name)
{
    PRG_NK Child;
    ULONG Cell, Index;

    if (Key == RG_NONE)
        return RG_NONE;

    for (Index = 0; (Cell = RgKeyAt(Hive, Key, Index)) != RG_NONE; Index++)
    {
        Child = RgKey(Hive, Cell);
        if (Child && RgNameIs(Child->Name, Child->NameLength, (Child->Flags & RG_NAME_IS_ASCII) != 0, Name))
            return Cell;
    }

    return RG_NONE;
}

ULONG
RgKeyName(
    _In_ PRG_HIVE Hive,
    _In_ ULONG Key,
    _Out_writes_z_(Chars) PWSTR Name,
    _In_ ULONG Chars)
{
    PRG_NK Node = RgKey(Hive, Key);
    BOOLEAN Ascii;
    ULONG Length, i;

    ASSERT(Chars != 0);
    Name[0] = UNICODE_NULL;
    if (!Node)
        return 0;

    Ascii = (Node->Flags & RG_NAME_IS_ASCII) != 0;
    Length = Ascii ? Node->NameLength : Node->NameLength / sizeof(WCHAR);
    if (Length >= Chars)
        return 0;

    for (i = 0; i < Length; i++)
        Name[i] = Ascii ? Node->Name[i] : ((PWCHAR)Node->Name)[i];
    Name[Length] = UNICODE_NULL;
    return Length;
}

BOOLEAN
RgFindValue(
    _In_ PRG_HIVE Hive,
    _In_ ULONG Key,
    _In_ PCWSTR Name,
    _Out_ PRG_VALUE Value)
{
    PRG_NK Node;
    PRG_VK Record;
    PULONG Values;
    ULONG i;

    RtlZeroMemory(Value, sizeof(*Value));
    if (Key == RG_NONE)
        return FALSE;

    Node = RgKey(Hive, Key);
    if (!Node || Node->ValueCount == 0 || Node->ValueCount > Hive->Length / sizeof(ULONG))
        return FALSE;
    Values = RgCell(Hive, Node->ValueList, Node->ValueCount * sizeof(ULONG), NULL);
    if (!Values)
        return FALSE;

    for (i = 0; i < Node->ValueCount; i++)
    {
        Record = RgValueRecord(Hive, Values[i]);
        if (!Record ||
            !RgNameIs(Record->Name, Record->NameLength, (Record->Flags & RG_VALUE_ASCII) != 0, Name))
        {
            continue;
        }

        Value->Type = Record->Type;
        if (Record->DataLength & RG_SMALL_DATA)
        {
            Value->Length = Record->DataLength & ~RG_SMALL_DATA;
            Value->Data = (PUCHAR)&Record->Data;
            return Value->Length <= sizeof(ULONG);
        }

        /* TODO: data kept in several segments is not returned */
        if (Record->DataLength == 0 || RgIsBig(Hive, Record->DataLength))
            return FALSE;
        Value->Length = Record->DataLength;
        Value->Data = RgCell(Hive, Record->Data, Record->DataLength, NULL);
        return Value->Data != NULL;
    }

    return FALSE;
}

static
VOID
RgRelease(
    _In_ PRG_HIVE Hive,
    _In_ ULONG Cell)
{
    PLONG Size = (PLONG)(Hive->Bins + Cell);

    ASSERT(Cell < Hive->Length);
    ASSERT(*Size < 0);
    *Size = -*Size;
}

BOOLEAN
RgDeleteKey(
    _In_ PRG_HIVE Hive,
    _In_ ULONG Parent,
    _In_ ULONG Key)
{
    PRG_NK Owner = RgKey(Hive, Parent);
    PRG_NK Node = RgKey(Hive, Key);
    PRG_SK Security = NULL;
    PRG_LIST List;
    PRG_VK Value;
    PULONG Values = NULL;
    ULONG Stride, Position, i;

    if (!Owner || !Node || Node->KeyCount[0] != 0 || Owner->KeyCount[0] == 0)
        return FALSE;

    /* TODO: a key listed through an index root (ri) cannot be deleted */
    List = RgList(Hive, Owner->KeyList[0], &Stride);
    if (!List || List->Signature == RG_ROOT || List->Count != Owner->KeyCount[0])
        return FALSE;
    for (Position = 0; Position < List->Count && List->Item[Position * Stride] != Key; Position++);
    if (Position == List->Count)
        return FALSE;

    if (Node->ValueCount != 0)
    {
        Values = RgCell(Hive, Node->ValueList, Node->ValueCount * sizeof(ULONG), NULL);
        if (!Values)
            return FALSE;
        for (i = 0; i < Node->ValueCount; i++)
        {
            Value = RgValueRecord(Hive, Values[i]);
            if (!Value || RgIsBig(Hive, Value->DataLength))
                return FALSE;
        }
    }

    if (Node->Security != RG_NONE)
    {
        Security = RgCell(Hive, Node->Security, FIELD_OFFSET(RG_SK, Descriptor), NULL);
        if (!Security || Security->Signature != RG_SECURITY || Security->References < 2)
            return FALSE;
    }

    RtlMoveMemory(&List->Item[Position * Stride],
                  &List->Item[(Position + 1) * Stride],
                  (List->Count - Position - 1) * Stride * sizeof(ULONG));
    List->Count--;
    Owner->KeyCount[0]--;
    ASSERT(List->Count == Owner->KeyCount[0]);
    if (List->Count == 0)
    {
        RgRelease(Hive, Owner->KeyList[0]);
        Owner->KeyList[0] = RG_NONE;
    }

    for (i = 0; i < Node->ValueCount; i++)
    {
        Value = RgValueRecord(Hive, Values[i]);
        if (Value->DataLength != 0 && !(Value->DataLength & RG_SMALL_DATA))
            RgRelease(Hive, Value->Data);
        RgRelease(Hive, Values[i]);
    }
    if (Values)
        RgRelease(Hive, Node->ValueList);
    if (Node->ClassLength != 0 && Node->Class != RG_NONE)
        RgRelease(Hive, Node->Class);
    if (Security)
        Security->References--;
    RgRelease(Hive, Key);
    return TRUE;
}

VOID
RgSeal(
    _In_ PRG_HIVE Hive)
{
    PRG_BASE Base = Hive->Base;

    ASSERT(Base != NULL);
    Base->Sequence1 = max(Base->Sequence1, Base->Sequence2) + 1;
    Base->Sequence2 = Base->Sequence1;
    Base->CheckSum = RgCheckSum(Base);
}

static
VOID
RgMix(
    _Inout_updates_(2) PULONG State,
    _In_ ULONG Word)
{
    State[0] += Word;
    State[1] ^= State[0];
    State[0] = _rotl(State[0], 20) + State[1];
    State[1] = _rotl(State[1], 9) ^ State[0];
    State[0] = _rotl(State[0], 27) + State[1];
    State[1] = _rotl(State[1], 19);
}

/* Marvin32, with the seed the registry uses for its logs */
static
BOOLEAN
RgHashIs(
    _In_reads_bytes_(Length) const UCHAR* Data,
    _In_ ULONG Length,
    _In_reads_(2) const ULONG* Expected)
{
    ULONG State[2] = {RG_LOG_SEED0, RG_LOG_SEED1};
    ULONG i;

    ASSERT(Length % sizeof(ULONG) == 0);
    for (i = 0; i < Length; i += sizeof(ULONG))
        RgMix(State, *(const ULONG*)(Data + i));
    RgMix(State, 0x80);
    RgMix(State, 0);
    return State[0] == Expected[0] && State[1] == Expected[1];
}

static
const RG_LOG_ENTRY*
RgLogEntry(
    _In_reads_bytes_(LogSize) const UCHAR* Log,
    _In_ ULONG LogSize,
    _In_ ULONG Offset)
{
    const RG_LOG_ENTRY* Entry;
    const ULONG* Page;
    ULONG Room, i;

    if (Offset > LogSize || LogSize - Offset < RG_LOG_HEADER)
        return NULL;

    Entry = (const RG_LOG_ENTRY*)(Log + Offset);
    if (Entry->Signature != RG_LOG_SIGNATURE ||
        Entry->Size < RG_LOG_HEADER ||
        Entry->Size % RG_LOG_UNIT != 0 ||
        Entry->Size > LogSize - Offset ||
        Entry->Length == 0 ||
        Entry->Length % RG_BIN_UNIT != 0 ||
        Entry->Length > RG_SMALL_DATA ||
        Entry->Pages > (Entry->Size - RG_LOG_HEADER) / (2 * sizeof(ULONG)) ||
        !RgHashIs((const UCHAR*)Entry, FIELD_OFFSET(RG_LOG_ENTRY, HeaderHash), Entry->HeaderHash) ||
        !RgHashIs((const UCHAR*)(Entry + 1), Entry->Size - RG_LOG_HEADER, Entry->DataHash))
    {
        return NULL;
    }

    Page = (const ULONG*)(Entry + 1);
    Room = Entry->Size - RG_LOG_HEADER - Entry->Pages * 2 * sizeof(ULONG);
    for (i = 0; i < Entry->Pages; i++, Page += 2)
    {
        if (Page[1] > Room || Page[0] > Entry->Length || Page[1] > Entry->Length - Page[0])
            return NULL;
        Room -= Page[1];
    }

    return Entry;
}

static
BOOLEAN
RgBaseIsSound(
    _In_ const RG_BASE* Base)
{
    return Base->Signature == RG_BASE_SIGNATURE && Base->CheckSum == RgCheckSum(Base);
}

/* The first entry that continues the hive; the ones after it follow without a gap in their numbers */
static
const RG_LOG_ENTRY*
RgFirstEntry(
    _In_ const RG_BASE* Base,
    _In_reads_bytes_(LogSize) const UCHAR* Log,
    _In_ ULONG LogSize,
    _Out_ PULONG Offset)
{
    const RG_LOG_ENTRY* Entry;
    const RG_BASE* LogBase = (const RG_BASE*)Log;

    if (LogSize < RG_LOG_START || !RgBaseIsSound(LogBase))
        return NULL;

    *Offset = RG_LOG_START;
    Entry = RgLogEntry(Log, LogSize, *Offset);
    while (Entry && RgBaseIsSound(Base) && Entry->Sequence < Base->Sequence2)
    {
        *Offset += Entry->Size;
        Entry = RgLogEntry(Log, LogSize, *Offset);
    }

    return Entry;
}

BOOLEAN
RgMeasureLog(
    _In_reads_bytes_(Size) const VOID* Image,
    _In_ ULONG Size,
    _In_reads_bytes_(LogSize) const VOID* Log,
    _In_ ULONG LogSize,
    _Out_ PULONG NewSize)
{
    const RG_LOG_ENTRY* Entry;
    ULONG Offset, Sequence;
    ULONG Length = 0;

    *NewSize = 0;
    if (Size < RG_BASE_SIZE)
        return FALSE;

    Entry = RgFirstEntry(Image, Log, LogSize, &Offset);
    if (!Entry)
        return FALSE;

    for (Sequence = Entry->Sequence; Entry && Entry->Sequence == Sequence; Sequence++)
    {
        Length = max(Length, Entry->Length);
        Offset += Entry->Size;
        Entry = RgLogEntry(Log, LogSize, Offset);
    }

    ASSERT(Length != 0);
    *NewSize = max(Size, RG_BASE_SIZE + Length);
    return TRUE;
}

BOOLEAN
RgReplayLog(
    _Inout_updates_bytes_(Size) PVOID Image,
    _In_ ULONG Size,
    _In_reads_bytes_(LogSize) const VOID* Log,
    _In_ ULONG LogSize)
{
    PRG_BASE Base = Image;
    PUCHAR Bins = (PUCHAR)Image + RG_BASE_SIZE;
    const RG_LOG_ENTRY* Entry;
    const ULONG* Page;
    const UCHAR* Data;
    ULONG Needed, Offset, Sequence, Length, i;

    if (!RgMeasureLog(Image, Size, Log, LogSize, &Needed) || Needed > Size)
        return FALSE;

    Entry = RgFirstEntry(Base, Log, LogSize, &Offset);
    ASSERT(Entry != NULL);
    if (!RgBaseIsSound(Base))
        RtlCopyMemory(Base, Log, RG_LOG_START);

    Length = 0;
    for (Sequence = Entry->Sequence; Entry && Entry->Sequence == Sequence; Sequence++)
    {
        Length = Entry->Length;
        Page = (const ULONG*)(Entry + 1);
        Data = (const UCHAR*)(Page + 2 * (SIZE_T)Entry->Pages);
        for (i = 0; i < Entry->Pages; i++, Page += 2)
        {
            ASSERT(Page[0] + Page[1] <= Size - RG_BASE_SIZE);
            RtlCopyMemory(Bins + Page[0], Data, Page[1]);
            Data += Page[1];
        }

        Offset += Entry->Size;
        Entry = RgLogEntry(Log, LogSize, Offset);
    }

    Base->Length = Length;
    Base->Type = 0;
    Base->Sequence1 = Sequence - 1;
    Base->Sequence2 = Sequence - 1;
    Base->CheckSum = RgCheckSum(Base);
    return TRUE;
}
