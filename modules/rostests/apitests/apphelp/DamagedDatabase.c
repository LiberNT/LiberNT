/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tags of a damaged application compatibility database
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <pseh/pseh2.h>
#include <wine/test.h>

#define TAG_SIZE                0x4001
#define TAG_NAME                0x6001
#define TAG_DATABASE            0x7001
#define TAG_DATABASE_ID         0x9007
#define TAG_LIST                0x7001
#define TAG_LIST_ITEM           0x700b
#define TAG_DATA                0x700f
#define TAG_DATA_VALUETYPE      0x4018
#define TAG_DATA_DWORD          0x4019
#define TAG_DATA_QWORD          0x5007
#define TAG_DATA_STRING         0x601e
#define TAG_DATA_BITS           0x9005
#define TAG_STRINGTABLE         0x7801
#define TAG_STRINGTABLE_ITEM    0x8801
#define TAG_BINARY              0x9004
#define HEAD_SIZE               6
#define MAX_STEPS               1000
#define NO_TYPE                 ~0ul
#define HID_DOS_PATHS           0x1
#define HID_DATABASE_FULLPATH   0x2
#define INFORMATION_GUID        0x1
#define INFORMATION_ALLOCATED   0x10000000

typedef struct _INFORMATION
{
    DWORD Flags;
    DWORD Major;
    DWORD Minor;
    PCWSTR Description;
    GUID Id;
} INFORMATION, *PINFORMATION;

typedef DWORD TAGID;
typedef PVOID (WINAPI *OPEN_DATABASE)(LPCWSTR, DWORD);
typedef VOID (WINAPI *CLOSE_DATABASE)(PVOID);
typedef TAGID (WINAPI *GET_FIRST_CHILD)(PVOID, TAGID);
typedef TAGID (WINAPI *GET_NEXT_CHILD)(PVOID, TAGID, TAGID);
typedef BOOL (WINAPI *READ_STRING_TAG)(PVOID, TAGID, LPWSTR, DWORD);
typedef LPWSTR (WINAPI *GET_STRING_TAG_PTR)(PVOID, TAGID);
typedef BOOL (WINAPI *READ_BINARY_TAG)(PVOID, TAGID, PBYTE, DWORD);
typedef DWORD (WINAPI *QUERY_DATA)(PVOID, TAGID, LPCWSTR, LPDWORD, LPVOID, LPDWORD, TAGID *);
typedef PVOID (WINAPI *INIT_DATABASE)(DWORD, LPCWSTR);
typedef VOID (WINAPI *RELEASE_DATABASE)(PVOID);
typedef BOOL (WINAPI *GET_INFORMATION)(PCWSTR, PINFORMATION *);
typedef VOID (WINAPI *FREE_INFORMATION)(PINFORMATION);

static OPEN_DATABASE OpenDatabase;
static CLOSE_DATABASE CloseDatabase;
static GET_FIRST_CHILD GetFirstChild;
static GET_NEXT_CHILD GetNextChild;
static READ_STRING_TAG ReadStringTag;
static GET_STRING_TAG_PTR GetStringTagPtr;
static READ_BINARY_TAG ReadBinaryTag;
static QUERY_DATA QueryData;
static QUERY_DATA QueryDataByReference;
static INIT_DATABASE InitDatabase;
static RELEASE_DATABASE ReleaseDatabase;
static GET_INFORMATION GetInformation;
static FREE_INFORMATION FreeInformation;

static BYTE Image[512];
static ULONG ImageSize;
static WCHAR FileName[MAX_PATH];

static VOID Put(const VOID *Data, ULONG Size)
{
    CopyMemory(Image + ImageSize, Data, Size);
    ImageSize += Size;
}

static TAGID PutDword(WORD Tag, DWORD Value)
{
    TAGID Start = ImageSize;

    Put(&Tag, sizeof(Tag));
    Put(&Value, sizeof(Value));
    return Start;
}

static TAGID PutText(PCWSTR Text)
{
    TAGID Start = PutDword(TAG_STRINGTABLE_ITEM, (DWORD)(wcslen(Text) + 1) * sizeof(WCHAR));

    Put(Text, (ULONG)(wcslen(Text) + 1) * sizeof(WCHAR));
    return Start;
}

static VOID End(TAGID List)
{
    DWORD Size = ImageSize - List - HEAD_SIZE;

    CopyMemory(Image + List + sizeof(WORD), &Size, sizeof(Size));
}

static VOID Begin(VOID)
{
    static const DWORD Version[] = { 2, 1 };

    ImageSize = 0;
    Put(Version, sizeof(Version));
    Put("sdbf", 4);
}

static VOID PutStringTable(VOID)
{
    TAGID Table = PutDword(TAG_STRINGTABLE, 0);

    PutText(L"text");
    End(Table);
}

static PVOID Load(VOID)
{
    HANDLE File = CreateFileW(FileName, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    PVOID Database;
    DWORD Written;

    ok(File != INVALID_HANDLE_VALUE && WriteFile(File, Image, ImageSize, &Written, NULL), "No file, error %lu\n", GetLastError());
    CloseHandle(File);
    Database = OpenDatabase(FileName, 0);
    ok(Database != NULL, "The database is refused\n");
    return Database;
}

static ULONG Count(PVOID Database, TAGID Parent)
{
    ULONG Steps = 0;
    TAGID Child;

    for (Child = GetFirstChild(Database, Parent); Child && Steps < MAX_STEPS; Child = GetNextChild(Database, Parent, Child))
        ++Steps;
    return Steps;
}

static VOID TestChildren(VOID)
{
    static const DWORD Sizes[] = { 0xfffffffa, 0xffffffff, 0xfffffff9, 0xfffffff4, 0xfffffff0, 0x7fffffff, 1000 };
    PVOID Database;
    TAGID List;
    ULONG n;

    for (n = 0; n < _countof(Sizes); ++n)
    {
        Begin();
        PutStringTable();
        List = PutDword(TAG_LIST, 0);
        PutDword(TAG_SIZE, 1);
        PutDword(TAG_LIST_ITEM, Sizes[n]);
        PutDword(TAG_SIZE, 1);
        End(List);
        Database = Load();
        if (!Database)
            continue;
        ok(Count(Database, List) == 2, "Child of size %#lx: %lu children\n", Sizes[n], Count(Database, List));
        CloseDatabase(Database);
    }

    for (n = 0; n <= 7; n += 7)
    {
        Begin();
        PutStringTable();
        List = PutDword(TAG_LIST, 12 + n);
        PutDword(TAG_SIZE, 1);
        PutDword(TAG_SIZE, 2);
        Database = Load();
        if (!Database)
            continue;
        ok(Count(Database, List) == 2, "List %lu bytes longer than the file: %lu children\n", n, Count(Database, List));
        CloseDatabase(Database);
    }

    Begin();
    PutStringTable();
    List = PutDword(TAG_LIST, 0);
    PutDword(TAG_SIZE, 1);
    Database = Load();
    if (Database)
    {
        ok_int(Count(Database, List), 0);
        ok_int(Count(Database, 0), 3);
        CloseDatabase(Database);
    }
}

static VOID TestStrings(VOID)
{
    static const DWORD Offsets[] = { HEAD_SIZE, 0, 0x10000000, 0x7fffffff, 0xffffffff, 4096, 20 };
    TAGID References[_countof(Offsets)], Table;
    WCHAR Text[16];
    PVOID Database;
    ULONG n;

    Begin();
    for (n = 0; n < _countof(Offsets); ++n)
        References[n] = PutDword(TAG_NAME, Offsets[n]);
    Table = PutDword(TAG_STRINGTABLE, 0);
    PutText(L"text");
    PutDword(TAG_SIZE, 1);
    End(Table);
    Database = Load();
    if (!Database)
        return;
    for (n = 0; n < _countof(Offsets); ++n)
    {
        PWSTR Pointer = GetStringTagPtr(Database, References[n]);
        BOOL Read = ReadStringTag(Database, References[n], Text, _countof(Text));

        ok((Pointer != NULL) == (n == 0), "Reference %#lx: pointer %p\n", Offsets[n], Pointer);
        ok(Read == (n == 0), "Reference %#lx: read %d\n", Offsets[n], Read);
    }
    CloseDatabase(Database);
}

static VOID TestBinary(VOID)
{
    PVOID Database;
    TAGID Empty, Odd, Last;
    BYTE Data[8];

    Begin();
    Empty = PutDword(TAG_BINARY, 0);
    Odd = PutDword(TAG_BINARY, 3);
    Put("123", 4);
    PutDword(TAG_SIZE, 1);
    Last = PutDword(TAG_BINARY, 8);
    Put("1234", 4);
    Database = Load();
    if (!Database)
        return;
    ok_int(ReadBinaryTag(Database, Empty, Data, sizeof(Data)), TRUE);
    ok_int(ReadBinaryTag(Database, Odd, Data, 3), TRUE);
    ok_int(ReadBinaryTag(Database, Odd, Data, 2), FALSE);
    ok_int(ReadBinaryTag(Database, Last, Data, sizeof(Data)), FALSE);
    ok_int(GetNextChild(Database, 0, Odd), Odd + HEAD_SIZE + 4);
    CloseDatabase(Database);
}

static VOID TestOddValues(VOID)
{
    static const struct
    {
        PCSTR Name;
        DWORD Type;
        WORD Tag;
        DWORD Present;
        DWORD Buffer;
        DWORD Result;
        DWORD Size;
    } Cases[] =
    {
        { "no type", NO_TYPE, TAG_DATA_DWORD, 4, 8, ERROR_SUCCESS, 0 },
        { "no type, no buffer", NO_TYPE, TAG_DATA_DWORD, 4, 0, ERROR_SUCCESS, 0 },
        { "type without a value", REG_NONE, TAG_DATA_DWORD, 4, 8, ERROR_SUCCESS, 0 },
        { "number missing", REG_DWORD, 0, 0, 8, ERROR_NOT_FOUND },
        { "number of another size", REG_DWORD, TAG_DATA_QWORD, 8, 8, ERROR_NOT_FOUND },
        { "big number missing", REG_QWORD, TAG_DATA_DWORD, 4, 8, ERROR_NOT_FOUND },
        { "text missing", REG_SZ, TAG_DATA_DWORD, 4, 8, ERROR_NOT_FOUND },
        { "text outside the table", REG_SZ, TAG_DATA_STRING, 4, 8, ERROR_NOT_FOUND },
        { "bytes missing", REG_BINARY, TAG_DATA_DWORD, 4, 8, ERROR_NOT_FOUND },
        { "bytes", REG_BINARY, TAG_DATA_BITS, 5, 8, ERROR_SUCCESS, 5 },
        { "bytes, buffer too small", REG_BINARY, TAG_DATA_BITS, 5, 4, ERROR_INSUFFICIENT_BUFFER, 5 },
        { "no bytes", REG_BINARY, TAG_DATA_BITS, 0, 8, ERROR_SUCCESS, 0 },
        { "expandable text", REG_EXPAND_SZ, TAG_DATA_STRING, 4, 8, ERROR_INTERNAL_DB_CORRUPTION },
        { "list of texts", REG_MULTI_SZ, TAG_DATA_STRING, 4, 8, ERROR_INTERNAL_DB_CORRUPTION },
        { "wrong type", 0x80000001, TAG_DATA_DWORD, 4, 8, ERROR_INTERNAL_DB_CORRUPTION },
    };
    static const BYTE Bytes[8] = { 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88 };
    DWORD Type, Size, Result;
    PVOID Database;
    TAGID List, Data;
    BYTE Value[8];
    ULONG n;

    for (n = 0; n < _countof(Cases); ++n)
    {
        BOOL Answered = Cases[n].Result == ERROR_SUCCESS || Cases[n].Result == ERROR_INSUFFICIENT_BUFFER;

        Begin();
        PutStringTable();
        List = PutDword(TAG_DATA, 0);
        PutDword(TAG_NAME, HEAD_SIZE);
        if (Cases[n].Type != NO_TYPE)
            PutDword(TAG_DATA_VALUETYPE, Cases[n].Type);
        if (Cases[n].Tag == TAG_DATA_BITS)
            PutDword(Cases[n].Tag, Cases[n].Present);
        else if (Cases[n].Tag)
            Put(&Cases[n].Tag, sizeof(WORD));
        Put(Bytes, Cases[n].Present);
        End(List);
        PutDword(TAG_SIZE, 1);
        Database = Load();
        if (!Database)
            continue;

        ZeroMemory(Value, sizeof(Value));
        Size = Cases[n].Buffer;
        Type = Data = 0x5555;
        Result = QueryData(Database, 0, L"text", &Type, Size ? Value : NULL, &Size, &Data);
        ok(Result == Cases[n].Result, "%s: error %lu, expected %lu\n", Cases[n].Name, Result, Cases[n].Result);
        if (Answered)
        {
            ok(Type == (Cases[n].Type == NO_TYPE ? REG_NONE : Cases[n].Type), "%s: type %#lx\n", Cases[n].Name, Type);
            ok(Size == Cases[n].Size, "%s: %lu bytes\n", Cases[n].Name, Size);
            ok(Data == List, "%s: entry %#lx, expected %#lx\n", Cases[n].Name, Data, List);
        }
        else
        {
            ok(Type == 0x5555 && Size == Cases[n].Buffer && Data == 0x5555, "%s: type %#lx, %lu bytes, entry %#lx\n",
               Cases[n].Name, Type, Size, Data);
        }
        if (Cases[n].Result == ERROR_SUCCESS)
            ok(!memcmp(Value, Bytes, Cases[n].Size), "%s: wrong bytes\n", Cases[n].Name);

        Result = QueryData(Database, 0, L"text", &Type, NULL, NULL, &Data);
        ok(Result == ERROR_INVALID_PARAMETER, "%s: neither buffer nor size: error %lu\n", Cases[n].Name, Result);
        CloseDatabase(Database);
    }
}

static VOID TestReference(VOID)
{
    DWORD Type, Value, Size = sizeof(Value), Result;
    TAGID List, Data;
    PVOID Handle;

    Begin();
    PutStringTable();
    List = PutDword(TAG_DATA, 0);
    PutDword(TAG_NAME, HEAD_SIZE);
    PutDword(TAG_DATA_VALUETYPE, REG_DWORD);
    PutDword(TAG_DATA_DWORD, 501);
    End(List);
    Handle = Load();
    if (!Handle)
        return;
    CloseDatabase(Handle);

    Handle = InitDatabase(HID_DOS_PATHS | HID_DATABASE_FULLPATH, FileName);
    if (!Handle)
    {
        skip("The database is not taken, error %lu\n", GetLastError());
        return;
    }
    Result = QueryDataByReference(Handle, 0, L"text", &Type, &Value, &Size, &Data);
    ok(Result == ERROR_SUCCESS && Value == 501, "error %lu, value %lu\n", Result, Value);
    Result = QueryDataByReference(Handle, 0x20000000, L"text", &Type, &Value, &Size, &Data);
    ok(Result == ERROR_INVALID_PARAMETER, "reference into a missing database: error %lu\n", Result);
    ReleaseDatabase(Handle);
}

static VOID TestCutValues(VOID)
{
    static const struct { DWORD Type; WORD Tag; DWORD Size; } Kinds[] =
    {
        { REG_DWORD, TAG_DATA_DWORD, sizeof(DWORD) }, { REG_QWORD, TAG_DATA_QWORD, sizeof(ULONGLONG) },
    };
    ULONGLONG Value;
    DWORD Type, Size, Present, Result;
    TAGID List;
    PVOID Database;
    ULONG n;

    for (n = 0; n < _countof(Kinds); ++n)
    {
        for (Present = 0; Present < Kinds[n].Size; ++Present)
        {
            Begin();
            PutStringTable();
            List = PutDword(TAG_DATA, 0);
            PutDword(TAG_NAME, HEAD_SIZE);
            PutDword(TAG_DATA_VALUETYPE, Kinds[n].Type);
            Put(&Kinds[n].Tag, sizeof(WORD));
            Value = 0x1122334455667788ULL;
            Put(&Value, Present);
            End(List);
            Database = Load();
            if (!Database)
                continue;
            Value = ~0ULL;
            Size = sizeof(Value);
            Type = REG_NONE;
            Result = QueryData(Database, 0, L"text", &Type, &Value, &Size, NULL);
            ok(Result == ERROR_SUCCESS, "Type %lu with %lu bytes: error %lu\n", Kinds[n].Type, Present, Result);
            ok(Type == Kinds[n].Type && Size == Kinds[n].Size, "Type %lu with %lu bytes: type %lu, %lu bytes\n",
               Kinds[n].Type, Present, Type, Size);
            /* The bytes behind the number are not defined */
            ok((DWORD)Value == 0, "Type %lu with %lu bytes: value %I64x\n", Kinds[n].Type, Present, Value);
            ok(Kinds[n].Size < sizeof(Value) || Value >> 32 == 0, "Type %lu with %lu bytes: value %I64x\n",
               Kinds[n].Type, Present, Value);
            CloseDatabase(Database);
        }
    }
}

static VOID TestInformation(VOID)
{
    static const GUID Id = { 0x12345678, 0x9abc, 0xdef0, { 1, 2, 3, 4, 5, 6, 7, 8 } };
    PINFORMATION Untouched = (PINFORMATION)(ULONG_PTR)0x5555, Information = Untouched;
    INFORMATION Foreign = { 0 };
    PVOID Database;
    TAGID Root;

    Begin();
    Root = PutDword(TAG_DATABASE, 0);
    PutDword(TAG_NAME, HEAD_SIZE);
    PutDword(TAG_DATABASE_ID, sizeof(Id));
    Put(&Id, sizeof(Id));
    End(Root);
    PutStringTable();
    Database = Load();
    if (!Database)
        return;
    CloseDatabase(Database);

    ok_int(GetInformation(FileName, &Information), TRUE);
    if (Information && Information != Untouched)
    {
        ok(Information->Flags == (INFORMATION_GUID | INFORMATION_ALLOCATED), "Flags %#lx\n", Information->Flags);
        ok(Information->Major == 2 && Information->Minor == 1, "Version %lu.%lu\n", Information->Major, Information->Minor);
        ok(Information->Description && !wcscmp(Information->Description, L"text"), "Description %ls\n", Information->Description);
        ok(IsEqualGUID(&Information->Id, &Id), "Another identifier\n");
        FreeInformation(Information);
    }

    Information = Untouched;
    ok_int(GetInformation(L"C:\\missing directory\\missing.sdb", &Information), FALSE);
    ok_ptr(Information, Untouched);
    FreeInformation(NULL);
    FreeInformation(&Foreign);
}

static VOID RunGuarded(VOID (*Test)(VOID), PCSTR Name)
{
    NTSTATUS Status = STATUS_SUCCESS;

    _SEH2_TRY
    {
        Test();
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    ok(Status == STATUS_SUCCESS, "%s: exception 0x%lx\n", Name, Status);
}

START_TEST(DamagedDatabase)
{
    HMODULE Library = LoadLibraryW(L"apphelp.dll");
    WCHAR Directory[MAX_PATH];

    OpenDatabase = (OPEN_DATABASE)GetProcAddress(Library, "SdbOpenDatabase");
    CloseDatabase = (CLOSE_DATABASE)GetProcAddress(Library, "SdbCloseDatabase");
    GetFirstChild = (GET_FIRST_CHILD)GetProcAddress(Library, "SdbGetFirstChild");
    GetNextChild = (GET_NEXT_CHILD)GetProcAddress(Library, "SdbGetNextChild");
    ReadStringTag = (READ_STRING_TAG)GetProcAddress(Library, "SdbReadStringTag");
    GetStringTagPtr = (GET_STRING_TAG_PTR)GetProcAddress(Library, "SdbGetStringTagPtr");
    ReadBinaryTag = (READ_BINARY_TAG)GetProcAddress(Library, "SdbReadBinaryTag");
    QueryData = (QUERY_DATA)GetProcAddress(Library, "SdbQueryDataExTagID");
    QueryDataByReference = (QUERY_DATA)GetProcAddress(Library, "SdbQueryDataEx");
    InitDatabase = (INIT_DATABASE)GetProcAddress(Library, "SdbInitDatabase");
    ReleaseDatabase = (RELEASE_DATABASE)GetProcAddress(Library, "SdbReleaseDatabase");
    GetInformation = (GET_INFORMATION)GetProcAddress(Library, "SdbGetDatabaseInformationByName");
    FreeInformation = (FREE_INFORMATION)GetProcAddress(Library, "SdbFreeDatabaseInformation");
    if (!OpenDatabase || !CloseDatabase || !GetFirstChild || !GetNextChild || !ReadStringTag || !GetStringTagPtr || !ReadBinaryTag ||
        !QueryData || !QueryDataByReference || !InitDatabase || !ReleaseDatabase || !GetInformation || !FreeInformation)
    {
        skip("The functions are missing\n");
        return;
    }

    GetTempPathW(_countof(Directory), Directory);
    GetTempFileNameW(Directory, L"sdb", 0, FileName);
    RunGuarded(TestChildren, "children");
    RunGuarded(TestStrings, "strings");
    RunGuarded(TestBinary, "binary data");
    RunGuarded(TestCutValues, "cut values");
    RunGuarded(TestOddValues, "odd values");
    RunGuarded(TestReference, "references");
    RunGuarded(TestInformation, "information");
    DeleteFileW(FileName);
}
