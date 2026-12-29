/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Creation and removal of the .ini files of a package
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <msi.h>
#include <msidefs.h>
#include <msiquery.h>
#include <strsafe.h>

#define LONG_VALUE "0123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890123456789"
#define PRODUCT_CODE L"{D82F6A41-3C95-4B7E-91D0-5EA8C7F31624}"

static const PCWSTR Tables[] =
{
    L"CREATE TABLE `Property` (`Property` CHAR(72) NOT NULL, `Value` CHAR(0) NOT NULL PRIMARY KEY `Property`)",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductName', 'msi_apitest inifile')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductVersion', '1.0.0')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductLanguage', '1033')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('Manufacturer', 'LiberNT')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductCode', '{D82F6A41-3C95-4B7E-91D0-5EA8C7F31624}')",
    L"CREATE TABLE `Directory` (`Directory` CHAR(72) NOT NULL, `Directory_Parent` CHAR(72), `DefaultDir` CHAR(255) NOT NULL LOCALIZABLE PRIMARY KEY `Directory`)",
    L"INSERT INTO `Directory` (`Directory`, `Directory_Parent`, `DefaultDir`) VALUES ('TARGETDIR', '', 'SourceDir')",
    L"INSERT INTO `Directory` (`Directory`, `Directory_Parent`, `DefaultDir`) VALUES ('PARENTDIR', 'TARGETDIR', 'parent:.')",
    L"INSERT INTO `Directory` (`Directory`, `Directory_Parent`, `DefaultDir`) VALUES ('NEWDIR', 'PARENTDIR', 'new:.')",
    L"CREATE TABLE `Feature` (`Feature` CHAR(38) NOT NULL, `Feature_Parent` CHAR(38), `Title` CHAR(64), `Description` CHAR(255), `Display` SHORT, `Level` SHORT NOT NULL, `Directory_` CHAR(72), `Attributes` SHORT NOT NULL PRIMARY KEY `Feature`)",
    L"INSERT INTO `Feature` (`Feature`, `Feature_Parent`, `Title`, `Description`, `Display`, `Level`, `Directory_`, `Attributes`) VALUES ('main', '', '', '', 0, 1, '', 0)",
    L"CREATE TABLE `Component` (`Component` CHAR(72) NOT NULL, `ComponentId` CHAR(38), `Directory_` CHAR(72) NOT NULL, `Attributes` SHORT NOT NULL, `Condition` CHAR(255), `KeyPath` CHAR(72) PRIMARY KEY `Component`)",
    L"INSERT INTO `Component` (`Component`, `ComponentId`, `Directory_`, `Attributes`, `Condition`, `KeyPath`) VALUES ('ini', '{93C1E5B8-6F04-4D7A-8E29-B1D5A0F76C01}', 'TARGETDIR', 0, '', '')",
    L"CREATE TABLE `FeatureComponents` (`Feature_` CHAR(38) NOT NULL, `Component_` CHAR(72) NOT NULL PRIMARY KEY `Feature_`, `Component_`)",
    L"INSERT INTO `FeatureComponents` (`Feature_`, `Component_`) VALUES ('main', 'ini')",
    L"CREATE TABLE `IniFile` (`IniFile` CHAR(72) NOT NULL, `FileName` CHAR(255) NOT NULL LOCALIZABLE, `DirProperty` CHAR(72), `Section` CHAR(96) NOT NULL LOCALIZABLE, `Key` CHAR(128) NOT NULL LOCALIZABLE, `Value` CHAR(255) NOT NULL LOCALIZABLE, `Action` SHORT NOT NULL, `Component_` CHAR(72) NOT NULL PRIMARY KEY `IniFile`)",
    L"INSERT INTO `IniFile` (`IniFile`, `FileName`, `DirProperty`, `Section`, `Key`, `Value`, `Action`, `Component_`) VALUES ('new1', 'new.ini', 'NEWDIR', 'first', 'one', 'value', 0, 'ini')",
    L"INSERT INTO `IniFile` (`IniFile`, `FileName`, `DirProperty`, `Section`, `Key`, `Value`, `Action`, `Component_`) VALUES ('new2', 'new.ini', 'NEWDIR', 'first', 'two', 'value', 0, 'ini')",
    L"INSERT INTO `IniFile` (`IniFile`, `FileName`, `DirProperty`, `Section`, `Key`, `Value`, `Action`, `Component_`) VALUES ('new3', 'new.ini', 'NEWDIR', 'second', 'one', 'value', 1, 'ini')",
    L"INSERT INTO `IniFile` (`IniFile`, `FileName`, `DirProperty`, `Section`, `Key`, `Value`, `Action`, `Component_`) VALUES ('note', 'note.ini', 'TARGETDIR', 'first', 'one', 'value', 0, 'ini')",
    L"INSERT INTO `IniFile` (`IniFile`, `FileName`, `DirProperty`, `Section`, `Key`, `Value`, `Action`, `Component_`) VALUES ('key', 'key.ini', 'TARGETDIR', 'first', 'one', 'value', 0, 'ini')",
    L"INSERT INTO `IniFile` (`IniFile`, `FileName`, `DirProperty`, `Section`, `Key`, `Value`, `Action`, `Component_`) VALUES ('empty', 'empty.ini', 'TARGETDIR', 'first', 'one', 'value', 0, 'ini')",
    L"INSERT INTO `IniFile` (`IniFile`, `FileName`, `DirProperty`, `Section`, `Key`, `Value`, `Action`, `Component_`) VALUES ('section', 'section.ini', 'TARGETDIR', 'first', 'one', 'value', 0, 'ini')",
    L"INSERT INTO `IniFile` (`IniFile`, `FileName`, `DirProperty`, `Section`, `Key`, `Value`, `Action`, `Component_`) VALUES ('old', 'old.ini', 'TARGETDIR', 'first', 'one', 'value', 0, 'ini')",
    L"CREATE TABLE `RemoveIniFile` (`RemoveIniFile` CHAR(72) NOT NULL, `FileName` CHAR(255) NOT NULL LOCALIZABLE, `DirProperty` CHAR(72), `Section` CHAR(96) NOT NULL LOCALIZABLE, `Key` CHAR(128) NOT NULL LOCALIZABLE, `Value` CHAR(255) LOCALIZABLE, `Action` SHORT NOT NULL, `Component_` CHAR(72) NOT NULL PRIMARY KEY `RemoveIniFile`)",
    L"INSERT INTO `RemoveIniFile` (`RemoveIniFile`, `FileName`, `DirProperty`, `Section`, `Key`, `Value`, `Action`, `Component_`) VALUES ('last', 'last.ini', 'TARGETDIR', 'first', 'one', 'value', 2, 'ini')",
    L"INSERT INTO `RemoveIniFile` (`RemoveIniFile`, `FileName`, `DirProperty`, `Section`, `Key`, `Value`, `Action`, `Component_`) VALUES ('old', 'old.ini', 'TARGETDIR', 'first', 'one', 'value', 2, 'ini')",
    L"INSERT INTO `RemoveIniFile` (`RemoveIniFile`, `FileName`, `DirProperty`, `Section`, `Key`, `Value`, `Action`, `Component_`) VALUES ('other', 'other.ini', 'TARGETDIR', 'first', 'one', 'value', 2, 'ini')",
    L"CREATE TABLE `Media` (`DiskId` SHORT NOT NULL, `LastSequence` LONG NOT NULL, `DiskPrompt` CHAR(64), `Cabinet` CHAR(255), `VolumeLabel` CHAR(32), `Source` CHAR(72) PRIMARY KEY `DiskId`)",
    L"INSERT INTO `Media` (`DiskId`, `LastSequence`, `DiskPrompt`, `Cabinet`, `VolumeLabel`, `Source`) VALUES (1, 0, '', '', '', '')",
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
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('RemoveIniValues', 530)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('WriteIniValues', 540)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('RegisterUser', 610)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('RegisterProduct', 620)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('PublishFeatures', 630)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('PublishProduct', 640)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('InstallExecute', 645)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Condition`, `Sequence`) VALUES ('Fail', 'FAIL', 650)",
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
                 !MsiSummaryInfoSetPropertyW(Summary, PID_REVNUMBER, VT_LPSTR, 0, NULL, L"{7B90E3D6-41AC-4F28-B6C5-08D2F9A71E43}") &&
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
WriteText(PCWSTR Name, PCSTR Text)
{
    DWORD Written, Size = lstrlenA(Text);
    BOOL Result;
    HANDLE File = CreateFileW(InRoot(Name), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);

    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Result = WriteFile(File, Text, Size, &Written, NULL) && Written == Size;
    CloseHandle(File);
    return Result;
}

static void
CheckText(PCSTR Step, PCWSTR Name, PCSTR Expected)
{
    CHAR Text[500];
    DWORD Size = 0;
    HANDLE File = CreateFileW(InRoot(Name), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);

    if (File == INVALID_HANDLE_VALUE)
    {
        ok(!Expected, "%s: %ls is missing\n", Step, Name);
        return;
    }
    if (!ReadFile(File, Text, sizeof(Text) - 1, &Size, NULL))
        Size = 0;
    CloseHandle(File);
    Text[Size] = ANSI_NULL;
    ok(Expected && !lstrcmpA(Text, Expected), "%s: %ls contains '%s'\n", Step, Name, Text);
}

START_TEST(inifile)
{
    static const PCWSTR Files[] =
    {
        L"parent\\new\\new.ini", L"note.ini", L"key.ini", L"empty.ini", L"section.ini", L"old.ini", L"last.ini", L"other.ini", L"package.msi"
    };
    static const PCWSTR Folders[] = { L"parent\\new", L"parent", L"" };
    WCHAR Package[MAX_PATH];
    INSTALLUILEVEL Level;
    UINT i;

    GetTempPathW(_countof(Root), Root);
    StringCchCatW(Root, _countof(Root), L"msi_inifile\\");
    CreateDirectoryW(Root, NULL);
    StringCchCopyW(Package, _countof(Package), InRoot(L"package.msi"));
    ok(CreatePackage(Package), "Cannot create the package\n");
    Level = MsiSetInternalUI(INSTALLUILEVEL_NONE, NULL);
    MsiConfigureProductW(PRODUCT_CODE, 0, INSTALLSTATE_ABSENT);
    ok(WriteText(L"key.ini", "[first]\r\nkept=1\r\n") && WriteText(L"empty.ini", "[first]\r\nkept=1\r\none=\r\n") &&
       WriteText(L"section.ini", "[empty]\r\n") &&
       WriteText(L"old.ini", "[first]\r\none=1\r\n") && WriteText(L"last.ini", "[first]\r\none=" LONG_VALUE LONG_VALUE LONG_VALUE "\r\n") &&
       WriteText(L"other.ini", "[first]\r\none=1\r\n[last]\r\nkept=1\r\n"),
       "Cannot create the files\n");

    ok_int(MsiInstallProductW(Package, L"FAIL=1"), ERROR_INSTALL_FAILURE);
    CheckText("failed", L"parent\\new\\new.ini", NULL);
    CheckText("failed", L"note.ini", NULL);
    CheckText("failed", L"key.ini", "[first]\r\nkept=1\r\n");
    /* Windows Installer does not put an empty value back */
    CheckText("failed", L"empty.ini", "[first]\r\nkept=1\r\n");
    CheckText("failed", L"section.ini", "[empty]\r\n");
    CheckText("failed", L"old.ini", "[first]\r\none=1\r\n");
    CheckText("failed", L"last.ini", "[first]\r\none=" LONG_VALUE LONG_VALUE LONG_VALUE "\r\n");
    CheckText("failed", L"other.ini", "[last]\r\nkept=1\r\n[first]\r\none=1\r\n");
    MsiConfigureProductW(PRODUCT_CODE, 0, INSTALLSTATE_ABSENT);

    ok_int(MsiInstallProductW(Package, NULL), ERROR_SUCCESS);
    CheckText("installed", L"parent\\new\\new.ini", "[first]\r\none=value\r\ntwo=value\r\n[second]\r\none=value\r\n");
    CheckText("installed", L"note.ini", "[first]\r\none=value\r\n");
    CheckText("installed", L"key.ini", "[first]\r\nkept=1\r\none=value\r\n");
    CheckText("installed", L"section.ini", "[empty]\r\n[first]\r\none=value\r\n");
    CheckText("installed", L"old.ini", "[first]\r\none=value\r\n");
    CheckText("installed", L"last.ini", NULL);
    CheckText("installed", L"other.ini", "[last]\r\nkept=1\r\n");

    ok(WriteText(L"note.ini", "[first]\r\none=value\r\n; note\r\n"), "Cannot change the file\n");
    ok_int(MsiConfigureProductW(PRODUCT_CODE, 0, INSTALLSTATE_ABSENT), ERROR_SUCCESS);
    CheckText("uninstalled", L"parent\\new\\new.ini", NULL);
    CheckText("uninstalled", L"note.ini", NULL);
    CheckText("uninstalled", L"old.ini", NULL);
    CheckText("uninstalled", L"key.ini", "[first]\r\nkept=1\r\n");
    CheckText("uninstalled", L"section.ini", "[empty]\r\n");
    CheckText("uninstalled", L"other.ini", "[last]\r\nkept=1\r\n");

    ok_int(MsiInstallProductW(Package, NULL), ERROR_SUCCESS);
    ok_int(MsiConfigureProductExW(PRODUCT_CODE, 0, INSTALLSTATE_ABSENT, L"FAIL=1"), ERROR_INSTALL_FAILURE);
    CheckText("uninstall failed", L"parent\\new\\new.ini", "[second]\r\none=value\r\n[first]\r\ntwo=value\r\none=value\r\n");
    CheckText("uninstall failed", L"note.ini", "[first]\r\none=value\r\n");
    CheckText("uninstall failed", L"key.ini", "[first]\r\nkept=1\r\none=value\r\n");

    MsiConfigureProductW(PRODUCT_CODE, 0, INSTALLSTATE_ABSENT);
    MsiSetInternalUI(Level, NULL);
    for (i = 0; i < _countof(Files); i++)
        DeleteFileW(InRoot(Files[i]));
    for (i = 0; i < _countof(Folders); i++)
        RemoveDirectoryW(InRoot(Folders[i]));
}
