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
#define TAG_LIST                0x7001
#define TAG_LIST_ITEM           0x700b
#define TAG_STRINGTABLE         0x7801
#define TAG_STRINGTABLE_ITEM    0x8801
#define TAG_BINARY              0x9004
#define HEAD_SIZE               6
#define MAX_STEPS               1000

typedef DWORD TAGID;
typedef PVOID (WINAPI *OPEN_DATABASE)(LPCWSTR, DWORD);
typedef VOID (WINAPI *CLOSE_DATABASE)(PVOID);
typedef TAGID (WINAPI *GET_FIRST_CHILD)(PVOID, TAGID);
typedef TAGID (WINAPI *GET_NEXT_CHILD)(PVOID, TAGID, TAGID);
typedef BOOL (WINAPI *READ_STRING_TAG)(PVOID, TAGID, LPWSTR, DWORD);
typedef LPWSTR (WINAPI *GET_STRING_TAG_PTR)(PVOID, TAGID);
typedef BOOL (WINAPI *READ_BINARY_TAG)(PVOID, TAGID, PBYTE, DWORD);

static OPEN_DATABASE OpenDatabase;
static CLOSE_DATABASE CloseDatabase;
static GET_FIRST_CHILD GetFirstChild;
static GET_NEXT_CHILD GetNextChild;
static READ_STRING_TAG ReadStringTag;
static GET_STRING_TAG_PTR GetStringTagPtr;
static READ_BINARY_TAG ReadBinaryTag;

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
    if (!OpenDatabase || !CloseDatabase || !GetFirstChild || !GetNextChild || !ReadStringTag || !GetStringTagPtr || !ReadBinaryTag)
    {
        skip("The functions are missing\n");
        return;
    }

    GetTempPathW(_countof(Directory), Directory);
    GetTempFileNameW(Directory, L"sdb", 0, FileName);
    RunGuarded(TestChildren, "children");
    RunGuarded(TestStrings, "strings");
    RunGuarded(TestBinary, "binary data");
    DeleteFileW(FileName);
}
