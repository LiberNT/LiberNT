/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the tokens that the columns of the metadata tables return
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "image.h"

#pragma pack(push, 1)

static const struct
{
    char Empty[1];
    char Module[9];
    char Type[5];
    char Member[7];
    char Attribute[10];
    char Constructor[6];
    char Fill[2];
} Strings = {"", "<Module>", "Type", "Member", "Attribute", ".ctor"};

#define NAME(Member) FIELD_OFFSET(__typeof__(Strings), Member)

typedef struct
{
    TYPEREF_ROW References[1];
    TYPEDEF_ROW Types[3];
    FIELD_ROW Fields[2];
    METHOD_ROW Methods[3];
    MEMBERREF_ROW Members[1];
    CUSTOMATTRIBUTE_ROW Attributes[4];
    MAP_ROW EventMap[1];
    EVENT_ROW Events[2];
    MAP_ROW PropertyMap[1];
    PROPERTY_ROW Properties[2];
    METHODSEMANTICS_ROW Semantics[3];
} TOKEN_TABLES;

static const TOKEN_TABLES TokenTables =
{
    {
        {0, NAME(Attribute), 0},
    },
    {
        {0, NAME(Module), 0, 0, 1, 1},
        {0, NAME(Type), 0, 0, 1, 1},
        {0, NAME(Member), 0, 0, 2, 3},
    },
    {
        {0, NAME(Member), 1},
        {0, NAME(Member), 1},
    },
    {
        {0, 0, 0, NAME(Member), 1, 1},
        {0, 0, 0, NAME(Member), 1, 1},
        {0, 0, 0, NAME(Member), 1, 1},
    },
    {
        {1 << 3 | 1, NAME(Constructor), 1},
    },
    {
        {2 << 5 | 3, 1 << 3 | 3, 4},
        {2 << 5 | 8, 1 << 3 | 3, 6},
        {2 << 5 | 9, 1 << 3 | 3, 8},
        {2 << 5 | 10, 1 << 3 | 3, 10},
    },
    {
        {3, 1},
    },
    {
        {0, NAME(Member), 0},
        {0, NAME(Member), 0},
    },
    {
        {2, 1},
    },
    {
        {0, NAME(Member), 1},
        {0, NAME(Member), 1},
    },
    {
        {2, 2, 2 << 1 | 1},
        {1, 1, 2 << 1 | 1},
        {8, 3, 2 << 1},
    },
};

#pragma pack(pop)

static const BYTE Blobs[12] = {0, 2, 6, 8, 1, 't', 1, 's', 1, 'p', 1, 'e'};
static const BYTE Guids[16] = {1};

static void
FillTokenParts(METADATA_PARTS *Parts)
{
    Parts->Rows[TABLE_TYPEREF] = ARRAYSIZE(TokenTables.References);
    Parts->Rows[TABLE_TYPEDEF] = ARRAYSIZE(TokenTables.Types);
    Parts->Rows[TABLE_FIELD] = ARRAYSIZE(TokenTables.Fields);
    Parts->Rows[TABLE_METHOD] = ARRAYSIZE(TokenTables.Methods);
    Parts->Rows[TABLE_MEMBERREF] = ARRAYSIZE(TokenTables.Members);
    Parts->Rows[TABLE_CUSTOMATTRIBUTE] = ARRAYSIZE(TokenTables.Attributes);
    Parts->Rows[TABLE_EVENTMAP] = ARRAYSIZE(TokenTables.EventMap);
    Parts->Rows[TABLE_EVENT] = ARRAYSIZE(TokenTables.Events);
    Parts->Rows[TABLE_PROPERTYMAP] = ARRAYSIZE(TokenTables.PropertyMap);
    Parts->Rows[TABLE_PROPERTY] = ARRAYSIZE(TokenTables.Properties);
    Parts->Rows[TABLE_METHODSEMANTICS] = ARRAYSIZE(TokenTables.Semantics);
    Parts->Tables = &TokenTables;
    Parts->TablesSize = sizeof(TokenTables);
    Parts->Strings = &Strings;
    Parts->StringsSize = sizeof(Strings);
    Parts->Blobs = Blobs;
    Parts->BlobsSize = sizeof(Blobs);
    Parts->Guids = Guids;
    Parts->GuidsSize = sizeof(Guids);
}

static void
CheckColumn(IMetaDataTables *Tables, ULONG Table, ULONG Column, ULONG Row, ULONG Expected)
{
    ULONG Value = 0xdeadbeef;
    HRESULT Result;

    Result = IMetaDataTables_GetColumn(Tables, Table, Column, Row, &Value);
    ok(Result == S_OK, "Table 0x%lx column %lu row %lu: result 0x%08lx\n", Table, Column, Row, Result);
    ok(Value == Expected, "Table 0x%lx column %lu row %lu: 0x%08lx instead of 0x%08lx\n", Table, Column, Row, Value,
       Expected);
}

static void
CheckAttribute(IMetaDataImport *Import, mdToken Token, HRESULT Expected, BYTE Value)
{
    const BYTE *Data = NULL;
    ULONG Size = 0;
    HRESULT Result;

    Result = IMetaDataImport_GetCustomAttributeByName(Import, Token, L"Attribute", &Data, &Size);
    ok(Result == Expected, "Token 0x%08x: result 0x%08lx instead of 0x%08lx\n", Token, Result, Expected);
    if (Result == S_OK)
        ok(Size == 1 && *Data == Value, "Token 0x%08x: %lu bytes, first 0x%x\n", Token, Size, *Data);
}

static void
CheckMembers(IMetaDataImport *Import)
{
    mdToken Tokens[4], Getter = 0, Setter = 0, Adder = 0, Remover = 0, Parent = 0;
    HCORENUM Enum = NULL;
    ULONG Count = 0;
    HRESULT Result;

    Result = IMetaDataImport_EnumProperties(Import, &Enum, 0x02000002, Tokens, ARRAYSIZE(Tokens), &Count);
    ok(Result == S_OK, "Result 0x%08lx\n", Result);
    ok(Count == 2, "%lu properties\n", Count);
    if (Count == 2)
        ok(Tokens[0] == 0x17000001 && Tokens[1] == 0x17000002, "Properties 0x%08x and 0x%08x\n", Tokens[0], Tokens[1]);
    IMetaDataImport_CloseEnum(Import, Enum);

    Enum = NULL;
    Count = 0;
    Result = IMetaDataImport_EnumEvents(Import, &Enum, 0x02000003, Tokens, ARRAYSIZE(Tokens), &Count);
    ok(Result == S_OK, "Result 0x%08lx\n", Result);
    ok(Count == 2, "%lu events\n", Count);
    if (Count == 2)
        ok(Tokens[0] == 0x14000001 && Tokens[1] == 0x14000002, "Events 0x%08x and 0x%08x\n", Tokens[0], Tokens[1]);
    IMetaDataImport_CloseEnum(Import, Enum);

    Enum = NULL;
    Count = 0;
    Result = IMetaDataImport_EnumMethods(Import, &Enum, 0x02000002, Tokens, ARRAYSIZE(Tokens), &Count);
    ok(Result == S_OK, "Result 0x%08lx\n", Result);
    ok(Count == 2, "%lu methods\n", Count);
    IMetaDataImport_CloseEnum(Import, Enum);

    Result = IMetaDataImport_GetPropertyProps(Import, 0x17000002, &Parent, NULL, 0, NULL, NULL, NULL, NULL, NULL, NULL,
                                              NULL, &Setter, &Getter, NULL, 0, NULL);
    ok(Result == S_OK, "Result 0x%08lx\n", Result);
    ok(Parent == 0x02000002, "Property of 0x%08x\n", Parent);
    ok(Getter == 0x06000002, "Getter 0x%08x\n", Getter);
    ok(Setter == 0x06000001, "Setter 0x%08x\n", Setter);

    Result = IMetaDataImport_GetEventProps(Import, 0x14000002, &Parent, NULL, 0, NULL, NULL, NULL, &Adder, &Remover,
                                           NULL, NULL, 0, NULL);
    ok(Result == S_OK, "Result 0x%08lx\n", Result);
    ok(Parent == 0x02000003, "Event of 0x%08x\n", Parent);
    ok(Adder == 0x06000003, "Add method 0x%08x\n", Adder);
    ok(Remover == mdMethodDefNil, "Remove method 0x%08x\n", Remover);
}

START_TEST(ColumnTokens)
{
    METADATA_PARTS Parts = {{0}};
    IMetaDataTables *Tables;
    IMetaDataImport *Import;
    HRESULT Result;
    BYTE *Image;
    ULONG Size;

    FillTokenParts(&Parts);
    Image = BuildImage(&Parts, &Size);

    Result = OpenImage(Image, Size, &IID_IMetaDataTables, (void **)&Tables);
    ok(Result == S_OK, "Result 0x%08lx\n", Result);
    if (Result == S_OK)
    {
        /* Columns that index a single table */
        CheckColumn(Tables, TABLE_TYPEDEF, 4, 3, 0x04000002);
        CheckColumn(Tables, TABLE_TYPEDEF, 5, 3, 0x06000003);
        CheckColumn(Tables, TABLE_METHOD, 5, 1, 0x08000001);
        CheckColumn(Tables, TABLE_EVENTMAP, 0, 1, 0x02000003);
        CheckColumn(Tables, TABLE_EVENTMAP, 1, 1, 0x14000001);
        CheckColumn(Tables, TABLE_PROPERTYMAP, 0, 1, 0x02000002);
        CheckColumn(Tables, TABLE_PROPERTYMAP, 1, 1, 0x17000001);
        CheckColumn(Tables, TABLE_METHODSEMANTICS, 1, 1, 0x06000002);

        /* Columns that index one of several tables */
        CheckColumn(Tables, TABLE_CUSTOMATTRIBUTE, 0, 1, 0x02000002);
        CheckColumn(Tables, TABLE_CUSTOMATTRIBUTE, 0, 2, 0x0e000002);
        CheckColumn(Tables, TABLE_CUSTOMATTRIBUTE, 0, 3, 0x17000002);
        CheckColumn(Tables, TABLE_CUSTOMATTRIBUTE, 0, 4, 0x14000002);
        CheckColumn(Tables, TABLE_CUSTOMATTRIBUTE, 1, 1, 0x0a000001);
        CheckColumn(Tables, TABLE_METHODSEMANTICS, 2, 1, 0x17000002);

        /* Other columns are plain numbers */
        CheckColumn(Tables, TABLE_TYPEDEF, 1, 2, NAME(Type));
        CheckColumn(Tables, TABLE_METHODSEMANTICS, 0, 1, 2);

        Result = IMetaDataTables_QueryInterface(Tables, &IID_IMetaDataImport, (void **)&Import);
        ok(Result == S_OK, "Result 0x%08lx\n", Result);
        if (Result == S_OK)
        {
            CheckAttribute(Import, 0x02000002, S_OK, 't');
            CheckAttribute(Import, 0x17000002, S_OK, 'p');
            CheckAttribute(Import, 0x14000002, S_OK, 'e');
            CheckAttribute(Import, 0x17000001, S_FALSE, 0);
            CheckMembers(Import);
            IMetaDataImport_Release(Import);
        }
        IMetaDataTables_Release(Tables);
    }
    FreeImage(Image);
}
