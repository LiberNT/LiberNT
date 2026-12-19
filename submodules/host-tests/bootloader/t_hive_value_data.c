/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     A hive value or subkey index that claims more than its cell holds fails validation and is never read past the cell
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <stdio.h>
#include <stdlib.h>

#include "cmlib.h"

C_ASSERT(PAGE_SIZE == sizeof(HBASE_BLOCK));

#ifndef REG_BINARY
#define REG_BINARY 3
#endif

#define BIN_SIZE   4096
#define DATA_BYTES 8

static UCHAR HiveImage[HBLOCK_SIZE + BIN_SIZE] __attribute__((aligned(16)));
static ULONG NextCell;
static int Failures;
static volatile unsigned Sink;

#define CHECK(Condition, ...) do { if (!(Condition)) { printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); Failures++; } } while (0)

PVOID NTAPI CmpAllocate(SIZE_T Size, BOOLEAN Paged, ULONG Tag) { (void)Paged; (void)Tag; return calloc(1, Size ? Size : 1); }
VOID NTAPI CmpFree(PVOID Ptr, ULONG Quota) { (void)Quota; free(Ptr); }
BOOLEAN CMAPI CmpFileFlush(PHHIVE Hive, ULONG FileType, PLARGE_INTEGER FileOffset, ULONG Length) { (void)Hive; (void)FileType; (void)FileOffset; (void)Length; return TRUE; }

static PUCHAR HiveData(void) { return HiveImage + HBLOCK_SIZE; }

static HCELL_INDEX AllocateCell(ULONG Size)
{
    ULONG Total = (Size + sizeof(HCELL) + 7) & ~7UL;
    HCELL_INDEX Cell = NextCell;

    ((PHCELL)(HiveData() + Cell))->Size = -(LONG)Total;
    NextCell += Total;
    return Cell;
}

static PVOID CellData(HCELL_INDEX Cell) { return HiveData() + Cell + sizeof(HCELL); }

static HCELL_INDEX Subkey(HCELL_INDEX Parent, char Name)
{
    HCELL_INDEX Cell = AllocateCell(FIELD_OFFSET(CM_KEY_NODE, Name) + 1);
    PCM_KEY_NODE Key = CellData(Cell);

    Key->Signature = CM_KEY_NODE_SIGNATURE;
    Key->Flags = KEY_COMP_NAME;
    Key->Parent = Parent;
    Key->SubKeyLists[Stable] = HCELL_NIL;
    Key->SubKeyLists[Volatile] = HCELL_NIL;
    Key->ValueList.List = HCELL_NIL;
    Key->Security = HCELL_NIL;
    Key->Class = HCELL_NIL;
    Key->NameLength = 1;
    ((PCHAR)Key->Name)[0] = Name;
    return Cell;
}

/*
 * Root key "R" with one REG_BINARY value "V" of DATA_BYTES bytes in a cell of its own, and subkeys "S" and "T" in an
 * index leaf whose cell holds exactly two entries. A free cell follows the leaf, sized so that its header reads as the
 * cell of a third subkey "U". Returns the value cell.
 */
static HCELL_INDEX BuildHive(USHORT Minor, USHORT LeafCount)
{
    PHBASE_BLOCK Base = (PHBASE_BLOCK)HiveImage;
    PHBIN Bin = (PHBIN)HiveData();
    HCELL_INDEX Root, List, ValueCell, Data;
    PCM_KEY_NODE Key;
    PCM_KEY_VALUE Value;

    memset(HiveImage, 0, sizeof(HiveImage));
    NextCell = sizeof(HBIN);

    Root = AllocateCell(FIELD_OFFSET(CM_KEY_NODE, Name) + 1);
    List = AllocateCell(sizeof(HCELL_INDEX));
    ValueCell = AllocateCell(FIELD_OFFSET(CM_KEY_VALUE, Name) + 1);
    Data = AllocateCell(DATA_BYTES);
    {
        HCELL_INDEX S = Subkey(Root, 'S'), T = Subkey(Root, 'T'), U = Subkey(Root, 'U');
        HCELL_INDEX Leaf = AllocateCell(FIELD_OFFSET(CM_KEY_INDEX, List) + 2 * sizeof(HCELL_INDEX));
        PCM_KEY_INDEX Index = CellData(Leaf);

        Index->Signature = CM_KEY_INDEX_LEAF;
        Index->Count = LeafCount;
        Index->List[0] = S;
        Index->List[1] = T;
        ((PHCELL)(HiveData() + NextCell))->Size = (LONG)U;
        NextCell += U;
        ((PCM_KEY_NODE)CellData(Root))->SubKeyCounts[Stable] = LeafCount;
        ((PCM_KEY_NODE)CellData(Root))->SubKeyLists[Stable] = Leaf;
    }
    ((PHCELL)(HiveData() + NextCell))->Size = (LONG)(BIN_SIZE - NextCell);

    Key = CellData(Root);
    Key->Signature = CM_KEY_NODE_SIGNATURE;
    Key->Flags = KEY_HIVE_ENTRY | KEY_NO_DELETE | KEY_COMP_NAME;
    Key->Parent = HCELL_NIL;
    Key->SubKeyLists[Volatile] = HCELL_NIL;
    Key->ValueList.Count = 1;
    Key->ValueList.List = List;
    Key->Security = HCELL_NIL;
    Key->Class = HCELL_NIL;
    Key->NameLength = 1;
    ((PCHAR)Key->Name)[0] = 'R';

    *(PHCELL_INDEX)CellData(List) = ValueCell;

    Value = CellData(ValueCell);
    Value->Signature = CM_KEY_VALUE_SIGNATURE;
    Value->NameLength = 1;
    Value->DataLength = DATA_BYTES;
    Value->Data = Data;
    Value->Type = REG_BINARY;
    Value->Flags = VALUE_COMP_NAME;
    ((PCHAR)Value->Name)[0] = 'V';
    memset(CellData(Data), 0x5A, DATA_BYTES);

    Bin->Signature = HV_HBIN_SIGNATURE;
    Bin->FileOffset = 0;
    Bin->Size = BIN_SIZE;

    Base->Signature = HV_HBLOCK_SIGNATURE;
    Base->Sequence1 = 1;
    Base->Sequence2 = 1;
    Base->Major = HSYS_MAJOR;
    Base->Minor = Minor;
    Base->Type = HFILE_TYPE_PRIMARY;
    Base->Format = HBASE_FORMAT_MEMORY;
    Base->RootCell = Root;
    Base->Length = BIN_SIZE;
    Base->Cluster = 1;
    return ValueCell;
}

static PCM_KEY_VALUE Value(HCELL_INDEX ValueCell) { return CellData(ValueCell); }

/* Validates the hive as the boot loader does; returns the value data it would then read, or NULL */
static PVOID OpenAndRead(CMHIVE* Hive, HCELL_INDEX ValueCell, PULONG Length, BOOLEAN* Valid)
{
    PHBASE_BLOCK Base = (PHBASE_BLOCK)HiveImage;

    Base->CheckSum = HvpHiveHeaderChecksum(Base);
    memset(Hive, 0, sizeof(*Hive));
    *Valid = FALSE;
    *Length = 0;
    if (!NT_SUCCESS(HvInitialize(&Hive->Hive, HINIT_FLAT, 0, HFILE_TYPE_PRIMARY, HiveImage,
                                 CmpAllocate, CmpFree, NULL, NULL, 1, NULL)))
    {
        return NULL;
    }

    *Valid = CM_CHECK_REGISTRY_SUCCESS(CmCheckRegistry(Hive, CM_CHECK_REGISTRY_BOOTLOADER_PURGE_VOLATILES |
                                                             CM_CHECK_REGISTRY_VALIDATE_HIVE));
    return *Valid ? CmpValueToData(&Hive->Hive, Value(ValueCell), Length) : NULL;
}

/* What a caller does with the data it got: reads all of it */
static unsigned Sum(const UCHAR* Data, ULONG Length)
{
    unsigned Total = 0;
    ULONG i;

    for (i = 0; i < Length; i++)
        Total += Data[i];
    return Total;
}

int main(void)
{
    CMHIVE Hive;
    HCELL_INDEX ValueCell;
    PUCHAR Data;
    ULONG Length;
    BOOLEAN Valid;

    ValueCell = BuildHive(HSYS_WHISTLER, 2);
    Data = OpenAndRead(&Hive, ValueCell, &Length, &Valid);
    CHECK(Valid && Data && Length == DATA_BYTES && Sum(Data, Length) == 0x5A * DATA_BYTES,
          "a well-formed value was not read (valid %d, length %u)", Valid, Length);

    /* An inline value holds at most 4 bytes */
    ValueCell = BuildHive(HSYS_WHISTLER, 2);
    Value(ValueCell)->DataLength = CM_KEY_VALUE_SPECIAL_SIZE | 0x8000;
    Data = OpenAndRead(&Hive, ValueCell, &Length, &Valid);
    CHECK(!Valid, "an inline value of %u bytes passed validation", Length);
    if (Data)
        Sink = Sum(Data, Length);

    /* A data cell of 8 bytes behind a value of 0x3000 */
    ValueCell = BuildHive(HSYS_WHISTLER, 2);
    Value(ValueCell)->DataLength = 0x3000;
    Data = OpenAndRead(&Hive, ValueCell, &Length, &Valid);
    CHECK(!Valid, "a value longer than its data cell passed validation");
    if (Data)
        Sink = Sum(Data, Length);

    /* A big value is stored as a list of segments; its data cell is not its data */
    ValueCell = BuildHive(HSYS_WHISTLER, 2);
    Value(ValueCell)->DataLength = CM_KEY_VALUE_BIG + 0x1000;
    Data = OpenAndRead(&Hive, ValueCell, &Length, &Valid);
    CHECK(!Data, "the data cell of a big value was returned as %u bytes of data", Length);
    if (Data)
        Sink = Sum(Data, Length);

    /* The index claims a third subkey; the entry for it would be read from the header of the cell after the index */
    ValueCell = BuildHive(HSYS_WHISTLER, 3);
    Data = OpenAndRead(&Hive, ValueCell, &Length, &Valid);
    CHECK(!Valid, "a subkey index with more entries than its cell holds passed validation");

    printf("hive value data: %d failure(s)\n", Failures);
    return Failures != 0;
}
