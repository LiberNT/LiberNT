/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Removal of the strings that a package added to REG_MULTI_SZ values
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <msi.h>
#include <msidefs.h>
#include <msiquery.h>
#include <strsafe.h>

#define PRODUCT_CODE L"{5A0D3C7E-91F4-4B62-8E1D-27C6B9F0A483}"
#define KEY_NAME L"Software\\msi_apitest_multisz"

static const PCWSTR Tables[] =
{
    L"CREATE TABLE `Property` (`Property` CHAR(72) NOT NULL, `Value` CHAR(0) NOT NULL PRIMARY KEY `Property`)",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductName', 'msi_apitest multisz')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductVersion', '1.0.0')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductLanguage', '1033')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('Manufacturer', 'LiberNT')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('TARGETDIR', 'C:\\msi_multisz')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductCode', '{5A0D3C7E-91F4-4B62-8E1D-27C6B9F0A483}')",
    L"CREATE TABLE `Directory` (`Directory` CHAR(72) NOT NULL, `Directory_Parent` CHAR(72), `DefaultDir` CHAR(255) NOT NULL LOCALIZABLE PRIMARY KEY `Directory`)",
    L"INSERT INTO `Directory` (`Directory`, `Directory_Parent`, `DefaultDir`) VALUES ('TARGETDIR', '', 'SourceDir')",
    L"CREATE TABLE `Feature` (`Feature` CHAR(38) NOT NULL, `Feature_Parent` CHAR(38), `Title` CHAR(64), `Description` CHAR(255), `Display` SHORT, `Level` SHORT NOT NULL, `Directory_` CHAR(72), `Attributes` SHORT NOT NULL PRIMARY KEY `Feature`)",
    L"INSERT INTO `Feature` (`Feature`, `Feature_Parent`, `Title`, `Description`, `Display`, `Level`, `Directory_`, `Attributes`) VALUES ('main', '', '', '', 0, 1, '', 0)",
    L"INSERT INTO `Feature` (`Feature`, `Feature_Parent`, `Title`, `Description`, `Display`, `Level`, `Directory_`, `Attributes`) VALUES ('extra', '', '', '', 0, 1, '', 0)",
    L"CREATE TABLE `Component` (`Component` CHAR(72) NOT NULL, `ComponentId` CHAR(38), `Directory_` CHAR(72) NOT NULL, `Attributes` SHORT NOT NULL, `Condition` CHAR(255), `KeyPath` CHAR(72) PRIMARY KEY `Component`)",
    L"INSERT INTO `Component` (`Component`, `ComponentId`, `Directory_`, `Attributes`, `Condition`, `KeyPath`) VALUES ('main', '{8C2F6B15-3D70-4E9A-A4B8-F16D05C3E701}', 'TARGETDIR', 4, '', 'main')",
    L"INSERT INTO `Component` (`Component`, `ComponentId`, `Directory_`, `Attributes`, `Condition`, `KeyPath`) VALUES ('extra', '{8C2F6B15-3D70-4E9A-A4B8-F16D05C3E702}', 'TARGETDIR', 4, '', 'extra')",
    L"CREATE TABLE `FeatureComponents` (`Feature_` CHAR(38) NOT NULL, `Component_` CHAR(72) NOT NULL PRIMARY KEY `Feature_`, `Component_`)",
    L"INSERT INTO `FeatureComponents` (`Feature_`, `Component_`) VALUES ('main', 'main')",
    L"INSERT INTO `FeatureComponents` (`Feature_`, `Component_`) VALUES ('extra', 'extra')",
    L"CREATE TABLE `File` (`File` CHAR(72) NOT NULL, `Component_` CHAR(72) NOT NULL, `FileName` CHAR(255) NOT NULL LOCALIZABLE, `FileSize` LONG NOT NULL, `Version` CHAR(72), `Language` CHAR(20), `Attributes` SHORT, `Sequence` LONG NOT NULL PRIMARY KEY `File`)",
    L"CREATE TABLE `Media` (`DiskId` SHORT NOT NULL, `LastSequence` LONG NOT NULL, `DiskPrompt` CHAR(64), `Cabinet` CHAR(255), `VolumeLabel` CHAR(32), `Source` CHAR(72) PRIMARY KEY `DiskId`)",
    L"INSERT INTO `Media` (`DiskId`, `LastSequence`, `DiskPrompt`, `Cabinet`, `VolumeLabel`, `Source`) VALUES (1, 1, '', '', 'DISK1', '')",
    L"CREATE TABLE `Registry` (`Registry` CHAR(72) NOT NULL, `Root` SHORT NOT NULL, `Key` CHAR(255) NOT NULL LOCALIZABLE, `Name` CHAR(255) LOCALIZABLE, `Value` CHAR(0) LOCALIZABLE, `Component_` CHAR(72) NOT NULL PRIMARY KEY `Registry`)",
    L"INSERT INTO `Registry` (`Registry`, `Root`, `Key`, `Name`, `Value`, `Component_`) VALUES ('main', 1, 'Software\\msi_apitest_multisz\\main', 'main', '1', 'main')",
    L"INSERT INTO `Registry` (`Registry`, `Root`, `Key`, `Name`, `Value`, `Component_`) VALUES ('extra', 1, 'Software\\msi_apitest_multisz\\extra', 'extra', '1', 'extra')",
    L"INSERT INTO `Registry` (`Registry`, `Root`, `Key`, `Name`, `Value`, `Component_`) VALUES ('shared1', 1, 'Software\\msi_apitest_multisz', 'shared', '[~]b', 'main')",
    L"INSERT INTO `Registry` (`Registry`, `Root`, `Key`, `Name`, `Value`, `Component_`) VALUES ('shared2', 1, 'Software\\msi_apitest_multisz', 'shared', '[~]c', 'extra')",
    L"INSERT INTO `Registry` (`Registry`, `Root`, `Key`, `Name`, `Value`, `Component_`) VALUES ('folder', 1, 'Software\\msi_apitest_multisz', 'folder', '[~][$main]', 'extra')",
    L"CREATE TABLE `CustomAction` (`Action` CHAR(72) NOT NULL, `Type` SHORT NOT NULL, `Source` CHAR(72), `Target` CHAR(255) PRIMARY KEY `Action`)",
    L"INSERT INTO `CustomAction` (`Action`, `Type`, `Source`, `Target`) VALUES ('Fail', 19, '', 'expected failure')",
    L"CREATE TABLE `InstallExecuteSequence` (`Action` CHAR(72) NOT NULL, `Condition` CHAR(255), `Sequence` SHORT PRIMARY KEY `Action`)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('CostInitialize', 100)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('FileCost', 200)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('CostFinalize', 300)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('InstallValidate', 400)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('InstallInitialize', 500)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('ProcessComponents', 510)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('UnpublishFeatures', 520)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('RemoveRegistryValues', 530)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('WriteRegistryValues', 600)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('RegisterUser', 610)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('RegisterProduct', 620)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('PublishFeatures', 630)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('PublishProduct', 640)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Condition`, `Sequence`) VALUES ('InstallExecute', 'FAIL', 650)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Condition`, `Sequence`) VALUES ('Fail', 'FAIL', 660)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('InstallFinalize', 700)",
};

static const struct
{
    PCWSTR Data;
    PCWSTR Installed;
    DWORD ChangedType;
    PCWSTR Changed;
    PCWSTR Left;
} Cases[] =
{
    { L"[~]b", L"a\0b\0", REG_NONE, NULL, L"a\0" },
    { L"b[~]", L"b\0a\0", REG_NONE, NULL, L"a\0" },
    { L"[~]b[~]c", L"a\0b\0c\0", REG_NONE, NULL, L"a\0" },
    { L"[~][ProductName]", L"a\0msi_apitest multisz\0", REG_NONE, NULL, L"a\0" },
    { L"[~]b[~]c", L"a\0b\0c\0", REG_MULTI_SZ, L"c\0a\0b\0d\0", L"a\0d\0" },
    { L"b[~]", L"b\0a\0", REG_MULTI_SZ, L"b\0a\0b\0", L"a\0" },
    { L"[~]b", L"a\0b\0", REG_MULTI_SZ, L"a\0B\0bc\0", L"a\0bc\0" },
    { L"[~]b", L"a\0b\0", REG_MULTI_SZ, L"a\0", L"a\0" },
    { L"[~]b", L"a\0b\0", REG_MULTI_SZ, L"b\0", NULL },
    { L"[~]b", L"a\0b\0", REG_SZ, L"x\0", NULL },
    { L"b[~]c", L"b\0c\0", REG_MULTI_SZ, L"b\0c\0d\0", NULL },
    { L"[~]b[~]", L"b\0", REG_MULTI_SZ, L"b\0d\0", NULL },
    { L"[~][GONE]", L"a\0gone\0", REG_MULTI_SZ, L"a\0gone\0", NULL },
    { L"[~]", L"", REG_MULTI_SZ, L"d\0", NULL },
    { L"[~][$main]", L"a\0C:\\msi_multisz\\\0", REG_NONE, NULL, NULL },
    { L"[$main][~]", L"C:\\msi_multisz\\\0a\0", REG_NONE, NULL, NULL },
    { L"[~][$extra]", L"a\0C:\\msi_multisz\\\0", REG_NONE, NULL, NULL },
    { L"[~][$main]x", L"a\0C:\\msi_multisz\\x\0", REG_NONE, NULL, L"a\0C:\\msi_multisz\\x\0" },
    { L"[~][$main][~]b", L"a\0C:\\msi_multisz\\\0b\0", REG_NONE, NULL, L"a\0C:\\msi_multisz\\\0b\0" },
};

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
    WCHAR Text[300];
    UINT i;

    DeleteFileW(Package);
    if (MsiOpenDatabaseW(Package, (LPCWSTR)MSIDBOPEN_CREATE, &Database))
        return FALSE;
    for (i = 0; Result && i < _countof(Tables); i++)
        Result = Query(Database, Tables[i]);
    for (i = 0; Result && i < _countof(Cases); i++)
    {
        StringCchPrintfW(Text, _countof(Text),
                         L"INSERT INTO `Registry` (`Registry`, `Root`, `Key`, `Name`, `Value`, `Component_`) "
                         L"VALUES ('case%u', 1, 'Software\\msi_apitest_multisz', 'case%u', '%ls', 'main')", i, i, Cases[i].Data);
        Result = Query(Database, Text);
    }
    if (Result && !MsiGetSummaryInformationW(Database, NULL, 4, &Summary))
    {
        Result = !MsiSummaryInfoSetPropertyW(Summary, PID_TEMPLATE, VT_LPSTR, 0, NULL, L"Intel;1033") &&
                 !MsiSummaryInfoSetPropertyW(Summary, PID_REVNUMBER, VT_LPSTR, 0, NULL, L"{B7E41F92-6C0A-4D38-95E3-A8D2074FC16B}") &&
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

static DWORD
ListSize(PCWSTR List)
{
    PCWSTR End = List;

    while (*End)
        End += wcslen(End) + 1;
    return (DWORD)(End + 1 - List) * sizeof(WCHAR);
}

static void
CheckValue(HKEY Key, PCSTR Step, PCWSTR Name, PCWSTR Expected)
{
    WCHAR Value[100];
    DWORD Type = REG_NONE, Size = sizeof(Value);
    LONG Error = RegQueryValueExW(Key, Name, NULL, &Type, (BYTE *)Value, &Size);

    if (!Expected)
    {
        ok(Error == ERROR_FILE_NOT_FOUND, "%s, %ls: error %ld\n", Step, Name, Error);
        return;
    }
    ok(Error == ERROR_SUCCESS && Type == REG_MULTI_SZ, "%s, %ls: error %ld, type %lu\n", Step, Name, Error, Type);
    if (!Error)
        ok(Size == ListSize(Expected) && !memcmp(Value, Expected, Size), "%s, %ls: got %s\n", Step, Name,
           wine_dbgstr_wn(Value, Size / sizeof(WCHAR)));
}

START_TEST(multisz)
{
    WCHAR Package[MAX_PATH], Name[20];
    INSTALLUILEVEL Level;
    HKEY Key;
    UINT i;

    GetTempPathW(_countof(Package), Package);
    StringCchCatW(Package, _countof(Package), L"msi_multisz.msi");
    ok(CreatePackage(Package), "Cannot create the package\n");
    Level = MsiSetInternalUI(INSTALLUILEVEL_NONE, NULL);

    MsiConfigureProductW(PRODUCT_CODE, 0, INSTALLSTATE_ABSENT);
    RegDeleteTreeW(HKEY_CURRENT_USER, KEY_NAME);
    ok_int(RegCreateKeyExW(HKEY_CURRENT_USER, KEY_NAME, 0, NULL, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, NULL, &Key, NULL), ERROR_SUCCESS);
    ok_int(RegSetValueExW(Key, L"other", 0, REG_MULTI_SZ, (const BYTE *)L"a\0", ListSize(L"a\0")), ERROR_SUCCESS);
    ok_int(RegSetValueExW(Key, L"shared", 0, REG_MULTI_SZ, (const BYTE *)L"a\0", ListSize(L"a\0")), ERROR_SUCCESS);
    ok_int(RegSetValueExW(Key, L"folder", 0, REG_MULTI_SZ, (const BYTE *)L"a\0", ListSize(L"a\0")), ERROR_SUCCESS);
    for (i = 0; i < _countof(Cases); i++)
    {
        StringCchPrintfW(Name, _countof(Name), L"case%u", i);
        ok_int(RegSetValueExW(Key, Name, 0, REG_MULTI_SZ, (const BYTE *)L"a\0", ListSize(L"a\0")), ERROR_SUCCESS);
    }

    ok_int(MsiInstallProductW(Package, L"GONE=gone FAIL=1"), ERROR_INSTALL_FAILURE);
    CheckValue(Key, "failed", L"other", L"a\0");
    CheckValue(Key, "failed", L"shared", L"a\0");
    CheckValue(Key, "failed", L"folder", L"a\0");
    ok_int(MsiInstallProductW(Package, L"GONE=gone"), ERROR_SUCCESS);
    CheckValue(Key, "installed", L"shared", L"a\0b\0c\0");
    CheckValue(Key, "installed", L"folder", L"a\0C:\\msi_multisz\\\0");
    for (i = 0; i < _countof(Cases); i++)
    {
        StringCchPrintfW(Name, _countof(Name), L"case%u", i);
        CheckValue(Key, "installed", Name, Cases[i].Installed);
    }

    ok_int(MsiConfigureFeatureW(PRODUCT_CODE, L"extra", INSTALLSTATE_ABSENT), ERROR_SUCCESS);
    CheckValue(Key, "feature removed", L"shared", L"a\0b\0");
    CheckValue(Key, "feature removed", L"folder", NULL);

    for (i = 0; i < _countof(Cases); i++)
    {
        StringCchPrintfW(Name, _countof(Name), L"case%u", i);
        if (Cases[i].Changed)
            ok_int(RegSetValueExW(Key, Name, 0, Cases[i].ChangedType, (const BYTE *)Cases[i].Changed, ListSize(Cases[i].Changed)), ERROR_SUCCESS);
    }
    ok_int(MsiConfigureProductW(PRODUCT_CODE, 0, INSTALLSTATE_ABSENT), ERROR_SUCCESS);
    CheckValue(Key, "uninstalled", L"other", L"a\0");
    CheckValue(Key, "uninstalled", L"shared", L"a\0");
    for (i = 0; i < _countof(Cases); i++)
    {
        StringCchPrintfW(Name, _countof(Name), L"case%u", i);
        CheckValue(Key, "uninstalled", Name, Cases[i].Left);
    }

    RegCloseKey(Key);
    RegDeleteTreeW(HKEY_CURRENT_USER, KEY_NAME);
    MsiSetInternalUI(Level, NULL);
    DeleteFileW(Package);
}
