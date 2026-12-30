/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Sharing of a package between its installation and other programs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <stdio.h>
#include <windows.h>
#include <shellapi.h>
#include <msi.h>
#include <msidefs.h>
#include <msiquery.h>

static const PCWSTR Queries[] =
{
    L"CREATE TABLE `Property` (`Property` CHAR(72) NOT NULL, `Value` CHAR(0) NOT NULL PRIMARY KEY `Property`)",
    L"CREATE TABLE `InstallExecuteSequence` (`Action` CHAR(72) NOT NULL, `Condition` CHAR(255), `Sequence` SHORT PRIMARY KEY `Action`)",
    L"CREATE TABLE `CustomAction` (`Action` CHAR(72) NOT NULL, `Type` SHORT NOT NULL, `Source` CHAR(72), `Target` CHAR(255) PRIMARY KEY `Action`)",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductName', 'msi_apitest packageshare')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductCode', '{2C9E5B17-6A40-4D83-8F1C-7B3D5E9A1062}')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductVersion', '1.0.0')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductLanguage', '1033')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('Manufacturer', 'LiberNT')",
    L"INSERT INTO `CustomAction` (`Action`, `Type`, `Source`, `Target`) VALUES ('Child', 50, 'CHILD', 'packageshare \"[DATABASE]\" \"[RESULT]\"')",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('CostInitialize', 100)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('Child', 200)",
};

typedef struct _RESULTS
{
    UINT ReadOnly;
    UINT Transact;
    UINT Direct;
    UINT Property;
    DWORD ShareRead;
    WCHAR Name[64];
} RESULTS;

static BOOL
CreatePackage(
    _In_ PCWSTR Path)
{
    MSIHANDLE Database, View, Summary;
    UINT Result = ERROR_SUCCESS, i;

    if (MsiOpenDatabaseW(Path, (LPCWSTR)MSIDBOPEN_CREATE, &Database) != ERROR_SUCCESS)
        return FALSE;
    for (i = 0; i < _countof(Queries) && Result == ERROR_SUCCESS; i++)
    {
        Result = MsiDatabaseOpenViewW(Database, Queries[i], &View);
        if (Result == ERROR_SUCCESS)
        {
            Result = MsiViewExecute(View, 0);
            MsiCloseHandle(View);
        }
    }
    if (Result == ERROR_SUCCESS)
        Result = MsiGetSummaryInformationW(Database, NULL, 4, &Summary);
    if (Result == ERROR_SUCCESS)
    {
        MsiSummaryInfoSetPropertyW(Summary, PID_TEMPLATE, VT_LPSTR, 0, NULL, L"Intel;1033");
        MsiSummaryInfoSetPropertyW(Summary, PID_REVNUMBER, VT_LPSTR, 0, NULL, L"{D41A7F3E-58B2-4C6D-9E07-1F8A6C2B5D90}");
        MsiSummaryInfoSetPropertyW(Summary, PID_PAGECOUNT, VT_I4, 200, NULL, NULL);
        MsiSummaryInfoSetPropertyW(Summary, PID_WORDCOUNT, VT_I4, 10, NULL, NULL);
        Result = MsiSummaryInfoPersist(Summary);
        MsiCloseHandle(Summary);
    }
    if (Result == ERROR_SUCCESS)
        Result = MsiDatabaseCommit(Database);
    MsiCloseHandle(Database);
    return Result == ERROR_SUCCESS;
}

static UINT
Open(
    _In_ PCWSTR Path,
    _In_ PCWSTR Mode)
{
    MSIHANDLE Database = 0;
    UINT Result = MsiOpenDatabaseW(Path, Mode, &Database);

    if (Database)
        MsiCloseHandle(Database);
    return Result;
}

static VOID
Probe(
    _In_ PCWSTR Path,
    _Out_ RESULTS *Results)
{
    MSIHANDLE Database, View, Record;
    DWORD Length = _countof(Results->Name);
    HANDLE File;

    ZeroMemory(Results, sizeof(*Results));
    Results->ReadOnly = Open(Path, (LPCWSTR)MSIDBOPEN_READONLY);
    Results->Transact = Open(Path, (LPCWSTR)MSIDBOPEN_TRANSACT);
    Results->Direct = Open(Path, (LPCWSTR)MSIDBOPEN_DIRECT);

    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    Results->ShareRead = File == INVALID_HANDLE_VALUE ? GetLastError() : ERROR_SUCCESS;
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);

    Results->Property = MsiOpenDatabaseW(Path, (LPCWSTR)MSIDBOPEN_READONLY, &Database);
    if (Results->Property != ERROR_SUCCESS)
        return;
    Results->Property = MsiDatabaseOpenViewW(Database, L"SELECT `Value` FROM `Property` WHERE `Property` = 'ProductName'", &View);
    if (Results->Property == ERROR_SUCCESS)
    {
        MsiViewExecute(View, 0);
        Results->Property = MsiViewFetch(View, &Record);
        if (Results->Property == ERROR_SUCCESS)
        {
            Results->Property = MsiRecordGetStringW(Record, 1, Results->Name, &Length);
            MsiCloseHandle(Record);
        }
        MsiCloseHandle(View);
    }
    MsiCloseHandle(Database);
}

static VOID
CheckShared(
    _In_ const RESULTS *Results)
{
    ok(Results->ReadOnly == ERROR_SUCCESS, "read only: %u\n", Results->ReadOnly);
    ok(Results->Transact == ERROR_OPEN_FAILED, "transacted: %u\n", Results->Transact);
    ok(Results->Direct == ERROR_OPEN_FAILED, "direct: %u\n", Results->Direct);
    ok(Results->ShareRead == ERROR_SUCCESS, "file shared for reading: %lu\n", Results->ShareRead);
    ok(Results->Property == ERROR_SUCCESS, "property: %u\n", Results->Property);
    ok(!wcscmp(Results->Name, L"msi_apitest packageshare"), "name %S\n", Results->Name);
}

static VOID
TestInstall(
    _In_ PCWSTR Package,
    _In_ PCWSTR ResultFile)
{
    WCHAR Self[MAX_PATH], Properties[2 * MAX_PATH + 64];
    RESULTS Results;
    DWORD Read = 0;
    HANDLE File;
    UINT Result;

    GetModuleFileNameW(NULL, Self, _countof(Self));
    swprintf(Properties, _countof(Properties), L"CHILD=\"%s\" RESULT=\"%s\"", Self, ResultFile);
    DeleteFileW(ResultFile);
    Result = MsiInstallProductW(Package, Properties);
    ok(Result == ERROR_SUCCESS, "MsiInstallProductW returned %u\n", Result);

    File = CreateFileW(ResultFile, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "no result of the custom action: %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    ok(ReadFile(File, &Results, sizeof(Results), &Read, NULL) && Read == sizeof(Results), "read %lu bytes\n", Read);
    CloseHandle(File);
    DeleteFileW(ResultFile);
    if (Read == sizeof(Results))
        CheckShared(&Results);
}

static VOID
TestPackage(
    _In_ PCWSTR Package)
{
    WCHAR Path[MAX_PATH] = L"";
    DWORD Length = _countof(Path);
    MSIHANDLE Product, Database;
    RESULTS Results;
    UINT Result;

    Result = MsiOpenPackageW(Package, &Product);
    ok(Result == ERROR_SUCCESS, "MsiOpenPackageW returned %u\n", Result);
    if (Result != ERROR_SUCCESS)
        return;
    MsiGetPropertyW(Product, L"DATABASE", Path, &Length);
    Probe(Path, &Results);
    CheckShared(&Results);
    Database = MsiGetActiveDatabase(Product);
    ok(MsiGetDatabaseState(Database) == MSIDBSTATE_READ, "state %d\n", MsiGetDatabaseState(Database));
    MsiCloseHandle(Database);
    MsiCloseHandle(Product);
}

static VOID
TestErrors(
    _In_ PCWSTR Package)
{
    MSIHANDLE Database, Product;
    HANDLE File;
    UINT Result;

    Result = MsiOpenDatabaseW(Package, (LPCWSTR)MSIDBOPEN_TRANSACT, &Database);
    ok(Result == ERROR_SUCCESS, "MsiOpenDatabaseW returned %u\n", Result);
    if (Result == ERROR_SUCCESS)
    {
        Result = Open(Package, (LPCWSTR)MSIDBOPEN_READONLY);
        ok(Result == ERROR_OPEN_FAILED, "read only next to a writer: %u\n", Result);
        MsiCloseHandle(Database);
    }

    File = CreateFileW(Package, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed: %lu\n", GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        Result = Open(Package, (LPCWSTR)MSIDBOPEN_READONLY);
        ok(Result == ERROR_OPEN_FAILED, "locked file: %u\n", Result);
        Result = MsiOpenPackageW(Package, &Product);
        ok(Result == ERROR_INSTALL_PACKAGE_OPEN_FAILED, "locked package: %u\n", Result);
        CloseHandle(File);
    }
}

START_TEST(packageshare)
{
    WCHAR Directory[MAX_PATH], Package[MAX_PATH], ResultFile[MAX_PATH];
    INSTALLUILEVEL Level;
    RESULTS Results;
    PWSTR *Arguments;
    DWORD Written;
    HANDLE File;
    int Count;

    Arguments = CommandLineToArgvW(GetCommandLineW(), &Count);
    if (Arguments && Count >= 4)
    {
        Probe(Arguments[2], &Results);
        File = CreateFileW(Arguments[3], GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
        WriteFile(File, &Results, sizeof(Results), &Written, NULL);
        CloseHandle(File);
        ExitProcess(0);
    }
    LocalFree(Arguments);

    GetTempPathW(_countof(Directory), Directory);
    GetTempFileNameW(Directory, L"pks", 0, Package);
    GetTempFileNameW(Directory, L"pks", 0, ResultFile);
    if (!CreatePackage(Package))
    {
        ok(0, "cannot create the package\n");
        DeleteFileW(Package);
        return;
    }
    Level = MsiSetInternalUI(INSTALLUILEVEL_NONE, NULL);
    TestInstall(Package, ResultFile);
    TestPackage(Package);
    TestErrors(Package);
    MsiSetInternalUI(Level, NULL);
    DeleteFileW(Package);
    DeleteFileW(ResultFile);
}
