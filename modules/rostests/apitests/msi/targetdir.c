/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Folder of an installed package during its maintenance and removal
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <msi.h>
#include <msidefs.h>
#include <msiquery.h>
#include <strsafe.h>

#define PRODUCT_CODE L"{E3B8D5A1-7C42-4F0E-9B66-15D2A8C7F304}"

static const PCWSTR Tables[] =
{
    L"CREATE TABLE `Property` (`Property` CHAR(72) NOT NULL, `Value` CHAR(0) NOT NULL PRIMARY KEY `Property`)",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductName', 'msi_apitest targetdir')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductVersion', '1.0.0')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductLanguage', '1033')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('Manufacturer', 'LiberNT')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductCode', '{E3B8D5A1-7C42-4F0E-9B66-15D2A8C7F304}')",
    L"CREATE TABLE `Directory` (`Directory` CHAR(72) NOT NULL, `Directory_Parent` CHAR(72), `DefaultDir` CHAR(255) NOT NULL LOCALIZABLE PRIMARY KEY `Directory`)",
    L"INSERT INTO `Directory` (`Directory`, `Directory_Parent`, `DefaultDir`) VALUES ('TARGETDIR', '', 'SourceDir')",
    L"INSERT INTO `Directory` (`Directory`, `Directory_Parent`, `DefaultDir`) VALUES ('APPDIR', 'TARGETDIR', 'app:.')",
    L"INSERT INTO `Directory` (`Directory`, `Directory_Parent`, `DefaultDir`) VALUES ('SUBDIR', 'APPDIR', 'sub:.')",
    L"INSERT INTO `Directory` (`Directory`, `Directory_Parent`, `DefaultDir`) VALUES ('EMPTYDIR', 'TARGETDIR', 'empty:.')",
    L"INSERT INTO `Directory` (`Directory`, `Directory_Parent`, `DefaultDir`) VALUES ('REGDIR', 'TARGETDIR', 'reg:.')",
    L"INSERT INTO `Directory` (`Directory`, `Directory_Parent`, `DefaultDir`) VALUES ('USEDDIR', 'TARGETDIR', 'used:.')",
    L"INSERT INTO `Directory` (`Directory`, `Directory_Parent`, `DefaultDir`) VALUES ('UNUSEDDIR', 'TARGETDIR', 'unused:.')",
    L"CREATE TABLE `CreateFolder` (`Directory_` CHAR(72) NOT NULL, `Component_` CHAR(72) NOT NULL PRIMARY KEY `Directory_`, `Component_`)",
    L"INSERT INTO `CreateFolder` (`Directory_`, `Component_`) VALUES ('EMPTYDIR', 'empty')",
    L"INSERT INTO `CreateFolder` (`Directory_`, `Component_`) VALUES ('USEDDIR', 'used')",
    L"INSERT INTO `CreateFolder` (`Directory_`, `Component_`) VALUES ('UNUSEDDIR', 'unused')",
    L"CREATE TABLE `Feature` (`Feature` CHAR(38) NOT NULL, `Feature_Parent` CHAR(38), `Title` CHAR(64), `Description` CHAR(255), `Display` SHORT, `Level` SHORT NOT NULL, `Directory_` CHAR(72), `Attributes` SHORT NOT NULL PRIMARY KEY `Feature`)",
    L"INSERT INTO `Feature` (`Feature`, `Feature_Parent`, `Title`, `Description`, `Display`, `Level`, `Directory_`, `Attributes`) VALUES ('main', '', '', '', 0, 1, '', 0)",
    L"INSERT INTO `Feature` (`Feature`, `Feature_Parent`, `Title`, `Description`, `Display`, `Level`, `Directory_`, `Attributes`) VALUES ('extra', '', '', '', 0, 1, '', 0)",
    L"CREATE TABLE `Component` (`Component` CHAR(72) NOT NULL, `ComponentId` CHAR(38), `Directory_` CHAR(72) NOT NULL, `Attributes` SHORT NOT NULL, `Condition` CHAR(255), `KeyPath` CHAR(72) PRIMARY KEY `Component`)",
    L"INSERT INTO `Component` (`Component`, `ComponentId`, `Directory_`, `Attributes`, `Condition`, `KeyPath`) VALUES ('main', '{2D9F4B70-A613-4C8E-B5D7-80E1C36A9F01}', 'APPDIR', 0, '', 'main.txt')",
    L"INSERT INTO `Component` (`Component`, `ComponentId`, `Directory_`, `Attributes`, `Condition`, `KeyPath`) VALUES ('extra', '{2D9F4B70-A613-4C8E-B5D7-80E1C36A9F02}', 'SUBDIR', 0, '', 'extra.txt')",
    L"INSERT INTO `Component` (`Component`, `ComponentId`, `Directory_`, `Attributes`, `Condition`, `KeyPath`) VALUES ('empty', '{2D9F4B70-A613-4C8E-B5D7-80E1C36A9F03}', 'EMPTYDIR', 0, '', '')",
    L"INSERT INTO `Component` (`Component`, `ComponentId`, `Directory_`, `Attributes`, `Condition`, `KeyPath`) VALUES ('used', '{2D9F4B70-A613-4C8E-B5D7-80E1C36A9F05}', 'USEDDIR', 0, '', '')",
    L"INSERT INTO `Component` (`Component`, `ComponentId`, `Directory_`, `Attributes`, `Condition`, `KeyPath`) VALUES ('unused', '{2D9F4B70-A613-4C8E-B5D7-80E1C36A9F05}', 'UNUSEDDIR', 0, '0', '')",
    L"INSERT INTO `Component` (`Component`, `ComponentId`, `Directory_`, `Attributes`, `Condition`, `KeyPath`) VALUES ('reg', '{2D9F4B70-A613-4C8E-B5D7-80E1C36A9F04}', 'REGDIR', 4, '', 'reg')",
    L"CREATE TABLE `FeatureComponents` (`Feature_` CHAR(38) NOT NULL, `Component_` CHAR(72) NOT NULL PRIMARY KEY `Feature_`, `Component_`)",
    L"INSERT INTO `FeatureComponents` (`Feature_`, `Component_`) VALUES ('main', 'main')",
    L"INSERT INTO `FeatureComponents` (`Feature_`, `Component_`) VALUES ('main', 'empty')",
    L"INSERT INTO `FeatureComponents` (`Feature_`, `Component_`) VALUES ('main', 'used')",
    L"INSERT INTO `FeatureComponents` (`Feature_`, `Component_`) VALUES ('main', 'unused')",
    L"INSERT INTO `FeatureComponents` (`Feature_`, `Component_`) VALUES ('main', 'reg')",
    L"INSERT INTO `FeatureComponents` (`Feature_`, `Component_`) VALUES ('extra', 'extra')",
    L"CREATE TABLE `File` (`File` CHAR(72) NOT NULL, `Component_` CHAR(72) NOT NULL, `FileName` CHAR(255) NOT NULL LOCALIZABLE, `FileSize` LONG NOT NULL, `Version` CHAR(72), `Language` CHAR(20), `Attributes` SHORT, `Sequence` LONG NOT NULL PRIMARY KEY `File`)",
    L"INSERT INTO `File` (`File`, `Component_`, `FileName`, `FileSize`, `Version`, `Language`, `Attributes`, `Sequence`) VALUES ('main.txt', 'main', 'main.txt', 4, '', '', 8192, 1)",
    L"INSERT INTO `File` (`File`, `Component_`, `FileName`, `FileSize`, `Version`, `Language`, `Attributes`, `Sequence`) VALUES ('extra.txt', 'extra', 'extra.txt', 4, '', '', 8192, 2)",
    L"CREATE TABLE `Media` (`DiskId` SHORT NOT NULL, `LastSequence` LONG NOT NULL, `DiskPrompt` CHAR(64), `Cabinet` CHAR(255), `VolumeLabel` CHAR(32), `Source` CHAR(72) PRIMARY KEY `DiskId`)",
    L"INSERT INTO `Media` (`DiskId`, `LastSequence`, `DiskPrompt`, `Cabinet`, `VolumeLabel`, `Source`) VALUES (1, 2, '', '', 'DISK1', '')",
    L"CREATE TABLE `Registry` (`Registry` CHAR(72) NOT NULL, `Root` SHORT NOT NULL, `Key` CHAR(255) NOT NULL LOCALIZABLE, `Name` CHAR(255) LOCALIZABLE, `Value` CHAR(0) LOCALIZABLE, `Component_` CHAR(72) NOT NULL PRIMARY KEY `Registry`)",
    L"INSERT INTO `Registry` (`Registry`, `Root`, `Key`, `Name`, `Value`, `Component_`) VALUES ('reg', 1, 'Software\\msi_apitest_targetdir', 'reg', '1', 'reg')",
    L"CREATE TABLE `InstallExecuteSequence` (`Action` CHAR(72) NOT NULL, `Condition` CHAR(255), `Sequence` SHORT PRIMARY KEY `Action`)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('CostInitialize', 100)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('FileCost', 200)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('CostFinalize', 300)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('InstallValidate', 400)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('InstallInitialize', 500)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('ProcessComponents', 510)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('UnpublishFeatures', 520)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('RemoveRegistryValues', 530)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('RemoveFiles', 540)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('RemoveFolders', 550)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('CreateFolders', 560)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('InstallFiles', 570)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('WriteRegistryValues', 600)",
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
                 !MsiSummaryInfoSetPropertyW(Summary, PID_REVNUMBER, VT_LPSTR, 0, NULL, L"{94A7C0E2-5F1B-4D83-A2C9-6B3E70D8F515}") &&
                 !MsiSummaryInfoSetPropertyW(Summary, PID_PAGECOUNT, VT_I4, 200, NULL, NULL) &&
                 !MsiSummaryInfoSetPropertyW(Summary, PID_WORDCOUNT, VT_I4, 8, NULL, NULL) && !MsiSummaryInfoPersist(Summary);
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
CheckExists(PCSTR Step, PCWSTR Name, BOOL Expected)
{
    BOOL Exists = GetFileAttributesW(InRoot(Name)) != INVALID_FILE_ATTRIBUTES;

    ok(Exists == Expected, "%s: %ls %s\n", Step, Name, Exists ? "exists" : "is missing");
}

static void
CheckFolder(MSIHANDLE Product, PCWSTR Folder, PCWSTR Expected)
{
    WCHAR Path[MAX_PATH] = L"";
    DWORD Length = _countof(Path);

    ok_int(MsiGetTargetPathW(Product, Folder, Path, &Length), ERROR_SUCCESS);
    ok(!wcscmp(Path, InRoot(Expected)), "%ls is %ls\n", Folder, Path);
}

START_TEST(targetdir)
{
    static const PCWSTR Folders[] =
    {
        L"chosen\\sub", L"chosen", L"kept", L"away", L"app\\sub", L"app", L"empty", L"used", L"unused", L"reg"
    };
    static const PCWSTR Files[] = { L"chosen\\sub\\extra.txt", L"chosen\\main.txt", L"app\\sub\\extra.txt", L"app\\main.txt" };
    WCHAR Package[MAX_PATH], Arguments[4 * MAX_PATH];
    INSTALLUILEVEL Level;
    MSIHANDLE Product = 0;
    UINT i;

    GetTempPathW(_countof(Root), Root);
    StringCchCatW(Root, _countof(Root), L"msi_targetdir\\");
    CreateDirectoryW(Root, NULL);
    StringCchCopyW(Package, _countof(Package), InRoot(L"package.msi"));
    ok(CreatePackage(Package), "Cannot create the package\n");
    ok(CreateSourceFile(L"main.txt") && CreateSourceFile(L"extra.txt"), "Cannot create the source files\n");
    Level = MsiSetInternalUI(INSTALLUILEVEL_NONE, NULL);
    MsiConfigureProductW(PRODUCT_CODE, 0, INSTALLSTATE_ABSENT);

    StringCchPrintfW(Arguments, _countof(Arguments), L"ADDLOCAL=main APPDIR=\"%lschosen\" EMPTYDIR=\"%lskept\" REGDIR=\"%lsaway\"",
                     Root, Root, Root);
    ok_int(MsiInstallProductW(Package, Arguments), ERROR_SUCCESS);
    CheckExists("installed", L"chosen\\main.txt", TRUE);
    CheckExists("installed", L"kept", TRUE);

    ok_int(MsiOpenProductW(PRODUCT_CODE, &Product), ERROR_SUCCESS);
    ok_int(MsiDoActionW(Product, L"CostInitialize"), ERROR_SUCCESS);
    ok_int(MsiDoActionW(Product, L"FileCost"), ERROR_SUCCESS);
    ok_int(MsiDoActionW(Product, L"CostFinalize"), ERROR_SUCCESS);
    CheckFolder(Product, L"TARGETDIR", L"");
    CheckFolder(Product, L"APPDIR", L"chosen\\");
    CheckFolder(Product, L"SUBDIR", L"chosen\\sub\\");
    CheckFolder(Product, L"EMPTYDIR", L"kept\\");
    CheckFolder(Product, L"REGDIR", L"reg\\");
    CheckFolder(Product, L"USEDDIR", L"used\\");
    MsiCloseHandle(Product);

    ok_int(MsiConfigureFeatureW(PRODUCT_CODE, L"extra", INSTALLSTATE_LOCAL), ERROR_SUCCESS);
    CheckExists("feature added", L"chosen\\sub\\extra.txt", TRUE);
    CheckExists("feature added", L"app\\sub\\extra.txt", FALSE);

    ok(DeleteFileW(InRoot(L"chosen\\main.txt")), "error %lu\n", GetLastError());
    StringCchPrintfW(Arguments, _countof(Arguments), L"REINSTALL=ALL APPDIR=\"%lsapp\"", Root);
    ok_int(MsiConfigureProductExW(PRODUCT_CODE, 0, INSTALLSTATE_DEFAULT, Arguments), ERROR_SUCCESS);
    CheckExists("repaired", L"chosen\\main.txt", TRUE);
    CheckExists("repaired", L"app\\main.txt", FALSE);

    ok_int(MsiConfigureProductW(PRODUCT_CODE, 0, INSTALLSTATE_ABSENT), ERROR_SUCCESS);
    CheckExists("uninstalled", L"chosen\\main.txt", FALSE);
    CheckExists("uninstalled", L"chosen\\sub\\extra.txt", FALSE);
    CheckExists("uninstalled", L"chosen", FALSE);
    CheckExists("uninstalled", L"kept", FALSE);

    MsiSetInternalUI(Level, NULL);
    for (i = 0; i < _countof(Files); i++)
        DeleteFileW(InRoot(Files[i]));
    for (i = 0; i < _countof(Folders); i++)
        RemoveDirectoryW(InRoot(Folders[i]));
    DeleteFileW(InRoot(L"main.txt"));
    DeleteFileW(InRoot(L"extra.txt"));
    DeleteFileW(Package);
    RemoveDirectoryW(InRoot(L""));
}
