/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test reg load and reg unload
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "reg_test.h"

#define HIVE_KEY "reg_hive_test"
#define HIVE_OTHER "reg_hive_other"
#define HIVE_FILE "reg hive.hiv"

static BOOL
set_privilege(const char *name, BOOL enable)
{
    TOKEN_PRIVILEGES privileges;
    HANDLE token;
    BOOL ret;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES, &token))
        return FALSE;
    privileges.PrivilegeCount = 1;
    privileges.Privileges[0].Attributes = enable ? SE_PRIVILEGE_ENABLED : 0;
    ret = LookupPrivilegeValueA(NULL, name, &privileges.Privileges[0].Luid) &&
          AdjustTokenPrivileges(token, FALSE, &privileges, 0, NULL, NULL) &&
          GetLastError() == ERROR_SUCCESS;
    CloseHandle(token);
    return ret;
}

static void
delete_hive_files(const char *name)
{
    static const char *const suffixes[] = { "", ".LOG", ".LOG1", ".LOG2" };
    char path[MAX_PATH];
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(suffixes); i++)
    {
        sprintf(path, "%s%s", name, suffixes[i]);
        SetFileAttributesA(path, FILE_ATTRIBUTE_NORMAL);
        DeleteFileA(path);
    }
}

static BOOL
make_hive(void)
{
    const DWORD value = 0x12345678;
    HKEY hkey, subkey;
    LONG rc;

    delete_hive_files(HIVE_FILE);
    add_key(HKEY_CURRENT_USER, KEY_BASE, 0, &hkey);
    add_key(hkey, "Subkey", 0, &subkey);
    add_value(subkey, "Value", REG_DWORD, &value, sizeof(value));
    close_key(subkey);
    rc = RegSaveKeyA(hkey, HIVE_FILE, NULL);
    ok(rc == ERROR_SUCCESS, "RegSaveKey failed: %ld\n", rc);
    close_key(hkey);
    delete_tree(HKEY_CURRENT_USER, KEY_BASE, 0);
    return rc == ERROR_SUCCESS;
}

#define check_reg(c, e) check_reg_(__FILE__, __LINE__, c, e)
static void
check_reg_(const char *file, unsigned int line, const char *command, DWORD expected)
{
    DWORD code = 0xdeadbeef;

    lok(run_reg_exe_(file, line, command, &code), "%s did not run\n", command);
    lok(code == expected, "%s: exit code %lu, expected %lu\n", command, code, expected);
}

static void
check_loaded(HKEY root, const char *name)
{
    const DWORD value = 0x12345678;
    char path[64];
    HKEY hkey;

    sprintf(path, "%s\\Subkey", name);
    open_key(root, path, KEY_READ, &hkey);
    if (!hkey)
        return;
    verify_reg(hkey, "Value", REG_DWORD, &value, sizeof(value), 0);
    close_key(hkey);
}

static void
test_load(void)
{
    HKEY hkey;

    check_reg("reg load HKLM\\" HIVE_KEY " \"" HIVE_FILE "\"", REG_EXIT_SUCCESS);
    check_loaded(HKEY_LOCAL_MACHINE, HIVE_KEY);
    check_reg("reg load HKLM\\" HIVE_KEY " \"" HIVE_FILE "\"", REG_EXIT_SUCCESS);
    check_reg("reg load HKLM\\" HIVE_OTHER " \"" HIVE_FILE "\"", REG_EXIT_FAILURE);
    verify_key_nonexist(HKEY_LOCAL_MACHINE, HIVE_OTHER, 0);

    open_key(HKEY_LOCAL_MACHINE, HIVE_KEY "\\Subkey", KEY_READ, &hkey);
    check_reg("reg unload HKLM\\" HIVE_KEY, REG_EXIT_FAILURE);
    close_key(hkey);
    check_loaded(HKEY_LOCAL_MACHINE, HIVE_KEY);
    check_reg("reg unload HKLM\\" HIVE_KEY "\\Subkey", REG_EXIT_FAILURE);
    check_loaded(HKEY_LOCAL_MACHINE, HIVE_KEY);
    check_reg("reg unload HKLM\\" HIVE_KEY, REG_EXIT_SUCCESS);
    verify_key_nonexist(HKEY_LOCAL_MACHINE, HIVE_KEY, 0);
    check_reg("reg unload HKLM\\" HIVE_KEY, REG_EXIT_FAILURE);

    check_reg("reg LOAD HKEY_USERS\\" HIVE_KEY " \"" HIVE_FILE "\"", REG_EXIT_SUCCESS);
    check_loaded(HKEY_USERS, HIVE_KEY);
    check_reg("reg UNLOAD HKU\\" HIVE_KEY, REG_EXIT_SUCCESS);
    verify_key_nonexist(HKEY_USERS, HIVE_KEY, 0);

    check_reg("reg load HKLM\\" HIVE_KEY "\\ \"" HIVE_FILE "\"", REG_EXIT_SUCCESS);
    check_loaded(HKEY_LOCAL_MACHINE, HIVE_KEY);
    check_reg("reg unload HKLM\\" HIVE_KEY "\\", REG_EXIT_SUCCESS);
    verify_key_nonexist(HKEY_LOCAL_MACHINE, HIVE_KEY, 0);

    check_reg("reg load HKLM\\" HIVE_KEY " reg_missing.hiv", REG_EXIT_SUCCESS);
    verify_key(HKEY_LOCAL_MACHINE, HIVE_KEY, 0);
    check_reg("reg unload HKLM\\" HIVE_KEY, REG_EXIT_SUCCESS);
    ok(GetFileAttributesA("reg_missing.hiv") != INVALID_FILE_ATTRIBUTES, "No hive was created\n");
    delete_hive_files("reg_missing.hiv");
}

static void
test_refused(void)
{
    static const char text[] = "This is not a hive.";
    HANDLE file;
    DWORD written;

    check_reg("reg load HKCU\\" HIVE_KEY " \"" HIVE_FILE "\"", REG_EXIT_FAILURE);
    verify_key_nonexist(HKEY_CURRENT_USER, HIVE_KEY, 0);
    check_reg("reg load HKCR\\" HIVE_KEY " \"" HIVE_FILE "\"", REG_EXIT_FAILURE);
    verify_key_nonexist(HKEY_CLASSES_ROOT, HIVE_KEY, 0);
    check_reg("reg load HKCC\\" HIVE_KEY " \"" HIVE_FILE "\"", REG_EXIT_FAILURE);
    verify_key_nonexist(HKEY_CURRENT_CONFIG, HIVE_KEY, 0);
    check_reg("reg load HKLM\\Software\\" HIVE_KEY " \"" HIVE_FILE "\"", REG_EXIT_FAILURE);
    verify_key_nonexist(HKEY_LOCAL_MACHINE, "Software\\" HIVE_KEY, 0);
    check_reg("reg load HKLM \"" HIVE_FILE "\"", REG_EXIT_FAILURE);
    check_reg("reg load HKLM\\ \"" HIVE_FILE "\"", REG_EXIT_FAILURE);
    check_reg("reg load " HIVE_KEY " \"" HIVE_FILE "\"", REG_EXIT_FAILURE);
    check_reg("reg load HKLM\\Software \"" HIVE_FILE "\"", REG_EXIT_FAILURE);

    file = CreateFileA("reg_text.hiv", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(file != INVALID_HANDLE_VALUE, "CreateFile failed: %lu\n", GetLastError());
    WriteFile(file, text, sizeof(text), &written, NULL);
    CloseHandle(file);
    check_reg("reg load HKLM\\" HIVE_KEY " reg_text.hiv", REG_EXIT_FAILURE);
    verify_key_nonexist(HKEY_LOCAL_MACHINE, HIVE_KEY, 0);
    delete_hive_files("reg_text.hiv");

    check_reg("reg unload HKCU\\Software", REG_EXIT_FAILURE);
    check_reg("reg unload HKLM", REG_EXIT_FAILURE);
    check_reg("reg unload HKLM\\", REG_EXIT_FAILURE);
    check_reg("reg unload " HIVE_KEY, REG_EXIT_FAILURE);
}

static void
test_syntax(void)
{
    check_reg("reg load", REG_EXIT_FAILURE);
    check_reg("reg unload", REG_EXIT_FAILURE);
    check_reg("reg load /?", REG_EXIT_SUCCESS);
    check_reg("reg unload /?", REG_EXIT_SUCCESS);
    check_reg("reg load /? /?", REG_EXIT_FAILURE);
    check_reg("reg load HKLM\\" HIVE_KEY, REG_EXIT_FAILURE);
    check_reg("reg load HKLM\\" HIVE_KEY " \"" HIVE_FILE "\" extra", REG_EXIT_FAILURE);
    check_reg("reg load HKLM\\" HIVE_KEY " \"" HIVE_FILE "\" /f", REG_EXIT_FAILURE);
    check_reg("reg load HKLM\\" HIVE_KEY " \"" HIVE_FILE "\" /reg:32", REG_EXIT_FAILURE);
    check_reg("reg load HKLM\\" HIVE_KEY " \"" HIVE_FILE "\" /reg:64", REG_EXIT_FAILURE);
    verify_key_nonexist(HKEY_LOCAL_MACHINE, HIVE_KEY, 0);

    check_reg("reg load HKLM\\" HIVE_KEY " \"" HIVE_FILE "\"", REG_EXIT_SUCCESS);
    check_reg("reg unload HKLM\\" HIVE_KEY " extra", REG_EXIT_FAILURE);
    check_reg("reg unload HKLM\\" HIVE_KEY " /f", REG_EXIT_FAILURE);
    check_reg("reg unload HKLM\\" HIVE_KEY " /reg:64", REG_EXIT_FAILURE);
    check_loaded(HKEY_LOCAL_MACHINE, HIVE_KEY);
    check_reg("reg unload HKLM\\" HIVE_KEY, REG_EXIT_SUCCESS);
    verify_key_nonexist(HKEY_LOCAL_MACHINE, HIVE_KEY, 0);
}

START_TEST(hive)
{
    char old_dir[MAX_PATH], temp[MAX_PATH];
    DWORD length;

    if (!set_privilege("SeBackupPrivilege", TRUE) || !set_privilege("SeRestorePrivilege", TRUE))
    {
        skip("No backup and restore privileges\n");
        return;
    }
    length = GetCurrentDirectoryA(ARRAY_SIZE(old_dir), old_dir);
    ok(length && length < ARRAY_SIZE(old_dir), "No current directory: %lu\n", length);
    length = GetTempPathA(ARRAY_SIZE(temp), temp);
    ok(length && length < ARRAY_SIZE(temp), "No temporary directory: %lu\n", length);
    if (!length || length >= ARRAY_SIZE(temp) || !SetCurrentDirectoryA(temp))
        return;

    if (make_hive())
    {
        /* reg has to enable the privileges itself */
        ok(set_privilege("SeBackupPrivilege", FALSE), "Backup privilege stays: %lu\n", GetLastError());
        ok(set_privilege("SeRestorePrivilege", FALSE), "Restore privilege stays: %lu\n", GetLastError());
        test_load();
        test_refused();
        test_syntax();
    }
    delete_hive_files(HIVE_FILE);
    SetCurrentDirectoryA(old_dir);
}
