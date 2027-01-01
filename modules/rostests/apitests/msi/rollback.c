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

#define PRODUCT_CODE L"{3E94B7D0-58C2-4A1F-B06D-92F7E1C4A835}"

static const PCWSTR Tables[] =
{
    L"CREATE TABLE `Property` (`Property` CHAR(72) NOT NULL, `Value` CHAR(0) NOT NULL PRIMARY KEY `Property`)",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductName', 'msi_apitest rollback')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductVersion', '1.0.0')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductLanguage', '1033')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('Manufacturer', 'LiberNT')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductCode', '{3E94B7D0-58C2-4A1F-B06D-92F7E1C4A835}')",
    L"CREATE TABLE `Directory` (`Directory` CHAR(72) NOT NULL, `Directory_Parent` CHAR(72), `DefaultDir` CHAR(255) NOT NULL LOCALIZABLE PRIMARY KEY `Directory`)",
    L"INSERT INTO `Directory` (`Directory`, `DefaultDir`) VALUES ('TARGETDIR', 'SourceDir')",
    L"INSERT INTO `Directory` (`Directory`, `Directory_Parent`, `DefaultDir`) VALUES ('SUBDIR', 'TARGETDIR', 'sub')",
    L"CREATE TABLE `Feature` (`Feature` CHAR(38) NOT NULL, `Feature_Parent` CHAR(38), `Title` CHAR(64), `Description` CHAR(255), `Display` SHORT, `Level` SHORT NOT NULL, `Directory_` CHAR(72), `Attributes` SHORT NOT NULL PRIMARY KEY `Feature`)",
    L"INSERT INTO `Feature` (`Feature`, `Display`, `Level`, `Attributes`) VALUES ('main', 0, 1, 0)",
    L"CREATE TABLE `Component` (`Component` CHAR(72) NOT NULL, `ComponentId` CHAR(38), `Directory_` CHAR(72) NOT NULL, `Attributes` SHORT NOT NULL, `Condition` CHAR(255), `KeyPath` CHAR(72) PRIMARY KEY `Component`)",
    L"INSERT INTO `Component` (`Component`, `ComponentId`, `Directory_`, `Attributes`, `KeyPath`) VALUES ('old', '{61F0B9A4-2C37-4D85-9E1B-7A40D3C58E01}', 'TARGETDIR', 0, 'old')",
    L"INSERT INTO `Component` (`Component`, `ComponentId`, `Directory_`, `Attributes`, `KeyPath`) VALUES ('same', '{61F0B9A4-2C37-4D85-9E1B-7A40D3C58E02}', 'TARGETDIR', 0, 'same')",
    L"INSERT INTO `Component` (`Component`, `ComponentId`, `Directory_`, `Attributes`, `KeyPath`) VALUES ('new', '{61F0B9A4-2C37-4D85-9E1B-7A40D3C58E03}', 'SUBDIR', 0, 'new')",
    L"INSERT INTO `Component` (`Component`, `ComponentId`, `Directory_`, `Attributes`, `KeyPath`) VALUES ('packed', '{61F0B9A4-2C37-4D85-9E1B-7A40D3C58E04}', 'TARGETDIR', 0, 'packed')",
    L"INSERT INTO `Component` (`Component`, `ComponentId`, `Directory_`, `Attributes`, `Condition`) VALUES ('wrong', '{61F0B9A4-2C37-4D85-9E1B-7A40D3C58E05}', 'TARGETDIR', 0, 'WRONG')",
    L"CREATE TABLE `DuplicateFile` (`FileKey` CHAR(72) NOT NULL, `Component_` CHAR(72) NOT NULL, `File_` CHAR(72), `DestName` CHAR(255) LOCALIZABLE, `DestFolder` CHAR(72) PRIMARY KEY `FileKey`)",
    L"INSERT INTO `DuplicateFile` (`FileKey`, `Component_`, `DestName`, `DestFolder`) VALUES ('wrong', 'wrong', 'copy.txt', 'TARGETDIR')",
    L"CREATE TABLE `FeatureComponents` (`Feature_` CHAR(38) NOT NULL, `Component_` CHAR(72) NOT NULL PRIMARY KEY `Feature_`, `Component_`)",
    L"INSERT INTO `FeatureComponents` (`Feature_`, `Component_`) VALUES ('main', 'old')",
    L"INSERT INTO `FeatureComponents` (`Feature_`, `Component_`) VALUES ('main', 'same')",
    L"INSERT INTO `FeatureComponents` (`Feature_`, `Component_`) VALUES ('main', 'new')",
    L"INSERT INTO `FeatureComponents` (`Feature_`, `Component_`) VALUES ('main', 'packed')",
    L"INSERT INTO `FeatureComponents` (`Feature_`, `Component_`) VALUES ('main', 'wrong')",
    L"CREATE TABLE `File` (`File` CHAR(72) NOT NULL, `Component_` CHAR(72) NOT NULL, `FileName` CHAR(255) NOT NULL LOCALIZABLE, `FileSize` LONG NOT NULL, `Version` CHAR(72), `Language` CHAR(20), `Attributes` SHORT, `Sequence` LONG NOT NULL PRIMARY KEY `File`)",
    L"INSERT INTO `File` (`File`, `Component_`, `FileName`, `FileSize`, `Attributes`, `Sequence`) VALUES ('old', 'old', 'old.txt', 7, 0, 1)",
    L"INSERT INTO `File` (`File`, `Component_`, `FileName`, `FileSize`, `Attributes`, `Sequence`) VALUES ('same', 'same', 'same.txt', 4, 0, 2)",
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
    UINT Error = MsiConfigureProductW(PRODUCT_CODE, 0, INSTALLSTATE_ABSENT);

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
    WCHAR Text[MAX_PATH + 100];
    UINT i;

    if (MsiOpenDatabaseW(InRoot(L"source\\package.msi"), (LPCWSTR)MSIDBOPEN_CREATE, &Database))
        return FALSE;
    for (i = 0; Result && i < _countof(Tables); i++)
        Result = Query(Database, Tables[i]);
    StringCchPrintfW(Text, _countof(Text), L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('TARGETDIR', '%lstarget')", Root);
    Result = Result && Query(Database, Text);
    if (Result && !MsiGetSummaryInformationW(Database, NULL, 4, &Summary))
    {
        Result = !MsiSummaryInfoSetPropertyW(Summary, PID_TEMPLATE, VT_LPSTR, 0, NULL, L"Intel;1033") &&
                 !MsiSummaryInfoSetPropertyW(Summary, PID_REVNUMBER, VT_LPSTR, 0, NULL, L"{D15A6C83-7E20-4B9F-8A34-F0C6B27E9D18}") &&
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
    return Result && WriteText(L"source\\old.txt", "package") && WriteText(L"source\\same.txt", "same") &&
           WriteText(L"source\\sub\\new.txt", "package");
}

static void
CheckBackups(void)
{
    WIN32_FIND_DATAW Data;
    WCHAR Path[MAX_PATH], Left[MAX_PATH] = L"";
    HANDLE Find;

    if (!is_reactos())
        return;
    GetVolumePathNameW(Root, Path, _countof(Path));
    StringCchCatW(Path, _countof(Path), L"Config.Msi.*");
    Find = FindFirstFileW(Path, &Data);
    if (Find != INVALID_HANDLE_VALUE)
    {
        do
        {
            if (lstrcmpiW(Data.cFileName, L"Config.Msi"))
                StringCchCopyW(Left, _countof(Left), Data.cFileName);
        } while (FindNextFileW(Find, &Data));
        FindClose(Find);
    }
    ok(!Left[0], "%ls was left behind\n", Left);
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

/* Counts the files with this text in the backup folders, and deletes them. */
static UINT
TakeBackups(PCSTR Expected)
{
    WCHAR Volume[MAX_PATH], Folder[MAX_PATH], Path[MAX_PATH];
    WIN32_FIND_DATAW FolderData, Data;
    HANDLE FindFolder, Find, File;
    UINT Count = 0;
    CHAR Text[50];
    DWORD Size;

    GetVolumePathNameW(Root, Volume, _countof(Volume));
    StringCchPrintfW(Path, _countof(Path), L"%lsConfig.Msi.*", Volume);
    FindFolder = FindFirstFileW(Path, &FolderData);
    if (FindFolder == INVALID_HANDLE_VALUE)
        return 0;
    do
    {
        if (!lstrcmpiW(FolderData.cFileName, L"Config.Msi"))
            continue;
        StringCchPrintfW(Folder, _countof(Folder), L"%ls%ls", Volume, FolderData.cFileName);
        StringCchPrintfW(Path, _countof(Path), L"%ls\\*.rbf", Folder);
        Find = FindFirstFileW(Path, &Data);
        if (Find == INVALID_HANDLE_VALUE)
            continue;
        do
        {
            StringCchPrintfW(Path, _countof(Path), L"%ls\\%ls", Folder, Data.cFileName);
            File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
            if (File == INVALID_HANDLE_VALUE)
                continue;
            if (!ReadFile(File, Text, sizeof(Text) - 1, &Size, NULL))
                Size = 0;
            CloseHandle(File);
            Text[Size] = ANSI_NULL;
            if (lstrcmpA(Text, Expected))
                continue;
            Count++;
            SetFileAttributesW(Path, FILE_ATTRIBUTE_NORMAL);
            DeleteFileW(Path);
        } while (FindNextFileW(Find, &Data));
        FindClose(Find);
        RemoveDirectoryW(Folder);
    } while (FindNextFileW(FindFolder, &FolderData));
    FindClose(FindFolder);
    return Count;
}

static void
TestFailedInstall(PCWSTR Package, const FILETIME *Time)
{
    BOOL Ready;

    Ready = RemoveProduct() && SetOldFile("mine", Time) && WriteText(L"target\\packed.txt", "mine") &&
            WriteText(L"target\\same.txt", "same") && WriteText(L"target\\gone.txt", "mine") &&
            WriteText(L"target\\later.txt", "mine");
    ok(Ready, "Cannot prepare the failed install\n");
    if (!Ready)
        return;

    ok_int(MsiInstallProductW(Package, L"REINSTALLMODE=amus FAIL=1"), ERROR_INSTALL_FAILURE);
    CheckText("install failed", L"target\\old.txt", "mine");
    CheckOldFile(Time, is_reactos() || !IsElevated());
    CheckText("install failed", L"target\\same.txt", "same");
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

    ok(MsiInstallProductW(Package, L"REINSTALLMODE=amus WRONG=1") != ERROR_SUCCESS, "The install succeeded\n");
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

    ok_int(MsiInstallProductW(Package, L"REINSTALLMODE=amus"), ERROR_SUCCESS);
    CheckText("installed", L"target\\old.txt", "package");
    CheckText("installed", L"target\\same.txt", "same");
    CheckText("installed", L"target\\gone.txt", NULL);
    CheckText("installed", L"target\\later.txt", "mine");
    CheckText("installed", L"target\\packed.txt", "package");
    CheckText("installed", L"target\\sub\\new.txt", "package");
    CheckBackups();

    ok_int(MsiConfigureProductW(PRODUCT_CODE, 0, INSTALLSTATE_ABSENT), ERROR_SUCCESS);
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

    ok_int(MsiInstallProductW(Package, L"FAILLATE=1"), ERROR_INSTALL_FAILURE);
    CheckText("failed after the end", L"target\\old.txt", "package");
    CheckText("failed after the end", L"target\\sub\\new.txt", "package");
    CheckBackups();
    ok_int(MsiConfigureProductW(PRODUCT_CODE, 0, INSTALLSTATE_ABSENT), ERROR_SUCCESS);
}

static void
TestFailedUninstall(PCWSTR Package, const FILETIME *Time)
{
    BOOL Ready;
    UINT Error;

    if (!RemoveProduct())
        return;
    Error = MsiInstallProductW(Package, NULL);
    ok_int(Error, ERROR_SUCCESS);
    if (Error != ERROR_SUCCESS)
        return;
    Ready = SetOldFile("changed", Time) && WriteText(L"target\\later.txt", "mine") &&
            DeleteFileW(InRoot(L"source\\old.txt")) && DeleteFileW(InRoot(L"source\\sub\\new.txt"));
    ok(Ready, "Cannot prepare the failed uninstall\n");
    if (!Ready)
        return;

    ok_int(MsiConfigureProductExW(PRODUCT_CODE, 0, INSTALLSTATE_ABSENT, L"FAIL=1"), ERROR_INSTALL_FAILURE);
    CheckText("uninstall failed", L"target\\old.txt", "changed");
    CheckOldFile(Time, TRUE);
    CheckText("uninstall failed", L"target\\packed.txt", "package");
    CheckText("uninstall failed", L"target\\same.txt", "same");
    CheckText("uninstall failed", L"target\\later.txt", "mine");
    CheckText("uninstall failed", L"target\\sub\\new.txt", "package");
    CheckBackups();
}

/* The rollback cannot write to old.txt and same.txt. The package has another old.txt with the same size and time. */
static void
TestLockedFiles(PCWSTR Package, const FILETIME *Time)
{
    static const PCWSTR Names[] = { L"target\\old.txt", L"target\\same.txt", L"source\\old.txt", L"source\\same.txt" };
    static const PCSTR Texts[] = { "my file", "same", "package", "same" };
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
    if (!Ready)
        return;

    Handler = MsiSetExternalUIW(LockFiles, INSTALLLOGMODE_ACTIONSTART, NULL);
    ok_int(MsiInstallProductW(Package, L"REINSTALLMODE=amus FAIL=1"), ERROR_INSTALL_FAILURE);
    MsiSetExternalUIW(Handler, 0, NULL);
    Ready = LockedOld != INVALID_HANDLE_VALUE && LockedSame != INVALID_HANDLE_VALUE;
    ok(Ready, "The files were not locked\n");
    if (Ready)
    {
        CheckText("locked", L"target\\old.txt", "package");
        CheckText("locked", L"target\\same.txt", "same");
        ZeroMemory(&Data, sizeof(Data));
        ok(GetFileAttributesExW(InRoot(L"target\\old.txt"), GetFileExInfoStandard, &Data) && Data.nFileSizeLow == 7 &&
           !CompareFileTime(&Data.ftLastWriteTime, Time), "old.txt has another size or time\n");
    }
    if (LockedOld != INVALID_HANDLE_VALUE)
        CloseHandle(LockedOld);
    if (LockedSame != INVALID_HANDLE_VALUE)
        CloseHandle(LockedSame);
    if (!Ready)
        return;
    if (is_reactos())
    {
        ok_int(TakeBackups("my file"), 1);
        ok_int(TakeBackups("same"), 0);
    }
    CheckBackups();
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
    static const PCWSTR Folders[] = { L"target\\sub", L"target", L"source\\sub", L"source", L"" };
    static const FILETIME Time = { 0x9A2B4000, 0x01D5C0F5 };
    WCHAR Package[MAX_PATH];
    INSTALLUILEVEL Level;
    BOOL Ready = TRUE;
    UINT i;

    GetTempPathW(_countof(Root), Root);
    StringCchCatW(Root, _countof(Root), L"msi_rollback\\");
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
        if (!is_reactos())
            skip("Windows keeps its backups elsewhere, so they are not checked\n");
        TestFailedInstall(Package, &Time);
        TestWrongRow(Package);
        TestInstall(Package);
        TestFailureAfterTheEnd(Package);
        TestFailedUninstall(Package, &Time);
        TestLockedFiles(Package, &Time);
        RemoveProduct();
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
}
