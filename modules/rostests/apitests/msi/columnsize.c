/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Number columns that a package declares with a size of one byte
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <stdio.h>
#include <windows.h>
#include <objbase.h>
#include <msi.h>
#include <msiquery.h>

/* Column types as they are stored in _Columns, 0x1501 is what WiX writes for WixFirewallException.Protocol */
#define TYPE_KEY   0x2502
#define TYPE_BYTE  0x1501
#define TYPE_SHORT 0x1502
#define TYPE_LONG  0x1104

#define STORED(Value) (USHORT)((Value) + 0x8000)

/* SQL cannot declare such a column, so the test writes the streams of the database itself */
static const char StringData[] = "tkbsl";
static const USHORT StringPool[] = { 1252, 0, 1, 5, 1, 1, 1, 1, 1, 1, 1, 1 };
static const USHORT TablesData[] = { 1 };
static const USHORT ColumnsData[] =
{
    1, 1, 1, 1,
    STORED(1), STORED(2), STORED(3), STORED(4),
    2, 3, 4, 5,
    STORED(TYPE_KEY), STORED(TYPE_BYTE), STORED(TYPE_SHORT), STORED(TYPE_LONG)
};

static const INT Values[] = { 6, 17, 0, -5, 300, 32767, -32767, MSI_NULL_INTEGER };

static BOOL
WriteStream(IStorage *Storage, PCWSTR Name, const void *Data, ULONG Size)
{
    IStream *Stream;
    HRESULT Result = IStorage_CreateStream(Storage, Name, STGM_WRITE | STGM_SHARE_EXCLUSIVE, 0, 0, &Stream);

    if (FAILED(Result))
        return FALSE;
    Result = IStream_Write(Stream, Data, Size, NULL);
    IStream_Release(Stream);
    return SUCCEEDED(Result);
}

static BOOL
WriteDatabase(PCWSTR Path)
{
    static const CLSID ClassId = { 0xc1084, 0, 0, { 0xc0, 0, 0, 0, 0, 0, 0, 0x46 } };
    static const WCHAR ColumnsName[] = { 0x4840, 0x3b3f, 0x43f2, 0x4438, 0x45b1, 0 };
    static const WCHAR TablesName[] = { 0x4840, 0x3f7f, 0x4164, 0x422f, 0x4836, 0 };
    static const WCHAR StringDataName[] = { 0x4840, 0x3f3f, 0x4577, 0x446c, 0x3b6a, 0x45e4, 0x4824, 0 };
    static const WCHAR StringPoolName[] = { 0x4840, 0x3f3f, 0x4577, 0x446c, 0x3e6a, 0x44b2, 0x482f, 0 };
    static const WCHAR TableName[] = { 0x4840, 0x4837, 0 };
    USHORT Table[_countof(Values) * 5];
    IStorage *Storage;
    BOOL Written;
    ULONG Long;
    UINT Index;

    for (Index = 0; Index < _countof(Values); Index++)
    {
        BOOL Null = Values[Index] == MSI_NULL_INTEGER;

        Table[Index] = STORED(Index + 1);
        Table[_countof(Values) + Index] = Null ? 0 : STORED(Values[Index]);
        Table[_countof(Values) * 2 + Index] = Null ? 0 : STORED(Values[Index]);
        Long = Null ? 0 : (ULONG)Values[Index] ^ 0x80000000;
        memcpy(&Table[_countof(Values) * 3 + Index * 2], &Long, sizeof(Long));
    }

    if (FAILED(StgCreateDocfile(Path, STGM_CREATE | STGM_READWRITE | STGM_DIRECT | STGM_SHARE_EXCLUSIVE, 0, &Storage)))
        return FALSE;
    Written = SUCCEEDED(IStorage_SetClass(Storage, &ClassId)) &&
              WriteStream(Storage, StringDataName, StringData, sizeof(StringData) - 1) &&
              WriteStream(Storage, StringPoolName, StringPool, sizeof(StringPool)) &&
              WriteStream(Storage, TablesName, TablesData, sizeof(TablesData)) &&
              WriteStream(Storage, ColumnsName, ColumnsData, sizeof(ColumnsData)) &&
              WriteStream(Storage, TableName, Table, sizeof(Table));
    IStorage_Release(Storage);
    return Written;
}

static UINT
Run(MSIHANDLE Database, PCWSTR Query)
{
    MSIHANDLE View = 0;
    UINT Result = MsiDatabaseOpenViewW(Database, Query, &View);

    if (Result == ERROR_SUCCESS)
        Result = MsiViewExecute(View, 0);
    MsiCloseHandle(View);
    return Result;
}

/* Number of rows, with the numbers of the last one */
static UINT
Fetch(MSIHANDLE Database, PCWSTR Query, INT *Byte, INT *Short, INT *Long)
{
    MSIHANDLE View = 0, Record;
    UINT Rows = 0;

    *Byte = *Short = *Long = 0x55555555;
    if (MsiDatabaseOpenViewW(Database, Query, &View) == ERROR_SUCCESS && MsiViewExecute(View, 0) == ERROR_SUCCESS)
    {
        while (Rows < 100 && MsiViewFetch(View, &Record) == ERROR_SUCCESS)
        {
            *Byte = MsiRecordGetInteger(Record, 1);
            *Short = MsiRecordGetInteger(Record, 2);
            *Long = MsiRecordGetInteger(Record, 3);
            MsiCloseHandle(Record);
            Rows++;
        }
    }
    MsiCloseHandle(View);
    return Rows;
}

static void
CheckRow(MSIHANDLE Database, UINT Key, INT Expected)
{
    INT Byte, Short, Long;
    WCHAR Query[128];
    UINT Rows;

    swprintf(Query, _countof(Query), L"SELECT `b`, `s`, `l` FROM `t` WHERE `k` = %u", Key);
    Rows = Fetch(Database, Query, &Byte, &Short, &Long);
    ok(Rows == 1, "Row %u: %u rows\n", Key, Rows);
    ok(Byte == Expected, "Row %u: the one-byte column is %d, expected %d\n", Key, Byte, Expected);
    ok(Short == Expected, "Row %u: the two-byte column is %d, expected %d\n", Key, Short, Expected);
    ok(Long == Expected, "Row %u: the four-byte column is %d, expected %d\n", Key, Long, Expected);
}

/* An exported table keeps the declared size */
static void
CheckExport(MSIHANDLE Database, PCWSTR Directory)
{
    static const char Expected[] = "k\tb\ts\tl\r\ni2\tI1\tI2\tI4\r\nt\tk\r\n1\t6\t6\t6\r\n";
    WCHAR Path[MAX_PATH];
    char Text[sizeof(Expected)] = "";
    HANDLE File;
    DWORD Size = 0;
    UINT Result;

    Result = GetTempFileNameW(Directory, L"idt", 0, Path);
    ok(Result != 0, "GetTempFileNameW failed with %lu\n", GetLastError());
    if (!Result)
        return;
    Result = MsiDatabaseExportW(Database, L"t", Directory, wcsrchr(Path, L'\\') + 1);
    ok(Result == ERROR_SUCCESS, "MsiDatabaseExportW returned %u\n", Result);
    File = CreateFileW(Path, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed with %lu\n", GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        ok(ReadFile(File, Text, sizeof(Expected) - 1, &Size, NULL), "ReadFile failed with %lu\n", GetLastError());
        CloseHandle(File);
    }
    ok(!strcmp(Text, Expected), "The exported table starts with %s\n", Text);
    DeleteFileW(Path);
}

static void
CheckDatabase(PCWSTR Path, PCWSTR Directory)
{
    WCHAR Query[128];
    INT Byte, Short, Long;
    MSIHANDLE Database = 0;
    UINT Result, Index;

    Result = MsiOpenDatabaseW(Path, (LPCWSTR)MSIDBOPEN_TRANSACT, &Database);
    ok(Result == ERROR_SUCCESS, "MsiOpenDatabaseW returned %u\n", Result);
    if (Result != ERROR_SUCCESS)
        return;
    CheckExport(Database, Directory);

    /* Numbers from the file */
    for (Index = 0; Index < _countof(Values); Index++)
        CheckRow(Database, Index + 1, Values[Index]);
    Result = Fetch(Database, L"SELECT `b`, `s`, `l` FROM `t` WHERE `b` = 6", &Byte, &Short, &Long);
    ok(Result == 1 && Byte == 6, "Search for 6: %u rows, value %d\n", Result, Byte);

    /* Numbers that are written, read back from memory and from the file */
    Result = Run(Database, L"UPDATE `t` SET `b` = 58, `s` = 58, `l` = 58 WHERE `k` = 1");
    ok(Result == ERROR_SUCCESS, "UPDATE returned %u\n", Result);
    for (Index = 0; Index < _countof(Values); Index++)
    {
        if (Values[Index] == MSI_NULL_INTEGER)
            swprintf(Query, _countof(Query), L"INSERT INTO `t` (`k`) VALUES (%u)", Index + 101);
        else if (Values[Index] < 0)
            continue;
        else
            swprintf(Query, _countof(Query), L"INSERT INTO `t` (`k`, `b`, `s`, `l`) VALUES (%u, %d, %d, %d)",
                     Index + 101, Values[Index], Values[Index], Values[Index]);
        Result = Run(Database, Query);
        ok(Result == ERROR_SUCCESS, "INSERT %u returned %u\n", Index + 101, Result);
    }
    /* A number that two bytes cannot hold */
    Result = Run(Database, L"UPDATE `t` SET `s` = 40000 WHERE `k` = 2");
    ok(Result == ERROR_FUNCTION_FAILED, "40000 in the two-byte column returned %u\n", Result);
    Result = Run(Database, L"UPDATE `t` SET `b` = 40000 WHERE `k` = 2");
    ok(Result == ERROR_FUNCTION_FAILED, "40000 in the one-byte column returned %u\n", Result);

    CheckRow(Database, 1, 58);
    Result = Fetch(Database, L"SELECT `b`, `s`, `l` FROM `t` WHERE `b` = 58", &Byte, &Short, &Long);
    ok(Result == 1 && Byte == 58, "Search for 58: %u rows, value %d\n", Result, Byte);
    Result = MsiDatabaseCommit(Database);
    ok(Result == ERROR_SUCCESS, "MsiDatabaseCommit returned %u\n", Result);
    MsiCloseHandle(Database);

    Database = 0;
    Result = MsiOpenDatabaseW(Path, (LPCWSTR)MSIDBOPEN_READONLY, &Database);
    ok(Result == ERROR_SUCCESS, "MsiOpenDatabaseW returned %u for the committed database\n", Result);
    if (Result != ERROR_SUCCESS)
        return;
    CheckRow(Database, 1, 58);
    for (Index = 1; Index < _countof(Values); Index++)
        CheckRow(Database, Index + 1, Values[Index]);
    for (Index = 0; Index < _countof(Values); Index++)
        if (Values[Index] >= 0 || Values[Index] == MSI_NULL_INTEGER)
            CheckRow(Database, Index + 101, Values[Index]);
    MsiCloseHandle(Database);
}

START_TEST(columnsize)
{
    WCHAR Directory[MAX_PATH], Path[MAX_PATH];
    DWORD Length;
    UINT Result;
    BOOL Written;

    Length = GetTempPathW(_countof(Directory), Directory);
    ok(Length != 0 && Length < _countof(Directory), "GetTempPathW returned %lu\n", Length);
    if (Length == 0 || Length >= _countof(Directory))
        return;
    Result = GetTempFileNameW(Directory, L"msi", 0, Path);
    ok(Result != 0, "GetTempFileNameW failed with %lu\n", GetLastError());
    if (!Result)
        return;

    Written = WriteDatabase(Path);
    ok(Written, "Cannot write the database\n");
    if (Written)
        CheckDatabase(Path, Directory);
    DeleteFileW(Path);
}
