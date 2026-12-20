/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Return values reported at the end of actions and installs
 * COPYRIGHT:   Copyright 2026 Ostap Brehin <hello@astroshippers.com>
 */

#include <apitest.h>
#include <windows.h>
#include <msi.h>
#include <msidefs.h>
#include <msiquery.h>
#include <strsafe.h>

static const PCWSTR Base[] =
{
    L"CREATE TABLE `Property` (`Property` CHAR(72) NOT NULL, `Value` CHAR(0) NOT NULL PRIMARY KEY `Property`)",
    L"CREATE TABLE `InstallExecuteSequence` (`Action` CHAR(72) NOT NULL, `Condition` CHAR(255), `Sequence` SHORT PRIMARY KEY `Action`)",
    L"CREATE TABLE `CustomAction` (`Action` CHAR(72) NOT NULL, `Type` SHORT NOT NULL, `Source` CHAR(72), `Target` CHAR(255) PRIMARY KEY `Action`)",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductName', 'msi_apitest installend')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductVersion', '1.0.0')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductLanguage', '1033')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('Manufacturer', 'LiberNT')",
    NULL
};

static const PCWSTR Plain[] =
{
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('CostInitialize', 100)",
    NULL
};

static const PCWSTR Fail[] =
{
    L"INSERT INTO `CustomAction` (`Action`, `Type`, `Source`, `Target`) VALUES ('Fail', 19, '', 'msi_apitest installend')",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('CostInitialize', 100)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('Fail', 200)",
    NULL
};

static const PCWSTR Cancel[] =
{
    L"INSERT INTO `CustomAction` (`Action`, `Type`, `Source`, `Target`) VALUES ('SetIt', 51, 'MYPROP', '1')",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('CostInitialize', 100)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('SetIt', 200)",
    NULL
};

static const PCWSTR Force[] =
{
    L"CREATE TABLE `Directory` (`Directory` CHAR(72) NOT NULL, `Directory_Parent` CHAR(72), `DefaultDir` CHAR(255) NOT NULL LOCALIZABLE PRIMARY KEY `Directory`)",
    L"INSERT INTO `Directory` (`Directory`, `Directory_Parent`, `DefaultDir`) VALUES ('TARGETDIR', '', 'SourceDir')",
    L"CREATE TABLE `Feature` (`Feature` CHAR(38) NOT NULL, `Feature_Parent` CHAR(38), `Title` CHAR(64), `Description` CHAR(255), `Display` SHORT, `Level` SHORT NOT NULL, `Directory_` CHAR(72), `Attributes` SHORT NOT NULL PRIMARY KEY `Feature`)",
    L"INSERT INTO `Feature` (`Feature`, `Feature_Parent`, `Title`, `Description`, `Display`, `Level`, `Directory_`, `Attributes`) VALUES ('f', '', '', '', 0, 1, '', 0)",
    L"CREATE TABLE `Component` (`Component` CHAR(72) NOT NULL, `ComponentId` CHAR(38), `Directory_` CHAR(72) NOT NULL, `Attributes` SHORT NOT NULL, `Condition` CHAR(255), `KeyPath` CHAR(72) PRIMARY KEY `Component`)",
    L"INSERT INTO `Component` (`Component`, `ComponentId`, `Directory_`, `Attributes`, `Condition`, `KeyPath`) VALUES ('c', '', 'TARGETDIR', 0, '', '')",
    L"CREATE TABLE `FeatureComponents` (`Feature_` CHAR(38) NOT NULL, `Component_` CHAR(72) NOT NULL PRIMARY KEY `Feature_`, `Component_`)",
    L"INSERT INTO `FeatureComponents` (`Feature_`, `Component_`) VALUES ('f', 'c')",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('CostInitialize', 100)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('FileCost', 200)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('CostFinalize', 300)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('InstallInitialize', 400)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Condition`, `Sequence`) VALUES ('ForceReboot', 'NOT AFTERREBOOT', 500)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('InstallFinalize', 600)",
    NULL
};

static PCWSTR WatchedAction;
static PCWSTR CancelledAction;
static UINT InstallEnds;
static INT InstallEndValue;
static INT InstallEndedValue;
static INT ActionEndedValue;

static BOOL run_queries(MSIHANDLE db, const PCWSTR *queries)
{
    MSIHANDLE view;
    UINT r;

    for (; *queries; queries++)
    {
        r = MsiDatabaseOpenViewW(db, *queries, &view);
        if (r != ERROR_SUCCESS)
            return FALSE;
        r = MsiViewExecute(view, 0);
        MsiViewClose(view);
        MsiCloseHandle(view);
        if (r != ERROR_SUCCESS)
            return FALSE;
    }
    return TRUE;
}

static BOOL create_package(PCWSTR path, const PCWSTR *sequence, PCWSTR product)
{
    WCHAR query[128];
    PCWSTR queries[] = { query, NULL };
    MSIHANDLE db, summary;
    BOOL res;

    StringCbPrintfW(query, sizeof(query),
                    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductCode', '%ls')", product);
    DeleteFileW(path);
    if (MsiOpenDatabaseW(path, (LPCWSTR)MSIDBOPEN_CREATE, &db) != ERROR_SUCCESS)
        return FALSE;
    res = run_queries(db, Base) && run_queries(db, queries) && run_queries(db, sequence);

    if (res && MsiGetSummaryInformationW(db, NULL, 5, &summary) == ERROR_SUCCESS)
    {
        res = MsiSummaryInfoSetPropertyW(summary, PID_TEMPLATE, VT_LPSTR, 0, NULL, L"Intel;1033") == ERROR_SUCCESS &&
              MsiSummaryInfoSetPropertyW(summary, PID_REVNUMBER, VT_LPSTR, 0, NULL,
                                         L"{3B8E2F61-74C9-4A0D-8E15-9C6D2A7F4E03}") == ERROR_SUCCESS &&
              MsiSummaryInfoSetPropertyW(summary, PID_PAGECOUNT, VT_I4, 200, NULL, NULL) == ERROR_SUCCESS &&
              MsiSummaryInfoSetPropertyW(summary, PID_WORDCOUNT, VT_I4, 2, NULL, NULL) == ERROR_SUCCESS &&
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

static BOOL record_names(MSIHANDLE record, PCWSTR action)
{
    WCHAR name[72];
    DWORD size = ARRAYSIZE(name);

    if (!action || MsiRecordGetStringW(record, 1, name, &size) != ERROR_SUCCESS)
        return FALSE;
    return !wcscmp(name, action);
}

static INT CALLBACK ui_handler(LPVOID context, UINT type, MSIHANDLE record)
{
    INT value;

    switch (type & 0xff000000)
    {
    case INSTALLMESSAGE_INSTALLEND:
        InstallEnds++;
        InstallEndValue = MsiRecordGetInteger(record, 3);
        return 0;
    case INSTALLMESSAGE_ACTIONSTART:
        return record_names(record, CancelledAction) ? IDCANCEL : 0;
    case INSTALLMESSAGE_INFO:
        if (MsiRecordGetFieldCount(record) != 2 || MsiRecordIsNull(record, 2))
            return 0;
        value = MsiRecordGetInteger(record, 2);
        if (record_names(record, L"INSTALL"))
            InstallEndedValue = value;
        else if (record_names(record, WatchedAction))
            ActionEndedValue = value;
        return 0;
    default:
        return (type & 0xf) == MB_YESNO ? IDNO : 0;
    }
}

/* Removes the RunOnce entries a suspended install of the test package leaves. */
static void remove_run_once(PCWSTR package, PCWSTR product)
{
    WCHAR name[64], data[512];
    DWORD name_size, data_size, index = 0, type;
    HKEY entries, run_once;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"Software\\Microsoft\\Windows\\CurrentVersion\\Installer\\RunOnceEntries",
                      0, KEY_ALL_ACCESS, &entries) != ERROR_SUCCESS)
        return;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"Software\\Microsoft\\Windows\\CurrentVersion\\RunOnce",
                      0, KEY_ALL_ACCESS, &run_once) != ERROR_SUCCESS)
        run_once = NULL;
    for (;;)
    {
        name_size = ARRAYSIZE(name);
        data_size = sizeof(data) - sizeof(WCHAR);
        ZeroMemory(data, sizeof(data));
        if (RegEnumValueW(entries, index, name, &name_size, NULL, &type, (BYTE *)data, &data_size) != ERROR_SUCCESS)
            break;
        if (type == REG_SZ && (wcsstr(data, package) || wcsstr(data, product)))
        {
            if (run_once)
                RegDeleteValueW(run_once, name);
            if (RegDeleteValueW(entries, name) == ERROR_SUCCESS)
                continue;
        }
        index++;
    }
    if (run_once)
        RegCloseKey(run_once);
    RegCloseKey(entries);
}

static void test_install(PCWSTR package, PCWSTR product, PCWSTR properties, PCWSTR action, PCWSTR cancelled,
                         UINT expected, INT value, INT action_value)
{
    UINT r;

    WatchedAction = action;
    CancelledAction = cancelled;
    InstallEnds = 0;
    InstallEndValue = -1;
    InstallEndedValue = -1;
    ActionEndedValue = -1;
    r = MsiInstallProductW(package, properties);
    remove_run_once(package, product);
    ok(r == expected, "%ls: expected %u, got %u\n", action, expected, r);
    ok(InstallEnds == 1, "%ls: expected 1 install end, got %u\n", action, InstallEnds);
    ok(InstallEndValue == value, "%ls: expected install end %d, got %d\n", action, value, InstallEndValue);
    ok(InstallEndedValue == value, "%ls: expected INSTALL ended %d, got %d\n", action, value, InstallEndedValue);
    if (action_value >= 0)
        ok(ActionEndedValue == action_value, "%ls: expected action ended %d, got %d\n", action, action_value, ActionEndedValue);
}

START_TEST(installend)
{
    static const PCWSTR Products[] =
    {
        L"{8A4F2C1E-3D5B-4E69-A7C0-1F2E3D4C5B61}",
        L"{8A4F2C1E-3D5B-4E69-A7C0-1F2E3D4C5B62}",
        L"{8A4F2C1E-3D5B-4E69-A7C0-1F2E3D4C5B63}",
        L"{8A4F2C1E-3D5B-4E69-A7C0-1F2E3D4C5B64}",
    };
    static const PCWSTR *Sequences[] = { Plain, Fail, Cancel, Force };
    WCHAR temp[MAX_PATH], packages[ARRAYSIZE(Products)][MAX_PATH];
    BOOL created = TRUE;
    UINT i;

    GetTempPathW(ARRAYSIZE(temp), temp);
    for (i = 0; i < ARRAYSIZE(Products); i++)
    {
        StringCbPrintfW(packages[i], sizeof(packages[i]), L"%lsmsi_installend%u.msi", temp, i);
        created = created && create_package(packages[i], Sequences[i], Products[i]);
    }
    if (!created)
    {
        skip("Cannot create the test packages\n");
        goto cleanup;
    }

    MsiSetInternalUI(INSTALLUILEVEL_NONE, NULL);
    MsiSetExternalUIRecord(ui_handler, INSTALLLOGMODE_INSTALLEND | INSTALLLOGMODE_ACTIONSTART | INSTALLLOGMODE_INFO |
                           INSTALLLOGMODE_USER | INSTALLLOGMODE_ERROR, NULL, NULL);

    test_install(packages[0], Products[0], L"", L"CostInitialize", NULL, ERROR_SUCCESS, 1, 1);
    test_install(packages[1], Products[1], L"", L"Fail", NULL, ERROR_INSTALL_FAILURE, 3, 3);
    test_install(packages[2], Products[2], L"", L"SetIt", L"SetIt", ERROR_INSTALL_USEREXIT, 2, -1);
    test_install(packages[3], Products[3], L"REBOOT=ReallySuppress", L"ForceReboot", NULL, ERROR_INSTALL_SUSPEND, 4, 4);

    MsiSetExternalUIRecord(NULL, 0, NULL, NULL);

cleanup:
    for (i = 0; i < ARRAYSIZE(Products); i++)
        DeleteFileW(packages[i]);
}

static WCHAR *read_log(PCWSTR path)
{
    HANDLE file;
    WCHAR *data = NULL;
    DWORD size, read;
    BOOL result;

    file = CreateFileW(path, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(file != INVALID_HANDLE_VALUE, "Opening %s after close failed with %lu\n", wine_dbgstr_w(path), GetLastError());
    if (file == INVALID_HANDLE_VALUE)
        return NULL;

    size = GetFileSize(file, NULL);
    ok(size >= sizeof(WCHAR) && !(size % sizeof(WCHAR)), "Log size %lu\n", size);
    if (size >= sizeof(WCHAR) && !(size % sizeof(WCHAR)))
    {
        data = calloc(size / sizeof(WCHAR) + 1, sizeof(WCHAR));
        ok(data != NULL, "Cannot allocate log buffer\n");
        if (data)
        {
            result = ReadFile(file, data, size, &read, NULL);
            ok(result && read == size, "Failed to read log\n");
            if (!result || read != size)
            {
                free(data);
                data = NULL;
            }
        }
    }
    CloseHandle(file);
    return data;
}

static void check_log_contents(PCWSTR path, BOOL appended)
{
    WCHAR *data = read_log(path);

    if (data)
    {
        ok(data[0] == 0xfeff, "Expected UTF-16LE log, first character %#x\n", data[0]);
        ok((wcsstr(data, L"previous entry") != NULL) == appended, "Previous entry, append %d\n", appended);
        ok(!wcschr(data + 1, 0xfeff), "Repeated byte order mark\n");
        ok(wcsstr(data, L"msi_apitest log entry") != NULL, "Missing message in %s\n", wine_dbgstr_w(path));
        free(data);
    }
}

static void test_log_mode(PCWSTR package, PCWSTR target, DWORD attributes)
{
    static const WCHAR entry[] = L"\xfeffprevious entry\r\n";
    WCHAR path[MAX_PATH] = {0}, mode[32] = {0};
    MSIHANDLE handle, record;
    DWORD length, written;
    HANDLE file;
    UINT r;

    file = CreateFileW(target, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(file != INVALID_HANDLE_VALUE, "Opening log target failed with %lu\n", GetLastError());
    if (file == INVALID_HANDLE_VALUE)
        return;
    ok(WriteFile(file, entry, sizeof(entry) - sizeof(WCHAR), &written, NULL) &&
       written == sizeof(entry) - sizeof(WCHAR), "Writing log prefix failed\n");
    CloseHandle(file);

    r = MsiEnableLogW(INSTALLLOGMODE_INFO, target, attributes);
    ok(!r, "MsiEnableLogW returned %u\n", r);
    r = MsiOpenPackageW(package, &handle);
    ok(!r, "MsiOpenPackageW returned %u\n", r);
    if (!r)
    {
        length = ARRAYSIZE(path);
        r = MsiGetPropertyW(handle, L"MsiLogFileLocation", path, &length);
        ok(!r && !lstrcmpiW(path, target), "Expected %s, got %s (error %u)\n", wine_dbgstr_w(target), wine_dbgstr_w(path), r);
        ok(GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES, "No log at %s\n", wine_dbgstr_w(path));
        length = ARRAYSIZE(mode);
        r = MsiGetPropertyW(handle, L"MsiLogging", mode, &length);
        ok(!r && !lstrcmpW(mode, L"voicewarmupx"), "MsiLogging returned %u, %s\n", r, wine_dbgstr_w(mode));
        record = MsiCreateRecord(0);
        ok(record != 0, "MsiCreateRecord failed\n");
        if (record)
        {
            MsiRecordSetStringW(record, 0, L"msi_apitest log entry");
            MsiProcessMessage(handle, INSTALLMESSAGE_INFO, record);
            MsiCloseHandle(record);
        }
        MsiCloseHandle(handle);
    }
    r = MsiEnableLogW(0, NULL, 0);
    ok(!r, "Disabling explicit logging returned %u\n", r);
    check_log_contents(target, !!(attributes & INSTALLLOGATTRIBUTES_APPEND));
}

START_TEST(logfile)
{
    static const PCWSTR logging[] =
    {
        L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('MsiLogging', 'voicewarmupx')",
        L"INSERT INTO `CustomAction` (`Action`, `Type`, `Source`, `Target`) VALUES ('MissingLog', 19, '', 'Expected a log path')",
        L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('CostInitialize', 100)",
        L"INSERT INTO `InstallExecuteSequence` (`Action`, `Condition`, `Sequence`) VALUES ('MissingLog', 'NOT MsiLogFileLocation', 200)",
        NULL
    };
    WCHAR temp[MAX_PATH], package[MAX_PATH], target[MAX_PATH], path[MAX_PATH];
    INSTALLUILEVEL previous;
    MSIHANDLE handle;
    DWORD length;
    UINT r;

    length = GetTempPathW(ARRAYSIZE(temp), temp);
    if (!length || length >= ARRAYSIZE(temp) || !GetTempFileNameW(temp, L"pkg", 0, package))
    {
        ok(0, "Failed to create a package path, error %lu\n", GetLastError());
        return;
    }
    previous = MsiSetInternalUI(INSTALLUILEVEL_NONE, NULL);
    if (!create_package(package, logging, L"{CCED6AC2-6D51-44B4-9C4B-101ADB6C85F6}") ||
        !GetTempFileNameW(temp, L"log", 0, target))
    {
        ok(0, "Failed to create logging package or log target\n");
        goto cleanup;
    }

    r = MsiEnableLogW(0, target, 0);
    ok(r == ERROR_INVALID_PARAMETER, "Zero log mode returned %u\n", r);
    if (SUCCEEDED(StringCchPrintfW(path, ARRAYSIZE(path), L"%s\\missing.log", target)))
    {
        r = MsiEnableLogW(INSTALLLOGMODE_INFO, path, 0);
        ok(!r, "Configuring log below a regular file returned %u\n", r);
        r = MsiOpenPackageW(package, &handle);
        ok(r == ERROR_INSTALL_LOG_FAILURE, "Opening package with unusable log returned %u\n", r);
        if (!r)
            MsiCloseHandle(handle);
        MsiEnableLogW(0, NULL, 0);
    }

    test_log_mode(package, target, INSTALLLOGATTRIBUTES_APPEND | INSTALLLOGATTRIBUTES_FLUSHEACHLINE);
    test_log_mode(package, target, 0);
    DeleteFileW(target);

    r = MsiInstallProductW(package, L"REBOOT=ReallySuppress");
    ok(!r, "Package logging did not supply MsiLogFileLocation, install returned %u\n", r);
    ok(GetFileAttributesW(target) == INVALID_FILE_ATTRIBUTES, "Reused disabled log %s\n", wine_dbgstr_w(target));

cleanup:
    DeleteFileW(package);
    MsiSetInternalUI(previous, NULL);
}

static void check_policy_log(PCWSTR package, PCWSTR directory, BOOL disabled)
{
    WIN32_FIND_DATAW found;
    WCHAR path[MAX_PATH], *data;
    HANDLE search;
    MSIHANDLE handle;
    HRESULT hr;
    DWORD length;
    UINT r;

    r = MsiInstallProductW(package, L"REBOOT=ReallySuppress");
    ok(!r, "DisableLoggingFromPackage %d, install returned %u\n", disabled, r);

    hr = StringCchPrintfW(path, ARRAYSIZE(path), L"%s\\MSI*.LOG", directory);
    ok(SUCCEEDED(hr), "Cannot construct log pattern, hr %#lx\n", hr);
    if (FAILED(hr))
        return;
    search = FindFirstFileW(path, &found);
    ok(search != INVALID_HANDLE_VALUE, "No installer log, error %lu\n", GetLastError());
    if (search == INVALID_HANDLE_VALUE)
        return;
    hr = StringCchPrintfW(path, ARRAYSIZE(path), L"%s\\%s", directory, found.cFileName);
    ok(!FindNextFileW(search, &found) && GetLastError() == ERROR_NO_MORE_FILES, "Expected a single installer log\n");
    FindClose(search);
    ok(SUCCEEDED(hr), "Cannot construct log path, hr %#lx\n", hr);
    if (FAILED(hr))
        return;

    data = read_log(path);
    if (data)
    {
        ok(data[0] == 0xfeff, "Expected UTF-16LE log, first character %#x\n", data[0]);
        ok((wcsstr(data, L"CostInitialize") != NULL) == !disabled, "DisableLoggingFromPackage %d, unexpected information logging\n", disabled);
        free(data);
    }
    ok(DeleteFileW(path), "Removing installer log failed, error %lu\n", GetLastError());

    r = MsiOpenPackageW(package, &handle);
    ok(!r, "Opening package under machine policy returned %u\n", r);
    if (!r)
    {
        length = ARRAYSIZE(path);
        r = MsiGetPropertyW(handle, L"MsiLogFileLocation", path, &length);
        MsiCloseHandle(handle);
        ok(!r && length, "MsiLogFileLocation returned %u, length %lu\n", r, length);
        if (!r && length)
        {
            size_t prefix = wcslen(directory);
            BOOL local = !_wcsnicmp(path, directory, prefix) && path[prefix] == L'\\';

            ok(local, "Standalone log outside test directory: %s\n", wine_dbgstr_w(path));
            if (local)
                ok(DeleteFileW(path), "Removing standalone log failed, error %lu\n", GetLastError());
        }
    }
}

START_TEST(logpolicy)
{
    static const PCWSTR logging[] =
    {
        L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('MsiLogging', 'i')",
        L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('CostInitialize', 100)",
        NULL
    };
    static const WCHAR policy[] = L"Software\\Policies\\Microsoft\\Windows\\Installer";
    WCHAR temp[MAX_PATH], package[MAX_PATH], directory[MAX_PATH], old[MAX_PATH];
    DWORD length, disabled = 0, size;
    WCHAR mode[8];
    INSTALLUILEVEL previous;
    LONG err;

    size = sizeof(mode);
    err = RegGetValueW(HKEY_LOCAL_MACHINE, policy, L"Logging", RRF_RT_REG_SZ, NULL, mode, &size);
    if (err || lstrcmpW(mode, L"e"))
    {
        skip("Requires installer Logging policy e, status %ld\n", err);
        return;
    }
    size = sizeof(disabled);
    err = RegGetValueW(HKEY_LOCAL_MACHINE, policy, L"DisableLoggingFromPackage", RRF_RT_REG_DWORD, NULL, &disabled, &size);
    if (err != ERROR_FILE_NOT_FOUND && (err || disabled != 1))
    {
        skip("Requires DisableLoggingFromPackage either absent or set to 1, status %ld\n", err);
        return;
    }
    trace("Logging=e DisableLoggingFromPackage=%lu\n", disabled);
    length = GetTempPathW(ARRAYSIZE(temp), temp);
    if (!length || length >= ARRAYSIZE(temp) || !GetTempFileNameW(temp, L"pkg", 0, package))
    {
        ok(0, "Cannot reserve package name\n");
        return;
    }
    if (!create_package(package, logging, L"{45E1CC17-54FD-4E33-A0A8-C908B25D8565}") ||
        !GetTempFileNameW(temp, L"log", 0, directory) || !DeleteFileW(directory) || !CreateDirectoryW(directory, NULL))
    {
        ok(0, "Cannot create policy logging fixture\n");
        goto cleanup;
    }
    length = GetEnvironmentVariableW(L"TMP", old, ARRAYSIZE(old));
    if (length >= ARRAYSIZE(old) || !SetEnvironmentVariableW(L"TMP", directory))
    {
        ok(0, "Cannot isolate installer logs\n");
        goto remove_dir;
    }
    previous = MsiSetInternalUI(INSTALLUILEVEL_NONE, NULL);
    check_policy_log(package, directory, disabled != 0);
    MsiSetInternalUI(previous, NULL);
    ok(SetEnvironmentVariableW(L"TMP", length ? old : NULL), "Cannot restore TMP, error %lu\n", GetLastError());
remove_dir:
    ok(RemoveDirectoryW(directory), "Removing log directory failed, error %lu\n", GetLastError());
cleanup:
    DeleteFileW(package);
}
