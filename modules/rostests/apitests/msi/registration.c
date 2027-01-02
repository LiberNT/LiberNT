/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check product registration after Windows Installer rollback
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <msi.h>
#include <msiquery.h>
#include <msidefs.h>
#include <strsafe.h>

#define PRODUCT L"{72526F79-5C72-4B29-9CD6-44412E63B70C}"
#define STEP(name, number) L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('" name L"', " number L")"

static const WCHAR *const Statements[] =
{
    L"CREATE TABLE `Property` (`Property` CHAR(72) NOT NULL, `Value` CHAR(0) NOT NULL LOCALIZABLE PRIMARY KEY `Property`)",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductCode', '" PRODUCT L"')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductName', 'LiberNT registration rollback test')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductVersion', '1.0.0')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductLanguage', '1033')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('Manufacturer', 'LiberNT')",
    L"CREATE TABLE `Media` (`DiskId` SHORT NOT NULL, `LastSequence` LONG NOT NULL, `DiskPrompt` CHAR(64) LOCALIZABLE, "
        L"`Cabinet` CHAR(255), `VolumeLabel` CHAR(32), `Source` CHAR(72) PRIMARY KEY `DiskId`)",
    L"INSERT INTO `Media` (`DiskId`, `LastSequence`) VALUES (1, 0)",
    L"CREATE TABLE `Directory` (`Directory` CHAR(72) NOT NULL, `Directory_Parent` CHAR(72), "
        L"`DefaultDir` CHAR(255) NOT NULL LOCALIZABLE PRIMARY KEY `Directory`)",
    L"INSERT INTO `Directory` (`Directory`, `DefaultDir`) VALUES ('TARGETDIR', 'SourceDir')",
    L"INSERT INTO `Directory` (`Directory`, `Directory_Parent`, `DefaultDir`) VALUES ('TempFolder', 'TARGETDIR', '.')",
    L"CREATE TABLE `Feature` (`Feature` CHAR(38) NOT NULL, `Feature_Parent` CHAR(38), `Title` CHAR(64) LOCALIZABLE, "
        L"`Description` CHAR(255) LOCALIZABLE, `Display` SHORT, `Level` SHORT NOT NULL, `Directory_` CHAR(72), "
        L"`Attributes` SHORT NOT NULL PRIMARY KEY `Feature`)",
    L"INSERT INTO `Feature` (`Feature`, `Level`, `Attributes`) VALUES ('Registration', 1, 0)",
    L"CREATE TABLE `Component` (`Component` CHAR(72) NOT NULL, `ComponentId` CHAR(38), `Directory_` CHAR(72) NOT NULL, "
        L"`Attributes` SHORT NOT NULL, `Condition` CHAR(255), `KeyPath` CHAR(72) PRIMARY KEY `Component`)",
    L"INSERT INTO `Component` (`Component`, `ComponentId`, `Directory_`, `Attributes`) "
        L"VALUES ('Marker', '{FE06540B-D769-4C27-B766-C37B3500E070}', 'TempFolder', 0)",
    L"CREATE TABLE `FeatureComponents` (`Feature_` CHAR(38) NOT NULL, `Component_` CHAR(72) NOT NULL "
        L"PRIMARY KEY `Feature_`, `Component_`)",
    L"INSERT INTO `FeatureComponents` (`Feature_`, `Component_`) VALUES ('Registration', 'Marker')",
    L"CREATE TABLE `CustomAction` (`Action` CHAR(72) NOT NULL, `Type` SHORT NOT NULL, `Source` CHAR(72), "
        L"`Target` CHAR(255) PRIMARY KEY `Action`)",
    L"INSERT INTO `CustomAction` (`Action`, `Type`, `Target`) VALUES ('AbortTest', 19, 'Rollback requested')",
    L"CREATE TABLE `InstallExecuteSequence` (`Action` CHAR(72) NOT NULL, `Condition` CHAR(255), "
        L"`Sequence` SHORT PRIMARY KEY `Action`)",
    STEP(L"CostInitialize", L"100"),
    STEP(L"FileCost", L"200"),
    STEP(L"CostFinalize", L"300"),
    STEP(L"InstallValidate", L"400"),
    STEP(L"InstallInitialize", L"500"),
    STEP(L"ProcessComponents", L"600"),
    STEP(L"RegisterProduct", L"700"),
    STEP(L"PublishFeatures", L"800"),
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Condition`, `Sequence`) VALUES ('PublishProduct', 'NOT REGISTERONLY', 900)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Condition`, `Sequence`) VALUES ('InstallExecute', 'EXECUTENOW', 1000)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Condition`, `Sequence`) VALUES ('AbortTest', 'ABORTTEST', 1100)",
    STEP(L"InstallFinalize", L"1200")
};

static UINT
CreateDatabase(MSIHANDLE Database)
{
    MSIHANDLE Summary, View;
    UINT i, Error;

    for (i = 0; i < ARRAYSIZE(Statements); ++i)
    {
        Error = MsiDatabaseOpenViewW(Database, Statements[i], &View);
        if (Error != ERROR_SUCCESS)
            return Error;
        Error = MsiViewExecute(View, 0);
        MsiCloseHandle(View);
        if (Error != ERROR_SUCCESS)
            return Error;
    }

    Error = MsiGetSummaryInformationW(Database, NULL, 4, &Summary);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = MsiSummaryInfoSetPropertyW(Summary, PID_TEMPLATE, VT_LPSTR, 0, NULL, L"Intel;1033");
    if (!Error)
        Error = MsiSummaryInfoSetPropertyW(Summary, PID_REVNUMBER, VT_LPSTR, 0, NULL,
                                           L"{242A6925-9D01-4BD2-972D-59335966CC85}");
    if (!Error)
        Error = MsiSummaryInfoSetPropertyW(Summary, PID_PAGECOUNT, VT_I4, 200, NULL, NULL);
    if (!Error)
        Error = MsiSummaryInfoSetPropertyW(Summary, PID_WORDCOUNT, VT_I4, 8, NULL, NULL);
    if (!Error)
        Error = MsiSummaryInfoPersist(Summary);
    MsiCloseHandle(Summary);
    return Error ? Error : MsiDatabaseCommit(Database);
}

static void
CheckRollback(PCWSTR Path, const char *Name, PCWSTR Options, BOOL Existing)
{
    INSTALLSTATE Before, After;
    UINT Error;

    if (Existing)
    {
        Error = MsiInstallProductW(Path, L"REBOOT=ReallySuppress");
        ok(Error == ERROR_SUCCESS, "%s setup returned %u\n", Name, Error);
        if (Error != ERROR_SUCCESS)
            return;
    }

    Before = MsiQueryProductStateW(PRODUCT);
    ok(Before == (Existing ? INSTALLSTATE_DEFAULT : INSTALLSTATE_UNKNOWN),
       "%s initial state %d\n", Name, Before);
    if (Before != (Existing ? INSTALLSTATE_DEFAULT : INSTALLSTATE_UNKNOWN))
        return;

    Error = MsiInstallProductW(Path, Options);
    ok(Error == ERROR_INSTALL_FAILURE, "%s returned %u\n", Name, Error);
    After = MsiQueryProductStateW(PRODUCT);
    ok(After == Before, "%s changed state from %d to %d\n", Name, Before, After);
}

static BOOL
RemoveTestProduct(PCWSTR Path)
{
    INSTALLSTATE State;
    UINT Error;

    if (MsiQueryProductStateW(PRODUCT) != INSTALLSTATE_UNKNOWN)
    {
        Error = MsiInstallProductW(Path, L"REMOVE=ALL REBOOT=ReallySuppress");
        ok(Error == ERROR_SUCCESS, "Cleanup returned %u\n", Error);
    }
    State = MsiQueryProductStateW(PRODUCT);
    ok(State == INSTALLSTATE_UNKNOWN, "Product still registered, state %d\n", State);
    return State == INSTALLSTATE_UNKNOWN;
}

START_TEST(registration)
{
    static const struct
    {
        const char *Name;
        PCWSTR Options;
        BOOL Existing;
    } Cases[] =
    {
        { "Early install", L"ABORTTEST=1 REBOOT=ReallySuppress", FALSE },
        { "Early uninstall", L"REMOVE=ALL ABORTTEST=1 REBOOT=ReallySuppress", TRUE },
        { "Late install", L"EXECUTENOW=1 ABORTTEST=1 REBOOT=ReallySuppress", FALSE },
        { "Late register only", L"REGISTERONLY=1 EXECUTENOW=1 ABORTTEST=1 REBOOT=ReallySuppress", FALSE },
        { "Late uninstall", L"REMOVE=ALL EXECUTENOW=1 ABORTTEST=1 REBOOT=ReallySuppress", TRUE },
        { "Late repair", L"REINSTALL=ALL REINSTALLMODE=omus EXECUTENOW=1 ABORTTEST=1 REBOOT=ReallySuppress", TRUE },
    };
    UINT i;
    WCHAR Temp[MAX_PATH], Directory[MAX_PATH], Path[MAX_PATH];
    MSIHANDLE Database;
    INSTALLUILEVEL Previous;
    DWORD Length;
    UINT Error;

    if (MsiQueryProductStateW(PRODUCT) != INSTALLSTATE_UNKNOWN)
    {
        skip("The test product is already registered\n");
        return;
    }
    Length = GetTempPathW(ARRAYSIZE(Temp), Temp);
    if (!Length || Length >= ARRAYSIZE(Temp) || !GetTempFileNameW(Temp, L"reg", 0, Directory) ||
        !DeleteFileW(Directory) || !CreateDirectoryW(Directory, NULL))
    {
        skip("Cannot create test directory, error %lu\n", GetLastError());
        return;
    }
    if (FAILED(StringCchPrintfW(Path, ARRAYSIZE(Path), L"%ls\\registration.msi", Directory)))
    {
        skip("Test path too long\n");
        RemoveDirectoryW(Directory);
        return;
    }
    Error = MsiOpenDatabaseW(Path, (LPCWSTR)MSIDBOPEN_CREATE, &Database);
    if (Error == ERROR_SUCCESS)
    {
        Error = CreateDatabase(Database);
        MsiCloseHandle(Database);
    }
    ok(Error == ERROR_SUCCESS, "Creating registration package returned %u\n", Error);
    if (Error == ERROR_SUCCESS)
    {
        Previous = MsiSetInternalUI(INSTALLUILEVEL_NONE, NULL);
        for (i = 0; i < ARRAYSIZE(Cases); ++i)
        {
            CheckRollback(Path, Cases[i].Name, Cases[i].Options, Cases[i].Existing);
            if (!RemoveTestProduct(Path))
                break;
        }
        MsiSetInternalUI(Previous, NULL);
    }
    DeleteFileW(Path);
    RemoveDirectoryW(Directory);
}
