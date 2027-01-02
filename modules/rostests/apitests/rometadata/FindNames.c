/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the search for types, methods, fields and attributes by name
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "image.h"

#define LONG_LENGTH 200

static const USHORT Lengths[] = {5, 78, 79, 80, 81, LONG_LENGTH};

#pragma pack(push, 1)

typedef struct
{
    char Empty[1];
    char Module[9];
    char Names[ARRAYSIZE(Lengths)][LONG_LENGTH + 1];
} LONG_NAME_STRINGS;

typedef struct
{
    TYPEDEF_ROW Types[2];
    FIELD_ROW Fields[ARRAYSIZE(Lengths)];
    METHOD_ROW Methods[ARRAYSIZE(Lengths)];
} LONG_NAME_TABLES;

static const struct
{
    char Empty[1];
    char Module[9];
    char DotName[5];
    char Name[4];
    char Outer[6];
    char Inner[12];
    char Constructor[6];
    char Fill[5];
} DotStrings = {"", "<Module>", ".Foo", "Bar", "Outer", "Outer.Inner", ".ctor"};

typedef struct
{
    TYPEREF_ROW References[2];
    TYPEDEF_ROW Types[6];
    MEMBERREF_ROW Members[2];
    CUSTOMATTRIBUTE_ROW Attributes[2];
} DOT_TABLES;

typedef struct
{
    TYPEDEF_ROW Types[2];
    FIELD_ROW Fields[4];
    METHOD_ROW Methods[4];
} SCOPE_TABLES;

#pragma pack(pop)

#define DOT(Member) FIELD_OFFSET(__typeof__(DotStrings), Member)

static const BYTE Blobs[8] = {0, 2, 6, 8, 1, 'x', 1, 'y'};
static const BYTE Guids[16] = {1};

static void
FillParts(METADATA_PARTS *Parts, const void *Tables, ULONG TablesSize, const void *Strings, ULONG StringsSize)
{
    Parts->Tables = Tables;
    Parts->TablesSize = TablesSize;
    Parts->Strings = Strings;
    Parts->StringsSize = StringsSize;
    Parts->Blobs = Blobs;
    Parts->BlobsSize = sizeof(Blobs);
    Parts->Guids = Guids;
    Parts->GuidsSize = sizeof(Guids);
}

static void
TestLongNames(void)
{
    char Strings[(sizeof(LONG_NAME_STRINGS) + 3) & ~3] = "\0<Module>";
    LONG_NAME_TABLES Tables = {{{0}}};
    METADATA_PARTS Parts = {{0}};
    WCHAR Name[LONG_LENGTH + 2];
    IMetaDataImport *Import;
    ULONG Index, Letter, Size, Count;
    HCORENUM Enum;
    mdToken Token;
    HRESULT Result;
    BYTE *Image;

    for (Index = 0; Index < ARRAYSIZE(Lengths); Index++)
    {
        ULONG Offset = FIELD_OFFSET(LONG_NAME_STRINGS, Names) + Index * (LONG_LENGTH + 1);

        memset(Strings + Offset, 'n', Lengths[Index]);
        Strings[Offset + Lengths[Index] - 1] = 'z';
        Tables.Fields[Index].Flags = fdPublic;
        Tables.Fields[Index].Name = Offset;
        Tables.Fields[Index].Signature = 1;
        Tables.Methods[Index].Flags = mdPublic;
        Tables.Methods[Index].Name = Offset;
        Tables.Methods[Index].Signature = 1;
        Tables.Methods[Index].Params = 1;
    }
    for (Index = 0; Index < ARRAYSIZE(Tables.Types); Index++)
    {
        Tables.Types[Index].Name = 1;
        Tables.Types[Index].Fields = 1;
        Tables.Types[Index].Methods = 1;
    }
    Parts.Rows[TABLE_TYPEDEF] = ARRAYSIZE(Tables.Types);
    Parts.Rows[TABLE_FIELD] = ARRAYSIZE(Tables.Fields);
    Parts.Rows[TABLE_METHOD] = ARRAYSIZE(Tables.Methods);
    FillParts(&Parts, &Tables, sizeof(Tables), Strings, sizeof(Strings));
    Image = BuildImage(&Parts, &Size);

    Result = OpenImage(Image, Size, &IID_IMetaDataImport, (void **)&Import);
    ok(Result == S_OK, "Result 0x%08lx\n", Result);
    if (Result != S_OK)
    {
        FreeImage(Image);
        return;
    }
    for (Index = 0; Index < ARRAYSIZE(Lengths); Index++)
    {
        for (Letter = 0; Letter < Lengths[Index] - 1; Letter++)
            Name[Letter] = L'n';
        Name[Letter] = L'z';
        Name[Letter + 1] = UNICODE_NULL;

        Token = 0;
        Result = IMetaDataImport_FindMethod(Import, 0x02000002, Name, NULL, 0, &Token);
        ok(Result == S_OK, "Method of %u characters: result 0x%08lx\n", Lengths[Index], Result);
        ok(Token == 0x06000001 + Index, "Method of %u characters: token 0x%08x\n", Lengths[Index], Token);

        Token = 0;
        Result = IMetaDataImport_FindField(Import, 0x02000002, Name, NULL, 0, &Token);
        ok(Result == S_OK, "Field of %u characters: result 0x%08lx\n", Lengths[Index], Result);
        ok(Token == 0x04000001 + Index, "Field of %u characters: token 0x%08x\n", Lengths[Index], Token);

        Token = 0;
        Count = 0;
        Enum = NULL;
        Result = IMetaDataImport_EnumMethodsWithName(Import, &Enum, 0x02000002, Name, &Token, 1, &Count);
        ok(Result == S_OK, "Method of %u characters: result 0x%08lx\n", Lengths[Index], Result);
        ok(Count == 1, "Method of %u characters: %lu found\n", Lengths[Index], Count);
        ok(Token == 0x06000001 + Index, "Method of %u characters: token 0x%08x\n", Lengths[Index], Token);
        IMetaDataImport_CloseEnum(Import, Enum);

        Token = 0;
        Count = 0;
        Enum = NULL;
        Result = IMetaDataImport_EnumFieldsWithName(Import, &Enum, 0x02000002, Name, &Token, 1, &Count);
        ok(Result == S_OK, "Field of %u characters: result 0x%08lx\n", Lengths[Index], Result);
        ok(Count == 1, "Field of %u characters: %lu found\n", Lengths[Index], Count);
        ok(Token == 0x04000001 + Index, "Field of %u characters: token 0x%08x\n", Lengths[Index], Token);
        IMetaDataImport_CloseEnum(Import, Enum);

        /* The start of a name is not the name */
        Name[Letter] = UNICODE_NULL;
        Token = 0;
        Result = IMetaDataImport_FindMethod(Import, 0x02000002, Name, NULL, 0, &Token);
        ok(Result == CLDB_E_RECORD_NOTFOUND, "First %lu characters: result 0x%08lx\n", Letter, Result);
        ok(Token == mdMethodDefNil, "First %lu characters: token 0x%08x\n", Letter, Token);
        Token = 0;
        Result = IMetaDataImport_FindField(Import, 0x02000002, Name, NULL, 0, &Token);
        ok(Result == CLDB_E_RECORD_NOTFOUND, "First %lu characters: result 0x%08lx\n", Letter, Result);
        ok(Token == mdFieldDefNil, "First %lu characters: token 0x%08x\n", Letter, Token);
    }
    IMetaDataImport_Release(Import);
    FreeImage(Image);
}

static void
CheckType(IMetaDataImport *Import, const WCHAR *Name, HRESULT Expected, mdTypeDef ExpectedType)
{
    mdTypeDef Type = 0;
    HRESULT Result;

    Result = IMetaDataImport_FindTypeDefByName(Import, Name, 0, &Type);
    ok(Result == Expected, "%S: result 0x%08lx instead of 0x%08lx\n", Name, Result, Expected);
    ok(Type == ExpectedType, "%S: type 0x%08x instead of 0x%08x\n", Name, Type, ExpectedType);
}

static void
CheckAttribute(IMetaDataImport *Import, const WCHAR *Name, HRESULT Expected, BYTE Value)
{
    const BYTE *Data = NULL;
    ULONG Size = 0;
    HRESULT Result;

    Result = IMetaDataImport_GetCustomAttributeByName(Import, 0x02000001, Name, &Data, &Size);
    ok(Result == Expected, "%S: result 0x%08lx instead of 0x%08lx\n", Name, Result, Expected);
    if (Result == S_OK)
        ok(Size == 1 && *Data == Value, "%S: %lu bytes, first 0x%x\n", Name, Size, *Data);
}

static void
TestDottedNames(void)
{
    static const DOT_TABLES Tables =
    {
        {
            {0, DOT(DotName), 0},
            {0, DOT(DotName), DOT(Outer)},
        },
        {
            {0, DOT(Module), 0, 0, 1, 1},
            {0, DOT(Name), 0, 0, 1, 1},
            {0, DOT(DotName), 0, 0, 1, 1},
            {0, DOT(Name), DOT(Outer), 0, 1, 1},
            {0, DOT(DotName), DOT(Outer), 0, 1, 1},
            {0, DOT(Name), DOT(Inner), 0, 1, 1},
        },
        {
            {1 << 3 | 1, DOT(Constructor), 1},
            {2 << 3 | 1, DOT(Constructor), 1},
        },
        {
            {1 << 5 | 3, 1 << 3 | 3, 4},
            {1 << 5 | 3, 2 << 3 | 3, 6},
        },
    };
    METADATA_PARTS Parts = {{0}};
    IMetaDataImport *Import;
    HRESULT Result;
    BYTE *Image;
    ULONG Size;

    Parts.Rows[TABLE_TYPEREF] = ARRAYSIZE(Tables.References);
    Parts.Rows[TABLE_TYPEDEF] = ARRAYSIZE(Tables.Types);
    Parts.Rows[TABLE_MEMBERREF] = ARRAYSIZE(Tables.Members);
    Parts.Rows[TABLE_CUSTOMATTRIBUTE] = ARRAYSIZE(Tables.Attributes);
    FillParts(&Parts, &Tables, sizeof(Tables), &DotStrings, sizeof(DotStrings));
    Image = BuildImage(&Parts, &Size);

    Result = OpenImage(Image, Size, &IID_IMetaDataImport, (void **)&Import);
    ok(Result == S_OK, "Result 0x%08lx\n", Result);
    if (Result == S_OK)
    {
        CheckType(Import, L"Bar", S_OK, 0x02000002);
        CheckType(Import, L"Outer.Bar", S_OK, 0x02000004);
        CheckType(Import, L"Outer.Inner.Bar", S_OK, 0x02000006);
        CheckType(Import, L"Nothing", CLDB_E_RECORD_NOTFOUND, mdTypeDefNil);
        CheckType(Import, L"Inner.Bar", CLDB_E_RECORD_NOTFOUND, mdTypeDefNil);
        CheckType(Import, L"Outer.", CLDB_E_RECORD_NOTFOUND, mdTypeDefNil);
        CheckAttribute(Import, L"Foo", S_FALSE, 0);

        /* A dot at the start belongs to the name of the type */
        CheckType(Import, L".Foo", S_OK, 0x02000003);
        CheckType(Import, L".Bar", CLDB_E_RECORD_NOTFOUND, mdTypeDefNil);
        CheckAttribute(Import, L".Foo", S_OK, 'x');
        CheckAttribute(Import, L".Bar", S_FALSE, 0);

        /* So does the second of two dots */
        CheckType(Import, L"Outer..Foo", S_OK, 0x02000005);
        CheckType(Import, L"Outer..Bar", CLDB_E_RECORD_NOTFOUND, mdTypeDefNil);
        CheckAttribute(Import, L"Outer..Foo", S_OK, 'y');
        IMetaDataImport_Release(Import);
    }
    FreeImage(Image);
}

static void
CheckMember(IMetaDataImport *Import, const WCHAR *Name, ULONG SignatureSize, HRESULT Expected, ULONG ExpectedRow)
{
    static const BYTE Signature[] = {6, 8};
    HRESULT Result;
    mdToken Token;

    Token = 0;
    Result = IMetaDataImport_FindMethod(Import, 0x02000002, Name, Signature, SignatureSize, &Token);
    ok(Result == Expected, "Method %S: result 0x%08lx instead of 0x%08lx\n", Name, Result, Expected);
    ok(Token == (0x06000000 | ExpectedRow), "Method %S: token 0x%08x\n", Name, Token);
    Token = 0;
    Result = IMetaDataImport_FindField(Import, 0x02000002, Name, Signature, SignatureSize, &Token);
    ok(Result == Expected, "Field %S: result 0x%08lx instead of 0x%08lx\n", Name, Result, Expected);
    ok(Token == (0x04000000 | ExpectedRow), "Field %S: token 0x%08x\n", Name, Token);
}

/* Members of private scope have no name for others: the search passes over them, a list does not */
static void
TestPrivateScope(void)
{
    static const SCOPE_TABLES Tables =
    {
        {
            {0, DOT(Module), 0, 0, 1, 1},
            {0, DOT(Outer), 0, 0, 1, 1},
        },
        {
            {fdPrivateScope, DOT(Name), 1},
            {fdPrivateScope | fdStatic, DOT(Name), 1},
            {fdPrivate, DOT(Name), 1},
            {fdPrivateScope, DOT(Inner), 1},
        },
        {
            {0, 0, mdPrivateScope, DOT(Name), 1, 1},
            {0, 0, mdPrivateScope | mdStatic, DOT(Name), 1, 1},
            {0, 0, mdPrivate, DOT(Name), 1, 1},
            {0, 0, mdPrivateScope, DOT(Inner), 1, 1},
        },
    };
    METADATA_PARTS Parts = {{0}};
    IMetaDataImport *Import;
    HCORENUM Enum = NULL;
    ULONG Size, Count = 0;
    mdToken Tokens[4];
    HRESULT Result;
    BYTE *Image;

    Parts.Rows[TABLE_TYPEDEF] = ARRAYSIZE(Tables.Types);
    Parts.Rows[TABLE_FIELD] = ARRAYSIZE(Tables.Fields);
    Parts.Rows[TABLE_METHOD] = ARRAYSIZE(Tables.Methods);
    FillParts(&Parts, &Tables, sizeof(Tables), &DotStrings, sizeof(DotStrings));
    Image = BuildImage(&Parts, &Size);

    Result = OpenImage(Image, Size, &IID_IMetaDataImport, (void **)&Import);
    ok(Result == S_OK, "Result 0x%08lx\n", Result);
    if (Result == S_OK)
    {
        CheckMember(Import, L"Bar", 0, S_OK, 3);
        CheckMember(Import, L"Bar", 2, S_OK, 3);
        CheckMember(Import, L"Bar", 1, CLDB_E_RECORD_NOTFOUND, 0);
        CheckMember(Import, L"Outer.Inner", 0, CLDB_E_RECORD_NOTFOUND, 0);

        Result = IMetaDataImport_EnumMethodsWithName(Import, &Enum, 0x02000002, L"Bar", Tokens, ARRAYSIZE(Tokens),
                                                     &Count);
        ok(Result == S_OK, "Result 0x%08lx\n", Result);
        ok(Count == 3, "%lu methods\n", Count);
        IMetaDataImport_CloseEnum(Import, Enum);
        Enum = NULL;
        Count = 0;
        Result = IMetaDataImport_EnumFieldsWithName(Import, &Enum, 0x02000002, L"Bar", Tokens, ARRAYSIZE(Tokens),
                                                    &Count);
        ok(Result == S_OK, "Result 0x%08lx\n", Result);
        ok(Count == 3, "%lu fields\n", Count);
        IMetaDataImport_CloseEnum(Import, Enum);
        IMetaDataImport_Release(Import);
    }
    FreeImage(Image);
}

static void
TestMissingRows(void)
{
    static const TYPEDEF_ROW Types[] =
    {
        {0, DOT(Module), 0, 0, 1, 1},
        {0, DOT(Name), 0, 0, 1, 1},
    };
    ULONG Table, Size, Value;
    METADATA_PARTS Parts = {{0}};
    IMetaDataTables *Object;
    IMetaDataImport *Import;
    const BYTE *Row;
    HRESULT Result;
    BYTE *Image;

    Parts.Rows[TABLE_TYPEDEF] = ARRAYSIZE(Types);
    FillParts(&Parts, Types, sizeof(Types), &DotStrings, sizeof(DotStrings));
    Image = BuildImage(&Parts, &Size);

    Result = OpenImage(Image, Size, &IID_IMetaDataTables, (void **)&Object);
    ok(Result == S_OK, "Result 0x%08lx\n", Result);
    if (Result != S_OK)
    {
        FreeImage(Image);
        return;
    }
    Row = NULL;
    Result = IMetaDataTables_GetRow(Object, TABLE_TYPEDEF, 2, (BYTE *)&Row);
    ok(Result == S_OK, "Result 0x%08lx\n", Result);
    ok(Row != NULL, "No row\n");
    Result = IMetaDataTables_GetRow(Object, TABLE_TYPEDEF, 3, (BYTE *)&Row);
    ok(Result == E_INVALIDARG, "Result 0x%08lx\n", Result);
    Result = IMetaDataTables_GetRow(Object, TABLE_TYPEDEF, 0, (BYTE *)&Row);
    ok(Result == E_INVALIDARG, "Result 0x%08lx\n", Result);
    Result = IMetaDataTables_GetRow(Object, 45, 1, (BYTE *)&Row);
    ok(Result == E_INVALIDARG, "Result 0x%08lx\n", Result);
    for (Table = 0; Table < 45; Table++)
    {
        if (Parts.Rows[Table])
            continue;
        Result = IMetaDataTables_GetRow(Object, Table, 1, (BYTE *)&Row);
        ok(Result == E_INVALIDARG, "Table 0x%lx: result 0x%08lx\n", Table, Result);
        Result = IMetaDataTables_GetColumn(Object, Table, 0, 1, &Value);
        ok(Result == E_INVALIDARG, "Table 0x%lx: result 0x%08lx\n", Table, Result);
    }

    Result = IMetaDataTables_QueryInterface(Object, &IID_IMetaDataImport, (void **)&Import);
    ok(Result == S_OK, "Result 0x%08lx\n", Result);
    if (Result == S_OK)
    {
        Result = IMetaDataImport_GetMethodProps(Import, 0x06000001, NULL, NULL, 0, NULL, NULL, NULL, NULL, NULL, NULL);
        ok(FAILED(Result), "Result 0x%08lx\n", Result);
        Result = IMetaDataImport_GetFieldProps(Import, 0x04000001, NULL, NULL, 0, NULL, NULL, NULL, NULL, NULL, NULL,
                                               NULL);
        ok(FAILED(Result), "Result 0x%08lx\n", Result);
        IMetaDataImport_Release(Import);
    }
    IMetaDataTables_Release(Object);
    FreeImage(Image);
}

START_TEST(FindNames)
{
    TestLongNames();
    TestPrivateScope();
    TestMissingRows();
    TestDottedNames();
}
