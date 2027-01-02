/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     State of features whose components have a registry key path
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <msi.h>
#include <msidefs.h>
#include <msiquery.h>
#include <strsafe.h>

#define PRODUCT_CODE L"{5E2B7C90-8D14-4A6F-93B5-1F70C4D8E2A6}"

static const PCWSTR Tables[] =
{
    L"CREATE TABLE `Property` (`Property` CHAR(72) NOT NULL, `Value` CHAR(0) NOT NULL PRIMARY KEY `Property`)",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductName', 'msi_apitest featurestate')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductVersion', '1.0.0')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductLanguage', '1033')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('Manufacturer', 'LiberNT')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ALLUSERS', '1')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductCode', '{5E2B7C90-8D14-4A6F-93B5-1F70C4D8E2A6}')",
    L"CREATE TABLE `Directory` (`Directory` CHAR(72) NOT NULL, `Directory_Parent` CHAR(72), `DefaultDir` CHAR(255) NOT NULL LOCALIZABLE PRIMARY KEY `Directory`)",
    L"INSERT INTO `Directory` (`Directory`, `Directory_Parent`, `DefaultDir`) VALUES ('TARGETDIR', '', 'SourceDir')",
    L"INSERT INTO `Directory` (`Directory`, `Directory_Parent`, `DefaultDir`) VALUES ('APPDIR', 'TARGETDIR', 'app:.')",
    L"CREATE TABLE `Feature` (`Feature` CHAR(38) NOT NULL, `Feature_Parent` CHAR(38), `Title` CHAR(64), `Description` CHAR(255), `Display` SHORT, `Level` SHORT NOT NULL, `Directory_` CHAR(72), `Attributes` SHORT NOT NULL PRIMARY KEY `Feature`)",
    L"INSERT INTO `Feature` (`Feature`, `Feature_Parent`, `Title`, `Description`, `Display`, `Level`, `Directory_`, `Attributes`) VALUES ('machine', '', '', '', 0, 1, '', 0)",
    L"INSERT INTO `Feature` (`Feature`, `Feature_Parent`, `Title`, `Description`, `Display`, `Level`, `Directory_`, `Attributes`) VALUES ('user', '', '', '', 0, 1, '', 0)",
    L"INSERT INTO `Feature` (`Feature`, `Feature_Parent`, `Title`, `Description`, `Display`, `Level`, `Directory_`, `Attributes`) VALUES ('file', '', '', '', 0, 1, '', 0)",
    L"INSERT INTO `Feature` (`Feature`, `Feature_Parent`, `Title`, `Description`, `Display`, `Level`, `Directory_`, `Attributes`) VALUES ('both', '', '', '', 0, 1, '', 0)",
    L"INSERT INTO `Feature` (`Feature`, `Feature_Parent`, `Title`, `Description`, `Display`, `Level`, `Directory_`, `Attributes`) VALUES ('source', '', '', '', 0, 1, '', 0)",
    L"CREATE TABLE `Component` (`Component` CHAR(72) NOT NULL, `ComponentId` CHAR(38), `Directory_` CHAR(72) NOT NULL, `Attributes` SHORT NOT NULL, `Condition` CHAR(255), `KeyPath` CHAR(72) PRIMARY KEY `Component`)",
    L"INSERT INTO `Component` (`Component`, `ComponentId`, `Directory_`, `Attributes`, `Condition`, `KeyPath`) VALUES ('machine', '{C47D0A1E-96B3-4F58-A2E7-3B8C5D91F601}', 'APPDIR', 4, '', 'machine')",
    L"INSERT INTO `Component` (`Component`, `ComponentId`, `Directory_`, `Attributes`, `Condition`, `KeyPath`) VALUES ('user', '{C47D0A1E-96B3-4F58-A2E7-3B8C5D91F602}', 'APPDIR', 4, '', 'user')",
    L"INSERT INTO `Component` (`Component`, `ComponentId`, `Directory_`, `Attributes`, `Condition`, `KeyPath`) VALUES ('file', '{C47D0A1E-96B3-4F58-A2E7-3B8C5D91F603}', 'APPDIR', 0, '', 'file.txt')",
    L"INSERT INTO `Component` (`Component`, `ComponentId`, `Directory_`, `Attributes`, `Condition`, `KeyPath`) VALUES ('source', '{C47D0A1E-96B3-4F58-A2E7-3B8C5D91F604}', 'APPDIR', 2, '', 'source.txt')",
    L"CREATE TABLE `FeatureComponents` (`Feature_` CHAR(38) NOT NULL, `Component_` CHAR(72) NOT NULL PRIMARY KEY `Feature_`, `Component_`)",
    L"INSERT INTO `FeatureComponents` (`Feature_`, `Component_`) VALUES ('machine', 'machine')",
    L"INSERT INTO `FeatureComponents` (`Feature_`, `Component_`) VALUES ('user', 'user')",
    L"INSERT INTO `FeatureComponents` (`Feature_`, `Component_`) VALUES ('file', 'file')",
    L"INSERT INTO `FeatureComponents` (`Feature_`, `Component_`) VALUES ('both', 'file')",
    L"INSERT INTO `FeatureComponents` (`Feature_`, `Component_`) VALUES ('both', 'machine')",
    L"INSERT INTO `FeatureComponents` (`Feature_`, `Component_`) VALUES ('source', 'source')",
    L"CREATE TABLE `File` (`File` CHAR(72) NOT NULL, `Component_` CHAR(72) NOT NULL, `FileName` CHAR(255) NOT NULL LOCALIZABLE, `FileSize` LONG NOT NULL, `Version` CHAR(72), `Language` CHAR(20), `Attributes` SHORT, `Sequence` LONG NOT NULL PRIMARY KEY `File`)",
    L"INSERT INTO `File` (`File`, `Component_`, `FileName`, `FileSize`, `Version`, `Language`, `Attributes`, `Sequence`) VALUES ('file.txt', 'file', 'file.txt', 4, '', '', 8192, 1)",
    L"INSERT INTO `File` (`File`, `Component_`, `FileName`, `FileSize`, `Version`, `Language`, `Attributes`, `Sequence`) VALUES ('source.txt', 'source', 'source.txt', 4, '', '', 8192, 2)",
    L"CREATE TABLE `Registry` (`Registry` CHAR(72) NOT NULL, `Root` SHORT NOT NULL, `Key` CHAR(255) NOT NULL LOCALIZABLE, `Name` CHAR(255) LOCALIZABLE, `Value` CHAR(0) LOCALIZABLE, `Component_` CHAR(72) NOT NULL PRIMARY KEY `Registry`)",
    L"INSERT INTO `Registry` (`Registry`, `Root`, `Key`, `Name`, `Value`, `Component_`) VALUES ('machine', 2, 'Software\\msi_featurestate', 'machine', '1', 'machine')",
    L"INSERT INTO `Registry` (`Registry`, `Root`, `Key`, `Name`, `Value`, `Component_`) VALUES ('user', 1, 'Software\\msi_featurestate', 'user', '1', 'user')",
    L"CREATE TABLE `Media` (`DiskId` SHORT NOT NULL, `LastSequence` LONG NOT NULL, `DiskPrompt` CHAR(64), `Cabinet` CHAR(255), `VolumeLabel` CHAR(32), `Source` CHAR(72) PRIMARY KEY `DiskId`)",
    L"INSERT INTO `Media` (`DiskId`, `LastSequence`, `DiskPrompt`, `Cabinet`, `VolumeLabel`, `Source`) VALUES (1, 2, '', '', 'DISK1', '')",
    L"CREATE TABLE `InstallExecuteSequence` (`Action` CHAR(72) NOT NULL, `Condition` CHAR(255), `Sequence` SHORT PRIMARY KEY `Action`)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('CostInitialize', 100)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('FileCost', 200)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('CostFinalize', 300)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('InstallValidate', 400)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('InstallInitialize', 500)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('ProcessComponents', 510)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('UnpublishFeatures', 520)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('RemoveFiles', 540)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('RemoveRegistryValues', 550)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('InstallFiles', 570)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('WriteRegistryValues', 580)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('RegisterUser', 610)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('RegisterProduct', 620)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('PublishFeatures', 630)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('PublishProduct', 640)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('InstallFinalize', 700)",
};

static WCHAR Root[MAX_PATH];

static BOOL
Query(MSIHANDLE Database, PCWSTR Text)
{
    MSIHANDLE View;
    UINT Error = MsiDatabaseOpenViewW(Database, Text, &View);

    if (Error)
        return FALSE;
    Error = MsiViewExecute(View, 0);
    MsiViewClose(View);
    MsiCloseHandle(View);
    return !Error;
}

static BOOL
CreatePackage(PCWSTR Package)
{
    MSIHANDLE Database, Summary;
    BOOL Result = TRUE;
    WCHAR Text[MAX_PATH + 100];
    UINT i;

    if (MsiOpenDatabaseW(Package, (LPCWSTR)MSIDBOPEN_CREATE, &Database))
        return FALSE;
    for (i = 0; Result && i < _countof(Tables); i++)
        Result = Query(Database, Tables[i]);
    StringCchPrintfW(Text, _countof(Text), L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('TARGETDIR', '%ls')", Root);
    Result = Result && Query(Database, Text);
    if (Result && !MsiGetSummaryInformationW(Database, NULL, 4, &Summary))
    {
        Result = !MsiSummaryInfoSetPropertyW(Summary, PID_TEMPLATE, VT_LPSTR, 0, NULL, L"Intel;1033") &&
                 !MsiSummaryInfoSetPropertyW(Summary, PID_REVNUMBER, VT_LPSTR, 0, NULL, L"{A81F3D62-57C9-4E0B-8A24-D96B0E7C1F35}") &&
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

static PCWSTR
InRoot(PCWSTR Name)
{
    static WCHAR Path[MAX_PATH];

    StringCchPrintfW(Path, _countof(Path), L"%ls%ls", Root, Name);
    return Path;
}

static BOOL
CreateSourceFile(PCWSTR Name)
{
    DWORD Written;
    BOOL Result;
    HANDLE File = CreateFileW(InRoot(Name), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);

    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Result = WriteFile(File, "test", 4, &Written, NULL) && Written == 4;
    CloseHandle(File);
    return Result;
}

static void
CheckComponent(PCWSTR Component, PCWSTR Prefix, INSTALLSTATE Expected)
{
    INSTALLSTATE State = INSTALLSTATE_UNKNOWN;
    WCHAR Path[MAX_PATH] = L"";
    DWORD Size = _countof(Path);

    ok(MsiQueryComponentStateW(PRODUCT_CODE, NULL, MSIINSTALLCONTEXT_MACHINE, Component, &State) == ERROR_SUCCESS,
       "%ls: no component state\n", Component);
    ok(State == Expected, "%ls: component state %d, expected %d\n", Component, State, Expected);
    MsiGetComponentPathW(PRODUCT_CODE, Component, Path, &Size);
    if (Prefix)
        ok(!wcsncmp(Path, Prefix, wcslen(Prefix)), "%ls: path %ls, expected %ls\n", Component, Path, Prefix);
}

static void
CheckFeature(PCWSTR Feature, INSTALLSTATE Expected)
{
    INSTALLSTATE State = MsiQueryFeatureStateW(PRODUCT_CODE, Feature);

    ok(State == Expected, "%ls: feature state %d, expected %d\n", Feature, State, Expected);
    State = INSTALLSTATE_UNKNOWN;
    ok_int(MsiQueryFeatureStateExW(PRODUCT_CODE, NULL, MSIINSTALLCONTEXT_MACHINE, Feature, &State), ERROR_SUCCESS);
    ok(State == Expected, "%ls: extended feature state %d, expected %d\n", Feature, State, Expected);
}

START_TEST(featurestate)
{
    WCHAR Package[MAX_PATH];
    INSTALLUILEVEL Level;
    DWORD Length;
    UINT Status;

    Length = GetTempPathW(_countof(Root), Root);
    if (!Length || Length >= _countof(Root) ||
        FAILED(StringCchPrintfW(Root + Length, _countof(Root) - Length, L"msi_featurestate%lu\\", GetCurrentProcessId())) ||
        !CreateDirectoryW(Root, NULL))
    {
        ok(FALSE, "Cannot create the directory, error %lu\n", GetLastError());
        return;
    }
    Level = MsiSetInternalUI(INSTALLUILEVEL_NONE, NULL);
    StringCchCopyW(Package, _countof(Package), InRoot(L"package.msi"));
    if (!CreatePackage(Package) || !CreateSourceFile(L"file.txt") || !CreateSourceFile(L"source.txt"))
    {
        ok(FALSE, "Cannot create the package and its source files\n");
        goto Cleanup;
    }
    Status = MsiConfigureProductW(PRODUCT_CODE, 0, INSTALLSTATE_ABSENT);
    if (Status != ERROR_SUCCESS && Status != ERROR_UNKNOWN_PRODUCT)
    {
        ok(FALSE, "Cannot remove the product, error %u\n", Status);
        goto Cleanup;
    }

    Status = MsiInstallProductW(Package, L"ADDLOCAL=machine,user,file,both ADDSOURCE=source");
    ok(Status == ERROR_SUCCESS, "Cannot install the package, error %u\n", Status);
    if (Status != ERROR_SUCCESS)
        goto Cleanup;

    CheckComponent(L"{C47D0A1E-96B3-4F58-A2E7-3B8C5D91F601}", L"02:\\", INSTALLSTATE_LOCAL);
    CheckComponent(L"{C47D0A1E-96B3-4F58-A2E7-3B8C5D91F602}", L"01:\\", INSTALLSTATE_LOCAL);
    CheckComponent(L"{C47D0A1E-96B3-4F58-A2E7-3B8C5D91F603}", Root, INSTALLSTATE_LOCAL);
    CheckComponent(L"{C47D0A1E-96B3-4F58-A2E7-3B8C5D91F604}", NULL, INSTALLSTATE_SOURCE);
    CheckFeature(L"machine", INSTALLSTATE_LOCAL);
    CheckFeature(L"user", INSTALLSTATE_LOCAL);
    CheckFeature(L"file", INSTALLSTATE_LOCAL);
    CheckFeature(L"both", INSTALLSTATE_LOCAL);
    CheckFeature(L"source", INSTALLSTATE_SOURCE);

    ok_int(MsiConfigureProductW(PRODUCT_CODE, 0, INSTALLSTATE_ABSENT), ERROR_SUCCESS);
    ok_int(MsiQueryFeatureStateW(PRODUCT_CODE, L"machine"), INSTALLSTATE_UNKNOWN);

Cleanup:
    MsiSetInternalUI(Level, NULL);
    DeleteFileW(InRoot(L"app\\file.txt"));
    RemoveDirectoryW(InRoot(L"app"));
    DeleteFileW(InRoot(L"file.txt"));
    DeleteFileW(InRoot(L"source.txt"));
    DeleteFileW(Package);
    RemoveDirectoryW(InRoot(L""));
}
