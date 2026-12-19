/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     msiexec /f repairs an installed product named by its package or its product code, per reinstall mode
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <msi.h>
#include <msidefs.h>
#include <msiquery.h>
#include <objbase.h>
#include <strsafe.h>

#define NOT_EXITED 0xffffffff
#define GUID_CHARS 39

static const CHAR Contents[] = "repair";
static const CHAR Modified[] = "zzzzzz";

typedef struct _FIXTURE
{
    PCWSTR Version;
    WCHAR Product[GUID_CHARS];
    WCHAR Revision[GUID_CHARS];
    WCHAR Component[GUID_CHARS];
    WCHAR Root[MAX_PATH];
    WCHAR PackageDir[MAX_PATH];
    WCHAR SourceDir[MAX_PATH];
    WCHAR SourceFile[MAX_PATH];
    WCHAR Package[MAX_PATH];
    WCHAR Missing[MAX_PATH];
    WCHAR TargetDir[MAX_PATH];
    WCHAR TargetFile[MAX_PATH];
    BOOL RootMade;
    BOOL PackageDirMade;
    BOOL SourceDirMade;
    BOOL SourceFileMade;
    BOOL PackageMade;
} FIXTURE;

static BOOL new_guid(WCHAR *text)
{
    GUID guid;

    return SUCCEEDED(CoCreateGuid(&guid)) && StringFromGUID2(&guid, text, GUID_CHARS) == GUID_CHARS;
}

static BOOL run_query(MSIHANDLE db, PCWSTR query)
{
    MSIHANDLE view;
    UINT r;

    r = MsiDatabaseOpenViewW(db, query, &view);
    if (r != ERROR_SUCCESS)
        return FALSE;
    r = MsiViewExecute(view, 0);
    MsiViewClose(view);
    MsiCloseHandle(view);
    return r == ERROR_SUCCESS;
}

static BOOL run_queryf(MSIHANDLE db, PCWSTR format, PCWSTR argument)
{
    WCHAR query[2 * MAX_PATH];

    return SUCCEEDED(StringCbPrintfW(query, sizeof(query), format, argument)) && run_query(db, query);
}

static BOOL create_package(const FIXTURE *fixture)
{
    static const PCWSTR Tables[] =
    {
        L"CREATE TABLE `Property` (`Property` CHAR(72) NOT NULL, `Value` CHAR(0) NOT NULL PRIMARY KEY `Property`)",
        L"CREATE TABLE `Directory` (`Directory` CHAR(255) NOT NULL, `Directory_Parent` CHAR(255), `DefaultDir` CHAR(255) NOT NULL LOCALIZABLE PRIMARY KEY `Directory`)",
        L"CREATE TABLE `Component` (`Component` CHAR(72) NOT NULL, `ComponentId` CHAR(38), `Directory_` CHAR(72) NOT NULL, `Attributes` SHORT NOT NULL, `Condition` CHAR(255), `KeyPath` CHAR(72) PRIMARY KEY `Component`)",
        L"CREATE TABLE `Feature` (`Feature` CHAR(38) NOT NULL, `Feature_Parent` CHAR(38), `Title` CHAR(64), `Description` CHAR(255), `Display` SHORT, `Level` SHORT NOT NULL, `Directory_` CHAR(72), `Attributes` SHORT NOT NULL PRIMARY KEY `Feature`)",
        L"CREATE TABLE `FeatureComponents` (`Feature_` CHAR(38) NOT NULL, `Component_` CHAR(72) NOT NULL PRIMARY KEY `Feature_`, `Component_`)",
        L"CREATE TABLE `File` (`File` CHAR(72) NOT NULL, `Component_` CHAR(72) NOT NULL, `FileName` CHAR(255) NOT NULL, `FileSize` LONG NOT NULL, `Version` CHAR(72), `Language` CHAR(20), `Attributes` SHORT, `Sequence` LONG NOT NULL PRIMARY KEY `File`)",
        L"CREATE TABLE `Media` (`DiskId` SHORT NOT NULL, `LastSequence` LONG NOT NULL, `DiskPrompt` CHAR(64), `Cabinet` CHAR(255), `VolumeLabel` CHAR(32), `Source` CHAR(72) PRIMARY KEY `DiskId`)",
        L"CREATE TABLE `InstallExecuteSequence` (`Action` CHAR(72) NOT NULL, `Condition` CHAR(255), `Sequence` SHORT PRIMARY KEY `Action`)",
        L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductName', 'msiexec_apitest repair')",
        L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductVersion', '1.0.0')",
        L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductLanguage', '1033')",
        L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('Manufacturer', 'LiberNT')",
        L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ALLUSERS', '1')",
        L"INSERT INTO `Directory` (`Directory`, `Directory_Parent`, `DefaultDir`) VALUES ('TARGETDIR', '', 'SourceDir')",
        L"INSERT INTO `Directory` (`Directory`, `Directory_Parent`, `DefaultDir`) VALUES ('REPAIRDIR', 'TARGETDIR', 'installed:msitest')",
        L"INSERT INTO `Feature` (`Feature`, `Feature_Parent`, `Title`, `Description`, `Display`, `Level`, `Directory_`, `Attributes`) VALUES ('repair', '', '', '', 0, 1, '', 0)",
        L"INSERT INTO `FeatureComponents` (`Feature_`, `Component_`) VALUES ('repair', 'repair')",
        L"INSERT INTO `Media` (`DiskId`, `LastSequence`, `DiskPrompt`, `Cabinet`, `VolumeLabel`, `Source`) VALUES (1, 1, '', '', '', '')",
        L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('CostInitialize', 800)",
        L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('FileCost', 900)",
        L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('CostFinalize', 1000)",
        L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('InstallValidate', 1400)",
        L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('InstallInitialize', 1500)",
        L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('ProcessComponents', 1600)",
        L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('RemoveFiles', 3500)",
        L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('InstallFiles', 4000)",
        L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('RegisterProduct', 6100)",
        L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('PublishFeatures', 6300)",
        L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('PublishProduct', 6400)",
        L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('InstallFinalize', 6600)",
    };
    WCHAR target[MAX_PATH];
    MSIHANDLE db, summary;
    BOOL res;
    UINT i;

    if (FAILED(StringCbPrintfW(target, sizeof(target), L"%ls\\", fixture->Root)) ||
        MsiOpenDatabaseW(fixture->Package, (LPCWSTR)MSIDBOPEN_CREATE, &db) != ERROR_SUCCESS)
        return FALSE;
    res = TRUE;
    for (i = 0; i < ARRAYSIZE(Tables); i++)
        res = res && run_query(db, Tables[i]);
    res = res &&
          run_queryf(db, L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductCode', '%ls')", fixture->Product) &&
          run_queryf(db, L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('TARGETDIR', '%ls')", target) &&
          run_queryf(db, L"INSERT INTO `File` (`File`, `Component_`, `FileName`, `FileSize`, `Version`, `Language`, `Attributes`, `Sequence`) VALUES ('repair_txt', 'repair', 'repair.txt', 6, '%ls', '', 0, 1)",
                     fixture->Version) &&
          run_queryf(db, L"INSERT INTO `Component` (`Component`, `ComponentId`, `Directory_`, `Attributes`, `Condition`, `KeyPath`) VALUES ('repair', '%ls', 'REPAIRDIR', 0, '', 'repair_txt')",
                     fixture->Component);
    if (res && MsiGetSummaryInformationW(db, NULL, 5, &summary) == ERROR_SUCCESS)
    {
        res = MsiSummaryInfoSetPropertyW(summary, PID_TEMPLATE, VT_LPSTR, 0, NULL, L"Intel;1033") == ERROR_SUCCESS &&
              MsiSummaryInfoSetPropertyW(summary, PID_REVNUMBER, VT_LPSTR, 0, NULL, fixture->Revision) == ERROR_SUCCESS &&
              MsiSummaryInfoSetPropertyW(summary, PID_PAGECOUNT, VT_I4, 200, NULL, NULL) == ERROR_SUCCESS &&
              MsiSummaryInfoSetPropertyW(summary, PID_WORDCOUNT, VT_I4, 0, NULL, NULL) == ERROR_SUCCESS &&
              MsiSummaryInfoPersist(summary) == ERROR_SUCCESS;
        MsiCloseHandle(summary);
    }
    else
    {
        res = FALSE;
    }
    res = res && MsiDatabaseCommit(db) == ERROR_SUCCESS;
    MsiCloseHandle(db);
    return res;
}

static BOOL write_new_file(PCWSTR path, PCSTR data)
{
    HANDLE file;
    DWORD written = 0;
    BOOL res;

    file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return FALSE;
    res = WriteFile(file, data, (DWORD)strlen(data), &written, NULL) && written == strlen(data);
    CloseHandle(file);
    return res;
}

/* A modified file is last written an hour after its creation, an unmodified one at its creation */
static BOOL overwrite_file(PCWSTR path, PCSTR data, BOOL modified)
{
    ULARGE_INTEGER time;
    FILETIME created, written_at;
    HANDLE file;
    DWORD written = 0;
    BOOL res;

    file = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return FALSE;
    res = WriteFile(file, data, (DWORD)strlen(data), &written, NULL) && written == strlen(data) &&
          GetFileTime(file, &created, NULL, NULL);
    if (res)
    {
        time.LowPart = created.dwLowDateTime;
        time.HighPart = created.dwHighDateTime;
        if (modified)
            time.QuadPart += 36000000000ULL;
        written_at.dwLowDateTime = time.LowPart;
        written_at.dwHighDateTime = time.HighPart;
        res = SetFileTime(file, NULL, NULL, &written_at);
    }
    CloseHandle(file);
    return res;
}

static BOOL file_has_contents(PCWSTR path, PCSTR data)
{
    CHAR buffer[64];
    HANDLE file;
    DWORD read = 0;
    BOOL res;

    file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return FALSE;
    res = ReadFile(file, buffer, sizeof(buffer), &read, NULL) && read == strlen(data) && !memcmp(buffer, data, read);
    CloseHandle(file);
    return res;
}

static BOOL file_exists(PCWSTR path)
{
    return GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES;
}

static BOOL setup_fixture(FIXTURE *fixture, PCWSTR version)
{
    WCHAR temp[MAX_PATH], run[GUID_CHARS];

    ZeroMemory(fixture, sizeof(*fixture));
    fixture->Version = version;
    if (!new_guid(fixture->Product) || !new_guid(fixture->Revision) || !new_guid(fixture->Component) ||
        !new_guid(run) || !GetTempPathW(ARRAYSIZE(temp), temp))
        return FALSE;
    run[GUID_CHARS - 2] = UNICODE_NULL;
    if (FAILED(StringCbPrintfW(fixture->Root, sizeof(fixture->Root), L"%lsmsiexec_repair_%ls", temp, run + 1)) ||
        FAILED(StringCbPrintfW(fixture->PackageDir, sizeof(fixture->PackageDir), L"%ls\\package", fixture->Root)) ||
        FAILED(StringCbPrintfW(fixture->SourceDir, sizeof(fixture->SourceDir), L"%ls\\msitest", fixture->PackageDir)) ||
        FAILED(StringCbPrintfW(fixture->SourceFile, sizeof(fixture->SourceFile), L"%ls\\repair.txt", fixture->SourceDir)) ||
        FAILED(StringCbPrintfW(fixture->Package, sizeof(fixture->Package), L"%ls\\repair.msi", fixture->PackageDir)) ||
        FAILED(StringCbPrintfW(fixture->Missing, sizeof(fixture->Missing), L"%ls\\missing.msi", fixture->PackageDir)) ||
        FAILED(StringCbPrintfW(fixture->TargetDir, sizeof(fixture->TargetDir), L"%ls\\installed", fixture->Root)) ||
        FAILED(StringCbPrintfW(fixture->TargetFile, sizeof(fixture->TargetFile), L"%ls\\repair.txt", fixture->TargetDir)))
        return FALSE;
    fixture->RootMade = CreateDirectoryW(fixture->Root, NULL);
    fixture->PackageDirMade = fixture->RootMade && CreateDirectoryW(fixture->PackageDir, NULL);
    fixture->SourceDirMade = fixture->PackageDirMade && CreateDirectoryW(fixture->SourceDir, NULL);
    fixture->SourceFileMade = fixture->SourceDirMade && write_new_file(fixture->SourceFile, Contents);
    if (!fixture->SourceFileMade || file_exists(fixture->Package))
        return FALSE;
    fixture->PackageMade = TRUE;
    return create_package(fixture);
}

static void cleanup_fixture(const FIXTURE *fixture)
{
    if (fixture->PackageMade && MsiQueryProductStateW(fixture->Product) != INSTALLSTATE_UNKNOWN)
        MsiConfigureProductW(fixture->Product, INSTALLLEVEL_DEFAULT, INSTALLSTATE_ABSENT);
    if (fixture->PackageMade)
    {
        DeleteFileW(fixture->TargetFile);
        RemoveDirectoryW(fixture->TargetDir);
        DeleteFileW(fixture->Package);
    }
    if (fixture->SourceFileMade)
        DeleteFileW(fixture->SourceFile);
    if (fixture->SourceDirMade)
        RemoveDirectoryW(fixture->SourceDir);
    if (fixture->PackageDirMade)
        RemoveDirectoryW(fixture->PackageDir);
    if (fixture->RootMade)
        RemoveDirectoryW(fixture->Root);
}

/* The exit code, or NOT_EXITED when msiexec had to be stopped after the time limit. */
static DWORD run_msiexec(PCWSTR arguments)
{
    WCHAR msiexec[MAX_PATH], command[3 * MAX_PATH];
    PROCESS_INFORMATION info;
    STARTUPINFOW startup = { sizeof(startup) };
    DWORD code = NOT_EXITED;

    GetSystemDirectoryW(msiexec, ARRAYSIZE(msiexec));
    StringCbCatW(msiexec, sizeof(msiexec), L"\\msiexec.exe");
    StringCbPrintfW(command, sizeof(command), L"\"%ls\" %ls", msiexec, arguments);
    if (!CreateProcessW(msiexec, command, NULL, NULL, FALSE, 0, NULL, NULL, &startup, &info))
    {
        ok(0, "CreateProcessW(%ls) failed: %lu\n", command, GetLastError());
        return NOT_EXITED;
    }
    if (WaitForSingleObject(info.hProcess, 60000) == WAIT_OBJECT_0)
        GetExitCodeProcess(info.hProcess, &code);
    else
        TerminateProcess(info.hProcess, 1);
    CloseHandle(info.hThread);
    CloseHandle(info.hProcess);
    return code;
}

static void test_msiexec(PCWSTR format, PCWSTR argument, DWORD expected)
{
    WCHAR arguments[2 * MAX_PATH];
    DWORD code;

    StringCbPrintfW(arguments, sizeof(arguments), format, argument);
    code = run_msiexec(arguments);
    ok(code == expected, "msiexec %ls: expected %lu, got %lu\n", arguments, expected, code);
}

static void test_repair(const FIXTURE *fixture, PCWSTR format, PCWSTR argument)
{
    BOOL deleted;

    deleted = DeleteFileW(fixture->TargetFile);
    ok(deleted, "DeleteFileW(%ls) failed: %lu\n", fixture->TargetFile, GetLastError());
    test_msiexec(format, argument, ERROR_SUCCESS);
    ok(file_has_contents(fixture->TargetFile, Contents), "%ls was not restored with its contents by msiexec %ls\n",
       fixture->TargetFile, format);
    ok_int(MsiQueryProductStateW(fixture->Product), INSTALLSTATE_DEFAULT);
}

/* The installed file keeps its size but not its contents; restored_by lists the modes that put the contents back */
static void test_reinstall_modes(const FIXTURE *fixture, BOOL modified, PCSTR restored_by)
{
    static const CHAR Modes[] = "poeda";
    WCHAR arguments[2 * MAX_PATH];
    DWORD code;
    UINT i;

    for (i = 0; Modes[i]; i++)
    {
        ok(overwrite_file(fixture->TargetFile, Modified, modified), "Cannot change %ls: %lu\n", fixture->TargetFile,
           GetLastError());
        StringCbPrintfW(arguments, sizeof(arguments), L"/qn /f%hc \"%ls\"", Modes[i], fixture->Package);
        code = run_msiexec(arguments);
        ok(code == ERROR_SUCCESS, "msiexec /f%c, file version '%ls', modified %d: expected 0, got %lu\n", Modes[i],
           fixture->Version, modified, code);
        if (strchr(restored_by, Modes[i]))
        {
            ok(file_has_contents(fixture->TargetFile, Contents),
               "msiexec /f%c, file version '%ls', modified %d: the changed contents stayed\n", Modes[i], fixture->Version,
               modified);
        }
        else
        {
            ok(file_has_contents(fixture->TargetFile, Modified),
               "msiexec /f%c, file version '%ls', modified %d: the changed contents were replaced\n", Modes[i],
               fixture->Version, modified);
        }
    }
}

static void test_versioned_file(void)
{
    FIXTURE fixture;

    if (!setup_fixture(&fixture, L"1.0.0.0"))
    {
        skip("Cannot create the versioned test package\n");
        cleanup_fixture(&fixture);
        return;
    }

    test_msiexec(L"/qn /i \"%ls\"", fixture.Package, ERROR_SUCCESS);
    ok(file_has_contents(fixture.TargetFile, Contents), "%ls was not installed with its contents\n", fixture.TargetFile);
    if (file_exists(fixture.TargetFile))
    {
        test_reinstall_modes(&fixture, TRUE, "oeda");
        test_reinstall_modes(&fixture, FALSE, "oeda");
    }
    test_msiexec(L"/qn /x %ls", fixture.Product, ERROR_SUCCESS);
    ok(!file_exists(fixture.TargetFile), "%ls is still there after the uninstall\n", fixture.TargetFile);
    cleanup_fixture(&fixture);
}

START_TEST(repair)
{
    FIXTURE fixture;
    BOOL ready;

    MsiSetInternalUI(INSTALLUILEVEL_NONE, NULL);
    ready = setup_fixture(&fixture, L"");
    if (!ready)
    {
        skip("Cannot create the test package\n");
        cleanup_fixture(&fixture);
        return;
    }

    ok_int(MsiQueryProductStateW(fixture.Product), INSTALLSTATE_UNKNOWN);
    test_msiexec(L"/qn /fp \"%ls\"", fixture.Missing, ERROR_INSTALL_PACKAGE_OPEN_FAILED);
    test_msiexec(L"/qn /fp \"%ls\"", fixture.Package, ERROR_UNKNOWN_PRODUCT);
    test_msiexec(L"/qn /fp %ls", fixture.Product, ERROR_UNKNOWN_PRODUCT);

    test_msiexec(L"/qn /i \"%ls\"", fixture.Package, ERROR_SUCCESS);
    ok_int(MsiQueryProductStateW(fixture.Product), INSTALLSTATE_DEFAULT);
    ok(file_has_contents(fixture.TargetFile, Contents), "%ls was not installed with its contents\n", fixture.TargetFile);
    if (file_exists(fixture.TargetFile))
    {
        test_repair(&fixture, L"/qn /fp \"%ls\"", fixture.Package);
        test_repair(&fixture, L"/qn /fa \"%ls\"", fixture.Package);
        test_repair(&fixture, L"/qn /fp %ls", fixture.Product);
        test_repair(&fixture, L"/qn /fa %ls", fixture.Product);
        test_reinstall_modes(&fixture, TRUE, "da");
        test_reinstall_modes(&fixture, FALSE, "oeda");
    }

    test_msiexec(L"/qn /x %ls", fixture.Product, ERROR_SUCCESS);
    ok_int(MsiQueryProductStateW(fixture.Product), INSTALLSTATE_UNKNOWN);
    ok(!file_exists(fixture.TargetFile), "%ls is still there after the uninstall\n", fixture.TargetFile);

    cleanup_fixture(&fixture);

    test_versioned_file();
}
