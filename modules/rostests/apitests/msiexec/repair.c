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
/* Finish with /fp so uninstall sees the newer file left by the last repair. */
static const CHAR Modes[] = "oedap";

typedef enum
{
    InTemp,
    InWindows,
    BesideWindows,
    OnSystemDrive
} FIXTURE_LOCATION;

typedef struct _FIXTURE
{
    PCWSTR Version;
    PCWSTR FileName;
    DWORD FileSize;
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
    WCHAR target[MAX_PATH], file_row[2 * MAX_PATH];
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
          SUCCEEDED(StringCbPrintfW(file_row, sizeof(file_row),
                                    L"INSERT INTO `File` (`File`, `Component_`, `FileName`, `FileSize`, `Version`, `Language`, `Attributes`, `Sequence`) VALUES ('repair_txt', 'repair', '%ls', %lu, '%ls', '', 0, 1)",
                                    fixture->FileName, fixture->FileSize, fixture->Version)) &&
          run_query(db, file_row) &&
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
          SetEndOfFile(file) && GetFileTime(file, &created, NULL, NULL);
    if (res)
    {
        time.LowPart = created.dwLowDateTime;
        time.HighPart = created.dwHighDateTime;
        /* FAT stores the last write time in two-second units. */
        time.QuadPart -= time.QuadPart % 20000000ULL;
        created.dwLowDateTime = time.LowPart;
        created.dwHighDateTime = time.HighPart;
        if (modified)
            time.QuadPart += 36000000000ULL;
        written_at.dwLowDateTime = time.LowPart;
        written_at.dwHighDateTime = time.HighPart;
        res = SetFileTime(file, &created, NULL, &written_at);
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

/* Give a private copy of the test executable a VS_VERSIONINFO resource. */
static BOOL write_versioned_file(PCWSTR path, WORD major, BOOL installed)
{
    struct
    {
        WORD Length, ValueLength, Type;
        WCHAR Key[16];
        WORD Padding;
        VS_FIXEDFILEINFO Info;
    } version = { sizeof(version), sizeof(VS_FIXEDFILEINFO), 0, L"VS_VERSION_INFO" };
    WCHAR module[MAX_PATH];
    DWORD length;
    HANDLE update;
    BOOL ret;

    length = GetModuleFileNameW(NULL, module, ARRAYSIZE(module));
    if (!length || length >= ARRAYSIZE(module) || !CopyFileW(module, path, !installed))
        return FALSE;
    version.Info.dwSignature = VS_FFI_SIGNATURE;
    version.Info.dwStrucVersion = VS_FFI_STRUCVERSION;
    version.Info.dwFileVersionMS = MAKELONG(0, major);
    /* Distinguish files even when their file versions match. */
    version.Info.dwProductVersionMS = MAKELONG(0, installed ? 1 : 2);
    update = BeginUpdateResourceW(path, TRUE);
    ret = FALSE;
    if (update)
    {
        ret = UpdateResourceW(update, (LPCWSTR)RT_VERSION, MAKEINTRESOURCEW(VS_VERSION_INFO),
                              MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL), &version, sizeof(version));
        ret = EndUpdateResourceW(update, !ret) && ret;
    }
    if (!ret && !installed)
        DeleteFileW(path);
    return ret;
}

static BOOL setup_fixture(FIXTURE *fixture, PCWSTR version, PCWSTR binary, FIXTURE_LOCATION location)
{
    WIN32_FILE_ATTRIBUTE_DATA data;
    WCHAR temp[MAX_PATH], run[GUID_CHARS];
    DWORD length;

    ZeroMemory(fixture, sizeof(*fixture));
    fixture->Version = version;
    fixture->FileName = binary ? binary : L"repair.txt";
    length = location == InTemp ? GetTempPathW(ARRAYSIZE(temp), temp) : GetWindowsDirectoryW(temp, ARRAYSIZE(temp));
    if (!length || length >= ARRAYSIZE(temp))
        return FALSE;
    if (location == OnSystemDrive)
    {
        WCHAR *separator = wcsrchr(temp, L'\\');

        if (!separator)
            return FALSE;
        separator[1] = UNICODE_NULL;
    }
    /* BesideWindows shares the prefix without being inside the Windows directory. */
    if (location == InWindows && FAILED(StringCbCatW(temp, sizeof(temp), L"\\")))
        return FALSE;
    if (!new_guid(fixture->Product) || !new_guid(fixture->Revision) || !new_guid(fixture->Component) ||
        !new_guid(run))
        return FALSE;
    run[GUID_CHARS - 2] = UNICODE_NULL;
    if (FAILED(StringCbPrintfW(fixture->Root, sizeof(fixture->Root), L"%lsmsiexec_repair_%ls", temp, run + 1)) ||
        FAILED(StringCbPrintfW(fixture->PackageDir, sizeof(fixture->PackageDir), L"%ls\\package", fixture->Root)) ||
        FAILED(StringCbPrintfW(fixture->SourceDir, sizeof(fixture->SourceDir), L"%ls\\msitest", fixture->PackageDir)) ||
        FAILED(StringCbPrintfW(fixture->SourceFile, sizeof(fixture->SourceFile), L"%ls\\%ls", fixture->SourceDir, fixture->FileName)) ||
        FAILED(StringCbPrintfW(fixture->Package, sizeof(fixture->Package), L"%ls\\repair.msi", fixture->PackageDir)) ||
        FAILED(StringCbPrintfW(fixture->Missing, sizeof(fixture->Missing), L"%ls\\missing.msi", fixture->PackageDir)) ||
        FAILED(StringCbPrintfW(fixture->TargetDir, sizeof(fixture->TargetDir), L"%ls\\installed", fixture->Root)) ||
        FAILED(StringCbPrintfW(fixture->TargetFile, sizeof(fixture->TargetFile), L"%ls\\%ls", fixture->TargetDir, fixture->FileName)))
        return FALSE;
    fixture->RootMade = CreateDirectoryW(fixture->Root, NULL);
    fixture->PackageDirMade = fixture->RootMade && CreateDirectoryW(fixture->PackageDir, NULL);
    fixture->SourceDirMade = fixture->PackageDirMade && CreateDirectoryW(fixture->SourceDir, NULL);
    if (!fixture->SourceDirMade)
        return FALSE;
    fixture->SourceFileMade = binary ? write_versioned_file(fixture->SourceFile, 2, FALSE)
                                     : write_new_file(fixture->SourceFile, Contents);
    if (!fixture->SourceFileMade || file_exists(fixture->Package) ||
        !GetFileAttributesExW(fixture->SourceFile, GetFileExInfoStandard, &data))
        return FALSE;
    fixture->FileSize = data.nFileSizeLow;
    if (!fixture->FileSize || data.nFileSizeHigh)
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

/* restored_by lists the modes that put the contents back */
static void test_reinstall_modes(const FIXTURE *fixture, PCSTR replacement, BOOL modified, PCSTR restored_by)
{
    WCHAR arguments[2 * MAX_PATH];
    DWORD code;
    UINT i;

    for (i = 0; Modes[i]; i++)
    {
        WIN32_FILE_ATTRIBUTE_DATA data;
        LONG order;
        BOOL valid;
        BOOL written = overwrite_file(fixture->TargetFile, replacement, modified);

        ok(written, "Cannot change %ls: %lu\n", fixture->TargetFile, GetLastError());
        if (!written)
            return;
        if (!GetFileAttributesExW(fixture->TargetFile, GetFileExInfoStandard, &data))
        {
            ok(0, "Cannot read file times before /f%c: %lu\n", Modes[i], GetLastError());
            return;
        }
        order = CompareFileTime(&data.ftLastWriteTime, &data.ftCreationTime);
        valid = modified ? order > 0 : order == 0;
        ok(valid,
           "Before /f%c, modified %d: created %08lx%08lx, written %08lx%08lx\n", Modes[i], modified,
           data.ftCreationTime.dwHighDateTime, data.ftCreationTime.dwLowDateTime,
           data.ftLastWriteTime.dwHighDateTime, data.ftLastWriteTime.dwLowDateTime);
        if (!valid)
            return;
        StringCbPrintfW(arguments, sizeof(arguments), L"/qn /f%hc \"%ls\"", Modes[i], fixture->Package);
        code = run_msiexec(arguments);
        ok(code == ERROR_SUCCESS, "msiexec /f%c, version '%ls', modified %d, size %u: expected 0, got %lu\n", Modes[i],
           fixture->Version, modified, (UINT)strlen(replacement), code);
        if (strchr(restored_by, Modes[i]))
        {
            ok(file_has_contents(fixture->TargetFile, Contents),
               "msiexec /f%c, version '%ls', modified %d, size %u: the changed contents stayed\n", Modes[i], fixture->Version,
               modified, (UINT)strlen(replacement));
        }
        else
        {
            ok(file_has_contents(fixture->TargetFile, replacement),
               "msiexec /f%c, version '%ls', modified %d, size %u: the changed contents were replaced\n", Modes[i],
               fixture->Version, modified, (UINT)strlen(replacement));
        }
    }
}

static void test_versioned_row(void)
{
    FIXTURE fixture;

    if (!setup_fixture(&fixture, L"1.0.0.0", NULL, InTemp))
    {
        skip("Cannot create the versioned test package\n");
        cleanup_fixture(&fixture);
        return;
    }

    test_msiexec(L"/qn /i \"%ls\"", fixture.Package, ERROR_SUCCESS);
    ok(file_has_contents(fixture.TargetFile, Contents), "%ls was not installed with its contents\n", fixture.TargetFile);
    if (file_exists(fixture.TargetFile))
    {
        test_reinstall_modes(&fixture, Modified, TRUE, "oeda");
        test_reinstall_modes(&fixture, Modified, FALSE, "oeda");
    }
    test_msiexec(L"/qn /x %ls", fixture.Product, ERROR_SUCCESS);
    ok(!file_exists(fixture.TargetFile), "%ls is still there after the uninstall\n", fixture.TargetFile);
    cleanup_fixture(&fixture);
}

static BOOL read_versioned_file(PCWSTR path, PCWSTR expected, MSIFILEHASHINFO *hash)
{
    WCHAR version[32];
    DWORD length = ARRAYSIZE(version);
    UINT result;

    hash->dwFileHashInfoSize = sizeof(*hash);
    result = MsiGetFileVersionW(path, version, &length, NULL, NULL);

    if (result != ERROR_SUCCESS)
    {
        trace("MsiGetFileVersionW(%ls) returned %u, expected version %ls\n", path, result, expected);
        return FALSE;
    }
    return !lstrcmpW(version, expected) && MsiGetFileHashW(path, 0, hash) == ERROR_SUCCESS;
}

static void test_file_versions(PCWSTR name, FIXTURE_LOCATION location, PCSTR modes, BOOL older_only)
{
    static const struct
    {
        WORD Major;
        PCWSTR Version;
        PCSTR RestoredBy;
    } cases[] =
    {
        { 1, L"1.0.0.0", "oeda" },
        { 2, L"2.0.0.0", "ea" },
        { 3, L"3.0.0.0", "da" }
    };
    FIXTURE fixture;
    MSIFILEHASHINFO source, disk, result;
    WCHAR arguments[2 * MAX_PATH];
    UINT i, j;
    BOOL replace;
    DWORD code;

    if (!setup_fixture(&fixture, L"2.0.0.0", name, location) ||
        !read_versioned_file(fixture.SourceFile, fixture.Version, &source))
    {
        ok(0, "Cannot create a package with a readable file version in %ls\n", fixture.Root);
        cleanup_fixture(&fixture);
        return;
    }
    test_msiexec(L"/qn /i \"%ls\"", fixture.Package, ERROR_SUCCESS);
    if (!read_versioned_file(fixture.TargetFile, fixture.Version, &result) ||
        memcmp(&source, &result, sizeof(source)) != 0)
    {
        ok(0, "The installed versioned file does not match the source\n");
        goto uninstall;
    }

    for (i = 0; i < ARRAYSIZE(cases); ++i)
    {
        for (j = 0; modes[j]; ++j)
        {
            if (!write_versioned_file(fixture.TargetFile, cases[i].Major, TRUE) ||
                !read_versioned_file(fixture.TargetFile, cases[i].Version, &disk) ||
                !memcmp(&source, &disk, sizeof(source)))
            {
                ok(0, "Cannot prepare distinct disk version %ls\n", cases[i].Version);
                goto uninstall;
            }
            StringCbPrintfW(arguments, sizeof(arguments), L"/qn /f%hc \"%ls\"", modes[j], fixture.Package);
            code = run_msiexec(arguments);
            ok(code == ERROR_SUCCESS, "msiexec /f%c, disk version %ls returned %lu\n", modes[j], cases[i].Version, code);
            replace = strchr(cases[i].RestoredBy, modes[j]) != NULL;
            if (older_only && cases[i].Major >= 2)
                replace = FALSE;
            ok(read_versioned_file(fixture.TargetFile, replace ? fixture.Version : cases[i].Version, &result) &&
               !memcmp(&result, replace ? &source : &disk, sizeof(result)),
               "msiexec /f%c should %s %ls version %ls in location %d\n",
               modes[j], replace ? "replace" : "keep", name, cases[i].Version, location);
        }
    }

uninstall:
    test_msiexec(L"/qn /x %ls", fixture.Product, ERROR_SUCCESS);
    ok(!file_exists(fixture.TargetFile), "%ls is still there after the uninstall\n", fixture.TargetFile);
    cleanup_fixture(&fixture);
}

START_TEST(repair_versions)
{
    MsiSetInternalUI(INSTALLUILEVEL_NONE, NULL);
    test_file_versions(L"repair.txt", InTemp, Modes, FALSE);
}

static BOOL is_native_arm64(void)
{
    SYSTEM_INFO info;

    GetNativeSystemInfo(&info);
    return info.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_ARM64;
}

/* Build 26100 matches a sibling even without a trailing separator. */
START_TEST(repair_redist_prefix)
{
    MsiSetInternalUI(INSTALLUILEVEL_NONE, NULL);
    test_file_versions(L"vcruntime140.dll", BesideWindows, "a", is_native_arm64());
}

START_TEST(repair_redist_paths)
{
    MsiSetInternalUI(INSTALLUILEVEL_NONE, NULL);
    test_file_versions(L"vcruntime140.dll", OnSystemDrive, "a", FALSE);
    test_file_versions(L"ordinary.dll", InWindows, "a", FALSE);
}

START_TEST(repair_redist)
{
    MsiSetInternalUI(INSTALLUILEVEL_NONE, NULL);
    test_file_versions(L"vcruntime140.dll", InWindows, Modes, is_native_arm64());
}

START_TEST(repair)
{
    FIXTURE fixture;
    BOOL ready;

    MsiSetInternalUI(INSTALLUILEVEL_NONE, NULL);
    ready = setup_fixture(&fixture, L"", NULL, InTemp);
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
        test_reinstall_modes(&fixture, Modified, TRUE, "da");
        test_reinstall_modes(&fixture, Modified, FALSE, "oeda");
        test_reinstall_modes(&fixture, "different size", TRUE, "da");
        test_reinstall_modes(&fixture, "different size", FALSE, "oeda");
    }

    test_msiexec(L"/qn /x %ls", fixture.Product, ERROR_SUCCESS);
    ok_int(MsiQueryProductStateW(fixture.Product), INSTALLSTATE_UNKNOWN);
    ok(!file_exists(fixture.TargetFile), "%ls is still there after the uninstall\n", fixture.TargetFile);

    cleanup_fixture(&fixture);

    test_versioned_row();
}
