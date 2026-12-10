/*
 * Copyright 2026 LiberNT Contributors
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include "reg.h"

static void enable_privilege(const WCHAR *name)
{
    HANDLE token;
    TOKEN_PRIVILEGES tp;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token))
        return;

    if (LookupPrivilegeValueW(NULL, name, &tp.Privileges[0].Luid))
    {
        tp.PrivilegeCount = 1;
        tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
        AdjustTokenPrivileges(token, FALSE, &tp, 0, NULL, NULL);
    }

    CloseHandle(token);
}

int reg_load(int argc, WCHAR *argvW[])
{
    HKEY root;
    WCHAR *path;
    LONG err;

    if (argc != 4)
    {
        output_message(STRING_INVALID_SYNTAX);
        output_message(STRING_FUNC_HELP, L"LOAD");
        return 1;
    }

    if (!parse_registry_key(argvW[2], &root, &path))
        return 1;

    if ((root != HKEY_LOCAL_MACHINE && root != HKEY_USERS) || !path || !*path)
    {
        output_message(STRING_INVALID_KEY);
        return 1;
    }

    enable_privilege(SE_RESTORE_NAME);
    enable_privilege(SE_BACKUP_NAME);

    err = RegLoadKeyW(root, path, argvW[3]);
    free(path);

    if (err != ERROR_SUCCESS)
    {
        if (err == ERROR_ACCESS_DENIED)
            output_message(STRING_ACCESS_DENIED);
        else if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND)
            output_message(STRING_FILE_NOT_FOUND, argvW[3]);
        else
            output_message(STRING_INVALID_CMDLINE);
        return 1;
    }

    output_message(STRING_SUCCESS);
    return 0;
}

int reg_unload(int argc, WCHAR *argvW[])
{
    HKEY root;
    WCHAR *path;
    LONG err;

    if (argc != 3)
    {
        output_message(STRING_INVALID_SYNTAX);
        output_message(STRING_FUNC_HELP, L"UNLOAD");
        return 1;
    }

    if (!parse_registry_key(argvW[2], &root, &path))
        return 1;

    if ((root != HKEY_LOCAL_MACHINE && root != HKEY_USERS) || !path || !*path)
    {
        output_message(STRING_INVALID_KEY);
        return 1;
    }

    enable_privilege(SE_RESTORE_NAME);

    err = RegUnLoadKeyW(root, path);
    free(path);

    if (err != ERROR_SUCCESS)
    {
        if (err == ERROR_ACCESS_DENIED)
            output_message(STRING_ACCESS_DENIED);
        else
            output_message(STRING_KEY_NONEXIST);
        return 1;
    }

    output_message(STRING_SUCCESS);
    return 0;
}
