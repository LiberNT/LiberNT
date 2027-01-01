/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Metadata of any length and with any wrong byte is refused or read without leaving its memory
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "image.c"
#include "ColumnTokens.c"

#define TABLES 45
#define STRING_COLUMN 101
#define GUID_COLUMN 102
#define BLOB_COLUMN 103
#define FIRST_ROWS 3

static ULONG Sum;

static void
ReadValue(IMetaDataTables *Tables, ULONG Table, ULONG Column, ULONG Row, ULONG Type)
{
    const char *String;
    const GUID *Guid;
    const BYTE *Blob;
    ULONG Value, Size;

    if (FAILED(IMetaDataTables_GetColumn(Tables, Table, Column, Row, &Value)))
        return;
    if (Type == STRING_COLUMN && SUCCEEDED(IMetaDataTables_GetString(Tables, Value, &String)))
        Sum += strlen(String);
    if (Type == GUID_COLUMN && SUCCEEDED(IMetaDataTables_GetGuid(Tables, Value, &Guid)))
        Sum += Guid != NULL;
    if (Type != BLOB_COLUMN || FAILED(IMetaDataTables_GetBlob(Tables, Value, &Size, &Blob)))
        return;
    while (Size--)
        Sum += *Blob++;
}

static void
ReadTables(IMetaDataTables *Tables)
{
    ULONG Table, Column, Row, Rows, Columns, RowSize, Key, Offset, Size, Type;
    const char *Name;

    for (Table = 0; Table < TABLES; Table++)
    {
        IMetaDataTables_GetTableInfo(Tables, Table, &RowSize, &Rows, &Columns, &Key, &Name);
        for (Column = 0; Column < Columns; Column++)
        {
            IMetaDataTables_GetColumnInfo(Tables, Table, Column, &Offset, &Size, &Type, &Name);
            for (Row = 0; Row <= FIRST_ROWS; Row++)
                ReadValue(Tables, Table, Column, Row, Type);
            ReadValue(Tables, Table, Column, Rows, Type);
            ReadValue(Tables, Table, Column, Rows + 1, Type);
        }
    }
}

static void
ReadImport(IMetaDataImport *Import)
{
    ULONG Row, Length, Flags, Size, Count, Rva, Kind;
    mdToken Token, First, Second, Others[2];
    const BYTE *Data;
    UVCP_CONSTANT Constant;
    WCHAR Name[8];
    HCORENUM Enum;

    IMetaDataImport_FindTypeDefByName(Import, L"Member", 0, &Token);
    for (Row = 0; Row <= FIRST_ROWS; Row++)
    {
        IMetaDataImport_GetTypeDefProps(Import, 0x02000000 | Row, Name, ARRAYSIZE(Name), &Length, &Flags, &Token);
        IMetaDataImport_GetTypeRefProps(Import, 0x01000000 | Row, &Token, Name, ARRAYSIZE(Name), &Length);
        IMetaDataImport_GetMethodProps(Import, 0x06000000 | Row, &Token, Name, ARRAYSIZE(Name), &Length, &Flags, &Data,
                                       &Size, &Rva, &Flags);
        IMetaDataImport_GetFieldProps(Import, 0x04000000 | Row, &Token, Name, ARRAYSIZE(Name), &Length, &Flags, &Data,
                                      &Size, &Kind, &Constant, &Size);
        IMetaDataImport_GetPropertyProps(Import, 0x17000000 | Row, &Token, Name, ARRAYSIZE(Name), &Length, &Flags, &Data,
                                         &Size, &Kind, &Constant, &Size, &First, &Second, Others, ARRAYSIZE(Others),
                                         &Count);
        IMetaDataImport_GetEventProps(Import, 0x14000000 | Row, &Token, Name, ARRAYSIZE(Name), &Length, &Flags, &Token,
                                      &First, &Second, &Token, Others, ARRAYSIZE(Others), &Count);
        IMetaDataImport_FindMethod(Import, 0x02000000 | Row, L"Member", NULL, 0, &Token);
        IMetaDataImport_FindField(Import, 0x02000000 | Row, L"Member", NULL, 0, &Token);
        IMetaDataImport_GetCustomAttributeByName(Import, 0x02000000 | Row, L"Attribute", &Data, &Size);
        IMetaDataImport_GetCustomAttributeByName(Import, 0x17000000 | Row, L"Attribute", &Data, &Size);
        IMetaDataImport_GetCustomAttributeByName(Import, 0x06000000 | Row, L"Attribute", &Data, &Size);
        Enum = NULL;
        IMetaDataImport_EnumEvents(Import, &Enum, 0x02000000 | Row, Others, ARRAYSIZE(Others), &Count);
        IMetaDataImport_CountEnum(Import, Enum, &Count);
        IMetaDataImport_CloseEnum(Import, Enum);
    }
}

static HRESULT
ReadAll(const BYTE *Image, ULONG Size)
{
    HRESULT Result = E_UNEXPECTED;
    IMetaDataTables *Tables = NULL;
    IMetaDataImport *Import = NULL;

    StartSeh()
        Result = OpenImage(Image, Size, &IID_IMetaDataTables, (void **)&Tables);
        if (Result == S_OK)
        {
            ReadTables(Tables);
            IMetaDataTables_QueryInterface(Tables, &IID_IMetaDataImport, (void **)&Import);
            ReadImport(Import);
            IMetaDataImport_Release(Import);
            IMetaDataTables_Release(Tables);
        }
    EndSeh(STATUS_SUCCESS)
    return Result;
}

static void
TestBytes(const BYTE *Image, ULONG Size)
{
    static const BYTE Values[] = {0x00, 0x01, 0x03, 0x40, 0x7f, 0x80, 0xff};
    ULONG Length, Offset, Index, Failures;
    BYTE *Copy;

    for (Length = 0; Length <= Size; Length++)
    {
        HRESULT Result;

        Copy = CopyBytes(Image, Length);
        Failures = HostCheckFailures;
        Result = ReadAll(Copy, Length);
        HOST_CHECK(Length == Size ? Result == S_OK : FAILED(Result));
        if (HostCheckFailures != Failures)
            fprintf(stderr, "%u of %u bytes, result %#x\n", Length, Size, Result);
        FreeImage(Copy);
    }
    Copy = CopyBytes(Image, Size);
    for (Offset = 0; Offset < Size; Offset++)
    {
        for (Index = 0; Index < ARRAYSIZE(Values) * 2; Index++)
        {
            Copy[Offset] = Index < ARRAYSIZE(Values) ? Values[Index] : Image[Offset] ^ Values[Index - ARRAYSIZE(Values)];
            Failures = HostCheckFailures;
            ReadAll(Copy, Size);
            if (HostCheckFailures != Failures)
                fprintf(stderr, "byte %#x of %#x is %#x\n", Offset, Size, Copy[Offset]);
        }
        Copy[Offset] = Image[Offset];
    }
    FreeImage(Copy);
}

START_TEST(DamagedBytes)
{
    METADATA_PARTS Parts = {{0}};
    BYTE *Image, *Metadata;
    ULONG Size;

    FillTokenParts(&Parts);
    Image = BuildImage(&Parts, &Size);
    TestBytes(Image, Size);
    Metadata = GetMetadata(Image, &Size);
    TestBytes(Metadata, Size);
    FreeImage(Image);
}

int main(void)
{
    return RunTest(func_DamagedBytes);
}
