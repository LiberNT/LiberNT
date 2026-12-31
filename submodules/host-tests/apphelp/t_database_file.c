/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Database files, memory and names of the application compatibility library
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/appcompat/apphelp/sdbapi.c"
#include <pseh/pseh2.h>
#include "hostcheck.h"

#ifndef REG_MULTI_SZ
#define REG_EXPAND_SZ 2
#define REG_MULTI_SZ 7
#endif
#define INFORMATION_ALLOCATED 0x10000000
#define NO_INFORMATION ((PDB_INFORMATION)(ULONG_PTR)0x5555)
#define FILE_HANDLE ((HANDLE)0x100)
#define SECTION_HANDLE ((HANDLE)0x200)

ULONG g_ShimDebugLevel;

static BYTE Image[1024];
static ULONG ImageSize;
static BYTE HeapMark;
static LONG Allocations;
static LONG AllocationsUntilFailure;
static LONG NameStrings;
static LONG Tables;
static LONG OpenFiles;
static LONG OpenSections;
static LONG Views;
static LONG BadHandles;
static NTSTATUS OpenStatus;
static NTSTATUS SizeStatus;
static NTSTATUS SectionStatus;
static NTSTATUS MapStatus;
static WCHAR NtName[MAX_PATH];

BOOL WINAPIV ShimDbgPrint(SHIM_LOG_LEVEL Level, PCSTR FunctionName, PCSTR Format, ...) { return TRUE; }

PVOID NTAPI RtlCreateHeap(ULONG Flags, PVOID Base, SIZE_T Reserve, SIZE_T Commit, PVOID Lock, PRTL_HEAP_PARAMETERS Parameters)
{
    return &HeapMark;
}

HANDLE NTAPI RtlDestroyHeap(HANDLE Heap)
{
    HOST_CHECK(Heap == &HeapMark);
    return NULL;
}

PVOID NTAPI RtlAllocateHeap(PVOID Heap, ULONG Flags, SIZE_T Size)
{
    HOST_CHECK(Heap == &HeapMark && (Flags & HEAP_ZERO_MEMORY));
    if (AllocationsUntilFailure && !--AllocationsUntilFailure)
        return NULL;
    ++Allocations;
    return calloc(1, Size);
}

LOGICAL NTAPI RtlFreeHeap(PVOID Heap, ULONG Flags, PVOID Block)
{
    if (Block)
        --Allocations;
    free(Block);
    return TRUE;
}

BOOLEAN NTAPI RtlDosPathNameToNtPathName_U(PCWSTR Name, PUNICODE_STRING Nt, PCWSTR *Part, PRTL_RELATIVE_NAME_U Relative)
{
    PWSTR Buffer = malloc((wcslen(Name) + 5) * sizeof(WCHAR));

    wcscpy(Buffer, L"\\??\\");
    wcscat(Buffer, Name);
    RtlInitUnicodeString(Nt, Buffer);
    ++NameStrings;
    return TRUE;
}

VOID NTAPI RtlFreeUnicodeString(PUNICODE_STRING String)
{
    if (String->Buffer)
        --NameStrings;
    free(String->Buffer);
    String->Buffer = NULL;
}

static NTSTATUS Open(PHANDLE Handle, POBJECT_ATTRIBUTES Attributes)
{
    wcscpy(NtName, Attributes->ObjectName->Buffer);
    if (Attributes->ObjectName->Buffer[0] != '\\')
        return STATUS_OBJECT_PATH_SYNTAX_BAD;
    if (!NT_SUCCESS(OpenStatus))
        return OpenStatus;
    ++OpenFiles;
    *Handle = FILE_HANDLE;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtCreateFile(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, PIO_STATUS_BLOCK Io,
                            PLARGE_INTEGER Size, ULONG FileAttributes, ULONG Share, ULONG Disposition, ULONG Options,
                            PVOID Ea, ULONG EaLength)
{
    return Open(Handle, Attributes);
}

NTSTATUS NTAPI NtOpenFile(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, PIO_STATUS_BLOCK Io,
                          ULONG Share, ULONG Options)
{
    return Open(Handle, Attributes);
}

NTSTATUS NTAPI NtClose(HANDLE Handle)
{
    if (Handle == FILE_HANDLE)
        --OpenFiles;
    else if (Handle == SECTION_HANDLE)
        --OpenSections;
    else
        ++BadHandles;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtQueryInformationFile(HANDLE Handle, PIO_STATUS_BLOCK Io, PVOID Information, ULONG Length,
                                      FILE_INFORMATION_CLASS Class)
{
    if (!NT_SUCCESS(SizeStatus))
        return SizeStatus;
    ((PFILE_STANDARD_INFORMATION)Information)->EndOfFile.QuadPart = ImageSize;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtReadFile(HANDLE Handle, HANDLE Event, PIO_APC_ROUTINE Apc, PVOID Context, PIO_STATUS_BLOCK Io,
                          PVOID Buffer, ULONG Length, PLARGE_INTEGER Offset, PULONG Key)
{
    if (!Length)
        return STATUS_SUCCESS;
    if (!Buffer)
        return STATUS_ACCESS_VIOLATION;
    memcpy(Buffer, Image, Length);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtWriteFile(HANDLE Handle, HANDLE Event, PIO_APC_ROUTINE Apc, PVOID Context, PIO_STATUS_BLOCK Io,
                           PVOID Buffer, ULONG Length, PLARGE_INTEGER Offset, PULONG Key)
{
    memcpy(Image, Buffer, Length);
    ImageSize = Length;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtCreateSection(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, PLARGE_INTEGER Size,
                               ULONG Protection, ULONG Allocation, HANDLE File)
{
    if (!ImageSize)
        return STATUS_MAPPED_FILE_SIZE_ZERO;
    if (!NT_SUCCESS(SectionStatus))
        return SectionStatus;
    ++OpenSections;
    *Handle = SECTION_HANDLE;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtMapViewOfSection(HANDLE Section, HANDLE Process, PVOID *Base, ULONG_PTR ZeroBits, SIZE_T Commit,
                                  PLARGE_INTEGER Offset, PSIZE_T Size, SECTION_INHERIT Inherit, ULONG Type, ULONG Protect)
{
    if (!NT_SUCCESS(MapStatus))
        return MapStatus;
    ++Views;
    *Base = Image;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtUnmapViewOfSection(HANDLE Process, PVOID Base)
{
    --Views;
    return STATUS_SUCCESS;
}

void SdbpTableDestroy(struct SdbStringHashTable **pTable)
{
    HOST_CHECK(*pTable != NULL);
    SdbFree(*pTable);
    *pTable = NULL;
    --Tables;
}

BOOL WINAPI SdbTagIDToTagRef(HSDB hsdb, PDB pdb, TAGID tiWhich, TAGREF *ptrWhich)
{
    *ptrWhich = tiWhich;
    return TRUE;
}

static void Put(const void *Data, ULONG Size)
{
    memcpy(Image + ImageSize, Data, Size);
    ImageSize += Size;
}

static void PutTag(TAG Tag) { Put(&Tag, sizeof(Tag)); }
static void PutDword(DWORD Value) { Put(&Value, sizeof(Value)); }

static ULONG Begin(TAG Tag)
{
    PutTag(Tag);
    PutDword(0);
    return ImageSize;
}

static void End(ULONG Start)
{
    DWORD Size = ImageSize - Start;

    memcpy(Image + Start - sizeof(Size), &Size, sizeof(Size));
}

static void PutString(TAG Tag, PCWSTR Text)
{
    ULONG Start = Begin(Tag);

    Put(Text, (ULONG)(wcslen(Text) + 1) * sizeof(WCHAR));
    End(Start);
}

static void PutName(ULONG Offset)
{
    PutTag(TAG_NAME);
    PutDword(Offset);
}

static const GUID TestGuid = { 0x12345678, 0x9abc, 0xdef0, { 1, 2, 3, 4, 5, 6, 7, 8 } };

static TAGID LayerTag;

static void BuildImage(DWORD Major)
{
    static const PCWSTR Names[] = { L"Database", L"256Color", L"NUMBER", L"TEXT", L"BIG", L"EMPTY", L"value" };
    ULONG Offsets[ARRAYSIZE(Names)], Offset = 6, Root, Layer, Data;
    QWORD Big = 0x1122334455667788ULL;

    ImageSize = 0;
    memset(Image, 0, sizeof(Image));
    PutDword(Major);
    PutDword(1);
    Put("sdbf", 4);
    for (ULONG n = 0; n < ARRAYSIZE(Names); ++n)
    {
        Offsets[n] = Offset;
        Offset += 6 + (ULONG)(wcslen(Names[n]) + 1) * sizeof(WCHAR);
    }

    Root = Begin(TAG_DATABASE);
    PutName(Offsets[0]);
    Data = Begin(TAG_DATABASE_ID);
    Put(&TestGuid, sizeof(TestGuid));
    End(Data);
    LayerTag = ImageSize;
    Layer = Begin(TAG_LAYER);
    PutName(Offsets[1]);

    Data = Begin(TAG_DATA);
    PutName(Offsets[2]);
    PutTag(TAG_DATA_VALUETYPE);
    PutDword(REG_DWORD);
    PutTag(TAG_DATA_DWORD);
    PutDword(501);
    End(Data);

    Data = Begin(TAG_DATA);
    PutName(Offsets[3]);
    PutTag(TAG_DATA_VALUETYPE);
    PutDword(REG_SZ);
    PutTag(TAG_DATA_STRING);
    PutDword(Offsets[6]);
    End(Data);

    Data = Begin(TAG_DATA);
    PutName(Offsets[4]);
    PutTag(TAG_DATA_VALUETYPE);
    PutDword(REG_QWORD);
    PutTag(TAG_DATA_QWORD);
    Put(&Big, sizeof(Big));
    End(Data);

    Data = Begin(TAG_DATA);
    PutName(Offsets[5]);
    End(Data);

    End(Layer);
    End(Root);

    Root = Begin(TAG_STRINGTABLE);
    for (ULONG n = 0; n < ARRAYSIZE(Names); ++n)
        PutString(TAG_STRINGTABLE_ITEM, Names[n]);
    End(Root);
}

static void CheckBalance(PCSTR What)
{
    HOST_CHECK_MSG(Allocations == 0, "%s: %d allocations left", What, Allocations);
    HOST_CHECK_MSG(NameStrings == 0, "%s: %d names left", What, NameStrings);
    HOST_CHECK_MSG(OpenFiles == 0 && OpenSections == 0 && Views == 0, "%s: %d files, %d sections, %d views left",
                   What, OpenFiles, OpenSections, Views);
    HOST_CHECK_MSG(BadHandles == 0, "%s: closed %d handles it did not have", What, BadHandles);
    Allocations = NameStrings = OpenFiles = OpenSections = Views = BadHandles = AllocationsUntilFailure = 0;
}

static void TestDuplicate(void)
{
    BOOL Fault = FALSE;
    PWSTR Copy;

    Copy = SdbpStrDup(L"text");
    HOST_CHECK(Copy && !wcscmp(Copy, L"text"));
    SdbFree(Copy);
    HOST_CHECK(SdbpStrlen(L"text") == 4 && SdbpStrsize(L"text") == 10);

    AllocationsUntilFailure = 1;
    Copy = (PWSTR)1;
    _SEH2_TRY
    {
        Copy = SdbpStrDup(L"text");
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Fault = TRUE;
    }
    _SEH2_END;
    HOST_CHECK_MSG(!Fault, "string copy without memory: memory fault");
    HOST_CHECK(Copy == NULL);
    CheckBalance("string copy");
}

static void TestOpen(void)
{
    static const PATH_TYPE Types[] = { DOS_PATH, NT_PATH };
    DWORD High, Low;
    PDB Database;

    BuildImage(3);
    for (ULONG n = 0; n < ARRAYSIZE(Types); ++n)
    {
        Database = SdbOpenDatabase(Types[n] == DOS_PATH ? L"C:\\a.sdb" : L"\\??\\C:\\a.sdb", Types[n]);
        HOST_CHECK(Database != NULL);
        if (!Database)
            continue;
        HOST_CHECK(!wcscmp(NtName, L"\\??\\C:\\a.sdb"));
        HOST_CHECK(Database->major == 3 && Database->minor == 1 && Database->size == ImageSize);
        HOST_CHECK(IsEqualGUID(&Database->database_id, &TestGuid));
        HOST_CHECK(Database->database_name && !wcscmp(Database->database_name, L"Database"));
        SdbCloseDatabase(Database);
        CheckBalance("open");

        for (LONG i = 1; i <= 2; ++i)
        {
            AllocationsUntilFailure = i;
            HOST_CHECK(!SdbOpenDatabase(Types[n] == DOS_PATH ? L"C:\\a.sdb" : L"\\??\\C:\\a.sdb", Types[n]));
            CheckBalance(Types[n] == DOS_PATH ? "open a DOS path without memory" : "open an NT path without memory");
        }
    }

    HOST_CHECK(SdbGetDatabaseVersion(L"C:\\a.sdb", &High, &Low) && High == 3 && Low == 1);
    CheckBalance("version");

    OpenStatus = STATUS_OBJECT_NAME_NOT_FOUND;
    HOST_CHECK(!SdbOpenDatabase(L"C:\\a.sdb", DOS_PATH));
    HOST_CHECK(!SdbGetDatabaseVersion(L"C:\\a.sdb", &High, &Low) && High == 0 && Low == 0);
    OpenStatus = STATUS_SUCCESS;
    SizeStatus = STATUS_UNSUCCESSFUL;
    HOST_CHECK(!SdbOpenDatabase(L"C:\\a.sdb", DOS_PATH));
    SizeStatus = STATUS_SUCCESS;
    BuildImage(4);
    HOST_CHECK(!SdbOpenDatabase(L"C:\\a.sdb", DOS_PATH));
    BuildImage(2);
    Image[8] = 'x';
    HOST_CHECK(!SdbOpenDatabase(L"C:\\a.sdb", DOS_PATH));
    ImageSize = 11;
    HOST_CHECK(!SdbOpenDatabase(L"C:\\a.sdb", DOS_PATH));
    ImageSize = 0;
    HOST_CHECK(!SdbOpenDatabase(L"C:\\a.sdb", DOS_PATH));
    CheckBalance("files that are no database");
}

static void TestMap(void)
{
    MEMMAPPED Mapping;

    BuildImage(2);
    HOST_CHECK(SdbpOpenMemMappedFile(L"\\??\\C:\\a.exe", &Mapping));
    HOST_CHECK(Mapping.view == Image && Mapping.size == ImageSize);
    SdbpCloseMemMappedFile(&Mapping);
    HOST_CHECK(!Mapping.view && !Mapping.file && !Mapping.section);
    CheckBalance("map an NT path");

    HOST_CHECK(SdbpOpenMemMappedFile(L"C:\\a.exe", &Mapping) && !wcscmp(NtName, L"\\??\\C:\\a.exe"));
    SdbpCloseMemMappedFile(&Mapping);
    CheckBalance("map a DOS path");

    SizeStatus = STATUS_UNSUCCESSFUL;
    HOST_CHECK(!SdbpOpenMemMappedFile(L"C:\\a.exe", &Mapping));
    SizeStatus = STATUS_SUCCESS;
    CheckBalance("no size");
    SectionStatus = STATUS_UNSUCCESSFUL;
    HOST_CHECK(!SdbpOpenMemMappedFile(L"C:\\a.exe", &Mapping));
    SectionStatus = STATUS_SUCCESS;
    CheckBalance("no section");
    MapStatus = STATUS_UNSUCCESSFUL;
    HOST_CHECK(!SdbpOpenMemMappedFile(L"C:\\a.exe", &Mapping));
    MapStatus = STATUS_SUCCESS;
    CheckBalance("no view");
    OpenStatus = STATUS_ACCESS_DENIED;
    HOST_CHECK(!SdbpOpenMemMappedFile(L"C:\\a.exe", &Mapping));
    OpenStatus = STATUS_SUCCESS;
    CheckBalance("no access");

    ImageSize = 0;
    HOST_CHECK(SdbpOpenMemMappedFile(L"C:\\a.exe", &Mapping));
    HOST_CHECK(!Mapping.view && !Mapping.size);
    SdbpCloseMemMappedFile(&Mapping);
    CheckBalance("empty file");
}

static void TestData(void)
{
    DB_INFORMATION Information;
    WCHAR Text[16];
    DWORD Type, Size, Number = 0;
    QWORD Big = 0;
    PDB Database;
    SDB Handle = { 0 };
    TAGID Data;

    BuildImage(3);
    Database = SdbOpenDatabase(L"C:\\a.sdb", DOS_PATH);
    HOST_CHECK(Database != NULL);
    if (!Database)
        return;
    Handle.pdb = Database;
    HOST_CHECK(SdbGetLayerTagRef(&Handle, L"256color") == LayerTag);
    HOST_CHECK(SdbGetLayerTagRef(&Handle, L"Other") == TAGREF_NULL);

    Size = sizeof(Number);
    HOST_CHECK(SdbQueryDataExTagID(Database, LayerTag, L"NUMBER", &Type, &Number, &Size, &Data) == ERROR_SUCCESS);
    HOST_CHECK(Type == REG_DWORD && Size == sizeof(Number) && Number == 501 && Data > LayerTag);
    Size = sizeof(Text);
    HOST_CHECK(SdbQueryDataExTagID(Database, LayerTag, L"TEXT", &Type, Text, &Size, NULL) == ERROR_SUCCESS);
    HOST_CHECK(Type == REG_SZ && Size == sizeof(L"value") && !wcscmp(Text, L"value"));
    Size = sizeof(Big);
    HOST_CHECK(SdbQueryDataExTagID(Database, LayerTag, L"BIG", NULL, &Big, &Size, NULL) == ERROR_SUCCESS);
    HOST_CHECK(Size == sizeof(Big) && Big == 0x1122334455667788ULL);
    Size = 7;
    HOST_CHECK(SdbQueryDataExTagID(Database, LayerTag, L"BIG", &Type, &Big, &Size, NULL) == ERROR_INSUFFICIENT_BUFFER);
    HOST_CHECK(Size == sizeof(Big) && Type == REG_QWORD);
    HOST_CHECK(SdbQueryDataExTagID(Database, LayerTag, L"BIG", &Type, NULL, &Size, NULL) == ERROR_INSUFFICIENT_BUFFER);
    HOST_CHECK(SdbQueryDataExTagID(Database, LayerTag, L"BIG", &Type, &Big, NULL, NULL) == ERROR_INSUFFICIENT_BUFFER);
    HOST_CHECK(SdbQueryDataExTagID(Database, LayerTag, L"EMPTY", &Type, &Big, &Size, NULL) == ERROR_SUCCESS);
    HOST_CHECK(Size == 0 && Type == REG_NONE);
    Size = sizeof(Big);
    HOST_CHECK(SdbQueryDataExTagID(Database, LayerTag, L"NONE", &Type, &Big, &Size, NULL) == ERROR_NOT_FOUND);
    HOST_CHECK(SdbQueryDataExTagID(Database, LayerTag, NULL, &Type, &Big, &Size, NULL) == ERROR_INVALID_PARAMETER);

    HOST_CHECK(SdbGetDatabaseInformation(Database, &Information));
    HOST_CHECK(Information.dwMajor == 3 && Information.dwMinor == 1 && Information.dwFlags == DB_INFO_FLAGS_VALID_GUID);
    HOST_CHECK(IsEqualGUID(&Information.Id, &TestGuid) && !wcscmp(Information.Description, L"Database"));
    HOST_CHECK(!SdbGetDatabaseInformation(NULL, &Information) && !Information.dwMajor);
    SdbCloseDatabase(Database);
    CheckBalance("data");
}

static void TestInformation(void)
{
    PDB_INFORMATION Information = NO_INFORMATION;

    BuildImage(3);
    HOST_CHECK_MSG(SdbGetDatabaseInformationByName(L"C:\\a.sdb", &Information), "no information about a file");
    HOST_CHECK(OpenFiles == 0);
    if (Information && Information != NO_INFORMATION)
    {
        HOST_CHECK(Information->dwFlags == (DB_INFO_FLAGS_VALID_GUID | INFORMATION_ALLOCATED));
        HOST_CHECK(Information->dwMajor == 3 && Information->dwMinor == 1 && IsEqualGUID(&Information->Id, &TestGuid));
        HOST_CHECK(Information->Description && !wcscmp(Information->Description, L"Database"));
        SdbFreeDatabaseInformation(Information);
    }
    CheckBalance("information about a file");

    ImageSize = 12;
    HOST_CHECK(SdbGetDatabaseInformationByName(L"C:\\a.sdb", &Information));
    if (Information && Information != NO_INFORMATION)
    {
        HOST_CHECK(Information->dwFlags == INFORMATION_ALLOCATED && !Information->Description);
        SdbFreeDatabaseInformation(Information);
    }
    CheckBalance("information about an empty database");

    Information = NO_INFORMATION;
    BuildImage(3);
    for (LONG i = 1; i <= 3; ++i)
    {
        AllocationsUntilFailure = i;
        HOST_CHECK(!SdbGetDatabaseInformationByName(L"C:\\a.sdb", &Information));
        CheckBalance("information without memory");
    }
    Image[8] = 'x';
    HOST_CHECK(!SdbGetDatabaseInformationByName(L"C:\\a.sdb", &Information));
    OpenStatus = STATUS_OBJECT_NAME_NOT_FOUND;
    HOST_CHECK(!SdbGetDatabaseInformationByName(L"C:\\a.sdb", &Information));
    OpenStatus = STATUS_SUCCESS;
    HOST_CHECK_MSG(Information == NO_INFORMATION, "a failed query changed the pointer to %p", Information);
    CheckBalance("no information");
}

static void TestForeignInformation(void)
{
    DB_INFORMATION Information = { 0 };

    SdbFreeDatabaseInformation(NULL);
    SdbFreeDatabaseInformation(&Information);
    HOST_CHECK(!Information.dwFlags && !Allocations);
}

#define NO_TYPE ~0u

static void TestOddValues(void)
{
    static const struct
    {
        PCSTR Name;
        DWORD Type;
        TAG Tag;
        DWORD Present;
        DWORD Claimed;
        DWORD Buffer;
        DWORD Result;
        DWORD Size;
    } Cases[] =
    {
        { "no type", NO_TYPE, TAG_DATA_DWORD, 4, 0, 8, ERROR_SUCCESS, 0 },
        { "no type, no buffer", NO_TYPE, TAG_DATA_DWORD, 4, 0, 0, ERROR_SUCCESS, 0 },
        { "type without a value", REG_NONE, TAG_DATA_DWORD, 4, 0, 8, ERROR_SUCCESS, 0 },
        { "number missing", REG_DWORD, TAG_NULL, 0, 0, 8, ERROR_NOT_FOUND },
        { "number of another size", REG_DWORD, TAG_DATA_QWORD, 8, 0, 8, ERROR_NOT_FOUND },
        { "big number missing", REG_QWORD, TAG_DATA_DWORD, 4, 0, 8, ERROR_NOT_FOUND },
        { "text missing", REG_SZ, TAG_DATA_DWORD, 4, 0, 8, ERROR_NOT_FOUND },
        { "text outside the table", REG_SZ, TAG_DATA_STRING, 4, 0, 8, ERROR_NOT_FOUND },
        { "bytes missing", REG_BINARY, TAG_DATA_DWORD, 4, 0, 8, ERROR_NOT_FOUND },
        { "bytes", REG_BINARY, TAG_DATA_BITS, 5, 5, 8, ERROR_SUCCESS, 5 },
        { "bytes, buffer too small", REG_BINARY, TAG_DATA_BITS, 5, 5, 4, ERROR_INSUFFICIENT_BUFFER, 5 },
        { "no bytes", REG_BINARY, TAG_DATA_BITS, 0, 0, 8, ERROR_SUCCESS, 0 },
        { "bytes cut off", REG_BINARY, TAG_DATA_BITS, 4, 6, 8, ERROR_NOT_FOUND },
        { "expandable text", REG_EXPAND_SZ, TAG_DATA_STRING, 4, 0, 8, ERROR_INTERNAL_DB_CORRUPTION },
        { "list of texts", REG_MULTI_SZ, TAG_DATA_STRING, 4, 0, 8, ERROR_INTERNAL_DB_CORRUPTION },
        { "wrong type", 0x80000001, TAG_DATA_DWORD, 4, 0, 8, ERROR_INTERNAL_DB_CORRUPTION },
    };
    static const BYTE Bytes[8] = { 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88 };
    DWORD Type, Size, Result;
    ULONG Table, List;
    TAGID Entry, Data;
    PDB Database;
    BYTE Value[8];

    for (ULONG n = 0; n < ARRAYSIZE(Cases); ++n)
    {
        BOOL Answered = Cases[n].Result == ERROR_SUCCESS || Cases[n].Result == ERROR_INSUFFICIENT_BUFFER;
        DWORD Expected = Cases[n].Type == NO_TYPE ? REG_NONE : Cases[n].Type;

        BuildImage(3);
        ImageSize = 12;
        Table = Begin(TAG_STRINGTABLE);
        PutString(TAG_STRINGTABLE_ITEM, L"ODD");
        End(Table);
        Entry = ImageSize;
        List = Begin(TAG_DATA);
        PutName(6);
        if (Cases[n].Type != NO_TYPE)
        {
            PutTag(TAG_DATA_VALUETYPE);
            PutDword(Cases[n].Type);
        }
        if (Cases[n].Tag != TAG_NULL)
            PutTag(Cases[n].Tag);
        if (Cases[n].Tag == TAG_DATA_BITS)
            PutDword(Cases[n].Claimed);
        Put(Bytes, Cases[n].Present);
        End(List);

        Database = SdbOpenDatabase(L"C:\\a.sdb", DOS_PATH);
        HOST_CHECK(Database != NULL);
        if (!Database)
            continue;
        memset(Value, 0xaa, sizeof(Value));
        Size = Cases[n].Buffer;
        Type = Data = 0x5555;
        Result = SdbQueryDataExTagID(Database, TAGID_ROOT, L"ODD", &Type, Size ? Value : NULL, &Size, &Data);
        HOST_CHECK_MSG(Result == Cases[n].Result, "%s: returned %u, expected %u", Cases[n].Name, Result, Cases[n].Result);
        HOST_CHECK_MSG(Type == (Answered ? Expected : 0x5555), "%s: type %#x", Cases[n].Name, Type);
        HOST_CHECK_MSG(Size == (Answered ? Cases[n].Size : Cases[n].Buffer), "%s: %u bytes", Cases[n].Name, Size);
        HOST_CHECK_MSG(Data == (Answered ? Entry : 0x5555), "%s: entry %#x", Cases[n].Name, Data);
        if (Cases[n].Result == ERROR_SUCCESS)
            HOST_CHECK_MSG(!memcmp(Value, Bytes, Cases[n].Size), "%s: wrong bytes", Cases[n].Name);
        if (Cases[n].Buffer)
            HOST_CHECK_MSG(Value[Cases[n].Buffer - 1] == 0xaa, "%s: wrote behind the value", Cases[n].Name);

        HOST_CHECK_MSG(SdbQueryDataExTagID(Database, TAGID_ROOT, L"ODD", &Type, NULL, NULL, &Data) == ERROR_INVALID_PARAMETER,
                       "%s: neither buffer nor size", Cases[n].Name);
        HOST_CHECK(SdbQueryDataExTagID(Database, TAGID_ROOT, L"OTHER", NULL, NULL, NULL, NULL) == ERROR_INVALID_PARAMETER);
        SdbCloseDatabase(Database);
    }
    CheckBalance("odd values");
}

static void TestCutValues(void)
{
    static const struct { DWORD Type; TAG Tag; DWORD Size; } Kinds[] =
    {
        { REG_DWORD, TAG_DATA_DWORD, sizeof(DWORD) }, { REG_QWORD, TAG_DATA_QWORD, sizeof(QWORD) },
    };
    QWORD Value;
    DWORD Type, Size;
    ULONG Table, List;
    PDB Database;

    for (ULONG n = 0; n < ARRAYSIZE(Kinds); ++n)
    {
        for (DWORD Present = 0; Present < Kinds[n].Size; ++Present)
        {
            BuildImage(3);
            ImageSize = 12;
            Table = Begin(TAG_STRINGTABLE);
            PutString(TAG_STRINGTABLE_ITEM, L"CUT");
            End(Table);
            List = Begin(TAG_DATA);
            PutName(6);
            PutTag(TAG_DATA_VALUETYPE);
            PutDword(Kinds[n].Type);
            PutTag(Kinds[n].Tag);
            Value = 0x1122334455667788ULL;
            Put(&Value, Present);
            End(List);

            Database = SdbOpenDatabase(L"C:\\a.sdb", DOS_PATH);
            HOST_CHECK(Database != NULL);
            if (!Database)
                continue;
            Value = ~0ULL;
            Size = sizeof(Value);
            Type = 0;
            HOST_CHECK_MSG(SdbQueryDataExTagID(Database, TAGID_ROOT, L"CUT", &Type, &Value, &Size, NULL) == ERROR_SUCCESS,
                           "type %u with %u bytes: the query fails", Kinds[n].Type, Present);
            HOST_CHECK_MSG(Type == Kinds[n].Type && Size == Kinds[n].Size, "type %u with %u bytes: type %u, %u bytes",
                           Kinds[n].Type, Present, Type, Size);
            HOST_CHECK_MSG(Value == (Kinds[n].Size == sizeof(Value) ? 0 : ~0ULL << 32), "type %u with %u bytes: value %llx",
                           Kinds[n].Type, Present, (unsigned long long)Value);
            SdbCloseDatabase(Database);
        }
    }
    CheckBalance("cut values");
}

static void TestNames(void)
{
    static const struct { TAG Tag; PCWSTR Name; } Cases[] =
    {
        { TAG_NULL, L"NULL" }, { TAG_INCLUDE, L"INCLUDE" }, { TAG_TAG, L"TAG" }, { TAG_TAGID, L"TAGID" },
        { TAG_FILESIZE, L"FILESIZE" }, { TAG_NAME, L"NAME" }, { TAG_DATABASE, L"DATABASE" }, { TAG_INDEX, L"INDEX" },
        { TAG_STRINGTABLE_ITEM, L"STRINGTABLE_ITEM" }, { TAG_EXE_ID, L"EXE_ID" }, { TAG_INDEX_BITS, L"INDEX_BITS" },
        { 0x2001, L"InvalidTag" }, { 0x7fff, L"InvalidTag" }, { TAG_OS_PLATFORM, L"GUEST_TARGET_PLATFORM" },
    };
    GUID Guid;

    for (ULONG n = 0; n < ARRAYSIZE(Cases); ++n)
        HOST_CHECK_MSG(!wcscmp(SdbTagToString(Cases[n].Tag), Cases[n].Name), "tag %#x", Cases[n].Tag);

    HOST_CHECK(SdbMakeIndexKeyFromString(L"notepad.exe") == 0x4e4f54455041442eLL);
    HOST_CHECK(SdbMakeIndexKeyFromString(L"ab") == 0x4142000000000000LL && SdbMakeIndexKeyFromString(L"") == 0);
    HOST_CHECK(SdbMakeIndexKeyFromString(L"\x1234\x5600z") == 0x3412565a00000000LL);

    HOST_CHECK(SdbGetStandardDatabaseGUID(SDB_DATABASE_MAIN_SHIM, &Guid) && Guid.Data1 == 0x11111111);
    HOST_CHECK(SdbGetStandardDatabaseGUID(SDB_DATABASE_MAIN_MSI, &Guid) && Guid.Data1 == 0xd8ff6d16);
    HOST_CHECK(SdbGetStandardDatabaseGUID(SDB_DATABASE_MAIN_DRIVERS, &Guid) && Guid.Data1 == 0xf9ab2228);
    HOST_CHECK(SdbGetStandardDatabaseGUID(SDB_DATABASE_MAIN_SHIM, NULL) && !SdbGetStandardDatabaseGUID(0, &Guid));
    HOST_CHECK(SdbGetStandardDatabaseGUID(SDB_DATABASE_MAIN_SHIM | HID_DOS_PATHS, &Guid) && Guid.Data1 == 0x11111111);
    HOST_CHECK(!SdbGetStandardDatabaseGUID(SDB_DATABASE_SHIM, &Guid) && !SdbGetStandardDatabaseGUID(0x80010000, &Guid));
    HOST_CHECK_MSG(!SdbGetStandardDatabaseGUID(SDB_DATABASE_MAIN_MSI | 0x200000, &Guid), "a type with another bit is taken for a main database");
    memset(&Guid, 0, sizeof(Guid));
    HOST_CHECK(SdbIsNullGUID(NULL) && SdbIsNullGUID(&Guid) && !SdbIsNullGUID(&TestGuid));
    HOST_CHECK(SdbpCheckTagType(TAG_NAME, TAG_TYPE_STRINGREF) && !SdbpCheckTagType(TAG_NAME, TAG_TYPE_STRING));
}

static void TestWrite(void)
{
    static const BYTE Data[] = { 1, 2, 3, 4 };
    PDB Database = SdbpCreate(L"C:\\a.sdb", DOS_PATH, TRUE);

    HOST_CHECK(Database && Database->for_write);
    if (!Database)
        return;
    Database->data = SdbAlloc(16);
    memcpy(Database->data, Data, sizeof(Data));
    Database->write_iter = sizeof(Data);
    SdbpFlush(Database);
    HOST_CHECK(ImageSize == sizeof(Data) && !memcmp(Image, Data, sizeof(Data)));
    Database->string_buffer = SdbAlloc(sizeof(*Database));
    Database->string_buffer->data = SdbAlloc(16);
    Database->string_lookup = SdbAlloc(16);
    Tables = 1;
    SdbCloseDatabase(Database);
    HOST_CHECK(Tables == 0);
    SdbCloseDatabase(NULL);
    CheckBalance("write");
}

int main(void)
{
    SdbpCreateHeap();
    TestDuplicate();
    TestOpen();
    TestMap();
    TestData();
    TestInformation();
    TestForeignInformation();
    TestOddValues();
    TestCutValues();
    TestNames();
    TestWrite();
    SdbpDeleteHeap();
    return HOST_CHECK_DONE();
}
