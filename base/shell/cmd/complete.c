/*
 * PROJECT:     LiberNT Command Prompt
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Subcommand and registry key tab-completion helpers
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#include <windows.h>
#include <wchar.h>
#include <string.h>
#include "complete.h"

#ifndef ARRAY_SIZE
#define ARRAY_SIZE(x) (sizeof(x) / sizeof((x)[0]))
#endif

#define WCMD_COMPLETE_MAXSTRING 8192

typedef struct _COMMAND_SUBCOMMANDS
{
    const WCHAR *command;
    const WCHAR * const *subcommands;
} COMMAND_SUBCOMMANDS;

static const WCHAR * const reg_subcommands[] = {
    L"add", L"copy", L"delete", L"export", L"import", L"query", NULL
};

static const COMMAND_SUBCOMMANDS command_subcommands[] = {
    { L"reg", reg_subcommands },
};

typedef struct _REG_ROOT_KEY
{
    HKEY key;
    const WCHAR *short_name;
    const WCHAR *long_name;
} REG_ROOT_KEY;

static const REG_ROOT_KEY reg_root_keys[] = {
    { HKEY_LOCAL_MACHINE,  L"HKLM", L"HKEY_LOCAL_MACHINE" },
    { HKEY_CURRENT_USER,   L"HKCU", L"HKEY_CURRENT_USER" },
    { HKEY_CLASSES_ROOT,   L"HKCR", L"HKEY_CLASSES_ROOT" },
    { HKEY_USERS,          L"HKU",  L"HKEY_USERS" },
    { HKEY_CURRENT_CONFIG, L"HKCC", L"HKEY_CURRENT_CONFIG" },
};

static BOOL complete_get_token(const WCHAR *s, int n, const WCHAR **start, WCHAR *out, size_t out_count)
{
    int cur = 0;
    const WCHAR *p = s;

    if (start)
        *start = NULL;
    if (out && out_count)
        out[0] = L'\0';

    while (TRUE) {
        const WCHAR *begin;

        while (*p && wcschr(WCMD_COMPLETE_PATH_DELIMS, *p) != NULL)
            p++;
        if (*p == L'\0')
            return FALSE;

        begin = p;
        if (cur == n && start)
            *start = p;

        while (*p) {
            if (wcschr(WCMD_COMPLETE_PATH_DELIMS, *p) != NULL)
                break;
            if (*p == L'"') {
                p++;
                while (*p && *p != L'"')
                    p++;
            }
            if (*p)
                p++;
        }

        if (cur == n) {
            if (out && out_count) {
                size_t i = 0;
                while (begin < p && i + 1 < out_count) {
                    if (*begin != L'"')
                        out[i++] = *begin;
                    begin++;
                }
                out[i] = L'\0';
            }
            return TRUE;
        }
        cur++;
    }
}

int WCMD_complete_find_command_start(const WCHAR *inputBuffer, int pos)
{
    int i, start = 0;
    BOOL in_quotes = FALSE;
    BOOL escaped = FALSE;

    for (i = 0; i < pos; i++) {
        if (escaped) {
            escaped = FALSE;
            continue;
        }
        if (inputBuffer[i] == L'"') {
            in_quotes = !in_quotes;
        } else if (!in_quotes) {
            if (inputBuffer[i] == L'^')
                escaped = TRUE;
            else if (wcschr(L"&|(", inputBuffer[i]) != NULL)
                start = i + 1;
        }
    }

    while (start < pos && (inputBuffer[start] == L' ' || inputBuffer[start] == L'\t' || inputBuffer[start] == L'@'))
        start++;

    return start;
}

static void normalize_command_name(const WCHAR *command, WCHAR *name, size_t name_count)
{
    const WCHAR *base, *slash;
    size_t len;

    base = command;
    slash = wcsrchr(base, L'\\');
    if (slash)
        base = slash + 1;
    slash = wcsrchr(base, L'/');
    if (slash)
        base = slash + 1;

    wcsncpy_s(name, name_count, base, _TRUNCATE);
    len = wcslen(name);
    if (len > 4 && !_wcsicmp(&name[len - 4], L".exe"))
        name[len - 4] = L'\0';
}

static const WCHAR * const *find_command_subcommands(const WCHAR *command)
{
    WCHAR name[MAX_PATH];
    size_t i;

    normalize_command_name(command, name, ARRAY_SIZE(name));

    for (i = 0; i < ARRAY_SIZE(command_subcommands); i++) {
        if (!_wcsicmp(command_subcommands[i].command, name))
            return command_subcommands[i].subcommands;
    }

    return NULL;
}

static HKEY find_reg_root_key(const WCHAR *name, size_t len)
{
    size_t i;

    for (i = 0; i < ARRAY_SIZE(reg_root_keys); i++) {
        if ((wcslen(reg_root_keys[i].short_name) == len && !_wcsnicmp(reg_root_keys[i].short_name, name, len)) ||
            (wcslen(reg_root_keys[i].long_name) == len && !_wcsnicmp(reg_root_keys[i].long_name, name, len)))
            return reg_root_keys[i].key;
    }
    return NULL;
}

BOOL WCMD_complete_subcommands(const WCHAR *inputBuffer, int search_pos, BOOL user_specified_quotes,
                               const WCHAR *searchstr, WCMD_COMPLETE_ADD_ENTRY_FN add_fn, void *context)
{
    WCHAR command[MAX_PATH], prefix[MAX_PATH];
    const WCHAR *param0 = NULL, *param1 = NULL;
    const WCHAR * const *subcommands;
    int cmd_start;
    size_t len, i;

    if (user_specified_quotes)
        return FALSE;

    cmd_start = WCMD_complete_find_command_start(inputBuffer, search_pos);
    if (search_pos <= cmd_start)
        return FALSE;

    if (!complete_get_token(&inputBuffer[cmd_start], 0, &param0, command, ARRAY_SIZE(command)) || !command[0])
        return FALSE;

    complete_get_token(&inputBuffer[cmd_start], 1, &param1, NULL, 0);
    if (param1 && (param1 - inputBuffer) != search_pos)
        return FALSE;

    subcommands = find_command_subcommands(command);
    if (!subcommands)
        return FALSE;

    wcsncpy_s(prefix, ARRAY_SIZE(prefix), searchstr, _TRUNCATE);
    len = wcslen(prefix);
    if (len && prefix[len - 1] == L'*')
        prefix[--len] = L'\0';
    if (wcspbrk(prefix, L"\\/:*?\""))
        return FALSE;

    for (i = 0; subcommands[i]; i++) {
        if (!len || !_wcsnicmp(subcommands[i], prefix, len))
            add_fn(context, subcommands[i], 0);
    }

    return TRUE;
}

BOOL WCMD_complete_reg_keys(const WCHAR *inputBuffer, int search_pos, BOOL user_specified_quotes,
                            const WCHAR *searchstr, WCMD_COMPLETE_ADD_ENTRY_FN add_fn, void *context)
{
    WCHAR cmd_token[MAX_PATH], cmd_name[MAX_PATH], subcmd[32], subkey_name[MAX_PATH];
    WCHAR prefix[WCMD_COMPLETE_MAXSTRING], parent_subkey[WCMD_COMPLETE_MAXSTRING];
    const WCHAR *param = NULL;
    WCHAR *first_sep, *last_sep;
    const WCHAR *leaf;
    int cmd_start, token_start, arg_index, max_key_arg = 0;
    size_t len, leaf_len, i;
    HKEY root, hKey;
    DWORD index, subkey_len;
    LONG status;

    token_start = user_specified_quotes ? search_pos - 1 : search_pos;
    cmd_start = WCMD_complete_find_command_start(inputBuffer, token_start);
    if (token_start <= cmd_start)
        return FALSE;

    if (!complete_get_token(&inputBuffer[cmd_start], 0, &param, cmd_token, ARRAY_SIZE(cmd_token)) || !cmd_token[0])
        return FALSE;
    normalize_command_name(cmd_token, cmd_name, ARRAY_SIZE(cmd_name));
    if (_wcsicmp(cmd_name, L"reg"))
        return FALSE;

    if (!complete_get_token(&inputBuffer[cmd_start], 1, &param, subcmd, ARRAY_SIZE(subcmd)) ||
        !subcmd[0] || (param - inputBuffer) == token_start)
        return FALSE;

    if (!_wcsicmp(subcmd, L"add") || !_wcsicmp(subcmd, L"delete") ||
        !_wcsicmp(subcmd, L"export") || !_wcsicmp(subcmd, L"query")) {
        max_key_arg = 2;
    } else if (!_wcsicmp(subcmd, L"copy")) {
        max_key_arg = 3;
    } else {
        return FALSE;
    }

    for (arg_index = 2; arg_index <= max_key_arg; arg_index++) {
        param = NULL;
        complete_get_token(&inputBuffer[cmd_start], arg_index, &param, NULL, 0);
        if (!param || (param - inputBuffer) == token_start)
            break;
    }
    if (arg_index > max_key_arg)
        return FALSE;

    wcsncpy_s(prefix, ARRAY_SIZE(prefix), searchstr, _TRUNCATE);
    len = wcslen(prefix);
    if (len && prefix[len - 1] == L'*')
        prefix[--len] = L'\0';
    if (prefix[0] == L'/' || prefix[0] == L'-')
        return FALSE;

    first_sep = wcschr(prefix, L'\\');
    if (!first_sep) {
        for (i = 0; i < ARRAY_SIZE(reg_root_keys); i++) {
            if (!len || !_wcsnicmp(reg_root_keys[i].short_name, prefix, len))
                add_fn(context, reg_root_keys[i].short_name, FILE_ATTRIBUTE_DIRECTORY);
            if (len >= 3 && !_wcsnicmp(reg_root_keys[i].long_name, prefix, len))
                add_fn(context, reg_root_keys[i].long_name, FILE_ATTRIBUTE_DIRECTORY);
        }
        return TRUE;
    }

    root = find_reg_root_key(prefix, (size_t)(first_sep - prefix));
    if (!root)
        return TRUE;

    last_sep = wcsrchr(first_sep + 1, L'\\');
    if (last_sep) {
        size_t parent_len = (size_t)(last_sep - (first_sep + 1));
        if (parent_len >= ARRAY_SIZE(parent_subkey))
            return TRUE;
        memcpy(parent_subkey, first_sep + 1, parent_len * sizeof(WCHAR));
        parent_subkey[parent_len] = L'\0';
        leaf = last_sep + 1;
        if (RegOpenKeyExW(root, parent_subkey, 0, KEY_ENUMERATE_SUB_KEYS, &hKey) != ERROR_SUCCESS)
            return TRUE;
    } else {
        hKey = root;
        leaf = first_sep + 1;
    }

    leaf_len = wcslen(leaf);
    for (index = 0; ; index++) {
        subkey_len = ARRAY_SIZE(subkey_name);
        status = RegEnumKeyExW(hKey, index, subkey_name, &subkey_len, NULL, NULL, NULL, NULL);
        if (status == ERROR_NO_MORE_ITEMS)
            break;
        if (status == ERROR_MORE_DATA)
            continue;
        if (status != ERROR_SUCCESS)
            break;
        if (!leaf_len || !_wcsnicmp(subkey_name, leaf, leaf_len))
            add_fn(context, subkey_name, FILE_ATTRIBUTE_DIRECTORY);
    }

    if (hKey != root)
        RegCloseKey(hKey);

    return TRUE;
}
