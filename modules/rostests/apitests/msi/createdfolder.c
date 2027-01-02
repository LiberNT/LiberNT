/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Removal of the folders that a package created
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <msi.h>
#include <msidefs.h>
#include <msiquery.h>
#include <strsafe.h>

#define LONGEST_NAME 40

static const PCWSTR Tables[] =
{
    L"CREATE TABLE `Property` (`Property` CHAR(72) NOT NULL, `Value` CHAR(0) NOT NULL PRIMARY KEY `Property`)",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductName', 'msi_apitest createdfolder')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductVersion', '1.0.0')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductLanguage', '1033')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('Manufacturer', 'LiberNT')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductCode', '%ls00}')",
    L"CREATE TABLE `Directory` (`Directory` CHAR(72) NOT NULL, `Directory_Parent` CHAR(72), `DefaultDir` CHAR(255) NOT NULL LOCALIZABLE PRIMARY KEY `Directory`)",
    L"INSERT INTO `Directory` (`Directory`, `Directory_Parent`, `DefaultDir`) VALUES ('TARGETDIR', '', 'SourceDir')",
    L"INSERT INTO `Directory` (`Directory`, `Directory_Parent`, `DefaultDir`) VALUES ('PARENTDIR', 'TARGETDIR', 'parent:.')",
    L"INSERT INTO `Directory` (`Directory`, `Directory_Parent`, `DefaultDir`) VALUES ('MIDDLEDIR', 'PARENTDIR', 'middle:.')",
    L"INSERT INTO `Directory` (`Directory`, `Directory_Parent`, `DefaultDir`) VALUES ('FILEDIR', 'MIDDLEDIR', 'file:.')",
    L"INSERT INTO `Directory` (`Directory`, `Directory_Parent`, `DefaultDir`) VALUES ('COPYDIR', 'PARENTDIR', 'copy:.')",
    L"INSERT INTO `Directory` (`Directory`, `Directory_Parent`, `DefaultDir`) VALUES ('LINKDIR', 'PARENTDIR', 'link:.')",
    L"INSERT INTO `Directory` (`Directory`, `Directory_Parent`, `DefaultDir`) VALUES ('MOVEDIR', 'PARENTDIR', 'move:.')",
    L"INSERT INTO `Directory` (`Directory`, `Directory_Parent`, `DefaultDir`) VALUES ('OUTERDIR', 'TARGETDIR', 'outer:.')",
    L"INSERT INTO `Directory` (`Directory`, `Directory_Parent`, `DefaultDir`) VALUES ('EMPTYDIR', 'OUTERDIR', 'empty:.')",
    L"INSERT INTO `Directory` (`Directory`, `Directory_Parent`, `DefaultDir`) VALUES ('OLDDIR', 'TARGETDIR', 'old:.')",
    L"INSERT INTO `Directory` (`Directory`, `Directory_Parent`, `DefaultDir`) VALUES ('OLDFILEDIR', 'OLDDIR', 'file:.')",
    L"INSERT INTO `Directory` (`Directory`, `Directory_Parent`, `DefaultDir`) VALUES ('OLDEMPTYDIR', 'OLDDIR', 'empty:.')",
    L"INSERT INTO `Directory` (`Directory`, `Directory_Parent`, `DefaultDir`) VALUES ('SHAREDDIR', 'TARGETDIR', 'shared:.')",
    L"INSERT INTO `Directory` (`Directory`, `Directory_Parent`, `DefaultDir`) VALUES ('SUBDIR', 'SHAREDDIR', 'sub:.')",
    L"CREATE TABLE `CreateFolder` (`Directory_` CHAR(72) NOT NULL, `Component_` CHAR(72) NOT NULL PRIMARY KEY `Directory_`, `Component_`)",
    L"INSERT INTO `CreateFolder` (`Directory_`, `Component_`) VALUES ('EMPTYDIR', 'file')",
    L"INSERT INTO `CreateFolder` (`Directory_`, `Component_`) VALUES ('OLDEMPTYDIR', 'file')",
    L"CREATE TABLE `Feature` (`Feature` CHAR(38) NOT NULL, `Feature_Parent` CHAR(38), `Title` CHAR(64), `Description` CHAR(255), `Display` SHORT, `Level` SHORT NOT NULL, `Directory_` CHAR(72), `Attributes` SHORT NOT NULL PRIMARY KEY `Feature`)",
    L"INSERT INTO `Feature` (`Feature`, `Feature_Parent`, `Title`, `Description`, `Display`, `Level`, `Directory_`, `Attributes`) VALUES ('main', '', '', '', 0, 1, '', 0)",
    L"CREATE TABLE `Component` (`Component` CHAR(72) NOT NULL, `ComponentId` CHAR(38), `Directory_` CHAR(72) NOT NULL, `Attributes` SHORT NOT NULL, `Condition` CHAR(255), `KeyPath` CHAR(72) PRIMARY KEY `Component`)",
    L"INSERT INTO `Component` (`Component`, `ComponentId`, `Directory_`, `Attributes`, `Condition`, `KeyPath`) VALUES ('file', '%ls01}', 'FILEDIR', 0, '', 'file.txt')",
    L"INSERT INTO `Component` (`Component`, `ComponentId`, `Directory_`, `Attributes`, `Condition`, `KeyPath`) VALUES ('old', '%ls02}', 'OLDFILEDIR', 0, '', 'old.txt')",
    L"INSERT INTO `Component` (`Component`, `ComponentId`, `Directory_`, `Attributes`, `Condition`, `KeyPath`) VALUES ('sub', '%ls03}', 'SUBDIR', 0, '', 'sub.txt')",
    L"INSERT INTO `Component` (`Component`, `ComponentId`, `Directory_`, `Attributes`, `Condition`, `KeyPath`) VALUES ('move', '%ls04}', 'MOVEDIR', 0, '', 'move.txt')",
    L"CREATE TABLE `FeatureComponents` (`Feature_` CHAR(38) NOT NULL, `Component_` CHAR(72) NOT NULL PRIMARY KEY `Feature_`, `Component_`)",
    L"INSERT INTO `FeatureComponents` (`Feature_`, `Component_`) VALUES ('main', 'file')",
    L"INSERT INTO `FeatureComponents` (`Feature_`, `Component_`) VALUES ('main', 'old')",
    L"INSERT INTO `FeatureComponents` (`Feature_`, `Component_`) VALUES ('main', 'sub')",
    L"INSERT INTO `FeatureComponents` (`Feature_`, `Component_`) VALUES ('main', 'move')",
    L"CREATE TABLE `File` (`File` CHAR(72) NOT NULL, `Component_` CHAR(72) NOT NULL, `FileName` CHAR(255) NOT NULL LOCALIZABLE, `FileSize` LONG NOT NULL, `Version` CHAR(72), `Language` CHAR(20), `Attributes` SHORT, `Sequence` LONG NOT NULL PRIMARY KEY `File`)",
    L"INSERT INTO `File` (`File`, `Component_`, `FileName`, `FileSize`, `Version`, `Language`, `Attributes`, `Sequence`) VALUES ('file.txt', 'file', 'file.txt', 4, '', '', 8192, 1)",
    L"INSERT INTO `File` (`File`, `Component_`, `FileName`, `FileSize`, `Version`, `Language`, `Attributes`, `Sequence`) VALUES ('old.txt', 'old', 'old.txt', 4, '', '', 8192, 2)",
    L"INSERT INTO `File` (`File`, `Component_`, `FileName`, `FileSize`, `Version`, `Language`, `Attributes`, `Sequence`) VALUES ('sub.txt', 'sub', 'sub.txt', 4, '', '', 8192, 3)",
    L"INSERT INTO `File` (`File`, `Component_`, `FileName`, `FileSize`, `Version`, `Language`, `Attributes`, `Sequence`) VALUES ('move.txt', 'move', 'move.txt', 4, '', '', 8192, 4)",
    L"CREATE TABLE `Media` (`DiskId` SHORT NOT NULL, `LastSequence` LONG NOT NULL, `DiskPrompt` CHAR(64), `Cabinet` CHAR(255), `VolumeLabel` CHAR(32), `Source` CHAR(72) PRIMARY KEY `DiskId`)",
    L"INSERT INTO `Media` (`DiskId`, `LastSequence`, `DiskPrompt`, `Cabinet`, `VolumeLabel`, `Source`) VALUES (1, 4, '', '', 'DISK1', '')",
    L"CREATE TABLE `MoveFile` (`FileKey` CHAR(72) NOT NULL, `Component_` CHAR(72) NOT NULL, `SourceName` CHAR(255) LOCALIZABLE, `DestName` CHAR(255) LOCALIZABLE, `SourceFolder` CHAR(72), `DestFolder` CHAR(72) NOT NULL, `Options` SHORT NOT NULL PRIMARY KEY `FileKey`)",
    L"INSERT INTO `MoveFile` (`FileKey`, `Component_`, `SourceName`, `DestName`, `SourceFolder`, `DestFolder`, `Options`) VALUES ('move', 'move', 'move.txt', 'move.txt', 'TARGETDIR', 'MOVEDIR', 0)",
    L"CREATE TABLE `DuplicateFile` (`FileKey` CHAR(72) NOT NULL, `Component_` CHAR(72) NOT NULL, `File_` CHAR(72) NOT NULL, `DestName` CHAR(255) LOCALIZABLE, `DestFolder` CHAR(72) PRIMARY KEY `FileKey`)",
    L"INSERT INTO `DuplicateFile` (`FileKey`, `Component_`, `File_`, `DestName`, `DestFolder`) VALUES ('copy', 'file', 'file.txt', 'copy.txt', 'COPYDIR')",
    L"CREATE TABLE `Shortcut` (`Shortcut` CHAR(72) NOT NULL, `Directory_` CHAR(72) NOT NULL, `Name` CHAR(128) NOT NULL LOCALIZABLE, `Component_` CHAR(72) NOT NULL, `Target` CHAR(72) NOT NULL, `Arguments` CHAR(255), `Description` CHAR(255) LOCALIZABLE, `Hotkey` SHORT, `Icon_` CHAR(72), `IconIndex` SHORT, `ShowCmd` SHORT, `WkDir` CHAR(72) PRIMARY KEY `Shortcut`)",
    L"INSERT INTO `Shortcut` (`Shortcut`, `Directory_`, `Name`, `Component_`, `Target`, `Arguments`, `Description`, `Icon_`, `WkDir`) VALUES ('link', 'LINKDIR', 'link', 'file', '[#file.txt]', '', '', '', '')",
    L"CREATE TABLE `CustomAction` (`Action` CHAR(72) NOT NULL, `Type` SHORT NOT NULL, `Source` CHAR(72), `Target` CHAR(255) PRIMARY KEY `Action`)",
    L"INSERT INTO `CustomAction` (`Action`, `Type`, `Source`, `Target`) VALUES ('Fail', 19, '', 'failed')",
    L"CREATE TABLE `InstallExecuteSequence` (`Action` CHAR(72) NOT NULL, `Condition` CHAR(255), `Sequence` SHORT PRIMARY KEY `Action`)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('CostInitialize', 100)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('FileCost', 200)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('CostFinalize', 300)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('InstallValidate', 400)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('InstallInitialize', 500)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('ProcessComponents', 510)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('UnpublishFeatures', 520)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('RemoveShortcuts', 530)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('RemoveDuplicateFiles', 540)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('RemoveFiles', 550)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('RemoveFolders', 560)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('CreateFolders', 570)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('MoveFiles', 575)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('InstallFiles', 580)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('DuplicateFiles', 590)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('CreateShortcuts', 600)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('RegisterUser', 610)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('RegisterProduct', 620)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('PublishFeatures', 630)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('PublishProduct', 640)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Condition`, `Sequence`) VALUES ('Fail', 'FAIL', 650)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('InstallFinalize', 700)",
};

static WCHAR RunId[39], ProductCode[39], Root[MAX_PATH];

static BOOL
CreateIdentifiers(void)
{
    GUID Guid;
    BOOL Result;

    Result = SUCCEEDED(CoCreateGuid(&Guid)) && StringFromGUID2(&Guid, RunId, _countof(RunId));
    ok(Result, "Cannot create the identifiers\n");
    if (!Result)
        return FALSE;
    RunId[35] = UNICODE_NULL;
    Result = SUCCEEDED(StringCchPrintfW(ProductCode, _countof(ProductCode), L"%ls00}", RunId)) &&
             MsiQueryProductStateW(ProductCode) == INSTALLSTATE_UNKNOWN;
    ok(Result, "The product is already there\n");
    return Result;
}

static BOOL
CreateRoot(void)
{
    DWORD Length = GetTempPathW(_countof(Root), Root);
    BOOL Result;

    Result = Length && Length < _countof(Root) - LONGEST_NAME &&
             SUCCEEDED(StringCchPrintfW(Root + Length, _countof(Root) - LONGEST_NAME - Length, L"msi_createdfolder%ls\\", RunId + 1)) &&
             CreateDirectoryW(Root, NULL);
    ok(Result, "Cannot create the root folder: %lu\n", GetLastError());
    return Result;
}

static UINT
RunInstaller(PCWSTR Package, PCWSTR CommandLine)
{
    UINT Error = ERROR_SUCCESS, i;

    for (i = 0; i < 120; i++)
    {
        if (Package)
            Error = MsiInstallProductW(Package, CommandLine);
        else
            Error = MsiConfigureProductExW(ProductCode, 0, INSTALLSTATE_ABSENT, CommandLine);
        if (Error != ERROR_INSTALL_ALREADY_RUNNING)
            break;
        Sleep(500);
    }
    return Error;
}

static BOOL
Query(MSIHANDLE Database, PCWSTR Format, PCWSTR Argument)
{
    WCHAR Text[600];
    MSIHANDLE View;
    UINT Error;

    if (FAILED(StringCchPrintfW(Text, _countof(Text), Format, Argument)) || MsiDatabaseOpenViewW(Database, Text, &View))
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
    WCHAR PackageCode[39];
    UINT i;

    if (MsiOpenDatabaseW(Package, (LPCWSTR)MSIDBOPEN_CREATE, &Database))
        return FALSE;
    for (i = 0; Result && i < _countof(Tables); i++)
        Result = Query(Database, Tables[i], RunId);
    Result = Result && Query(Database, L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('TARGETDIR', '%ls')", Root);
    Result = Result && SUCCEEDED(StringCchPrintfW(PackageCode, _countof(PackageCode), L"%lsFF}", RunId));
    if (Result && !MsiGetSummaryInformationW(Database, NULL, 4, &Summary))
    {
        Result = !MsiSummaryInfoSetPropertyW(Summary, PID_TEMPLATE, VT_LPSTR, 0, NULL, L"Intel;1033") &&
                 !MsiSummaryInfoSetPropertyW(Summary, PID_REVNUMBER, VT_LPSTR, 0, NULL, PackageCode) &&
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
CreateFolder(PCWSTR Name)
{
    return CreateDirectoryW(InRoot(Name), NULL) || GetLastError() == ERROR_ALREADY_EXISTS;
}

static BOOL
RemoveProduct(void)
{
    UINT Error = RunInstaller(NULL, NULL);

    ok(Error == ERROR_SUCCESS || Error == ERROR_UNKNOWN_PRODUCT, "Cannot remove the product: %u\n", Error);
    return Error == ERROR_SUCCESS || Error == ERROR_UNKNOWN_PRODUCT;
}


static BOOL
CreateOldFolders(void)
{
    BOOL Result = CreateFolder(L"old") && CreateFolder(L"old\\file") && CreateFolder(L"old\\empty") && CreateFolder(L"shared");

    ok(Result, "Cannot create the folders: %lu\n", GetLastError());
    return Result;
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
CheckRecord(PCSTR Step, PCWSTR Name, PCWSTR Expected)
{
    WCHAR Data[8] = L"none";
    DWORD Size = sizeof(Data);
    HKEY Key;

    if (!RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"Software\\Microsoft\\Windows\\CurrentVersion\\Installer\\Folders", 0,
                       KEY_READ | KEY_WOW64_64KEY, &Key))
    {
        RegQueryValueExW(Key, InRoot(Name), NULL, NULL, (PBYTE)Data, &Size);
        RegCloseKey(Key);
    }
    ok(!lstrcmpW(Data, Expected), "%s: %ls is recorded as '%ls'\n", Step, Name, Data);
}

static void
CheckOldFolders(PCSTR Step)
{
    CheckExists(Step, L"old\\file", TRUE);
    CheckExists(Step, L"old\\empty", TRUE);
    CheckExists(Step, L"shared", TRUE);
}

static const PCWSTR Files[] =
{
    L"parent\\middle\\file\\file.txt", L"parent\\copy\\copy.txt", L"parent\\link\\link.lnk", L"parent\\move\\move.txt",
    L"old\\file\\old.txt", L"shared\\sub\\sub.txt", L"file.txt", L"old.txt", L"sub.txt", L"move.txt", L"package.msi"
};

static void
TestFolders(PCWSTR Package)
{
    UINT i;

    if (!RemoveProduct() || !CreateOldFolders())
        return;

    ok_int(RunInstaller(Package, L"FAIL=1"), ERROR_INSTALL_FAILURE);
    CheckOldFolders("failed");
    CheckExists("failed", L"parent", FALSE);
    CheckExists("failed", L"outer", FALSE);

    if (!CreateOldFolders())
        return;
    ok_int(RunInstaller(Package, NULL), ERROR_SUCCESS);
    for (i = 0; i < 6; i++)
        CheckExists("installed", Files[i], TRUE);
    CheckExists("installed", L"outer\\empty", TRUE);
    CheckRecord("installed", L"parent\\", L"");
    CheckRecord("installed", L"parent\\move\\", L"");
    CheckRecord("installed", L"outer\\", L"1");
    CheckRecord("installed", L"old\\empty\\", L"none");

    ok_int(RunInstaller(NULL, NULL), ERROR_SUCCESS);
    CheckOldFolders("uninstalled");
    CheckExists("uninstalled", L"parent\\middle", FALSE);
    CheckExists("uninstalled", L"parent\\copy", FALSE);
    CheckExists("uninstalled", L"parent\\link", FALSE);
    CheckExists("uninstalled", L"parent\\move", FALSE);
    CheckExists("uninstalled", L"parent", FALSE);
    CheckExists("uninstalled", L"outer", FALSE);
    CheckExists("uninstalled", L"shared\\sub", FALSE);
    CheckRecord("uninstalled", L"parent\\", L"none");
    CheckRecord("uninstalled", L"outer\\", L"none");
}

START_TEST(createdfolder)
{
    static const PCWSTR Folders[] =
    {
        L"parent\\middle\\file", L"parent\\middle", L"parent\\copy", L"parent\\link", L"parent\\move", L"parent", L"outer\\empty", L"outer",
        L"old\\file", L"old\\empty", L"old", L"shared\\sub", L"shared"
    };
    WCHAR Package[MAX_PATH];
    INSTALLUILEVEL Level;
    BOOL Ready;
    UINT i;

    if (!CreateIdentifiers() || !CreateRoot())
        return;
    StringCchCopyW(Package, _countof(Package), InRoot(L"package.msi"));
    Level = MsiSetInternalUI(INSTALLUILEVEL_NONE, NULL);
    Ready = CreatePackage(Package) && CreateSourceFile(L"file.txt") && CreateSourceFile(L"old.txt") &&
            CreateSourceFile(L"sub.txt") && CreateSourceFile(L"move.txt");
    ok(Ready, "Cannot create the package and its files\n");
    if (Ready)
    {
        TestFolders(Package);
        RemoveProduct();
    }

    MsiSetInternalUI(Level, NULL);
    for (i = 0; i < _countof(Files); i++)
        DeleteFileW(InRoot(Files[i]));
    for (i = 0; i < _countof(Folders); i++)
        RemoveDirectoryW(InRoot(Folders[i]));
    ok(RemoveDirectoryW(Root), "Cannot remove the root folder: %lu\n", GetLastError());
}
