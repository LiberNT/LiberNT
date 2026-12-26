/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Views that run again, queries with other characters and missing lengths
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <stdio.h>
#include <msi.h>
#include <msiquery.h>

static UINT Run(MSIHANDLE Database, PCWSTR Query)
{
    MSIHANDLE View = 0;
    UINT Result = MsiDatabaseOpenViewW(Database, Query, &View);

    if (Result == ERROR_SUCCESS)
        Result = MsiViewExecute(View, 0);
    MsiCloseHandle(View);
    return Result;
}

static UINT CountRows(MSIHANDLE View)
{
    MSIHANDLE Record = 0;
    UINT Rows = 0;

    while (Rows < 1000 && MsiViewFetch(View, &Record) == ERROR_SUCCESS)
    {
        MsiCloseHandle(Record);
        Rows++;
    }
    return Rows;
}

START_TEST(database)
{
    WCHAR Directory[MAX_PATH], Path[MAX_PATH], Buffer[MAX_PATH], Query[128];
    MSIHANDLE Database = 0, View = 0;
    UINT Result, Index;

    GetTempPathW(_countof(Directory), Directory);
    GetTempFileNameW(Directory, L"msi", 0, Path);
    Result = MsiOpenDatabaseW(Path, (LPCWSTR)MSIDBOPEN_CREATE, &Database);
    ok(Result == ERROR_SUCCESS, "MsiOpenDatabaseW returned %u\n", Result);
    Result = Run(Database, L"CREATE TABLE `t` (`a` INT, `b` INT PRIMARY KEY `a`)");
    ok(Result == ERROR_SUCCESS, "CREATE TABLE returned %u\n", Result);
    for (Index = 1; Index <= 40; Index++)
    {
        swprintf(Query, _countof(Query), L"INSERT INTO `t` (`a`, `b`) VALUES (%u, %u)", Index, Index % 20);
        Result = Run(Database, Query);
        ok(Result == ERROR_SUCCESS, "INSERT %u returned %u\n", Index, Result);
    }
    Result = MsiDatabaseOpenViewW(Database, L"SELECT DISTINCT `b` FROM `t`", &View);
    ok(Result == ERROR_SUCCESS, "MsiDatabaseOpenViewW returned %u\n", Result);
    for (Index = 0; Index < 4; Index++)
    {
        Result = MsiViewExecute(View, 0);
        trace("Run %u: MsiViewExecute returned %u\n", Index, Result);
        ok(Result == ERROR_SUCCESS || (Index % 2 && Result == ERROR_FUNCTION_FAILED), "Run %u: MsiViewExecute returned %u\n", Index, Result);
        if (Result == ERROR_SUCCESS)
        {
            Result = CountRows(View);
            ok(Result == 20, "Run %u: %u rows\n", Index, Result);
        }
        if (Index % 2)
            MsiViewClose(View);
    }
    MsiCloseHandle(View);

    for (Index = 0x80; Index < 0x10000; Index += 0x1fff)
    {
        swprintf(Query, _countof(Query), L"SELECT * FROM %c%c", Index, Index);
        Result = MsiDatabaseOpenViewW(Database, Query, &View);
        ok(Result == ERROR_BAD_QUERY_SYNTAX, "Character 0x%04x: returned %u\n", Index, Result);
    }
    MsiCloseHandle(Database);
    DeleteFileW(Path);

    Result = MsiGetPatchInfoW(L"{00000000-0000-0000-0000-000000000001}", INSTALLPROPERTY_LOCALPACKAGEW, Buffer, NULL);
    ok(Result == ERROR_INVALID_PARAMETER, "MsiGetPatchInfoW returned %u\n", Result);
    Result = MsiGetPatchInfoA("{00000000-0000-0000-0000-000000000001}", INSTALLPROPERTY_LOCALPACKAGEA, (PSTR)Buffer, NULL);
    ok(Result == ERROR_INVALID_PARAMETER, "MsiGetPatchInfoA returned %u\n", Result);
}
