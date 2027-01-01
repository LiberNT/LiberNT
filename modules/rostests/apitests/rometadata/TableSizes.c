/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the size of columns that index another metadata table
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "image.h"

#pragma pack(push, 1)

typedef struct
{
    ULONG Flags;
    USHORT Name;
    USHORT Namespace;
    USHORT Extends;
    ULONG Fields;
    USHORT Methods;
} WIDE_TYPEDEF_ROW;

#pragma pack(pop)

static const char Strings[32] = "\0<Module>\0First\0Second\0Member";
static const BYTE Blobs[8] = {0, 2, 6, 8};
static const BYTE Guids[16] = {1};

#define NAME_MODULE 1
#define NAME_FIRST 10
#define NAME_SECOND 16
#define NAME_MEMBER 23

static void
CheckTable(IMetaDataTables *Tables, ULONG Table, ULONG RowSize, ULONG Rows)
{
    ULONG Size = 0, Count = 0, Columns, Key;
    const char *Name;
    HRESULT Result;

    Result = IMetaDataTables_GetTableInfo(Tables, Table, &Size, &Count, &Columns, &Key, &Name);
    ok(Result == S_OK, "Table 0x%lx: result 0x%08lx\n", Table, Result);
    ok(Size == RowSize, "Table 0x%lx: rows of %lu bytes instead of %lu\n", Table, Size, RowSize);
    ok(Count == Rows, "Table 0x%lx: %lu rows instead of %lu\n", Table, Count, Rows);
}

static void
CheckColumn(IMetaDataTables *Tables, ULONG Table, ULONG Column, ULONG Offset, ULONG Size)
{
    ULONG FoundOffset = 0, FoundSize = 0, Type;
    const char *Name;
    HRESULT Result;

    Result = IMetaDataTables_GetColumnInfo(Tables, Table, Column, &FoundOffset, &FoundSize, &Type, &Name);
    ok(Result == S_OK, "Table 0x%lx column %lu: result 0x%08lx\n", Table, Column, Result);
    ok(FoundOffset == Offset, "Table 0x%lx column %lu: offset %lu instead of %lu\n", Table, Column, FoundOffset, Offset);
    ok(FoundSize == Size, "Table 0x%lx column %lu: size %lu instead of %lu\n", Table, Column, FoundSize, Size);
}

static void
CheckType(IMetaDataImport *Import, mdTypeDef Type, const WCHAR *Expected)
{
    WCHAR Name[32] = L"";
    ULONG Length = 0;
    HRESULT Result;

    Result = IMetaDataImport_GetTypeDefProps(Import, Type, Name, ARRAYSIZE(Name), &Length, NULL, NULL);
    ok(Result == S_OK, "Type 0x%08x: result 0x%08lx\n", Type, Result);
    ok(!wcscmp(Name, Expected), "Type 0x%08x: %S instead of %S\n", Type, Name, Expected);
}

static void
TestSmallTableBesideFields(ULONG FieldCount, BOOL Wide)
{
    ULONG RowSize = Wide ? sizeof(WIDE_TYPEDEF_ROW) : sizeof(TYPEDEF_ROW);
    ULONG TableSize = 3 * RowSize + FieldCount * sizeof(FIELD_ROW);
    ULONG FirstField[3] = {1, 1, FieldCount}, NameIndex[3] = {NAME_MODULE, NAME_FIRST, NAME_SECOND};
    BYTE *Table = calloc(1, TableSize), *Image;
    METADATA_PARTS Parts = {{0}};
    IMetaDataTables *Tables;
    IMetaDataImport *Import;
    ULONG Index, Size, Value;
    FIELD_ROW *Fields;
    mdFieldDef Field;
    HRESULT Result;

    if (!Table)
    {
        skip("No memory\n");
        return;
    }
    for (Index = 0; Index < 3; Index++)
    {
        if (Wide)
        {
            WIDE_TYPEDEF_ROW *Row = (WIDE_TYPEDEF_ROW *)Table + Index;

            Row->Name = NameIndex[Index];
            Row->Fields = FirstField[Index];
            Row->Methods = 1;
        }
        else
        {
            TYPEDEF_ROW *Row = (TYPEDEF_ROW *)Table + Index;

            Row->Name = NameIndex[Index];
            Row->Fields = FirstField[Index];
            Row->Methods = 1;
        }
    }
    Fields = (FIELD_ROW *)(Table + 3 * RowSize);
    Fields[FieldCount - 1].Flags = fdPublic;
    Fields[FieldCount - 1].Name = NAME_MEMBER;
    Fields[FieldCount - 1].Signature = 1;

    Parts.Rows[TABLE_TYPEDEF] = 3;
    Parts.Rows[TABLE_FIELD] = FieldCount;
    Parts.Tables = Table;
    Parts.TablesSize = TableSize;
    Parts.Strings = Strings;
    Parts.StringsSize = sizeof(Strings);
    Parts.Blobs = Blobs;
    Parts.BlobsSize = sizeof(Blobs);
    Parts.Guids = Guids;
    Parts.GuidsSize = sizeof(Guids);
    Image = BuildImage(&Parts, &Size);
    free(Table);

    Result = OpenImage(Image, Size, &IID_IMetaDataTables, (void **)&Tables);
    ok(Result == S_OK, "%lu fields: result 0x%08lx\n", FieldCount, Result);
    if (Result == S_OK)
    {
        CheckTable(Tables, TABLE_TYPEDEF, RowSize, 3);
        CheckColumn(Tables, TABLE_TYPEDEF, 4, 10, Wide ? 4 : 2);
        CheckColumn(Tables, TABLE_TYPEDEF, 5, Wide ? 14 : 12, 2);
        CheckTable(Tables, TABLE_FIELD, sizeof(FIELD_ROW), FieldCount);

        Value = 0;
        Result = IMetaDataTables_GetColumn(Tables, TABLE_TYPEDEF, 1, 3, &Value);
        ok(Result == S_OK, "%lu fields: result 0x%08lx\n", FieldCount, Result);
        ok(Value == NAME_SECOND, "%lu fields: name %lu\n", FieldCount, Value);
        Value = 0;
        Result = IMetaDataTables_GetColumn(Tables, TABLE_FIELD, 1, FieldCount, &Value);
        ok(Result == S_OK, "%lu fields: result 0x%08lx\n", FieldCount, Result);
        ok(Value == NAME_MEMBER, "%lu fields: name %lu\n", FieldCount, Value);

        Result = IMetaDataTables_QueryInterface(Tables, &IID_IMetaDataImport, (void **)&Import);
        ok(Result == S_OK, "Result 0x%08lx\n", Result);
        if (Result == S_OK)
        {
            CheckType(Import, 0x02000002, L"First");
            CheckType(Import, 0x02000003, L"Second");
            Field = 0;
            Result = IMetaDataImport_FindField(Import, 0x02000003, L"Member", NULL, 0, &Field);
            ok(Result == S_OK, "%lu fields: result 0x%08lx\n", FieldCount, Result);
            ok(Field == (0x04000000 | FieldCount), "%lu fields: field 0x%08x\n", FieldCount, Field);
            IMetaDataImport_Release(Import);
        }
        IMetaDataTables_Release(Tables);
    }
    FreeImage(Image);
}

static void
TestLargeTableBesideNoParams(ULONG MethodCount)
{
    ULONG TableSize = MethodCount * sizeof(METHOD_ROW), Size, Value = 0;
    METHOD_ROW *Table = calloc(1, TableSize);
    METADATA_PARTS Parts = {{0}};
    IMetaDataTables *Tables;
    HRESULT Result;
    BYTE *Image;

    if (!Table)
    {
        skip("No memory\n");
        return;
    }
    Table[MethodCount - 1].Name = NAME_MEMBER;
    Parts.Rows[TABLE_METHOD] = MethodCount;
    Parts.Tables = Table;
    Parts.TablesSize = TableSize;
    Parts.Strings = Strings;
    Parts.StringsSize = sizeof(Strings);
    Parts.Blobs = Blobs;
    Parts.BlobsSize = sizeof(Blobs);
    Parts.Guids = Guids;
    Parts.GuidsSize = sizeof(Guids);
    Image = BuildImage(&Parts, &Size);
    free(Table);

    Result = OpenImage(Image, Size, &IID_IMetaDataTables, (void **)&Tables);
    ok(Result == S_OK, "%lu methods: result 0x%08lx\n", MethodCount, Result);
    if (Result == S_OK)
    {
        CheckTable(Tables, TABLE_METHOD, sizeof(METHOD_ROW), MethodCount);
        CheckColumn(Tables, TABLE_METHOD, 5, 12, 2);
        Result = IMetaDataTables_GetColumn(Tables, TABLE_METHOD, 3, MethodCount, &Value);
        ok(Result == S_OK, "%lu methods: result 0x%08lx\n", MethodCount, Result);
        ok(Value == NAME_MEMBER, "%lu methods: name %lu\n", MethodCount, Value);
        IMetaDataTables_Release(Tables);
    }
    FreeImage(Image);
}

START_TEST(TableSizes)
{
    TestSmallTableBesideFields(3, FALSE);
    TestSmallTableBesideFields(0xffff, FALSE);
    TestSmallTableBesideFields(0x10000, TRUE);
    TestLargeTableBesideNoParams(3);
    TestLargeTableBesideNoParams(0x10000);
}
