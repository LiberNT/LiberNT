/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Estimated size that RegisterProduct records for a product
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <msi.h>
#include <msidefs.h>
#include <msiquery.h>
#include <strsafe.h>

#define PRODUCT_CODE L"{C4E1A9D6-58B3-4F27-9A0C-61D7E2F8B354}"

static const PCWSTR Tables[] =
{
    L"CREATE TABLE `Property` (`Property` CHAR(72) NOT NULL, `Value` CHAR(0) NOT NULL PRIMARY KEY `Property`)",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductName', 'msi_apitest estimatedsize')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductVersion', '1.0.0')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductLanguage', '1033')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('Manufacturer', 'LiberNT')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductCode', '{C4E1A9D6-58B3-4F27-9A0C-61D7E2F8B354}')",
    L"CREATE TABLE `Directory` (`Directory` CHAR(72) NOT NULL, `Directory_Parent` CHAR(72), `DefaultDir` CHAR(255) NOT NULL LOCALIZABLE PRIMARY KEY `Directory`)",
    L"INSERT INTO `Directory` (`Directory`, `Directory_Parent`, `DefaultDir`) VALUES ('TARGETDIR', '', 'SourceDir')",
    L"INSERT INTO `Directory` (`Directory`, `Directory_Parent`, `DefaultDir`) VALUES ('INSTALLDIR', 'TARGETDIR', 'target:.')",
    L"CREATE TABLE `Feature` (`Feature` CHAR(38) NOT NULL, `Feature_Parent` CHAR(38), `Title` CHAR(64), `Description` CHAR(255), `Display` SHORT, `Level` SHORT NOT NULL, `Directory_` CHAR(72), `Attributes` SHORT NOT NULL PRIMARY KEY `Feature`)",
    L"INSERT INTO `Feature` (`Feature`, `Feature_Parent`, `Title`, `Description`, `Display`, `Level`, `Directory_`, `Attributes`) VALUES ('main', '', '', '', 0, 1, '', 0)",
    L"INSERT INTO `Feature` (`Feature`, `Feature_Parent`, `Title`, `Description`, `Display`, `Level`, `Directory_`, `Attributes`) VALUES ('extra', '', '', '', 0, 100, '', 0)",
    L"CREATE TABLE `Component` (`Component` CHAR(72) NOT NULL, `ComponentId` CHAR(38), `Directory_` CHAR(72) NOT NULL, `Attributes` SHORT NOT NULL, `Condition` CHAR(255), `KeyPath` CHAR(72) PRIMARY KEY `Component`)",
    L"INSERT INTO `Component` (`Component`, `ComponentId`, `Directory_`, `Attributes`, `Condition`, `KeyPath`) VALUES ('main', '{1D7B3E58-94C2-4A6F-8E05-B2F6C1A7D901}', 'INSTALLDIR', 0, '', 'main')",
    L"INSERT INTO `Component` (`Component`, `ComponentId`, `Directory_`, `Attributes`, `Condition`, `KeyPath`) VALUES ('extra', '{1D7B3E58-94C2-4A6F-8E05-B2F6C1A7D902}', 'INSTALLDIR', 0, '', 'extra')",
    L"INSERT INTO `Component` (`Component`, `ComponentId`, `Directory_`, `Attributes`, `Condition`, `KeyPath`) VALUES ('never', '{1D7B3E58-94C2-4A6F-8E05-B2F6C1A7D903}', 'INSTALLDIR', 0, '0', 'never')",
    L"INSERT INTO `Component` (`Component`, `ComponentId`, `Directory_`, `Attributes`, `Condition`, `KeyPath`) VALUES ('noid', '', 'INSTALLDIR', 0, '', 'noid')",
    L"CREATE TABLE `FeatureComponents` (`Feature_` CHAR(38) NOT NULL, `Component_` CHAR(72) NOT NULL PRIMARY KEY `Feature_`, `Component_`)",
    L"INSERT INTO `FeatureComponents` (`Feature_`, `Component_`) VALUES ('main', 'main')",
    L"INSERT INTO `FeatureComponents` (`Feature_`, `Component_`) VALUES ('main', 'never')",
    L"INSERT INTO `FeatureComponents` (`Feature_`, `Component_`) VALUES ('extra', 'extra')",
    L"INSERT INTO `FeatureComponents` (`Feature_`, `Component_`) VALUES ('main', 'noid')",
    L"CREATE TABLE `File` (`File` CHAR(72) NOT NULL, `Component_` CHAR(72) NOT NULL, `FileName` CHAR(255) NOT NULL LOCALIZABLE, `FileSize` LONG NOT NULL, `Version` CHAR(72), `Language` CHAR(20), `Attributes` SHORT, `Sequence` LONG NOT NULL PRIMARY KEY `File`)",
    L"INSERT INTO `File` (`File`, `Component_`, `FileName`, `FileSize`, `Version`, `Language`, `Attributes`, `Sequence`) VALUES ('extra', 'extra', 'extra.txt', 512000, '', '', 8192, 2)",
    L"INSERT INTO `File` (`File`, `Component_`, `FileName`, `FileSize`, `Version`, `Language`, `Attributes`, `Sequence`) VALUES ('noid', 'noid', 'noid.txt', 4096, '', '', 8192, 3)",
    L"INSERT INTO `File` (`File`, `Component_`, `FileName`, `FileSize`, `Version`, `Language`, `Attributes`, `Sequence`) VALUES ('never', 'never', 'never.txt', 2048000, '', '', 8192, 4)",
    L"CREATE TABLE `Media` (`DiskId` SHORT NOT NULL, `LastSequence` LONG NOT NULL, `DiskPrompt` CHAR(64), `Cabinet` CHAR(255), `VolumeLabel` CHAR(32), `Source` CHAR(72) PRIMARY KEY `DiskId`)",
    L"INSERT INTO `Media` (`DiskId`, `LastSequence`, `DiskPrompt`, `Cabinet`, `VolumeLabel`, `Source`) VALUES (1, 4, '', '', 'DISK1', '')",
    L"CREATE TABLE `Binary` (`Name` CHAR(72) NOT NULL, `Data` OBJECT NOT NULL PRIMARY KEY `Name`)",
    L"CREATE TABLE `InstallExecuteSequence` (`Action` CHAR(72) NOT NULL, `Condition` CHAR(255), `Sequence` SHORT PRIMARY KEY `Action`)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('CostInitialize', 100)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('FileCost', 200)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('CostFinalize', 300)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('InstallValidate', 400)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('InstallInitialize', 500)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('ProcessComponents', 510)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('UnpublishFeatures', 520)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('RemoveFiles', 530)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('InstallFiles', 600)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('RegisterUser', 610)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('RegisterProduct', 620)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('PublishFeatures', 630)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('PublishProduct', 640)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('InstallFinalize', 700)",
};

static WCHAR SourceDir[MAX_PATH], Package[MAX_PATH];

static BOOL
Query(MSIHANDLE Database, PCWSTR Text, MSIHANDLE Record)
{
    MSIHANDLE View;
    UINT Error = MsiDatabaseOpenViewW(Database, Text, &View);

    if (Error)
        return FALSE;
    Error = MsiViewExecute(View, Record);
    MsiViewClose(View);
    MsiCloseHandle(View);
    return !Error;
}

static BOOL
PutSource(PCWSTR Name, DWORD Size, PWSTR Path)
{
    HANDLE File;
    BOOL Result;

    StringCchPrintfW(Path, MAX_PATH, L"%ls\\%ls", SourceDir, Name);
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Result = SetFilePointer(File, Size, NULL, FILE_BEGIN) == Size && SetEndOfFile(File);
    CloseHandle(File);
    return Result;
}

static BOOL
CreatePackage(DWORD FileSize, DWORD StreamSize)
{
    WCHAR Text[300], Path[MAX_PATH];
    MSIHANDLE Database, Summary, Record;
    BOOL Result = TRUE;
    UINT i;

    DeleteFileW(Package);
    if (MsiOpenDatabaseW(Package, (LPCWSTR)MSIDBOPEN_CREATE, &Database))
        return FALSE;
    for (i = 0; Result && i < _countof(Tables); i++)
        Result = Query(Database, Tables[i], 0);
    StringCchPrintfW(Text, _countof(Text),
                     L"INSERT INTO `File` (`File`, `Component_`, `FileName`, `FileSize`, `Version`, `Language`, `Attributes`, `Sequence`) "
                     L"VALUES ('main', 'main', 'main.txt', %lu, '', '', 8192, 1)", FileSize);
    Result = Result && Query(Database, Text, 0);
    Record = MsiCreateRecord(1);
    Result = Result && !MsiRecordSetStringW(Record, 1, SourceDir) &&
             Query(Database, L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('TARGETDIR', ?)", Record);
    if (Result && StreamSize)
    {
        Result = PutSource(L"stream.bin", StreamSize, Path) && !MsiRecordSetStreamW(Record, 1, Path) &&
                 Query(Database, L"INSERT INTO `Binary` (`Name`, `Data`) VALUES ('stream', ?)", Record);
    }
    MsiCloseHandle(Record);
    if (Result && !MsiGetSummaryInformationW(Database, NULL, 4, &Summary))
    {
        Result = !MsiSummaryInfoSetPropertyW(Summary, PID_TEMPLATE, VT_LPSTR, 0, NULL, L"Intel;1033") &&
                 !MsiSummaryInfoSetPropertyW(Summary, PID_REVNUMBER, VT_LPSTR, 0, NULL, L"{E93B5C70-2A8D-4C16-B7F4-0D5A6E1C82F9}") &&
                 !MsiSummaryInfoSetPropertyW(Summary, PID_PAGECOUNT, VT_I4, 200, NULL, NULL) &&
                 !MsiSummaryInfoSetPropertyW(Summary, PID_WORDCOUNT, VT_I4, 0, NULL, NULL) && !MsiSummaryInfoPersist(Summary);
        MsiCloseHandle(Summary);
    }
    else
    {
        Result = FALSE;
    }
    Result = Result && !MsiDatabaseCommit(Database);
    MsiCloseHandle(Database);
    return Result;
}

static BOOL
Install(PCWSTR Arguments)
{
    UINT Error = MsiInstallProductW(Package, Arguments);

    ok(Error == ERROR_SUCCESS, "Cannot install the package with \"%ls\", error %u\n", Arguments, Error);
    return !Error;
}

static DWORD
CheckSize(PCSTR Step, DWORD Minimum, DWORD Maximum)
{
    DWORD Value = 0, Size = sizeof(Value);
    LONG Error;

    Error = RegGetValueW(HKEY_LOCAL_MACHINE, L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\" PRODUCT_CODE,
                         L"EstimatedSize", RRF_RT_REG_DWORD | RRF_SUBKEY_WOW6432KEY, NULL, &Value, &Size);
    ok(Error == ERROR_SUCCESS, "%s: no size, error %ld\n", Step, Error);
    ok(Value >= Minimum && Value <= Maximum, "%s: %lu KB, expected %lu to %lu\n", Step, Value, Minimum, Maximum);
    return Value;
}

START_TEST(estimatedsize)
{
    static const PCWSTR Names[] =
    {
        L"target\\main.txt", L"target\\extra.txt", L"target\\noid.txt", L"main.txt", L"extra.txt", L"noid.txt", L"stream.bin"
    };
    WIN32_FILE_ATTRIBUTE_DATA Data;
    WCHAR Path[MAX_PATH];
    INSTALLUILEVEL Level;
    DWORD Length, Size;
    BOOL Result;
    UINT i;

    Length = GetTempPathW(_countof(Path), Path);
    if (!Length || Length >= _countof(Path) ||
        FAILED(StringCchPrintfW(SourceDir, _countof(SourceDir), L"%lsmsi_estimatedsize%lu", Path, GetCurrentProcessId())) ||
        FAILED(StringCchPrintfW(Package, _countof(Package), L"%ls\\estimatedsize.msi", SourceDir)) ||
        !CreateDirectoryW(SourceDir, NULL))
    {
        ok(FALSE, "Cannot create the directory, error %lu\n", GetLastError());
        return;
    }
    Level = MsiSetInternalUI(INSTALLUILEVEL_NONE, NULL);
    Result = PutSource(L"main.txt", 4097, Path) && PutSource(L"extra.txt", 512000, Path) && PutSource(L"noid.txt", 4096, Path);
    ok(Result, "Cannot create %ls\n", Path);
    if (!Result)
        goto Cleanup;

    MsiConfigureProductW(PRODUCT_CODE, 0, INSTALLSTATE_ABSENT);

    Result = CreatePackage(4097, 1024000);
    ok(Result, "Cannot create the package\n");
    if (!Result)
        goto Cleanup;
    Result = GetFileAttributesExW(Package, GetFileExInfoStandard, &Data);
    ok(Result, "No package\n");
    if (!Result)
        goto Cleanup;
    Size = (Data.nFileSizeLow + 4095) / 4096 * 4;
    if (!Install(L""))
        goto Cleanup;
    CheckSize("small file", Size + 12, Size + 12);
    ok_int(MsiConfigureFeatureW(PRODUCT_CODE, L"extra", INSTALLSTATE_LOCAL), ERROR_SUCCESS);
    Size = CheckSize("small file, feature added", Size + 450, Size + 550);
    ok_int(MsiReinstallProductW(PRODUCT_CODE, REINSTALLMODE_FILEREPLACE | REINSTALLMODE_MACHINEDATA | REINSTALLMODE_USERDATA), ERROR_SUCCESS);
    CheckSize("small file, repaired", Size, Size);
    ok_int(MsiConfigureProductW(PRODUCT_CODE, 0, INSTALLSTATE_ABSENT), ERROR_SUCCESS);

    if (!Install(L"ADDLOCAL=ALL"))
        goto Cleanup;
    Size = CheckSize("all features", 450, 550);
    ok_int(MsiConfigureFeatureW(PRODUCT_CODE, L"extra", INSTALLSTATE_ABSENT), ERROR_SUCCESS);
    CheckSize("all features, feature removed", Size, Size);
    ok_int(MsiConfigureProductW(PRODUCT_CODE, 0, INSTALLSTATE_ABSENT), ERROR_SUCCESS);

    Result = CreatePackage(1024000, 1024000) && PutSource(L"main.txt", 1024000, Path);
    ok(Result, "Cannot create the package\n");
    if (!Result)
        goto Cleanup;
    if (!Install(L""))
        goto Cleanup;
    CheckSize("large file", 900, 1010);
    ok_int(MsiConfigureFeatureW(PRODUCT_CODE, L"extra", INSTALLSTATE_LOCAL), ERROR_SUCCESS);
    Size = CheckSize("feature added", 1400, 1510);
    ok_int(MsiReinstallProductW(PRODUCT_CODE, REINSTALLMODE_FILEREPLACE | REINSTALLMODE_MACHINEDATA | REINSTALLMODE_USERDATA), ERROR_SUCCESS);
    CheckSize("repaired", Size, Size);
    ok_int(MsiConfigureFeatureW(PRODUCT_CODE, L"extra", INSTALLSTATE_ABSENT), ERROR_SUCCESS);
    CheckSize("feature removed", Size, Size);
    ok_int(MsiConfigureFeatureW(PRODUCT_CODE, L"extra", INSTALLSTATE_LOCAL), ERROR_SUCCESS);
    CheckSize("feature added again", 1850, 2010);
    ok_int(MsiConfigureProductW(PRODUCT_CODE, 0, INSTALLSTATE_ABSENT), ERROR_SUCCESS);

Cleanup:
    MsiSetInternalUI(Level, NULL);
    for (i = 0; i < _countof(Names); i++)
    {
        StringCchPrintfW(Path, _countof(Path), L"%ls\\%ls", SourceDir, Names[i]);
        DeleteFileW(Path);
    }
    StringCchPrintfW(Path, _countof(Path), L"%ls\\target", SourceDir);
    RemoveDirectoryW(Path);
    DeleteFileW(Package);
    RemoveDirectoryW(SourceDir);
}
