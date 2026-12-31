/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The progress messages when an install script starts and runs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <msi.h>
#include <msidefs.h>
#include <msiquery.h>
#include <strsafe.h>

#define PRODUCT_CODE L"{7F3A2C91-5E4D-4B08-A6D7-93C1E0B52F48}"

typedef struct _STEP
{
    PCWSTR Action;
    int Sequence;
} STEP;

static const PCWSTR Tables[] =
{
    L"CREATE TABLE `Property` (`Property` CHAR(72) NOT NULL, `Value` CHAR(0) NOT NULL PRIMARY KEY `Property`)",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductName', 'msi_apitest scriptprogress')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductVersion', '1.0.0')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductLanguage', '1033')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('Manufacturer', 'LiberNT')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductCode', '" PRODUCT_CODE L"')",
    L"CREATE TABLE `CustomAction` (`Action` CHAR(72) NOT NULL, `Type` SHORT NOT NULL, `Source` CHAR(72), "
    L"`Target` CHAR(255) PRIMARY KEY `Action`)",
    L"INSERT INTO `CustomAction` (`Action`, `Type`, `Source`, `Target`) "
    L"VALUES ('SetTarget', 51, 'TARGETDIR', '[TempFolder]')",
    L"CREATE TABLE `Directory` (`Directory` CHAR(72) NOT NULL, `Directory_Parent` CHAR(72), "
    L"`DefaultDir` CHAR(255) NOT NULL LOCALIZABLE PRIMARY KEY `Directory`)",
    L"INSERT INTO `Directory` (`Directory`, `Directory_Parent`, `DefaultDir`) VALUES ('TARGETDIR', '', 'SourceDir')",
    L"INSERT INTO `Directory` (`Directory`, `Directory_Parent`, `DefaultDir`) "
    L"VALUES ('INSTALLDIR', 'TARGETDIR', 'msi_scriptprogress_target:.')",
    L"CREATE TABLE `Feature` (`Feature` CHAR(38) NOT NULL, `Feature_Parent` CHAR(38), `Title` CHAR(64), "
    L"`Description` CHAR(255), `Display` SHORT, `Level` SHORT NOT NULL, `Directory_` CHAR(72), "
    L"`Attributes` SHORT NOT NULL PRIMARY KEY `Feature`)",
    L"INSERT INTO `Feature` (`Feature`, `Feature_Parent`, `Title`, `Description`, `Display`, `Level`, `Directory_`, "
    L"`Attributes`) VALUES ('main', '', '', '', 0, 1, '', 0)",
    L"CREATE TABLE `Component` (`Component` CHAR(72) NOT NULL, `ComponentId` CHAR(38), `Directory_` CHAR(72) NOT NULL, "
    L"`Attributes` SHORT NOT NULL, `Condition` CHAR(255), `KeyPath` CHAR(72) PRIMARY KEY `Component`)",
    L"INSERT INTO `Component` (`Component`, `ComponentId`, `Directory_`, `Attributes`, `Condition`, `KeyPath`) "
    L"VALUES ('main', '{0B6D4E17-C2A9-4538-8F61-D47B9E3A5C01}', 'INSTALLDIR', 0, '', 'main')",
    L"INSERT INTO `Component` (`Component`, `ComponentId`, `Directory_`, `Attributes`, `Condition`, `KeyPath`) "
    L"VALUES ('second', '{0B6D4E17-C2A9-4538-8F61-D47B9E3A5C02}', 'INSTALLDIR', 0, '', 'second')",
    L"CREATE TABLE `FeatureComponents` (`Feature_` CHAR(38) NOT NULL, `Component_` CHAR(72) NOT NULL "
    L"PRIMARY KEY `Feature_`, `Component_`)",
    L"INSERT INTO `FeatureComponents` (`Feature_`, `Component_`) VALUES ('main', 'main')",
    L"INSERT INTO `FeatureComponents` (`Feature_`, `Component_`) VALUES ('main', 'second')",
    L"CREATE TABLE `File` (`File` CHAR(72) NOT NULL, `Component_` CHAR(72) NOT NULL, "
    L"`FileName` CHAR(255) NOT NULL LOCALIZABLE, `FileSize` LONG NOT NULL, `Version` CHAR(72), `Language` CHAR(20), "
    L"`Attributes` SHORT, `Sequence` LONG NOT NULL PRIMARY KEY `File`)",
    L"INSERT INTO `File` (`File`, `Component_`, `FileName`, `FileSize`, `Version`, `Language`, "
    L"`Attributes`, `Sequence`) VALUES ('main', 'main', 'main.txt', 300000, '', '', 8192, 1)",
    L"INSERT INTO `File` (`File`, `Component_`, `FileName`, `FileSize`, `Version`, `Language`, "
    L"`Attributes`, `Sequence`) VALUES ('second', 'second', 'second.txt', 5000, '', '', 8192, 2)",
    L"CREATE TABLE `Media` (`DiskId` SHORT NOT NULL, `LastSequence` LONG NOT NULL, `DiskPrompt` CHAR(64), "
    L"`Cabinet` CHAR(255), `VolumeLabel` CHAR(32), `Source` CHAR(72) PRIMARY KEY `DiskId`)",
    L"INSERT INTO `Media` (`DiskId`, `LastSequence`, `DiskPrompt`, `Cabinet`, `VolumeLabel`, `Source`) "
    L"VALUES (1, 2, '', '', 'DISK1', '')",
    L"CREATE TABLE `Registry` (`Registry` CHAR(72) NOT NULL, `Root` SHORT NOT NULL, "
    L"`Key` CHAR(255) NOT NULL LOCALIZABLE, `Name` CHAR(255) LOCALIZABLE, `Value` CHAR(0) LOCALIZABLE, "
    L"`Component_` CHAR(72) NOT NULL PRIMARY KEY `Registry`)",
    L"INSERT INTO `Registry` (`Registry`, `Root`, `Key`, `Name`, `Value`, `Component_`) "
    L"VALUES ('r1', 1, 'Software\\msi_scriptprogress', 'v1', 'x', 'main')",
    L"INSERT INTO `Registry` (`Registry`, `Root`, `Key`, `Name`, `Value`, `Component_`) "
    L"VALUES ('r2', 1, 'Software\\msi_scriptprogress', 'v2', 'x', 'main')",
    L"INSERT INTO `Registry` (`Registry`, `Root`, `Key`, `Name`, `Value`, `Component_`) "
    L"VALUES ('r3', 1, 'Software\\msi_scriptprogress', 'v3', 'x', 'second')",
    L"CREATE TABLE `InstallExecuteSequence` (`Action` CHAR(72) NOT NULL, `Condition` CHAR(255), `Sequence` SHORT "
    L"PRIMARY KEY `Action`)",
};

static const STEP Common[] =
{
    { L"CostInitialize", 100 }, { L"FileCost", 200 }, { L"SetTarget", 250 }, { L"CostFinalize", 300 },
    { L"InstallValidate", 400 }, { L"InstallInitialize", 500 }, { L"InstallFinalize", 700 }, { NULL }
};
static const STEP Registration[] =
{
    { L"UnpublishFeatures", 520 }, { L"RegisterUser", 610 }, { L"RegisterProduct", 620 }, { L"PublishFeatures", 630 },
    { L"PublishProduct", 640 }, { NULL }
};
static const STEP Full[] =
{
    { L"ProcessComponents", 510 }, { L"RemoveRegistryValues", 525 }, { L"RemoveFiles", 530 }, { L"InstallFiles", 600 },
    { L"WriteRegistryValues", 605 }, { NULL }
};
static const STEP Registry[] = { { L"ProcessComponents", 510 }, { L"WriteRegistryValues", 605 }, { NULL } };
static const STEP TwoScripts[] =
{
    { L"ProcessComponents", 510 }, { L"InstallExecute", 600 }, { L"WriteRegistryValues", 605 }, { NULL }
};
static const STEP FilesOnly[] = { { L"InstallFiles", 600 }, { NULL } };
static const STEP Nothing[] = { { NULL } };

static WCHAR SourceDir[MAX_PATH], Package[MAX_PATH];

static BOOL
Query(MSIHANDLE Database, PCWSTR Text)
{
    MSIHANDLE View;
    UINT Error;

    if (MsiDatabaseOpenViewW(Database, Text, &View))
        return FALSE;
    Error = MsiViewExecute(View, 0);
    MsiViewClose(View);
    MsiCloseHandle(View);
    return !Error;
}

static BOOL
AddSteps(MSIHANDLE Database, const STEP *Steps)
{
    WCHAR Text[200];
    BOOL Result = TRUE;

    for (; Result && Steps->Action; Steps++)
    {
        StringCchPrintfW(Text, _countof(Text),
                         L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('%ls', %d)",
                         Steps->Action, Steps->Sequence);
        Result = Query(Database, Text);
    }
    return Result;
}

static BOOL
PutSource(PCWSTR Name, DWORD Size)
{
    WCHAR Path[MAX_PATH];
    HANDLE File;
    BOOL Result;

    StringCchPrintfW(Path, _countof(Path), L"%ls\\%ls", SourceDir, Name);
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Result = SetFilePointer(File, Size, NULL, FILE_BEGIN) == Size && SetEndOfFile(File);
    CloseHandle(File);
    return Result;
}

static BOOL
CreatePackage(const STEP *Steps, BOOL Registered)
{
    MSIHANDLE Database, Summary;
    BOOL Result = TRUE;
    UINT i;

    DeleteFileW(Package);
    if (MsiOpenDatabaseW(Package, (LPCWSTR)MSIDBOPEN_CREATE, &Database))
        return FALSE;
    for (i = 0; Result && i < _countof(Tables); i++)
        Result = Query(Database, Tables[i]);
    Result = Result && AddSteps(Database, Common) && AddSteps(Database, Steps) &&
             (!Registered || AddSteps(Database, Registration));
    if (Result && !MsiGetSummaryInformationW(Database, NULL, 4, &Summary))
    {
        Result = !MsiSummaryInfoSetPropertyW(Summary, PID_TEMPLATE, VT_LPSTR, 0, NULL, L"Intel;1033") &&
                 !MsiSummaryInfoSetPropertyW(Summary, PID_REVNUMBER, VT_LPSTR, 0, NULL,
                                             L"{A1D58E36-7C02-4F9B-B3E4-68F0C25D7A19}") &&
                 !MsiSummaryInfoSetPropertyW(Summary, PID_PAGECOUNT, VT_I4, 200, NULL, NULL) &&
                 !MsiSummaryInfoSetPropertyW(Summary, PID_WORDCOUNT, VT_I4, 0, NULL, NULL) &&
                 !MsiSummaryInfoPersist(Summary);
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

static int Totals[4], Sums[4], Increment;
static UINT Scripts;
static BOOL Gathered;

static INT CALLBACK
Handler(LPVOID Context, UINT Type, MSIHANDLE Record)
{
    int Value = Record ? MsiRecordGetInteger(Record, 2) : 0;

    switch (Type & 0xff000000)
    {
        case INSTALLMESSAGE_ACTIONSTART:
            Increment = 0;
            break;
        case INSTALLMESSAGE_ACTIONDATA:
            if (Scripts)
                Sums[Scripts - 1] += Increment;
            break;
        case INSTALLMESSAGE_PROGRESS:
            switch (Record ? MsiRecordGetInteger(Record, 1) : -1)
            {
                case 0:
                    if (MsiRecordGetInteger(Record, 4) == 1)
                        Gathered = TRUE;
                    else if (Value > 2 && Scripts < _countof(Totals))
                        Totals[Scripts++] = Value;
                    break;
                case 1:
                    Increment = MsiRecordGetInteger(Record, 3) == 1 ? Value : 0;
                    break;
                case 2:
                    if (Scripts && MsiRecordGetInteger(Record, 4) != 1)
                        Sums[Scripts - 1] += Value;
                    break;
            }
            break;
    }
    return 0;
}

static void
Check(PCSTR Name, UINT Error, UINT Expected, int First, int Second)
{
    UINT i;

    ok(Error == ERROR_SUCCESS, "%s: error %u\n", Name, Error);
    ok(Gathered, "%s: no progress for the preparation\n", Name);
    ok(Scripts == Expected, "%s: %u scripts announced their progress, expected %u\n", Name, Scripts, Expected);
    for (i = 0; i < Expected; i++)
        ok(Sums[i] == Totals[i], "%s: script %u moved %d of %d\n", Name, i, Sums[i], Totals[i]);
    ok(!First || Totals[0] == First, "%s: the first script announced %d, expected %d\n", Name, Totals[0], First);
    ok(Totals[1] == Second, "%s: the second script announced %d, expected %d\n", Name, Totals[1], Second);
}

static void
Reset(void)
{
    ZeroMemory(Totals, sizeof(Totals));
    ZeroMemory(Sums, sizeof(Sums));
    Increment = 0;
    Scripts = 0;
    Gathered = FALSE;
}

static void
Install(PCSTR Name, const STEP *Steps, BOOL Registered, UINT Expected, int First, int Second)
{
    ok(CreatePackage(Steps, Registered), "%s: cannot create the package\n", Name);
    Reset();
    Check(Name, MsiInstallProductW(Package, L""), Expected, First, Second);
}

static void
RemoveInstalledFiles(PCWSTR TempPath)
{
    static const PCWSTR Names[] = { L"main.txt", L"second.txt" };
    WCHAR Path[MAX_PATH];
    UINT i;

    for (i = 0; i < _countof(Names); i++)
    {
        StringCchPrintfW(Path, _countof(Path), L"%lsmsi_scriptprogress_target\\%ls", TempPath, Names[i]);
        ok(DeleteFileW(Path), "%ls was not installed, error %lu\n", Names[i], GetLastError());
    }
    StringCchPrintfW(Path, _countof(Path), L"%lsmsi_scriptprogress_target", TempPath);
    ok(RemoveDirectoryW(Path), "Cannot remove the target directory, error %lu\n", GetLastError());
}

START_TEST(scriptprogress)
{
    INSTALLUI_HANDLER_RECORD Previous;
    INSTALLUILEVEL Level;
    WCHAR Path[MAX_PATH];

    GetTempPathW(_countof(Path), Path);
    StringCchPrintfW(SourceDir, _countof(SourceDir), L"%lsmsi_scriptprogress", Path);
    StringCchPrintfW(Package, _countof(Package), L"%ls\\scriptprogress.msi", SourceDir);
    CreateDirectoryW(SourceDir, NULL);
    ok(PutSource(L"main.txt", 300000) && PutSource(L"second.txt", 5000), "Cannot create the source files\n");
    Level = MsiSetInternalUI(INSTALLUILEVEL_NONE, NULL);
    MsiSetExternalUIRecord(Handler, INSTALLLOGMODE_PROGRESS | INSTALLLOGMODE_ACTIONSTART | INSTALLLOGMODE_ACTIONDATA,
                           NULL, &Previous);
    Install("nothing", Nothing, FALSE, 0, 0, 0);
    Install("one script", Registry, FALSE, 1, 2 * 24000 + 3 * 13200, 0);
    Install("two scripts", TwoScripts, FALSE, 2, 2 * 24000, 3 * 13200);
    Install("files", Full, TRUE, 1, 0, 0);
    Reset();
    Check("removal", MsiConfigureProductW(PRODUCT_CODE, 0, INSTALLSTATE_ABSENT), 1,
          2 * 24000 + 3 * 13200 + 2 * 175000, 0);
    Install("files only", FilesOnly, FALSE, 1, 300000 + 5000, 0);
    RemoveInstalledFiles(Path);
    MsiSetExternalUIRecord(Previous, 0, NULL, NULL);
    MsiSetInternalUI(Level, NULL);

    RegDeleteKeyW(HKEY_CURRENT_USER, L"Software\\msi_scriptprogress");
    DeleteFileW(Package);
    StringCchPrintfW(Path, _countof(Path), L"%ls\\main.txt", SourceDir);
    DeleteFileW(Path);
    StringCchPrintfW(Path, _countof(Path), L"%ls\\second.txt", SourceDir);
    DeleteFileW(Path);
    RemoveDirectoryW(SourceDir);
}
