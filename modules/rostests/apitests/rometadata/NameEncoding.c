/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test names with characters outside of the ASCII range
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "image.h"

#pragma pack(push, 1)

typedef struct
{
    TYPEREF_ROW References[1];
    TYPEDEF_ROW Types[2];
    FIELD_ROW Fields[1];
    METHOD_ROW Methods[1];
    MEMBERREF_ROW Members[1];
    CUSTOMATTRIBUTE_ROW Attributes[1];
    MAP_ROW EventMap[1];
    EVENT_ROW Events[1];
    MAP_ROW PropertyMap[1];
    PROPERTY_ROW Properties[1];
} NAME_TABLES;

#pragma pack(pop)

static const char Strings[40] = "\0<Module>\0.ctor\0Caf\xc3\xa9\0\xe2\x82\xac\xc3\xa9t";
static const BYTE Blobs[8] = {0, 2, 6, 8, 1, 'x'};
static const BYTE Guids[16] = {1};

#define NAME_MODULE 1
#define NAME_CONSTRUCTOR 10
#define NAME_CAFE 16
#define NAME_EURO 22

static const WCHAR Cafe[] = L"Caf\x00e9";
static const WCHAR Euro[] = L"\x20ac\x00e9t";
static const WCHAR EuroCafe[] = L"\x20ac\x00e9t.Caf\x00e9";

static const NAME_TABLES Tables =
{
    {
        {0, NAME_CAFE, NAME_EURO},
    },
    {
        {0, NAME_MODULE, 0, 0, 1, 1},
        {0, NAME_CAFE, NAME_EURO, 0, 1, 1},
    },
    {
        {fdPublic, NAME_CAFE, 1},
    },
    {
        {0, 0, mdPublic, NAME_EURO, 1, 1},
    },
    {
        {1 << 3 | 1, NAME_CONSTRUCTOR, 1},
    },
    {
        {2 << 5 | 3, 1 << 3 | 3, 4},
    },
    {
        {2, 1},
    },
    {
        {0, NAME_CAFE, 0},
    },
    {
        {2, 1},
    },
    {
        {0, NAME_EURO, 1},
    },
};

static void
CheckName(const char *What, HRESULT Result, const WCHAR *Name, ULONG Length, const WCHAR *Expected)
{
    ok(Result == S_OK, "%s: result 0x%08lx\n", What, Result);
    ok(Length == wcslen(Expected) + 1, "%s: length %lu instead of %Iu\n", What, Length, wcslen(Expected) + 1);
    ok(!wcscmp(Name, Expected), "%s: %s instead of %s\n", What, wine_dbgstr_w(Name), wine_dbgstr_w(Expected));
}

static void
CheckNames(IMetaDataImport *Import)
{
    const BYTE *Data = NULL;
    WCHAR Name[16];
    ULONG Length, Size;
    HRESULT Result;
    mdToken Token;

    Name[0] = UNICODE_NULL;
    Length = 0;
    Result = IMetaDataImport_GetTypeDefProps(Import, 0x02000002, Name, ARRAYSIZE(Name), &Length, NULL, NULL);
    CheckName("Type", Result, Name, Length, EuroCafe);

    /* Room for the name and nothing more */
    Name[0] = UNICODE_NULL;
    Length = 0;
    Result = IMetaDataImport_GetTypeDefProps(Import, 0x02000002, Name, ARRAYSIZE(EuroCafe), &Length, NULL, NULL);
    CheckName("Type", Result, Name, Length, EuroCafe);

    Name[0] = UNICODE_NULL;
    Length = 0;
    Result = IMetaDataImport_GetTypeRefProps(Import, 0x01000001, NULL, Name, ARRAYSIZE(Name), &Length);
    CheckName("Reference", Result, Name, Length, EuroCafe);

    Name[0] = UNICODE_NULL;
    Length = 0;
    Result = IMetaDataImport_GetMethodProps(Import, 0x06000001, NULL, Name, ARRAYSIZE(Euro), &Length, NULL, NULL, NULL,
                                            NULL, NULL);
    CheckName("Method", Result, Name, Length, Euro);

    Name[0] = UNICODE_NULL;
    Length = 0;
    Result = IMetaDataImport_GetFieldProps(Import, 0x04000001, NULL, Name, ARRAYSIZE(Cafe), &Length, NULL, NULL, NULL,
                                           NULL, NULL, NULL);
    CheckName("Field", Result, Name, Length, Cafe);

    Name[0] = UNICODE_NULL;
    Length = 0;
    Result = IMetaDataImport_GetPropertyProps(Import, 0x17000001, NULL, Name, ARRAYSIZE(Euro), &Length, NULL, NULL,
                                              NULL, NULL, NULL, NULL, NULL, NULL, NULL, 0, NULL);
    CheckName("Property", Result, Name, Length, Euro);

    Name[0] = UNICODE_NULL;
    Length = 0;
    Result = IMetaDataImport_GetEventProps(Import, 0x14000001, NULL, Name, ARRAYSIZE(Cafe), &Length, NULL, NULL, NULL,
                                           NULL, NULL, NULL, 0, NULL);
    CheckName("Event", Result, Name, Length, Cafe);

    Token = 0;
    Result = IMetaDataImport_FindTypeDefByName(Import, EuroCafe, 0, &Token);
    ok(Result == S_OK, "Result 0x%08lx\n", Result);
    ok(Token == 0x02000002, "Type 0x%08x\n", Token);
    Token = 0;
    Result = IMetaDataImport_FindMethod(Import, 0x02000002, Euro, NULL, 0, &Token);
    ok(Result == S_OK, "Result 0x%08lx\n", Result);
    ok(Token == 0x06000001, "Method 0x%08x\n", Token);
    Token = 0;
    Result = IMetaDataImport_FindField(Import, 0x02000002, Cafe, NULL, 0, &Token);
    ok(Result == S_OK, "Result 0x%08lx\n", Result);
    ok(Token == 0x04000001, "Field 0x%08x\n", Token);
    Size = 0;
    Result = IMetaDataImport_GetCustomAttributeByName(Import, 0x02000002, EuroCafe, &Data, &Size);
    ok(Result == S_OK, "Result 0x%08lx\n", Result);
    if (Result == S_OK)
        ok(Size == 1 && *Data == 'x', "%lu bytes, first 0x%x\n", Size, *Data);
}

START_TEST(NameEncoding)
{
    METADATA_PARTS Parts = {{0}};
    IMetaDataImport *Import;
    HRESULT Result;
    BYTE *Image;
    ULONG Size;

    Parts.Rows[TABLE_TYPEREF] = ARRAYSIZE(Tables.References);
    Parts.Rows[TABLE_TYPEDEF] = ARRAYSIZE(Tables.Types);
    Parts.Rows[TABLE_FIELD] = ARRAYSIZE(Tables.Fields);
    Parts.Rows[TABLE_METHOD] = ARRAYSIZE(Tables.Methods);
    Parts.Rows[TABLE_MEMBERREF] = ARRAYSIZE(Tables.Members);
    Parts.Rows[TABLE_CUSTOMATTRIBUTE] = ARRAYSIZE(Tables.Attributes);
    Parts.Rows[TABLE_EVENTMAP] = ARRAYSIZE(Tables.EventMap);
    Parts.Rows[TABLE_EVENT] = ARRAYSIZE(Tables.Events);
    Parts.Rows[TABLE_PROPERTYMAP] = ARRAYSIZE(Tables.PropertyMap);
    Parts.Rows[TABLE_PROPERTY] = ARRAYSIZE(Tables.Properties);
    Parts.Tables = &Tables;
    Parts.TablesSize = sizeof(Tables);
    Parts.Strings = Strings;
    Parts.StringsSize = sizeof(Strings);
    Parts.Blobs = Blobs;
    Parts.BlobsSize = sizeof(Blobs);
    Parts.Guids = Guids;
    Parts.GuidsSize = sizeof(Guids);
    Image = BuildImage(&Parts, &Size);

    Result = OpenImage(Image, Size, &IID_IMetaDataImport, (void **)&Import);
    ok(Result == S_OK, "Result 0x%08lx\n", Result);
    if (Result == S_OK)
    {
        CheckNames(Import);
        IMetaDataImport_Release(Import);
    }
    FreeImage(Image);
}
