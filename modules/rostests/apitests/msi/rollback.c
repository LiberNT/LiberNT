/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Files after a failed installation or uninstallation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <msi.h>
#include <msidefs.h>
#include <msiquery.h>
#include <strsafe.h>

NTSYSAPI PVOID NTAPI RtlImageDirectoryEntryToData(PVOID, BOOLEAN, USHORT, PULONG);
#include <apitest_iathook.h>

#define LONGEST_NAME 40

static const PCWSTR Tables[] =
{
    L"CREATE TABLE `Property` (`Property` CHAR(72) NOT NULL, `Value` CHAR(0) NOT NULL PRIMARY KEY `Property`)",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductName', 'msi_apitest rollback')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductVersion', '1.0.0')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductLanguage', '1033')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('Manufacturer', 'LiberNT')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductCode', '%ls00}')",
    L"CREATE TABLE `Directory` (`Directory` CHAR(72) NOT NULL, `Directory_Parent` CHAR(72), `DefaultDir` CHAR(255) NOT NULL LOCALIZABLE PRIMARY KEY `Directory`)",
    L"INSERT INTO `Directory` (`Directory`, `DefaultDir`) VALUES ('TARGETDIR', 'SourceDir')",
    L"INSERT INTO `Directory` (`Directory`, `Directory_Parent`, `DefaultDir`) VALUES ('SUBDIR', 'TARGETDIR', 'sub')",
    L"CREATE TABLE `Feature` (`Feature` CHAR(38) NOT NULL, `Feature_Parent` CHAR(38), `Title` CHAR(64), `Description` CHAR(255), `Display` SHORT, `Level` SHORT NOT NULL, `Directory_` CHAR(72), `Attributes` SHORT NOT NULL PRIMARY KEY `Feature`)",
    L"INSERT INTO `Feature` (`Feature`, `Display`, `Level`, `Attributes`) VALUES ('main', 0, 1, 0)",
    L"CREATE TABLE `Component` (`Component` CHAR(72) NOT NULL, `ComponentId` CHAR(38), `Directory_` CHAR(72) NOT NULL, `Attributes` SHORT NOT NULL, `Condition` CHAR(255), `KeyPath` CHAR(72) PRIMARY KEY `Component`)",
    L"INSERT INTO `Component` (`Component`, `ComponentId`, `Directory_`, `Attributes`, `KeyPath`) VALUES ('old', '%ls01}', 'TARGETDIR', 0, 'old')",
    L"INSERT INTO `Component` (`Component`, `ComponentId`, `Directory_`, `Attributes`, `KeyPath`) VALUES ('same', '%ls02}', 'TARGETDIR', 0, 'same')",
    L"INSERT INTO `Component` (`Component`, `ComponentId`, `Directory_`, `Attributes`, `KeyPath`) VALUES ('new', '%ls03}', 'SUBDIR', 0, 'new')",
    L"INSERT INTO `Component` (`Component`, `ComponentId`, `Directory_`, `Attributes`, `KeyPath`) VALUES ('packed', '%ls04}', 'TARGETDIR', 0, 'packed')",
    L"INSERT INTO `Component` (`Component`, `ComponentId`, `Directory_`, `Attributes`, `Condition`) VALUES ('wrong', '%ls05}', 'TARGETDIR', 0, 'WRONG')",
    L"CREATE TABLE `DuplicateFile` (`FileKey` CHAR(72) NOT NULL, `Component_` CHAR(72) NOT NULL, `File_` CHAR(72), `DestName` CHAR(255) LOCALIZABLE, `DestFolder` CHAR(72) PRIMARY KEY `FileKey`)",
    L"INSERT INTO `DuplicateFile` (`FileKey`, `Component_`, `DestName`, `DestFolder`) VALUES ('wrong', 'wrong', 'copy.txt', 'TARGETDIR')",
    L"CREATE TABLE `FeatureComponents` (`Feature_` CHAR(38) NOT NULL, `Component_` CHAR(72) NOT NULL PRIMARY KEY `Feature_`, `Component_`)",
    L"INSERT INTO `FeatureComponents` (`Feature_`, `Component_`) VALUES ('main', 'old')",
    L"INSERT INTO `FeatureComponents` (`Feature_`, `Component_`) VALUES ('main', 'same')",
    L"INSERT INTO `FeatureComponents` (`Feature_`, `Component_`) VALUES ('main', 'new')",
    L"INSERT INTO `FeatureComponents` (`Feature_`, `Component_`) VALUES ('main', 'packed')",
    L"INSERT INTO `FeatureComponents` (`Feature_`, `Component_`) VALUES ('main', 'wrong')",
    L"CREATE TABLE `File` (`File` CHAR(72) NOT NULL, `Component_` CHAR(72) NOT NULL, `FileName` CHAR(255) NOT NULL LOCALIZABLE, `FileSize` LONG NOT NULL, `Version` CHAR(72), `Language` CHAR(20), `Attributes` SHORT, `Sequence` LONG NOT NULL PRIMARY KEY `File`)",
    L"INSERT INTO `File` (`File`, `Component_`, `FileName`, `FileSize`, `Attributes`, `Sequence`) VALUES ('old', 'old', 'old.txt', 43, 0, 1)",
    L"INSERT INTO `File` (`File`, `Component_`, `FileName`, `FileSize`, `Attributes`, `Sequence`) VALUES ('same', 'same', 'same.txt', 40, 0, 2)",
    L"INSERT INTO `File` (`File`, `Component_`, `FileName`, `FileSize`, `Attributes`, `Sequence`) VALUES ('new', 'new', 'new.txt', 7, 0, 3)",
    L"INSERT INTO `File` (`File`, `Component_`, `FileName`, `FileSize`, `Attributes`, `Sequence`) VALUES ('packed', 'packed', 'packed.txt', 7, 16384, 4)",
    L"CREATE TABLE `RemoveFile` (`FileKey` CHAR(72) NOT NULL, `Component_` CHAR(72) NOT NULL, `FileName` CHAR(255) LOCALIZABLE, `DirProperty` CHAR(72) NOT NULL, `InstallMode` SHORT NOT NULL PRIMARY KEY `FileKey`)",
    L"INSERT INTO `RemoveFile` (`FileKey`, `Component_`, `FileName`, `DirProperty`, `InstallMode`) VALUES ('gone', 'old', 'gone.txt', 'TARGETDIR', 1)",
    L"INSERT INTO `RemoveFile` (`FileKey`, `Component_`, `FileName`, `DirProperty`, `InstallMode`) VALUES ('later', 'old', 'later.txt', 'TARGETDIR', 2)",
    L"CREATE TABLE `Media` (`DiskId` SHORT NOT NULL, `LastSequence` LONG NOT NULL, `DiskPrompt` CHAR(64), `Cabinet` CHAR(255), `VolumeLabel` CHAR(32), `Source` CHAR(72) PRIMARY KEY `DiskId`)",
    L"INSERT INTO `Media` (`DiskId`, `LastSequence`, `DiskPrompt`) VALUES (1, 3, '')",
    L"INSERT INTO `Media` (`DiskId`, `LastSequence`, `DiskPrompt`, `Cabinet`) VALUES (2, 4, '', 'files.cab')",
    L"CREATE TABLE `CustomAction` (`Action` CHAR(72) NOT NULL, `Type` SHORT NOT NULL, `Source` CHAR(72), `Target` CHAR(255) PRIMARY KEY `Action`)",
    L"INSERT INTO `CustomAction` (`Action`, `Type`, `Target`) VALUES ('Fail', 19, 'failed')",
    L"INSERT INTO `CustomAction` (`Action`, `Type`, `Target`) VALUES ('FailLate', 19, 'failed')",
    L"CREATE TABLE `InstallExecuteSequence` (`Action` CHAR(72) NOT NULL, `Condition` CHAR(255), `Sequence` SHORT PRIMARY KEY `Action`)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('CostInitialize', 100)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('FileCost', 200)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('CostFinalize', 300)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('InstallValidate', 400)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('InstallInitialize', 500)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('ProcessComponents', 510)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('UnpublishFeatures', 520)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('RemoveFiles', 540)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('InstallFiles', 560)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('DuplicateFiles', 570)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('RegisterUser', 610)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('RegisterProduct', 620)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('PublishFeatures', 630)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('PublishProduct', 640)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('InstallExecute', 645)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Condition`, `Sequence`) VALUES ('Fail', 'FAIL', 650)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('InstallFinalize', 700)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Condition`, `Sequence`) VALUES ('FailLate', 'FAILLATE', 750)",
};

static WCHAR RunId[39], ProductCode[39], Root[MAX_PATH];
static CHAR OldText[50], PackageText[50], SameText[50];
static WCHAR BackupFolders[32][MAX_PATH];
static UINT BackupFolderCount;
static BOOL (WINAPI *RealCreateDirectory)(PCWSTR, LPSECURITY_ATTRIBUTES);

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
             SUCCEEDED(StringCchPrintfW(Root + Length, _countof(Root) - LONGEST_NAME - Length, L"msi_rollback%ls\\", RunId + 1)) &&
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
IsMissing(void)
{
    return GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND;
}

static BOOL
MakeWritable(PCWSTR Name)
{
    return SetFileAttributesW(InRoot(Name), FILE_ATTRIBUTE_NORMAL) || IsMissing();
}

static BOOL
IsElevated(void)
{
    TOKEN_ELEVATION Elevation = { 0 };
    HANDLE Token;
    DWORD Size;
    BOOL Result;

    Result = OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token);
    ok(Result, "OpenProcessToken failed with %lu\n", GetLastError());
    if (!Result)
        return FALSE;
    Result = GetTokenInformation(Token, TokenElevation, &Elevation, sizeof(Elevation), &Size);
    ok(Result, "GetTokenInformation failed with %lu\n", GetLastError());
    CloseHandle(Token);
    return Result && Elevation.TokenIsElevated;
}

static BOOL
CreatePackage(void)
{
    MSIHANDLE Database, Summary;
    BOOL Result = TRUE;
    WCHAR PackageCode[39];
    UINT i;

    if (MsiOpenDatabaseW(InRoot(L"source\\package.msi"), (LPCWSTR)MSIDBOPEN_CREATE, &Database))
        return FALSE;
    for (i = 0; Result && i < _countof(Tables); i++)
        Result = Query(Database, Tables[i], RunId);
    Result = Result && Query(Database, L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('TARGETDIR', '%lstarget')", Root);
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
    CHAR Text[50];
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

static BOOL
SetTime(PCWSTR Name, const FILETIME *Time)
{
    HANDLE File = CreateFileW(InRoot(Name), FILE_WRITE_ATTRIBUTES, 0, NULL, OPEN_EXISTING, 0, NULL);
    BOOL Result;

    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Result = SetFileTime(File, Time, Time, Time);
    CloseHandle(File);
    return Result;
}

static BOOL
SetOldFile(PCSTR Text, const FILETIME *Time)
{
    return WriteText(L"target\\old.txt", Text) && SetTime(L"target\\old.txt", Time) &&
           SetFileAttributesW(InRoot(L"target\\old.txt"), FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_HIDDEN);
}

static void
CheckOldFile(const FILETIME *Time, BOOL CheckCreation)
{
    WIN32_FILE_ATTRIBUTE_DATA Data;

    ZeroMemory(&Data, sizeof(Data));
    ok(GetFileAttributesExW(InRoot(L"target\\old.txt"), GetFileExInfoStandard, &Data), "old.txt is missing\n");
    ok((Data.dwFileAttributes & (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_HIDDEN)) == (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_HIDDEN),
       "old.txt has attributes %lx\n", Data.dwFileAttributes);
    ok(!CompareFileTime(&Data.ftLastWriteTime, Time), "old.txt has another write time\n");
    if (!CheckCreation)
        skip("Windows does not restore the creation time here for an administrator\n");
    else
        ok(!CompareFileTime(&Data.ftCreationTime, Time), "old.txt has another creation time\n");
}

static BOOL
CreateSource(void)
{
    /* A cabinet with one uncompressed file: packed, which contains "package". */
    static const BYTE Cabinet[] =
    {
        'M', 'S', 'C', 'F', 0, 0, 0, 0, 82, 0, 0, 0, 0, 0, 0, 0, 44, 0, 0, 0, 0, 0, 0, 0, 3, 1, 1, 0, 1, 0, 0, 0, 0, 0, 0, 0,
        67, 0, 0, 0, 1, 0, 0, 0,
        7, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x21, 0x5A, 0, 0, 0x20, 0, 'p', 'a', 'c', 'k', 'e', 'd', 0,
        0, 0, 0, 0, 7, 0, 7, 0, 'p', 'a', 'c', 'k', 'a', 'g', 'e'
    };
    HANDLE File = CreateFileW(InRoot(L"source\\files.cab"), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    DWORD Written;
    BOOL Result;

    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Result = WriteFile(File, Cabinet, sizeof(Cabinet), &Written, NULL) && Written == sizeof(Cabinet);
    CloseHandle(File);
    return Result && WriteText(L"source\\old.txt", PackageText) && WriteText(L"source\\same.txt", SameText) &&
           WriteText(L"source\\sub\\new.txt", "package");
}

static BOOL WINAPI
HookCreateDirectory(PCWSTR Path, LPSECURITY_ATTRIBUTES Attributes)
{
    PCWSTR Name = wcsrchr(Path, L'\\');
    BOOL Result = RealCreateDirectory(Path, Attributes);
    DWORD Error = GetLastError();

    if (Result && Name && !_wcsnicmp(Name, L"\\Config.Msi.", 12))
    {
        if (BackupFolderCount < _countof(BackupFolders))
            StringCchCopyW(BackupFolders[BackupFolderCount], _countof(BackupFolders[0]), Path);
        BackupFolderCount++;
    }
    SetLastError(Error);
    return Result;
}

static void
CheckBackups(void)
{
    PCWSTR Left = NULL;
    UINT i;

    if (!is_reactos())
        return;
    ok(BackupFolderCount <= _countof(BackupFolders), "%u backup folders\n", BackupFolderCount);
    for (i = 0; i < min(BackupFolderCount, _countof(BackupFolders)); i++)
    {
        if (GetFileAttributesW(BackupFolders[i]) != INVALID_FILE_ATTRIBUTES)
            Left = BackupFolders[i];
    }
    ok(!Left, "%ls was left behind\n", Left);
}

/* Opens a file for reading and lets nobody write to it. */
static HANDLE
Lock(PCWSTR Name)
{
    return CreateFileW(InRoot(Name), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
}

static HANDLE LockedOld = INVALID_HANDLE_VALUE, LockedSame = INVALID_HANDLE_VALUE;

/* The Fail action comes after InstallFiles, so the files are locked when the rollback starts. */
static INT CALLBACK
LockFiles(LPVOID Context, UINT Type, LPCWSTR Message)
{
    if ((Type & 0xFF000000) == INSTALLMESSAGE_ACTIONSTART && Message && wcsstr(Message, L" Fail.") &&
        LockedOld == INVALID_HANDLE_VALUE)
    {
        LockedOld = Lock(L"target\\old.txt");
        LockedSame = Lock(L"target\\same.txt");
    }
    return 0;
}

static BOOL
HasText(PCWSTR Path, PCSTR Expected)
{
    CHAR Text[50];
    DWORD Size;
    HANDLE File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);

    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    if (!ReadFile(File, Text, sizeof(Text) - 1, &Size, NULL))
        Size = 0;
    CloseHandle(File);
    Text[Size] = ANSI_NULL;
    return !lstrcmpA(Text, Expected);
}

/* Counts the files with this text in the backup folders of this run, and deletes them. */
static UINT
TakeBackups(PCSTR Expected)
{
    WCHAR Path[MAX_PATH];
    WIN32_FIND_DATAW Data;
    UINT Count = 0, i;
    HANDLE Find;

    for (i = 0; i < min(BackupFolderCount, _countof(BackupFolders)); i++)
    {
        StringCchPrintfW(Path, _countof(Path), L"%ls\\*.rbf", BackupFolders[i]);
        Find = FindFirstFileW(Path, &Data);
        if (Find == INVALID_HANDLE_VALUE)
            continue;
        do
        {
            StringCchPrintfW(Path, _countof(Path), L"%ls\\%ls", BackupFolders[i], Data.cFileName);
            if (!HasText(Path, Expected))
                continue;
            Count++;
            SetFileAttributesW(Path, FILE_ATTRIBUTE_NORMAL);
            DeleteFileW(Path);
        } while (FindNextFileW(Find, &Data));
        FindClose(Find);
        RemoveDirectoryW(BackupFolders[i]);
    }
    return Count;
}

static BOOL
CreateOtherBackup(PWSTR Folder, PWSTR File, UINT Size)
{
    WCHAR Volume[MAX_PATH];
    BOOL Result;

    Result = GetVolumePathNameW(Root, Volume, _countof(Volume)) &&
             SUCCEEDED(StringCchPrintfW(Folder, Size, L"%lsConfig.Msi.%ls", Volume, RunId + 1)) &&
             SUCCEEDED(StringCchPrintfW(File, Size, L"%ls\\00000000.rbf", Folder)) && CreateDirectoryW(Folder, NULL);
    if (Result && !CopyFileW(InRoot(L"target\\old.txt"), File, TRUE))
    {
        RemoveDirectoryW(Folder);
        Result = FALSE;
    }
    ok(Result, "Cannot create the other backup: %lu\n", GetLastError());
    return Result;
}

static void
TestFailedInstall(PCWSTR Package, const FILETIME *Time)
{
    BOOL Ready;

    Ready = RemoveProduct() && SetOldFile("mine", Time) && WriteText(L"target\\packed.txt", "mine") &&
            WriteText(L"target\\same.txt", SameText) && WriteText(L"target\\gone.txt", "mine") &&
            WriteText(L"target\\later.txt", "mine");
    ok(Ready, "Cannot prepare the failed install\n");
    if (!Ready)
        return;

    ok_int(RunInstaller(Package, L"REINSTALLMODE=amus FAIL=1"), ERROR_INSTALL_FAILURE);
    CheckText("install failed", L"target\\old.txt", "mine");
    CheckOldFile(Time, is_reactos() || !IsElevated());
    CheckText("install failed", L"target\\same.txt", SameText);
    CheckText("install failed", L"target\\gone.txt", "mine");
    CheckText("install failed", L"target\\later.txt", "mine");
    CheckText("install failed", L"target\\packed.txt", "mine");
    CheckText("install failed", L"target\\sub\\new.txt", NULL);
    ok(GetFileAttributesW(InRoot(L"target\\sub")) == INVALID_FILE_ATTRIBUTES, "The folder was left behind\n");
    CheckBackups();
}

/* The row for WRONG has no file, so DuplicateFiles fails. */
static void
TestWrongRow(PCWSTR Package)
{
    BOOL Ready;

    Ready = RemoveProduct() && CreateFolder(L"target") && MakeWritable(L"target\\old.txt") &&
            WriteText(L"target\\old.txt", "mine");
    ok(Ready, "Cannot prepare the wrong row\n");
    if (!Ready)
        return;

    ok(RunInstaller(Package, L"REINSTALLMODE=amus WRONG=1") != ERROR_SUCCESS, "The install succeeded\n");
    CheckText("wrong row", L"target\\old.txt", "mine");
    CheckText("wrong row", L"target\\sub\\new.txt", NULL);
    CheckBackups();
}

static void
TestInstall(PCWSTR Package)
{
    BOOL Ready;

    Ready = RemoveProduct() && CreateFolder(L"target") && MakeWritable(L"target\\old.txt") &&
            WriteText(L"target\\old.txt", "mine") && WriteText(L"target\\gone.txt", "mine") &&
            WriteText(L"target\\later.txt", "mine");
    ok(Ready, "Cannot prepare the install\n");
    if (!Ready)
        return;

    ok_int(RunInstaller(Package, L"REINSTALLMODE=amus"), ERROR_SUCCESS);
    CheckText("installed", L"target\\old.txt", PackageText);
    CheckText("installed", L"target\\same.txt", SameText);
    CheckText("installed", L"target\\gone.txt", NULL);
    CheckText("installed", L"target\\later.txt", "mine");
    CheckText("installed", L"target\\packed.txt", "package");
    CheckText("installed", L"target\\sub\\new.txt", "package");
    CheckBackups();

    ok_int(RunInstaller(NULL, NULL), ERROR_SUCCESS);
    CheckText("uninstalled", L"target\\old.txt", NULL);
    CheckText("uninstalled", L"target\\same.txt", NULL);
    CheckText("uninstalled", L"target\\later.txt", NULL);
    CheckText("uninstalled", L"target\\packed.txt", NULL);
    CheckText("uninstalled", L"target\\sub\\new.txt", NULL);
    CheckBackups();
}

static void
TestFailureAfterTheEnd(PCWSTR Package)
{
    BOOL Ready;

    Ready = RemoveProduct() && MakeWritable(L"target\\old.txt") &&
            (DeleteFileW(InRoot(L"target\\old.txt")) || IsMissing());
    ok(Ready, "Cannot prepare the failure after the end\n");
    if (!Ready)
        return;

    ok_int(RunInstaller(Package, L"FAILLATE=1"), ERROR_INSTALL_FAILURE);
    CheckText("failed after the end", L"target\\old.txt", PackageText);
    CheckText("failed after the end", L"target\\sub\\new.txt", "package");
    CheckBackups();
    ok_int(RunInstaller(NULL, NULL), ERROR_SUCCESS);
}

static void
TestFailedUninstall(PCWSTR Package, const FILETIME *Time)
{
    BOOL Ready;
    UINT Error;

    if (!RemoveProduct())
        return;
    Error = RunInstaller(Package, NULL);
    ok_int(Error, ERROR_SUCCESS);
    if (Error != ERROR_SUCCESS)
        return;
    Ready = SetOldFile("changed", Time) && WriteText(L"target\\later.txt", "mine") &&
            DeleteFileW(InRoot(L"source\\old.txt")) && DeleteFileW(InRoot(L"source\\sub\\new.txt"));
    ok(Ready, "Cannot prepare the failed uninstall\n");
    if (!Ready)
        return;

    ok_int(RunInstaller(NULL, L"FAIL=1"), ERROR_INSTALL_FAILURE);
    CheckText("uninstall failed", L"target\\old.txt", "changed");
    CheckOldFile(Time, TRUE);
    CheckText("uninstall failed", L"target\\packed.txt", "package");
    CheckText("uninstall failed", L"target\\same.txt", SameText);
    CheckText("uninstall failed", L"target\\later.txt", "mine");
    CheckText("uninstall failed", L"target\\sub\\new.txt", "package");
    CheckBackups();
}

/* The rollback cannot write to old.txt and same.txt. The package has another old.txt with the same size and time. */
static void
TestLockedFiles(PCWSTR Package, const FILETIME *Time)
{
    static const PCWSTR Names[] = { L"target\\old.txt", L"target\\same.txt", L"source\\old.txt", L"source\\same.txt" };
    const PCSTR Texts[] = { OldText, SameText, PackageText, SameText };
    WCHAR OtherFolder[MAX_PATH], OtherFile[MAX_PATH];
    WIN32_FILE_ATTRIBUTE_DATA Data;
    INSTALLUI_HANDLERW Handler;
    BOOL Ready;
    UINT i;

    Ready = RemoveProduct() && CreateFolder(L"target");
    for (i = 0; Ready && i < _countof(Names); i++)
    {
        Ready = MakeWritable(Names[i]) && WriteText(Names[i], Texts[i]) && SetTime(Names[i], Time);
    }
    Ready = Ready && WriteText(L"source\\sub\\new.txt", "package");
    ok(Ready, "Cannot prepare the locked files\n");
    if (!Ready || (is_reactos() && !CreateOtherBackup(OtherFolder, OtherFile, MAX_PATH)))
        return;

    Handler = MsiSetExternalUIW(LockFiles, INSTALLLOGMODE_ACTIONSTART, NULL);
    ok_int(RunInstaller(Package, L"REINSTALLMODE=amus FAIL=1"), ERROR_INSTALL_FAILURE);
    MsiSetExternalUIW(Handler, 0, NULL);
    Ready = LockedOld != INVALID_HANDLE_VALUE && LockedSame != INVALID_HANDLE_VALUE;
    ok(Ready, "The files were not locked\n");
    if (Ready)
    {
        CheckText("locked", L"target\\old.txt", PackageText);
        CheckText("locked", L"target\\same.txt", SameText);
        ZeroMemory(&Data, sizeof(Data));
        ok(GetFileAttributesExW(InRoot(L"target\\old.txt"), GetFileExInfoStandard, &Data) && Data.nFileSizeLow == lstrlenA(OldText) &&
           !CompareFileTime(&Data.ftLastWriteTime, Time), "old.txt has another size or time\n");
    }
    if (LockedOld != INVALID_HANDLE_VALUE)
        CloseHandle(LockedOld);
    if (LockedSame != INVALID_HANDLE_VALUE)
        CloseHandle(LockedSame);
    if (!is_reactos())
        return;
    if (Ready)
    {
        ok_int(TakeBackups(OldText), 1);
        ok_int(TakeBackups(SameText), 0);
        CheckBackups();
    }
    ok(HasText(OtherFile, OldText), "The other backup changed\n");
    ok(DeleteFileW(OtherFile) && RemoveDirectoryW(OtherFolder), "Cannot delete the other backup: %lu\n", GetLastError());
}

static void
DeleteWindowsBackups(void)
{
    WIN32_FIND_DATAW Data;
    WCHAR Path[MAX_PATH];
    HANDLE Find = FindFirstFileW(InRoot(L"target\\TBM*.tmp"), &Data);

    if (Find == INVALID_HANDLE_VALUE)
        return;
    do
    {
        StringCchPrintfW(Path, _countof(Path), L"%lstarget\\%ls", Root, Data.cFileName);
        SetFileAttributesW(Path, FILE_ATTRIBUTE_NORMAL);
        ok(DeleteFileW(Path), "Cannot delete %ls: %lu\n", Path, GetLastError());
    } while (FindNextFileW(Find, &Data));
    FindClose(Find);
}

START_TEST(rollback)
{
    static const PCWSTR Files[] =
    {
        L"target\\old.txt", L"target\\same.txt", L"target\\sub\\new.txt", L"target\\gone.txt", L"target\\later.txt",
        L"target\\packed.txt", L"source\\files.cab",
        L"source\\old.txt", L"source\\same.txt", L"source\\sub\\new.txt", L"source\\package.msi"
    };
    static const PCWSTR Folders[] = { L"target\\sub", L"target", L"source\\sub", L"source" };
    static const FILETIME Time = { 0x9A2B4000, 0x01D5C0F5 };
    WCHAR Package[MAX_PATH];
    INSTALLUILEVEL Level;
    BOOL Ready;
    UINT i;

    if (!CreateIdentifiers() || !CreateRoot())
        return;
    Ready = SUCCEEDED(StringCchPrintfA(OldText, _countof(OldText), "my file %ls", RunId)) &&
            SUCCEEDED(StringCchPrintfA(PackageText, _countof(PackageText), "package %ls", RunId)) &&
            SUCCEEDED(StringCchPrintfA(SameText, _countof(SameText), "same %ls", RunId));
    for (i = _countof(Folders); Ready && i-- > 1;)
        Ready = CreateFolder(Folders[i]);
    ok(Ready, "Cannot create the folders: %lu\n", GetLastError());
    StringCchCopyW(Package, _countof(Package), InRoot(L"source\\package.msi"));
    Level = MsiSetInternalUI(INSTALLUILEVEL_NONE, NULL);
    if (Ready)
    {
        Ready = CreatePackage() && CreateSource();
        ok(Ready, "Cannot create the package\n");
    }
    if (Ready)
    {
        if (is_reactos())
        {
            Ready = RedirectIat(GetModuleHandleW(L"msi.dll"), "kernel32.dll", "CreateDirectoryW", (ULONG_PTR)HookCreateDirectory,
                                (ULONG_PTR *)&RealCreateDirectory);
            ok(Ready, "Cannot watch msi.dll\n");
        }
        else
        {
            skip("Windows keeps its backups elsewhere, so they are not checked\n");
        }
    }
    if (Ready)
    {
        TestFailedInstall(Package, &Time);
        TestWrongRow(Package);
        TestInstall(Package);
        TestFailureAfterTheEnd(Package);
        TestFailedUninstall(Package, &Time);
        TestLockedFiles(Package, &Time);
        RemoveProduct();
        if (RealCreateDirectory)
            RestoreIat(GetModuleHandleW(L"msi.dll"), "kernel32.dll", "CreateDirectoryW", (ULONG_PTR)RealCreateDirectory);
    }
    MsiSetInternalUI(Level, NULL);
    DeleteWindowsBackups();
    for (i = 0; i < _countof(Files); i++)
    {
        SetFileAttributesW(InRoot(Files[i]), FILE_ATTRIBUTE_NORMAL);
        DeleteFileW(InRoot(Files[i]));
    }
    for (i = 0; i < _countof(Folders); i++)
        RemoveDirectoryW(InRoot(Folders[i]));
    ok(RemoveDirectoryW(Root), "Cannot remove the root folder: %lu\n", GetLastError());
}
