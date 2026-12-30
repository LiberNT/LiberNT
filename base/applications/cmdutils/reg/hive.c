/*
 * PROJECT:     LiberNT registry console tool
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Load and unload registry hives
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "reg.h"

static void output_system_error(LONG rc)
{
    WCHAR *message;

    if (!FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                        NULL, rc, 0, (WCHAR *)&message, 0, NULL))
    {
        output_message(STRING_ACCESS_DENIED);
        return;
    }

    output_string(L"reg: %1", message);
    LocalFree(message);
}

static LONG enable_hive_privileges(void)
{
    static const WCHAR *const names[] = { L"SeBackupPrivilege", L"SeRestorePrivilege" };
    TOKEN_PRIVILEGES privileges;
    HANDLE token;
    LONG rc = ERROR_SUCCESS;
    unsigned int i;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES, &token))
        return GetLastError();

    privileges.PrivilegeCount = 1;
    privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;

    for (i = 0; i < ARRAY_SIZE(names) && rc == ERROR_SUCCESS; i++)
    {
        if (!LookupPrivilegeValueW(NULL, names[i], &privileges.Privileges[0].Luid))
        {
            rc = GetLastError();
            break;
        }

        AdjustTokenPrivileges(token, FALSE, &privileges, 0, NULL, NULL);
        rc = GetLastError();
    }

    CloseHandle(token);
    return rc;
}

static int invalid_syntax(WCHAR *operation)
{
    output_message(STRING_INVALID_SYNTAX);
    output_message(STRING_FUNC_HELP, wcsupr(operation));
    return 1;
}

static int run_hive(WCHAR *operation, WCHAR *key, const WCHAR *file)
{
    HKEY root;
    WCHAR *path;
    LONG rc;

    if (!parse_registry_key(key, &root, &path))
        return 1;

    if (!path)
        return invalid_syntax(operation);

    if (root != HKEY_LOCAL_MACHINE && root != HKEY_USERS)
    {
        output_message(STRING_HIVE_ROOT);
        return 1;
    }

    rc = enable_hive_privileges();
    if (rc == ERROR_SUCCESS)
        rc = file ? RegLoadKeyW(root, path, file) : RegUnLoadKeyW(root, path);

    if (rc != ERROR_SUCCESS)
    {
        output_system_error(rc);
        return 1;
    }

    output_message(STRING_SUCCESS);
    return 0;
}

int reg_load(int argc, WCHAR *argvW[])
{
    if (argc != 4)
        return invalid_syntax(argvW[1]);

    return run_hive(argvW[1], argvW[2], argvW[3]);
}

int reg_unload(int argc, WCHAR *argvW[])
{
    if (argc != 3)
        return invalid_syntax(argvW[1]);

    return run_hive(argvW[1], argvW[2], NULL);
}
