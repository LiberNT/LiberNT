/*
 * PROJECT:     ReactOS Registry Tool (reg.exe)
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The load and unload commands
 * COPYRIGHT:   Copyright 2026 Mahmoud Ahmed <petv11@hotmail.com>
 */

#include "reg.h"

/* NtLoadKey checks for restore and backup, and Windows enables them inside RegLoadKey */
static void enable_hive_privileges(void)
{
    static const WCHAR *names[] = { SE_RESTORE_NAME, SE_BACKUP_NAME };
    TOKEN_PRIVILEGES privileges;
    LUID luid;
    HANDLE token;
    int i;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token))
        return;

    for (i = 0; i < sizeof(names) / sizeof(names[0]); i++)
    {
        if (!LookupPrivilegeValueW(NULL, names[i], &luid))
            continue;

        privileges.PrivilegeCount = 1;
        privileges.Privileges[0].Luid = luid;
        privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
        AdjustTokenPrivileges(token, FALSE, &privileges, 0, NULL, NULL);
    }

    CloseHandle(token);
}

static void output_system_error(LONG rc)
{
    WCHAR *message = NULL;

    if (FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                       NULL, rc, 0, (WCHAR *)&message, 0, NULL) && message)
    {
        output_string(L"%s", message);
        LocalFree(message);
    }
}

static BOOL get_hive_key(const WCHAR *key, HKEY *root, WCHAR **path)
{
    if (!parse_registry_key(key, root, path))
        return FALSE;

    if ((*root != HKEY_LOCAL_MACHINE && *root != HKEY_USERS) || !*path || !**path)
    {
        output_message(STRING_INVALID_SYSTEM_KEY);
        return FALSE;
    }

    return TRUE;
}

int reg_load(int argc, WCHAR *argvW[])
{
    HKEY root;
    WCHAR *path;
    LONG rc;

    if (argc != 4)
        goto invalid;

    if (!get_hive_key(argvW[2], &root, &path))
        return 1;

    enable_hive_privileges();

    rc = RegLoadKeyW(root, path, argvW[3]);
    if (rc != ERROR_SUCCESS)
    {
        output_message(STRING_LOAD_FAILED, argvW[2]);
        output_system_error(rc);
        return 1;
    }

    output_message(STRING_SUCCESS);
    return 0;

invalid:
    output_message(STRING_INVALID_SYNTAX);
    output_message(STRING_FUNC_HELP, wcsupr(argvW[1]));
    return 1;
}

int reg_unload(int argc, WCHAR *argvW[])
{
    HKEY root;
    WCHAR *path;
    LONG rc;

    if (argc != 3)
        goto invalid;

    if (!get_hive_key(argvW[2], &root, &path))
        return 1;

    enable_hive_privileges();

    rc = RegUnLoadKeyW(root, path);
    if (rc != ERROR_SUCCESS)
    {
        output_message(STRING_UNLOAD_FAILED, argvW[2]);
        output_system_error(rc);
        return 1;
    }

    output_message(STRING_SUCCESS);
    return 0;

invalid:
    output_message(STRING_INVALID_SYNTAX);
    output_message(STRING_FUNC_HELP, wcsupr(argvW[1]));
    return 1;
}
