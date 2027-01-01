/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test damaged and unusual metadata
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "image.h"

#pragma pack(push, 1)

typedef struct
{
    MODULE_ROW Modules[1];
    TYPEDEF_ROW Types[4];
    METHOD_ROW Methods[2];
    MEMBERREF_ROW Members[1];
    CUSTOMATTRIBUTE_ROW Attributes[4];
    USHORT ModuleReferences[1];
} BASE_TABLES;

typedef struct
{
    const char *What;
    ULONG Offset;
    ULONG Value;
    ULONG Size;
    HRESULT Expected;
} PATCH;

#pragma pack(pop)

static const char Strings[24] = "\0<Module>\0Type\0.ctor";
static const BYTE Blobs[8] = {0, 2, 6, 8, 1, 'x', 1, 'y'};
static const BYTE Guids[24] = {1, 0, 0, 0, 2, 0, 3, 0, 4, 4, 4, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5};

#define NAME_MODULE 1
#define NAME_TYPE 10
#define NAME_CONSTRUCTOR 15

static const BASE_TABLES Tables =
{
    {
        {0, NAME_MODULE, 1, 0, 0},
    },
    {
        {0, NAME_MODULE, 0, 0, 1, 1},
        {0, NAME_TYPE, 0, 1 << 2 | 3, 1, 1},
        {0, NAME_TYPE, NAME_TYPE, 0, 1, 0},
        {0, NAME_TYPE, NAME_MODULE, 0, 1, 0},
    },
    {
        {0, 0, 0, NAME_CONSTRUCTOR, 1, 1},
        {0, 0, 0, NAME_CONSTRUCTOR, 1, 1},
    },
    {
        {1 << 3 | 2, NAME_CONSTRUCTOR, 1},
    },
    {
        {1 << 5 | 3, 1 << 3, 4},
        {2 << 5 | 3, 9 << 3 | 7, 4},
        {3 << 5 | 3, 1 << 3 | 3, 4},
        {1 << 5 | 31, 1 << 3 | 2, 4},
    },
    {
        NAME_TYPE,
    },
};

#define TABLE_COUNT 6
#define SHARE_ALL (FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE)

#define NT(Field) (sizeof(IMAGE_DOS_HEADER) + FIELD_OFFSET(IMAGE_NT_HEADERS32, Field))
#define SECTION(Field) (sizeof(IMAGE_DOS_HEADER) + sizeof(IMAGE_NT_HEADERS32) + FIELD_OFFSET(IMAGE_SECTION_HEADER, Field))
#define RUNTIME(Field) (HEADERS_SIZE + FIELD_OFFSET(IMAGE_COR20_HEADER, Field))
#define RUNTIME_DIRECTORY NT(OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_COM_DESCRIPTOR].VirtualAddress)

static void
FillParts(METADATA_PARTS *Parts)
{
    memset(Parts, 0, sizeof(*Parts));
    Parts->Rows[TABLE_MODULE] = ARRAYSIZE(Tables.Modules);
    Parts->Rows[TABLE_TYPEDEF] = ARRAYSIZE(Tables.Types);
    Parts->Rows[TABLE_METHOD] = ARRAYSIZE(Tables.Methods);
    Parts->Rows[TABLE_MEMBERREF] = ARRAYSIZE(Tables.Members);
    Parts->Rows[TABLE_CUSTOMATTRIBUTE] = ARRAYSIZE(Tables.Attributes);
    Parts->Rows[TABLE_MODULEREF] = ARRAYSIZE(Tables.ModuleReferences);
    Parts->Tables = &Tables;
    Parts->TablesSize = sizeof(Tables);
    Parts->Strings = Strings;
    Parts->StringsSize = sizeof(Strings);
    Parts->Blobs = Blobs;
    Parts->BlobsSize = sizeof(Blobs);
    Parts->Guids = Guids;
    Parts->GuidsSize = sizeof(Guids);
}

static HRESULT
TryOpen(const BYTE *Image, ULONG Size, REFIID Interface, void **Object)
{
    HRESULT Result = E_UNEXPECTED;

    *Object = NULL;
    StartSeh()
        Result = OpenImage(Image, Size, Interface, Object);
    EndSeh(STATUS_SUCCESS)
    return Result;
}

static void
CheckOpen(const char *What, ULONG Number, const BYTE *Image, ULONG Size, HRESULT Expected)
{
    IMetaDataTables *Object;
    HRESULT Result;

    Result = TryOpen(Image, Size, &IID_IMetaDataTables, (void **)&Object);
    ok(Result == Expected, "%s (%lu): result 0x%08lx instead of 0x%08lx\n", What, Number, Result, Expected);
    if (Object)
        IMetaDataTables_Release(Object);
}

static void
CheckShortened(const char *What, const BYTE *Image, ULONG First, ULONG Last, HRESULT Expected)
{
    ULONG Size, Wrong = 0, WrongSize = 0;
    HRESULT Result, WrongResult = S_OK;
    IMetaDataTables *Object;
    BYTE *Copy;

    for (Size = First; Size <= Last; Size++)
    {
        Copy = CopyBytes(Image, Size);
        Result = TryOpen(Copy, Size, &IID_IMetaDataTables, (void **)&Object);
        if (Object)
            IMetaDataTables_Release(Object);
        FreeImage(Copy);
        if (Result == Expected || Wrong++)
            continue;
        WrongSize = Size;
        WrongResult = Result;
    }
    ok(!Wrong, "%s: wrong for %lu of the sizes %lu to %lu, first %lu with 0x%08lx instead of 0x%08lx\n", What, Wrong,
       First, Last, WrongSize, WrongResult, Expected);
}

static void
CheckPatches(const BYTE *Image, ULONG Size, ULONG Base, const PATCH *Patches, ULONG Count)
{
    ULONG Index;
    BYTE *Copy;

    for (Index = 0; Index < Count; Index++)
    {
        Copy = CopyBytes(Image, Size);
        memcpy(Copy + Base + Patches[Index].Offset, &Patches[Index].Value, Patches[Index].Size);
        CheckOpen(Patches[Index].What, Index, Copy, Size, Patches[Index].Expected);
        FreeImage(Copy);
    }
}

static void
TestLengths(void)
{
    ULONG Size, MetadataSize, HeapOffset;
    METADATA_PARTS Parts;
    BYTE *Image, *Metadata, *Copy;

    FillParts(&Parts);
    Image = BuildImage(&Parts, &Size);
    CheckOpen("Whole image", 0, Image, Size, S_OK);
    CheckOpen("Empty image", 0, Image, 0, CLDB_E_NO_DATA);
    CheckOpen("No image", 0, NULL, 0, E_FAIL);
    CheckShortened("Shortened image", Image, 1, sizeof(IMAGE_DOS_HEADER) + 1, CLDB_E_FILE_CORRUPT);
    CheckShortened("Shortened image", Image, sizeof(IMAGE_DOS_HEADER) + 4, Size - 1, COR_E_BADIMAGEFORMAT);

    /* Metadata without an image around it */
    Metadata = GetMetadata(Image, &MetadataSize);
    HeapOffset = FindStream(Metadata, "#Strings")[0];
    Copy = CopyBytes(Metadata, MetadataSize);
    CheckOpen("Whole metadata", 0, Copy, MetadataSize, S_OK);
    FreeImage(Copy);
    CheckShortened("Shortened metadata", Metadata, 1, 3, CLDB_E_FILE_CORRUPT);
    CheckShortened("Shortened metadata", Metadata, 4, 15, E_INVALIDARG);
    CheckShortened("Shortened metadata", Metadata, HeapOffset, MetadataSize - 1, E_INVALIDARG);
    FreeImage(Image);
}

static void
TestHeaders(void)
{
    static const PATCH Headers[] =
    {
        {"Unknown file type", 0, 0x5a5a5a5a, 4, CLDB_E_FILE_CORRUPT},
        {"Type library", 0, 0x5446534d, 4, CLDB_E_NO_DATA},
        {"Type library", 0, 0x47544c53, 4, CLDB_E_NO_DATA},
        {"Headers behind the end", FIELD_OFFSET(IMAGE_DOS_HEADER, e_lfanew), 0x10000, 4, CLDB_E_FILE_CORRUPT},
        {"Headers behind the end", FIELD_OFFSET(IMAGE_DOS_HEADER, e_lfanew), 0xfffffff0, 4, CLDB_E_FILE_CORRUPT},
        {"Unknown image type", NT(OptionalHeader.Magic), 0x107, 2, COR_E_BADIMAGEFORMAT},
        {"No sections", NT(FileHeader.NumberOfSections), 0, 2, COR_E_BADIMAGEFORMAT},
        {"Sections behind the end", NT(FileHeader.NumberOfSections), 0xffff, 2, COR_E_BADIMAGEFORMAT},
        {"No runtime header", RUNTIME_DIRECTORY, 0, 4, COR_E_BADIMAGEFORMAT},
        {"Runtime header outside of the section", RUNTIME_DIRECTORY, 0x10000000, 4, COR_E_BADIMAGEFORMAT},
        {"Section behind the end", SECTION(PointerToRawData), 0x10000, 4, COR_E_BADIMAGEFORMAT},
        {"Section behind the end", SECTION(PointerToRawData), 0xfffffe00, 4, COR_E_BADIMAGEFORMAT},
        {"Section longer than the file", SECTION(SizeOfRawData), 0x10000, 4, COR_E_BADIMAGEFORMAT},
        {"Section at the last address", SECTION(VirtualAddress), 0xffffe000, 4, COR_E_BADIMAGEFORMAT},
        {"Runtime header too short", RUNTIME(cb), 0x10, 4, COR_E_BADIMAGEFORMAT},
        {"Metadata outside of the section", RUNTIME(MetaData.VirtualAddress), 0x10000000, 4, COR_E_BADIMAGEFORMAT},
        {"Metadata outside of the section", RUNTIME(MetaData.VirtualAddress), 0xfffffff0, 4, COR_E_BADIMAGEFORMAT},
        {"Metadata longer than the section", RUNTIME(MetaData.Size), 0x10000, 4, COR_E_BADIMAGEFORMAT},
        {"Metadata longer than the section", RUNTIME(MetaData.Size), 0xffffffff, 4, COR_E_BADIMAGEFORMAT},
        {"No metadata", RUNTIME(MetaData.Size), 0, 4, COR_E_BADIMAGEFORMAT},
        {"Metadata header only", RUNTIME(MetaData.Size), 16, 4, COR_E_BADIMAGEFORMAT},
        {"Metadata too short for its streams", RUNTIME(MetaData.Size), 0x80, 4, COR_E_BADIMAGEFORMAT},
    };
    /* All sections have to be looked at before the runtime header is known to be missing */
    static const PATCH NoRuntime = {"", RUNTIME_DIRECTORY, 0x10000000, 4, 0};
    ULONG Size, MetadataSize, VersionLength;
    METADATA_PARTS Parts;
    BYTE *Image, *Metadata;

    FillParts(&Parts);
    Image = BuildImage(&Parts, &Size);
    CheckPatches(Image, Size, 0, Headers, ARRAYSIZE(Headers));

    Metadata = GetMetadata(Image, &MetadataSize);
    VersionLength = MetadataSize - 16;
    {
        const PATCH Roots[] =
        {
            {"Unknown signature", 0, 0, 4, COR_E_BADIMAGEFORMAT},
            {"Newer version", 4, 2, 2, CLDB_E_FILE_OLDVER},
            {"Name up to the end", 12, VersionLength, 4, COR_E_BADIMAGEFORMAT},
            {"Name behind the end", 12, VersionLength + 4, 4, COR_E_BADIMAGEFORMAT},
            {"Name behind the end", 12, 0xfffffff0, 4, COR_E_BADIMAGEFORMAT},
            {"Too many streams", (BYTE *)FindStream(Metadata, "#~") - Metadata - 2, 0xffff, 2, COR_E_BADIMAGEFORMAT},
            {"Stream behind the end", (BYTE *)FindStream(Metadata, "#Blob") - Metadata, MetadataSize, 4,
             COR_E_BADIMAGEFORMAT},
            {"Stream behind the end", (BYTE *)FindStream(Metadata, "#Blob") - Metadata, 0xfffffff0, 4,
             COR_E_BADIMAGEFORMAT},
            {"Stream too long", (BYTE *)FindStream(Metadata, "#Blob") - Metadata + 4, sizeof(Blobs) + 4, 4,
             COR_E_BADIMAGEFORMAT},
            {"Stream too long", (BYTE *)FindStream(Metadata, "#Blob") - Metadata + 4, 0xfffffff0, 4,
             COR_E_BADIMAGEFORMAT},
        };

        CheckPatches(Image, Size, Metadata - Image, Roots, ARRAYSIZE(Roots));
    }

    memcpy(Image + NoRuntime.Offset, &NoRuntime.Value, NoRuntime.Size);
    CheckPatches(Image, Size, 0, &Headers[7], 1);
    FreeImage(Image);
}

static void
TestTables(void)
{
    static const PATCH Patches[] =
    {
        {"Old version", 4, 1, 1, CLDB_E_FILE_OLDVER},
        {"One module more", 24, 2, 4, CLDB_E_FILE_CORRUPT},
        {"Too many modules", 24, 0x00ffffff, 4, CLDB_E_FILE_CORRUPT},
        {"Too many modules", 24, 0xffffffff, 4, CLDB_E_FILE_CORRUPT},
        /* The size of the table has more than 32 bits */
        {"Too many types", 28, 0x10000001, 4, CLDB_E_FILE_CORRUPT},
        {"Too many types", 28, 0xffffffff, 4, CLDB_E_FILE_CORRUPT},
    };
    static const ULONG Sizes[] = {0, 4, 23, 24, 24 + 4 * TABLE_COUNT, 24 + 4 * TABLE_COUNT + sizeof(Tables) - 1};
    ULONG Size, MetadataSize, Index, *Stream;
    METADATA_PARTS Parts;
    BYTE *Image, *Metadata, *Copy;

    FillParts(&Parts);
    Image = BuildImage(&Parts, &Size);
    Metadata = GetMetadata(Image, &MetadataSize);
    Stream = FindStream(Metadata, "#~");
    CheckPatches(Image, Size, Metadata + Stream[0] - Image, Patches, ARRAYSIZE(Patches));
    for (Index = 0; Index < ARRAYSIZE(Sizes); Index++)
    {
        Copy = CopyBytes(Image, Size);
        FindStream(GetMetadata(Copy, &MetadataSize), "#~")[1] = Sizes[Index];
        CheckOpen("Short tables", Sizes[Index], Copy, Size, CLDB_E_FILE_CORRUPT);
        FreeImage(Copy);
    }
    FreeImage(Image);

    FillParts(&Parts);
    Parts.NoTables = TRUE;
    Image = BuildImage(&Parts, &Size);
    CheckOpen("No tables", 0, Image, Size, STG_E_FILENOTFOUND);
    FreeImage(Image);
}

static void
CheckTypeName(IMetaDataImport *Import, const char *What)
{
    WCHAR Name[16] = L"";
    HRESULT Result;

    Result = IMetaDataImport_GetTypeDefProps(Import, 0x02000002, Name, ARRAYSIZE(Name), NULL, NULL, NULL);
    ok(Result == S_OK, "%s: result 0x%08lx\n", What, Result);
    ok(!wcscmp(Name, L"Type"), "%s: %S\n", What, Name);
}

static void
TestUnusualFiles(void)
{
    BYTE LongTables[4 + sizeof(Tables)] = {0}, *Image, *Metadata, *Stream;
    ULONG Size, MetadataSize, HeapSize, BlobSize;
    IMetaDataImport *Import;
    IMetaDataTables *Object;
    METADATA_PARTS Parts;
    const char *String;
    const BYTE *Blob;
    const GUID *Guid;
    HRESULT Result;

    memcpy(LongTables + 4, &Tables, sizeof(Tables));

    /* An additional number stands behind the row counts */
    FillParts(&Parts);
    Parts.Tables = LongTables;
    Parts.TablesSize = sizeof(LongTables);
    Image = BuildImage(&Parts, &Size);
    Metadata = GetMetadata(Image, &MetadataSize);
    Stream = Metadata + FindStream(Metadata, "#~")[0];
    Stream[6] |= 0x40;
    Result = TryOpen(Image, Size, &IID_IMetaDataImport, (void **)&Import);
    ok(Result == S_OK, "Result 0x%08lx\n", Result);
    if (Import)
    {
        CheckTypeName(Import, "Additional number");
        IMetaDataImport_Release(Import);
    }
    Stream[6] &= ~0x40;

    /* The row count of an unknown table stands behind the others */
    Stream[8 + 50 / 8] |= 1 << 50 % 8;
    Result = TryOpen(Image, Size, &IID_IMetaDataImport, (void **)&Import);
    ok(Result == S_OK, "Result 0x%08lx\n", Result);
    if (Import)
    {
        CheckTypeName(Import, "Unknown table");
        IMetaDataImport_Release(Import);
    }
    FreeImage(Image);

    /* Unknown streams are passed over, and heaps may be missing */
    FillParts(&Parts);
    Image = BuildImage(&Parts, &Size);
    Metadata = GetMetadata(Image, &MetadataSize);
    memcpy(FindStream(Metadata, "#GUID") + 2, "#More", 5);
    Result = TryOpen(Image, Size, &IID_IMetaDataTables, (void **)&Object);
    ok(Result == S_OK, "Result 0x%08lx\n", Result);
    if (Object)
    {
        HeapSize = 0xdeadbeef;
        Result = IMetaDataTables_GetGuidHeapSize(Object, &HeapSize);
        ok(Result == S_OK, "Result 0x%08lx\n", Result);
        ok(HeapSize == 0, "%lu bytes\n", HeapSize);
        Result = IMetaDataTables_GetGuid(Object, 1, &Guid);
        ok(Result == CLDB_E_INDEX_NOTFOUND, "Result 0x%08lx\n", Result);
        IMetaDataTables_Release(Object);
    }
    memcpy(FindStream(Metadata, "#Strings") + 2, "#Unknown", 8);
    memcpy(FindStream(Metadata, "#Blob") + 2, "#None", 5);
    Result = TryOpen(Image, Size, &IID_IMetaDataTables, (void **)&Object);
    ok(Result == S_OK, "Result 0x%08lx\n", Result);
    if (Object)
    {
        String = NULL;
        Result = IMetaDataTables_GetString(Object, 0, &String);
        ok(Result == S_OK, "Result 0x%08lx\n", Result);
        ok(String && !*String, "No empty string\n");
        Result = IMetaDataTables_GetString(Object, NAME_TYPE, &String);
        ok(Result == CLDB_E_INDEX_NOTFOUND, "Result 0x%08lx\n", Result);
        BlobSize = 0xdeadbeef;
        Result = IMetaDataTables_GetBlob(Object, 0, &BlobSize, &Blob);
        ok(Result == S_OK, "Result 0x%08lx\n", Result);
        ok(BlobSize == 0, "%lu bytes\n", BlobSize);
        IMetaDataTables_Release(Object);
    }

    /* The names of the streams have no case */
    memcpy(FindStream(Metadata, "#Unknown") + 2, "#STRINGS", 8);
    memcpy(FindStream(Metadata, "#None") + 2, "#blob", 5);
    Result = TryOpen(Image, Size, &IID_IMetaDataImport, (void **)&Import);
    ok(Result == S_OK, "Result 0x%08lx\n", Result);
    if (Import)
    {
        CheckTypeName(Import, "Other case");
        IMetaDataImport_Release(Import);
    }
    FreeImage(Image);
}

static void
CheckBlob(IMetaDataTables *Object, ULONG Offset, HRESULT Expected, ULONG ExpectedSize, BYTE First)
{
    const BYTE *Blob = (const BYTE *)Object;
    ULONG Size = 0xdeadbeef;
    HRESULT Result;

    Result = IMetaDataTables_GetBlob(Object, Offset, &Size, &Blob);
    ok(Result == Expected, "Blob %lu: result 0x%08lx instead of 0x%08lx\n", Offset, Result, Expected);
    ok(Size == ExpectedSize, "Blob %lu: %lu bytes instead of %lu\n", Offset, Size, ExpectedSize);
    if (Expected != S_OK)
        ok(Blob == NULL, "Blob %lu: data at %p\n", Offset, Blob);
    else if (Result == S_OK && Size)
        ok(*Blob == First, "Blob %lu: first byte 0x%x instead of 0x%x\n", Offset, *Blob, First);
}

static void
TestHeaps(void)
{
    static const char OpenStrings[24] = {0, 'O', 'n', 'e', 0, 'T', 'w', 'o', 0, 'O', 'p', 'e', 'n', 'O', 'p', 'e', 'n',
                                         'O', 'p', 'e', 'n', 'O', 'p', 'e'};
    static const BYTE LongBlobs[16] = {0, 2, 6, 8, 11, 0x80, 1, 'a', 0xc0, 0, 0, 1, 'b', 0xff, 0x80, 0};
    static const BYTE CutBlobs[8] = {0, 2, 6, 8, 0xc0, 0, 1, 0x81};
    static const GUID NoGuid;
    ULONG HeapSize, Size;
    IMetaDataTables *Object;
    METADATA_PARTS Parts;
    const char *String;
    const GUID *Guid;
    HRESULT Result;
    BYTE *Image;

    FillParts(&Parts);
    Parts.Strings = OpenStrings;
    Parts.StringsSize = sizeof(OpenStrings);
    Parts.Blobs = LongBlobs;
    Parts.BlobsSize = sizeof(LongBlobs);
    Image = BuildImage(&Parts, &Size);
    Result = TryOpen(Image, Size, &IID_IMetaDataTables, (void **)&Object);
    ok(Result == S_OK, "Result 0x%08lx\n", Result);
    if (Object)
    {
        /* A last string without an end is not a part of the heap */
        HeapSize = 0;
        Result = IMetaDataTables_GetStringHeapSize(Object, &HeapSize);
        ok(Result == S_OK, "Result 0x%08lx\n", Result);
        ok(HeapSize == 9, "%lu bytes\n", HeapSize);
        String = NULL;
        Result = IMetaDataTables_GetString(Object, 5, &String);
        ok(Result == S_OK, "Result 0x%08lx\n", Result);
        ok(String && !strcmp(String, "Two"), "Wrong string\n");
        String = "";
        Result = IMetaDataTables_GetString(Object, 9, &String);
        ok(Result == CLDB_E_INDEX_NOTFOUND, "Result 0x%08lx\n", Result);
        ok(String == NULL, "String at %p\n", String);
        String = "";
        Result = IMetaDataTables_GetString(Object, 0xffffffff, &String);
        ok(Result == CLDB_E_INDEX_NOTFOUND, "Result 0x%08lx\n", Result);
        ok(String == NULL, "String at %p\n", String);

        CheckBlob(Object, 0, S_OK, 0, 0);
        CheckBlob(Object, 1, S_OK, 2, 6);
        CheckBlob(Object, 4, S_OK, 11, 0x80);
        CheckBlob(Object, 5, S_OK, 1, 'a');
        CheckBlob(Object, 8, S_OK, 1, 'b');
        CheckBlob(Object, 7, COR_E_BADIMAGEFORMAT, 0, 0);
        CheckBlob(Object, 13, COR_E_BADIMAGEFORMAT, 0, 0);
        CheckBlob(Object, 14, S_OK, 0, 0);
        CheckBlob(Object, 15, S_OK, 0, 0);
        CheckBlob(Object, 16, CLDB_E_INDEX_NOTFOUND, 0, 0);
        CheckBlob(Object, 0xffffffff, CLDB_E_INDEX_NOTFOUND, 0, 0);

        Guid = NULL;
        Result = IMetaDataTables_GetGuid(Object, 0, &Guid);
        ok(Result == S_OK, "Result 0x%08lx\n", Result);
        ok(Guid && IsEqualGUID(Guid, &NoGuid), "Wrong identifier\n");
        Guid = NULL;
        Result = IMetaDataTables_GetGuid(Object, 1, &Guid);
        ok(Result == S_OK, "Result 0x%08lx\n", Result);
        ok(Guid && !memcmp(Guid, Guids, sizeof(*Guid)), "Wrong identifier\n");
        /* Half of the second one is there */
        Result = IMetaDataTables_GetGuid(Object, 2, &Guid);
        ok(Result == S_OK, "Result 0x%08lx\n", Result);
        Result = IMetaDataTables_GetGuid(Object, 3, &Guid);
        ok(Result == CLDB_E_INDEX_NOTFOUND, "Result 0x%08lx\n", Result);
        Result = IMetaDataTables_GetGuid(Object, 0x10000001, &Guid);
        ok(Result == CLDB_E_INDEX_NOTFOUND, "Result 0x%08lx\n", Result);
        IMetaDataTables_Release(Object);
    }
    FreeImage(Image);

    FillParts(&Parts);
    Parts.Blobs = CutBlobs;
    Parts.BlobsSize = sizeof(CutBlobs);
    Image = BuildImage(&Parts, &Size);
    Result = TryOpen(Image, Size, &IID_IMetaDataTables, (void **)&Object);
    ok(Result == S_OK, "Result 0x%08lx\n", Result);
    if (Object)
    {
        CheckBlob(Object, 3, COR_E_BADIMAGEFORMAT, 0, 0);
        CheckBlob(Object, 4, COR_E_BADIMAGEFORMAT, 0, 0);
        CheckBlob(Object, 6, S_OK, 1, 0x81);
        CheckBlob(Object, 7, COR_E_BADIMAGEFORMAT, 0, 0);
        IMetaDataTables_Release(Object);
    }
    FreeImage(Image);
}

static void
CheckAttribute(IMetaDataImport *Import, mdToken Token, HRESULT Expected)
{
    HRESULT Result = E_UNEXPECTED;
    const BYTE *Data;
    ULONG Size;

    StartSeh()
        Result = IMetaDataImport_GetCustomAttributeByName(Import, Token, L"Type", &Data, &Size);
    EndSeh(STATUS_SUCCESS)
    ok(Result == Expected, "Token 0x%08x: result 0x%08lx instead of 0x%08lx\n", Token, Result, Expected);
}

static void
TestRecords(void)
{
    mdToken Tokens[4] = {0}, Base = 0;
    HCORENUM Enum = NULL;
    IMetaDataImport *Import;
    IMetaDataTables *Object;
    METADATA_PARTS Parts;
    ULONG Size, Value, Count;
    HRESULT Result;
    BYTE *Image;

    FillParts(&Parts);
    Image = BuildImage(&Parts, &Size);
    Result = TryOpen(Image, Size, &IID_IMetaDataTables, (void **)&Object);
    ok(Result == S_OK, "Result 0x%08lx\n", Result);
    if (!Object)
    {
        FreeImage(Image);
        return;
    }
    Result = IMetaDataTables_QueryInterface(Object, &IID_IMetaDataImport, (void **)&Import);
    ok(Result == S_OK, "Result 0x%08lx\n", Result);

    /* The table of an index may be one that does not exist */
    Value = 0xdeadbeef;
    Result = IMetaDataTables_GetColumn(Object, TABLE_TYPEDEF, 3, 2, &Value);
    ok(Result == S_OK, "Result 0x%08lx\n", Result);
    ok(Value == mdTypeDefNil, "Token 0x%08lx\n", Value);
    Value = 0xdeadbeef;
    Result = IMetaDataTables_GetColumn(Object, TABLE_CUSTOMATTRIBUTE, 0, 4, &Value);
    ok(Result == S_OK, "Result 0x%08lx\n", Result);
    ok(Value == mdMethodDefNil, "Token 0x%08lx\n", Value);
    Value = 0xdeadbeef;
    Result = IMetaDataTables_GetColumn(Object, TABLE_CUSTOMATTRIBUTE, 1, 1, &Value);
    ok(Result == S_OK, "Result 0x%08lx\n", Result);
    ok(Value == 1, "Token 0x%08lx\n", Value);
    Result = IMetaDataImport_GetTypeDefProps(Import, 0x02000002, NULL, 0, NULL, NULL, &Base);
    ok(Result == S_OK, "Result 0x%08lx\n", Result);
    ok(Base == mdTypeRefNil, "Base 0x%08x\n", Base);

    /* No constructor, and constructors of a class without a name */
    CheckAttribute(Import, 0x02000001, COR_E_BADIMAGEFORMAT);
    CheckAttribute(Import, 0x02000002, COR_E_BADIMAGEFORMAT);
    CheckAttribute(Import, 0x02000003, COR_E_BADIMAGEFORMAT);

    /* Types without a method list stand behind the last methods */
    Count = 0;
    Result = IMetaDataImport_EnumMethods(Import, &Enum, 0x02000002, Tokens, ARRAYSIZE(Tokens), &Count);
    ok(Result == S_OK, "Result 0x%08lx\n", Result);
    ok(Count == 2, "%lu methods\n", Count);
    Count = 0;
    Result = IMetaDataImport_CountEnum(Import, Enum, &Count);
    ok(Result == S_OK, "Result 0x%08lx\n", Result);
    ok(Count == 2, "%lu methods\n", Count);
    IMetaDataImport_CloseEnum(Import, Enum);
    Enum = NULL;
    Count = 0xdeadbeef;
    Result = IMetaDataImport_EnumMethods(Import, &Enum, 0x02000003, Tokens, ARRAYSIZE(Tokens), &Count);
    ok(Result == S_FALSE, "Result 0x%08lx\n", Result);
    ok(Count == 0, "%lu methods\n", Count);
    IMetaDataImport_CloseEnum(Import, Enum);

    IMetaDataImport_Release(Import);
    IMetaDataTables_Release(Object);
    FreeImage(Image);
}

static void
TestParameters(void)
{
    IMetaDataDispenserEx *Dispenser = NULL;
    IMetaDataTables *Object;
    IMetaDataImport *Import;
    METADATA_PARTS Parts;
    WCHAR Path[MAX_PATH], File[MAX_PATH];
    HANDLE Handle;
    ULONG Size, Rows;
    IUnknown *Unknown;
    HRESULT Result;
    DWORD Written;
    BYTE *Image;

    FillParts(&Parts);
    Image = BuildImage(&Parts, &Size);

    /* The caller may change its memory after it asked for a copy */
    Result = OpenImageWithFlags(Image, Size, OPEN_COPY_MEMORY, &IID_IMetaDataImport, (void **)&Import);
    ok(Result == S_OK, "Result 0x%08lx\n", Result);
    if (Result == S_OK)
    {
        BYTE *Copy = CopyBytes(Image, Size);

        memset(Image, 0, Size);
        CheckTypeName(Import, "Copied memory");
        IMetaDataImport_Release(Import);
        FreeImage(Image);
        Image = Copy;
    }
    Result = OpenImageWithFlags(Image, Size, OPEN_TAKE_OWNERSHIP, &IID_IMetaDataImport, (void **)&Import);
    ok(Result == E_INVALIDARG, "Result 0x%08lx\n", Result);

    Result = MetaDataGetDispenser(&CLSID_CorMetaDataDispenser, &IID_IMetaDataDispenserEx, (void **)&Dispenser);
    ok(Result == S_OK, "Result 0x%08lx\n", Result);
    if (Result != S_OK)
    {
        FreeImage(Image);
        return;
    }
    StartSeh()
        Result = IMetaDataDispenserEx_OpenScopeOnMemory(Dispenser, Image, Size, OPEN_READ, &IID_IMetaDataTables, NULL);
        ok(Result == E_INVALIDARG, "Result 0x%08lx\n", Result);
        Result = IMetaDataDispenserEx_OpenScope(Dispenser, L"file", OPEN_READ, &IID_IMetaDataTables, NULL);
        ok(Result == E_INVALIDARG, "Result 0x%08lx\n", Result);
        Result = IMetaDataDispenserEx_OpenScope(Dispenser, NULL, OPEN_READ, &IID_IMetaDataTables, &Unknown);
        ok(Result == E_INVALIDARG, "Result 0x%08lx\n", Result);
        Result = IMetaDataDispenserEx_OpenScope(Dispenser, L"", OPEN_READ, &IID_IMetaDataTables, &Unknown);
        ok(Result == E_INVALIDARG, "Result 0x%08lx\n", Result);
    EndSeh(STATUS_SUCCESS)
    Unknown = (IUnknown *)Dispenser;
    Result = IMetaDataDispenserEx_OpenScopeOnMemory(Dispenser, Image, Size, OPEN_READ, &IID_IClassFactory, &Unknown);
    ok(Result == E_NOINTERFACE, "Result 0x%08lx\n", Result);
    ok(Unknown == NULL, "Object %p\n", Unknown);

    Result = IMetaDataDispenserEx_OpenScopeOnMemory(Dispenser, Image, Size, OPEN_READ, &IID_IMetaDataTables,
                                                    (IUnknown **)&Object);
    ok(Result == S_OK, "Result 0x%08lx\n", Result);
    if (Result == S_OK)
    {
        Unknown = (IUnknown *)Dispenser;
        Result = IMetaDataTables_QueryInterface(Object, &IID_IClassFactory, (void **)&Unknown);
        ok(Result == E_NOINTERFACE, "Result 0x%08lx\n", Result);
        ok(Unknown == NULL, "Object %p\n", Unknown);
        StartSeh()
            Rows = 0;
            Result = IMetaDataTables_GetTableInfo(Object, TABLE_TYPEDEF, NULL, &Rows, NULL, NULL, NULL);
            ok(Result == S_OK, "Result 0x%08lx\n", Result);
            ok(Rows == ARRAYSIZE(Tables.Types), "%lu rows\n", Rows);
            Result = IMetaDataTables_GetColumnInfo(Object, TABLE_TYPEDEF, 1, NULL, NULL, NULL, NULL);
            ok(Result == S_OK, "Result 0x%08lx\n", Result);
        EndSeh(STATUS_SUCCESS)
        IMetaDataTables_Release(Object);
    }

    GetTempPathW(ARRAYSIZE(Path), Path);
    if (GetTempFileNameW(Path, L"md", 0, File))
    {
        Result = IMetaDataDispenserEx_OpenScope(Dispenser, File, OPEN_READ, &IID_IMetaDataTables, &Unknown);
        ok(Result == CLDB_E_NO_DATA, "Result 0x%08lx\n", Result);

        /* Nobody may write to the file while it is read */
        Handle = CreateFileW(File, GENERIC_WRITE, SHARE_ALL, NULL, OPEN_EXISTING, 0, NULL);
        ok(Handle != INVALID_HANDLE_VALUE, "Error %lu\n", GetLastError());
        WriteFile(Handle, Image, Size, &Written, NULL);
        Result = IMetaDataDispenserEx_OpenScope(Dispenser, File, OPEN_READ, &IID_IMetaDataTables, &Unknown);
        ok(Result == HRESULT_FROM_WIN32(ERROR_SHARING_VIOLATION), "Result 0x%08lx\n", Result);
        ok(Unknown == NULL, "Object %p\n", Unknown);
        if (Result == S_OK)
            IUnknown_Release(Unknown);
        CloseHandle(Handle);

        /* But others may ask for the right to delete it, before and after */
        Handle = CreateFileW(File, DELETE, SHARE_ALL, NULL, OPEN_EXISTING, 0, NULL);
        ok(Handle != INVALID_HANDLE_VALUE, "Error %lu\n", GetLastError());
        Result = IMetaDataDispenserEx_OpenScope(Dispenser, File, OPEN_READ, &IID_IMetaDataTables, &Unknown);
        ok(Result == S_OK, "Result 0x%08lx\n", Result);
        CloseHandle(Handle);
        if (Result == S_OK)
        {
            Handle = CreateFileW(File, DELETE, SHARE_ALL, NULL, OPEN_EXISTING, 0, NULL);
            ok(Handle != INVALID_HANDLE_VALUE, "Error %lu\n", GetLastError());
            CloseHandle(Handle);
            IUnknown_Release(Unknown);
        }
        ok(DeleteFileW(File), "Error %lu\n", GetLastError());
        Result = IMetaDataDispenserEx_OpenScope(Dispenser, File, OPEN_READ, &IID_IMetaDataTables, &Unknown);
        ok(Result == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), "Result 0x%08lx\n", Result);
        ok(Unknown == NULL, "Object %p\n", Unknown);
    }
    IMetaDataDispenserEx_Release(Dispenser);
    FreeImage(Image);
}

START_TEST(DamagedFiles)
{
    TestLengths();
    TestHeaders();
    TestTables();
    TestUnusualFiles();
    TestHeaps();
    TestParameters();
    TestRecords();
}
