/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     msiexec /f repairs an installed product named by its package or its product code
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <msi.h>
#include <msidefs.h>
#include <msiquery.h>
#include <strsafe.h>

#define NOT_EXITED 0xffffffff
#define PRODUCT_CODE L"{8B3E0F52-6C1A-4D7B-A29E-5F4C3D1B7E60}"

static const PCWSTR Queries[] =
{
    L"CREATE TABLE `Property` (`Property` CHAR(72) NOT NULL, `Value` CHAR(0) NOT NULL PRIMARY KEY `Property`)",
    L"CREATE TABLE `Directory` (`Directory` CHAR(255) NOT NULL, `Directory_Parent` CHAR(255), `DefaultDir` CHAR(255) NOT NULL LOCALIZABLE PRIMARY KEY `Directory`)",
    L"CREATE TABLE `Component` (`Component` CHAR(72) NOT NULL, `ComponentId` CHAR(38), `Directory_` CHAR(72) NOT NULL, `Attributes` SHORT NOT NULL, `Condition` CHAR(255), `KeyPath` CHAR(72) PRIMARY KEY `Component`)",
    L"CREATE TABLE `Feature` (`Feature` CHAR(38) NOT NULL, `Feature_Parent` CHAR(38), `Title` CHAR(64), `Description` CHAR(255), `Display` SHORT, `Level` SHORT NOT NULL, `Directory_` CHAR(72), `Attributes` SHORT NOT NULL PRIMARY KEY `Feature`)",
    L"CREATE TABLE `FeatureComponents` (`Feature_` CHAR(38) NOT NULL, `Component_` CHAR(72) NOT NULL PRIMARY KEY `Feature_`, `Component_`)",
    L"CREATE TABLE `File` (`File` CHAR(72) NOT NULL, `Component_` CHAR(72) NOT NULL, `FileName` CHAR(255) NOT NULL, `FileSize` LONG NOT NULL, `Version` CHAR(72), `Language` CHAR(20), `Attributes` SHORT, `Sequence` LONG NOT NULL PRIMARY KEY `File`)",
    L"CREATE TABLE `Media` (`DiskId` SHORT NOT NULL, `LastSequence` LONG NOT NULL, `DiskPrompt` CHAR(64), `Cabinet` CHAR(255), `VolumeLabel` CHAR(32), `Source` CHAR(72) PRIMARY KEY `DiskId`)",
    L"CREATE TABLE `InstallExecuteSequence` (`Action` CHAR(72) NOT NULL, `Condition` CHAR(255), `Sequence` SHORT PRIMARY KEY `Action`)",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductCode', '" PRODUCT_CODE L"')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductName', 'msiexec_apitest repair')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductVersion', '1.0.0')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductLanguage', '1033')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('Manufacturer', 'LiberNT')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ALLUSERS', '1')",
    L"INSERT INTO `Directory` (`Directory`, `Directory_Parent`, `DefaultDir`) VALUES ('TARGETDIR', '', 'SourceDir')",
    L"INSERT INTO `Directory` (`Directory`, `Directory_Parent`, `DefaultDir`) VALUES ('TempFolder', 'TARGETDIR', '.')",
    L"INSERT INTO `Directory` (`Directory`, `Directory_Parent`, `DefaultDir`) VALUES ('REPAIRDIR', 'TempFolder', 'msiexec_repair:msitest')",
    L"INSERT INTO `Component` (`Component`, `ComponentId`, `Directory_`, `Attributes`, `Condition`, `KeyPath`) VALUES ('repair', '{2D7C4A19-0E85-4B36-9F1D-6A3E8C5B2F74}', 'REPAIRDIR', 0, '', 'repair_txt')",
    L"INSERT INTO `Feature` (`Feature`, `Feature_Parent`, `Title`, `Description`, `Display`, `Level`, `Directory_`, `Attributes`) VALUES ('repair', '', '', '', 0, 1, '', 0)",
    L"INSERT INTO `FeatureComponents` (`Feature_`, `Component_`) VALUES ('repair', 'repair')",
    L"INSERT INTO `File` (`File`, `Component_`, `FileName`, `FileSize`, `Version`, `Language`, `Attributes`, `Sequence`) VALUES ('repair_txt', 'repair', 'repair.txt', 6, '', '', 0, 1)",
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

static BOOL create_package(PCWSTR path)
{
    MSIHANDLE db, summary;
    BOOL res = TRUE;
    UINT i;

    DeleteFileW(path);
    if (MsiOpenDatabaseW(path, (LPCWSTR)MSIDBOPEN_CREATE, &db) != ERROR_SUCCESS)
        return FALSE;
    for (i = 0; i < ARRAYSIZE(Queries); i++)
        res = res && run_query(db, Queries[i]);
    if (res && MsiGetSummaryInformationW(db, NULL, 5, &summary) == ERROR_SUCCESS)
    {
        res = MsiSummaryInfoSetPropertyW(summary, PID_TEMPLATE, VT_LPSTR, 0, NULL, L"Intel;1033") == ERROR_SUCCESS &&
              MsiSummaryInfoSetPropertyW(summary, PID_REVNUMBER, VT_LPSTR, 0, NULL,
                                         L"{C4A97E21-3B58-4F06-8D1C-7E2B5A9F0D38}") == ERROR_SUCCESS &&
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

static BOOL write_file(PCWSTR path, PCSTR data)
{
    HANDLE file;
    DWORD written = 0;
    BOOL res;

    file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return FALSE;
    res = WriteFile(file, data, (DWORD)strlen(data), &written, NULL) && written == strlen(data);
    CloseHandle(file);
    return res;
}

static BOOL file_exists(PCWSTR path)
{
    return GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES;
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

static void test_repair(PCWSTR format, PCWSTR argument, PCWSTR target)
{
    BOOL deleted;

    deleted = DeleteFileW(target);
    ok(deleted, "DeleteFileW(%ls) failed: %lu\n", target, GetLastError());
    test_msiexec(format, argument, ERROR_SUCCESS);
    ok(file_exists(target), "%ls was not restored by msiexec %ls\n", target, format);
    ok_int(MsiQueryProductStateW(PRODUCT_CODE), INSTALLSTATE_DEFAULT);
}

START_TEST(repair)
{
    WCHAR temp[MAX_PATH], folder[MAX_PATH], source[MAX_PATH], package[MAX_PATH];
    WCHAR target_folder[MAX_PATH], target[MAX_PATH], missing[MAX_PATH];

    GetTempPathW(ARRAYSIZE(temp), temp);
    StringCbPrintfW(folder, sizeof(folder), L"%lsmsiexec_repair_package", temp);
    StringCbPrintfW(source, sizeof(source), L"%ls\\msitest", folder);
    StringCbPrintfW(package, sizeof(package), L"%ls\\repair.msi", folder);
    StringCbPrintfW(missing, sizeof(missing), L"%ls\\missing.msi", folder);
    StringCbPrintfW(target_folder, sizeof(target_folder), L"%lsmsiexec_repair", temp);
    StringCbPrintfW(target, sizeof(target), L"%ls\\repair.txt", target_folder);

    MsiSetInternalUI(INSTALLUILEVEL_NONE, NULL);
    MsiConfigureProductW(PRODUCT_CODE, INSTALLLEVEL_DEFAULT, INSTALLSTATE_ABSENT);
    CreateDirectoryW(folder, NULL);
    CreateDirectoryW(source, NULL);
    StringCbCatW(source, sizeof(source), L"\\repair.txt");
    if (!write_file(source, "repair") || !create_package(package))
    {
        skip("Cannot create the test package\n");
        DeleteFileW(source);
        DeleteFileW(package);
        return;
    }

    ok_int(MsiQueryProductStateW(PRODUCT_CODE), INSTALLSTATE_UNKNOWN);
    test_msiexec(L"/qn /fp \"%ls\"", missing, ERROR_INSTALL_PACKAGE_OPEN_FAILED);
    test_msiexec(L"/qn /fp \"%ls\"", package, ERROR_UNKNOWN_PRODUCT);
    test_msiexec(L"/qn /fp %ls", PRODUCT_CODE, ERROR_UNKNOWN_PRODUCT);

    test_msiexec(L"/qn /i \"%ls\"", package, ERROR_SUCCESS);
    ok_int(MsiQueryProductStateW(PRODUCT_CODE), INSTALLSTATE_DEFAULT);
    ok(file_exists(target), "%ls was not installed\n", target);
    if (file_exists(target))
    {
        test_repair(L"/qn /fp \"%ls\"", package, target);
        test_repair(L"/qn /fa \"%ls\"", package, target);
        test_repair(L"/qn /fp %ls", PRODUCT_CODE, target);
        test_repair(L"/qn /fa %ls", PRODUCT_CODE, target);
    }

    test_msiexec(L"/qn /x %ls", PRODUCT_CODE, ERROR_SUCCESS);
    ok_int(MsiQueryProductStateW(PRODUCT_CODE), INSTALLSTATE_UNKNOWN);
    ok(!file_exists(target), "%ls is still there after the uninstall\n", target);

    DeleteFileW(target);
    RemoveDirectoryW(target_folder);
    DeleteFileW(source);
    source[lstrlenW(source) - lstrlenW(L"\\repair.txt")] = UNICODE_NULL;
    RemoveDirectoryW(source);
    DeleteFileW(package);
    RemoveDirectoryW(folder);
}
