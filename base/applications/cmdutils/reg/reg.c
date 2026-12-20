/*
 * Copyright 2008 Andrew Riedi
 * Copyright 2016-2017, 2021 Hugh McMaster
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
#include <wine/debug.h>
#ifdef __LIBERNT__
#include <stdio.h>
#include <libernt/lntcmd.h>
#endif

WINE_DEFAULT_DEBUG_CHANNEL(reg);

static const struct
{
    HKEY key;
    const WCHAR *short_name;
    const WCHAR *long_name;
}
root_rels[] =
{
    {HKEY_LOCAL_MACHINE,  L"HKLM", L"HKEY_LOCAL_MACHINE"},
    {HKEY_CURRENT_USER,   L"HKCU", L"HKEY_CURRENT_USER"},
    {HKEY_CLASSES_ROOT,   L"HKCR", L"HKEY_CLASSES_ROOT"},
    {HKEY_USERS,          L"HKU",  L"HKEY_USERS"},
    {HKEY_CURRENT_CONFIG, L"HKCC", L"HKEY_CURRENT_CONFIG"},
};

const struct reg_type_rels type_rels[] =
{
    {REG_NONE,                L"REG_NONE"},
    {REG_SZ,                  L"REG_SZ"},
    {REG_EXPAND_SZ,           L"REG_EXPAND_SZ"},
    {REG_BINARY,              L"REG_BINARY"},
    {REG_DWORD,               L"REG_DWORD"},
    {REG_DWORD_LITTLE_ENDIAN, L"REG_DWORD_LITTLE_ENDIAN"},
    {REG_DWORD_BIG_ENDIAN,    L"REG_DWORD_BIG_ENDIAN"},
    {REG_QWORD,               L"REG_QWORD"},
    {REG_MULTI_SZ,            L"REG_MULTI_SZ"},
};

void output_writeconsole(const WCHAR *str, DWORD wlen)
{
    DWORD count;

    if (!WriteConsoleW(GetStdHandle(STD_OUTPUT_HANDLE), str, wlen, &count, NULL))
    {
        DWORD len;
        char  *msgA;

        /* On Windows WriteConsoleW() fails if the output is redirected. So fall
         * back to WriteFile() with OEM code page.
         */
        len = WideCharToMultiByte(GetOEMCP(), 0, str, wlen, NULL, 0, NULL, NULL);
        msgA = malloc(len);

        WideCharToMultiByte(GetOEMCP(), 0, str, wlen, msgA, len, NULL, NULL);
        WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), msgA, len, &count, FALSE);
        free(msgA);
    }
}

static void output_formatstring(const WCHAR *fmt, va_list va_args)
{
    WCHAR *str;
    DWORD len;

    len = FormatMessageW(FORMAT_MESSAGE_FROM_STRING|FORMAT_MESSAGE_ALLOCATE_BUFFER,
                         fmt, 0, 0, (WCHAR *)&str, 0, &va_args);
    if (len == 0 && GetLastError() != ERROR_NO_WORK_DONE)
    {
        WINE_FIXME("Could not format string: le=%lu, fmt=%s\n", GetLastError(), wine_dbgstr_w(fmt));
        return;
    }
    output_writeconsole(str, len);
    LocalFree(str);
}

#ifdef __LIBERNT__
enum message_kind
{
    MESSAGE_TEXT,
    MESSAGE_OPERATION,
    MESSAGE_SYSTEM
};

/* The messages scripts read, in the words and on the stream they expect */
static const struct
{
    unsigned int id;
    enum message_kind kind;
    unsigned int text;
    DWORD stream;
} message_map[] =
{
    { STRING_USAGE, MESSAGE_TEXT, STRING_LNT_USAGE, STD_OUTPUT_HANDLE },
    { STRING_SUCCESS, MESSAGE_SYSTEM, ERROR_SUCCESS, STD_OUTPUT_HANDLE },
    { STRING_CANCELLED, MESSAGE_SYSTEM, ERROR_CANCELLED, STD_OUTPUT_HANDLE },
    { STRING_LNT_IMPORTED, MESSAGE_SYSTEM, ERROR_SUCCESS, STD_ERROR_HANDLE },
    { STRING_INVALID_SYNTAX, MESSAGE_TEXT, STRING_LNT_INVALID_SYNTAX, STD_ERROR_HANDLE },
    { STRING_REG_HELP, MESSAGE_TEXT, STRING_LNT_REG_HELP, STD_ERROR_HANDLE },
    { STRING_FUNC_HELP, MESSAGE_TEXT, STRING_LNT_FUNC_HELP, STD_ERROR_HANDLE },
    { STRING_INVALID_OPTION, MESSAGE_TEXT, STRING_LNT_INVALID_OPTION, STD_ERROR_HANDLE },
    { STRING_INVALID_KEY, MESSAGE_OPERATION, STRING_LNT_INVALID_KEY, STD_ERROR_HANDLE },
    { STRING_INVALID_SYSTEM_KEY, MESSAGE_OPERATION, STRING_LNT_INVALID_KEY, STD_ERROR_HANDLE },
    { STRING_KEY_NONEXIST, MESSAGE_TEXT, STRING_LNT_NOT_FOUND, STD_ERROR_HANDLE },
    { STRING_VALUE_NONEXIST, MESSAGE_TEXT, STRING_LNT_NOT_FOUND, STD_ERROR_HANDLE },
    { STRING_MISSING_NUMBER, MESSAGE_TEXT, STRING_LNT_BAD_NUMBER, STD_ERROR_HANDLE },
    { STRING_INVALID_CMDLINE, MESSAGE_TEXT, STRING_LNT_BAD_NUMBER, STD_ERROR_HANDLE },
    { STRING_MISSING_HEXDATA, MESSAGE_TEXT, STRING_LNT_BAD_HEX, STD_ERROR_HANDLE },
    { STRING_UNSUPPORTED_TYPE, MESSAGE_TEXT, STRING_LNT_BAD_TYPE, STD_ERROR_HANDLE },
    { STRING_INVALID_STRING, MESSAGE_TEXT, STRING_LNT_BAD_VALUE, STD_ERROR_HANDLE },
    { STRING_COPY_SRC_DEST_SAME, MESSAGE_TEXT, STRING_LNT_COPY_ITSELF, STD_ERROR_HANDLE },
    { STRING_HIVE_ROOT, MESSAGE_OPERATION, STRING_LNT_HIVE_ROOT, STD_ERROR_HANDLE },
    { STRING_FILE_NOT_FOUND, MESSAGE_TEXT, STRING_LNT_FILE_OPEN, STD_ERROR_HANDLE },
    { STRING_OVERWRITE_VALUE, MESSAGE_TEXT, STRING_LNT_OVERWRITE_VALUE, STD_OUTPUT_HANDLE },
    { STRING_DELETE_VALUE, MESSAGE_TEXT, STRING_LNT_DELETE_VALUE, STD_OUTPUT_HANDLE },
    { STRING_DELETE_VALUEALL, MESSAGE_TEXT, STRING_LNT_DELETE_VALUEALL, STD_OUTPUT_HANDLE },
    { STRING_DELETE_SUBKEY, MESSAGE_TEXT, STRING_LNT_DELETE_KEY, STD_OUTPUT_HANDLE },
    { STRING_OVERWRITE_FILE, MESSAGE_TEXT, STRING_LNT_OVERWRITE_FILE, STD_OUTPUT_HANDLE },
};
/* TODO: the Windows wording and stream of the other messages, still in Wine's words on standard output */

static WCHAR operation_name[16];

/* Written as text: each line feed goes out as a carriage return and a line feed */
static BOOL output_mapped_message(unsigned int id, va_list va_args)
{
    WCHAR *format, *text;
    va_list copy;
    unsigned int i;
    int length;

    for (i = 0; i < ARRAY_SIZE(message_map) && message_map[i].id != id; i++)
        ;
    if (i == ARRAY_SIZE(message_map))
        return FALSE;

    if (message_map[i].kind == MESSAGE_SYSTEM)
    {
        if (FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_IGNORE_INSERTS,
                           NULL, message_map[i].text, 0, (WCHAR *)&text, 0, NULL))
        {
            CmdWrite(message_map[i].stream, text);
            LocalFree(text);
        }
        return TRUE;
    }

    format = (WCHAR *)CmdLoadString(message_map[i].text);
    if (message_map[i].kind == MESSAGE_OPERATION)
    {
        CmdPrint(message_map[i].stream, format, operation_name);
        free(format);
        return TRUE;
    }

    va_copy(copy, va_args);
    length = _vscwprintf(format, copy);
    va_end(copy);
    text = length >= 0 ? malloc((length + 1) * sizeof(WCHAR)) : NULL;
    if (text)
    {
        _vsnwprintf(text, length + 1, format, va_args);
        text[length] = 0;
        CmdWrite(message_map[i].stream, text);
        free(text);
    }
    free(format);
    return TRUE;
}
#endif

void WINAPIV output_message(unsigned int id, ...)
{
    WCHAR *fmt = NULL;
    int len;
    va_list va_args;

#ifdef __LIBERNT__
    BOOL mapped;

    va_start(va_args, id);
    mapped = output_mapped_message(id, va_args);
    va_end(va_args);
    if (mapped)
        return;

#endif
    if (!(len = LoadStringW(GetModuleHandleW(NULL), id, (WCHAR *)&fmt, 0)))
    {
        WINE_FIXME("LoadString failed with %ld\n", GetLastError());
        return;
    }

    len++;
    fmt = malloc(len * sizeof(WCHAR));
    if (!fmt) return;

    LoadStringW(GetModuleHandleW(NULL), id, fmt, len);

    va_start(va_args, id);
    output_formatstring(fmt, va_args);
    va_end(va_args);

    free(fmt);
}

void WINAPIV output_string(const WCHAR *fmt, ...)
{
    va_list va_args;

    va_start(va_args, fmt);
    output_formatstring(fmt, va_args);
    va_end(va_args);
}

#ifdef __LIBERNT__
/* An answer is read one character at a time, a carriage return and line feed pair counting as one */
static WCHAR answer_line[MAX_PATH];
static DWORD answer_length, answer_next;
static int answer_pending = -1;

static int read_answer_byte(HANDLE input)
{
    BYTE byte;
    DWORD count;
    int value;

    if (answer_pending >= 0)
    {
        value = answer_pending;
        answer_pending = -1;
        return value;
    }
    if (!ReadFile(input, &byte, 1, &count, NULL) || !count)
        return -1;
    return byte;
}

static WCHAR read_answer(void)
{
    HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    WCHAR character;
    DWORD mode;
    CHAR byte;
    int value;

    if (GetConsoleMode(input, &mode))
    {
        if (answer_next >= answer_length)
        {
            answer_next = 0;
            if (!ReadConsoleW(input, answer_line, ARRAY_SIZE(answer_line), &answer_length, NULL) || !answer_length)
            {
                answer_length = 0;
                return WEOF;
            }
        }
        character = answer_line[answer_next++];
        if (character == '\r' && answer_next < answer_length && answer_line[answer_next] == '\n')
            character = answer_line[answer_next++];
        return character;
    }

    value = read_answer_byte(input);
    if (value < 0)
        return WEOF;
    if (value == '\r')
    {
        answer_pending = read_answer_byte(input);
        if (answer_pending == '\n')
        {
            answer_pending = -1;
            return '\n';
        }
    }
    byte = (CHAR)value;
    if (!MultiByteToWideChar(GetConsoleCP() ? GetConsoleCP() : CP_OEMCP, 0, &byte, 1, &character, 1))
        character = (WCHAR)value;
    return character;
}

BOOL ask_confirm(unsigned int msgid, WCHAR *reg_info)
{
    HMODULE hmod;
    WCHAR Ybuffer[4];
    WCHAR Nbuffer[4];
    WCHAR defval[32];
    WCHAR *str;
    WCHAR answer;

    hmod = GetModuleHandleW(NULL);
    LoadStringW(hmod, STRING_YES, Ybuffer, ARRAY_SIZE(Ybuffer));
    LoadStringW(hmod, STRING_NO,  Nbuffer, ARRAY_SIZE(Nbuffer));
    LoadStringW(hmod, STRING_DEFAULT_VALUE, defval, ARRAY_SIZE(defval));

    str = (reg_info && *reg_info) ? reg_info : defval;

    while (1)
    {
        output_message(msgid, str);
        answer = read_answer();
        /* FIXME: the end of the input cancels the operation; Windows asks again for ever */
        if (answer == WEOF)
            return FALSE;
        answer = towupper(answer);
        if (answer == Ybuffer[0])
            return TRUE;
        if (answer == Nbuffer[0])
            return FALSE;
    }
}
#else
/* ask_confirm() adapted from programs/cmd/builtins.c */
BOOL ask_confirm(unsigned int msgid, WCHAR *reg_info)
{
    HMODULE hmod;
    WCHAR Ybuffer[4];
    WCHAR Nbuffer[4];
    WCHAR defval[32];
    WCHAR answer[MAX_PATH];
    WCHAR *str;
    DWORD count;

    hmod = GetModuleHandleW(NULL);
    LoadStringW(hmod, STRING_YES, Ybuffer, ARRAY_SIZE(Ybuffer));
    LoadStringW(hmod, STRING_NO,  Nbuffer, ARRAY_SIZE(Nbuffer));
    LoadStringW(hmod, STRING_DEFAULT_VALUE, defval, ARRAY_SIZE(defval));

    str = (reg_info && *reg_info) ? reg_info : defval;

    while (1)
    {
        output_message(msgid, str);
        output_message(STRING_YESNO);
        ReadConsoleW(GetStdHandle(STD_INPUT_HANDLE), answer, ARRAY_SIZE(answer), &count, NULL);
        answer[0] = towupper(answer[0]);
        if (answer[0] == Ybuffer[0])
            return TRUE;
        if (answer[0] == Nbuffer[0])
            return FALSE;
    }
}
#endif

static inline BOOL path_rootname_cmp(const WCHAR *input_path, const WCHAR *rootkey_name)
{
    DWORD length = lstrlenW(rootkey_name);

    return (!wcsnicmp(input_path, rootkey_name, length) &&
            (input_path[length] == 0 || input_path[length] == '\\'));
}

HKEY path_get_rootkey(const WCHAR *path)
{
    DWORD i;

    for (i = 0; i < ARRAY_SIZE(root_rels); i++)
    {
        if (path_rootname_cmp(path, root_rels[i].short_name) ||
            path_rootname_cmp(path, root_rels[i].long_name))
            return root_rels[i].key;
    }

    return NULL;
}

static BOOL sane_path(const WCHAR *key)
{
    unsigned int i = lstrlenW(key);

    if (i < 3 || (key[i - 1] == '\\' && key[i - 2] == '\\'))
    {
        output_message(STRING_INVALID_KEY);
        return FALSE;
    }

    if (key[0] == '\\' && key[1] == '\\' && key[2] != '\\')
    {
        output_message(STRING_NO_REMOTE);
        return FALSE;
    }

    return TRUE;
}

WCHAR *build_subkey_path(WCHAR *path, DWORD path_len, WCHAR *subkey_name, DWORD subkey_len)
{
    WCHAR *subkey_path;

    subkey_path = malloc((path_len + subkey_len + 2) * sizeof(WCHAR));
    swprintf(subkey_path, path_len + subkey_len + 2, L"%s\\%s", path, subkey_name);

    return subkey_path;
}

WCHAR *get_long_key(HKEY root, WCHAR *path)
{
    int i, len;
    WCHAR *long_key;

    for (i = 0; i < ARRAY_SIZE(root_rels); i++)
    {
        if (root == root_rels[i].key)
            break;
    }

    len = lstrlenW(root_rels[i].long_name);

    if (!path)
    {
        long_key = malloc((len + 1) * sizeof(WCHAR));
        lstrcpyW(long_key, root_rels[i].long_name);
        return long_key;
    }

    len += lstrlenW(path) + 1; /* add one for the concatenating backslash */
    long_key = malloc((len + 1) * sizeof(WCHAR));
    swprintf(long_key, len + 1, L"%s\\%s", root_rels[i].long_name, path);
    return long_key;
}

BOOL parse_registry_key(const WCHAR *key, HKEY *root, WCHAR **path)
{
    WCHAR *p;

    if (!sane_path(key))
        return FALSE;

    *root = path_get_rootkey(key);
    if (!*root)
    {
        output_message(STRING_INVALID_SYSTEM_KEY);
        return FALSE;
    }

    *path = wcschr(key, '\\');

    if (!*path)
        return TRUE;

    (*path)++;

    if (!**path)
    {
        output_message(STRING_INVALID_SYSTEM_KEY);
        return FALSE;
    }

    p = *path + lstrlenW(*path) - 1;
    if (*p == '\\') *p = 0;

    return TRUE;
}

BOOL is_char(const WCHAR s, const WCHAR c)
{
    return (s == c || s == towupper(c));
}

BOOL is_switch(const WCHAR *s, const WCHAR c)
{
    if (lstrlenW(s) > 2)
        return FALSE;

    return ((s[0] == '/' || s[0] == '-') && is_char(s[1], c));
}

static BOOL is_help_switch(const WCHAR *s)
{
    return (is_switch(s, '?') || is_switch(s, 'h'));
}

enum operations {
    REG_ADD,
    REG_COPY,
    REG_DELETE,
    REG_EXPORT,
    REG_IMPORT,
    REG_LOAD,
    REG_QUERY,
    REG_UNLOAD,
#ifdef __LIBERNT__
    REG_COMPARE,
#endif
    REG_INVALID
};

static enum operations get_operation(const WCHAR *str, int *op_help)
{
    struct op_info { const WCHAR *op; int id; int help_id; };

    static const struct op_info op_array[] =
    {
        { L"add",     REG_ADD,     STRING_ADD_USAGE },
#ifdef __LIBERNT__
        { L"compare", REG_COMPARE, STRING_LNT_COMPARE_USAGE },
#endif
        { L"copy",    REG_COPY,    STRING_COPY_USAGE },
        { L"delete",  REG_DELETE,  STRING_DELETE_USAGE },
        { L"export",  REG_EXPORT,  STRING_EXPORT_USAGE },
        { L"import",  REG_IMPORT,  STRING_IMPORT_USAGE },
        { L"load",    REG_LOAD,    STRING_LOAD_USAGE },
        { L"query",   REG_QUERY,   STRING_QUERY_USAGE },
        { L"unload",  REG_UNLOAD,  STRING_UNLOAD_USAGE },
        { NULL,    -1,          0 }
    };

    const struct op_info *ptr;

    for (ptr = op_array; ptr->op; ptr++)
    {
        if (!lstrcmpiW(str, ptr->op))
        {
            *op_help = ptr->help_id;
            return ptr->id;
        }
    }

    return REG_INVALID;
}

int __cdecl wmain(int argc, WCHAR *argvW[])
{
    int op, op_help;

    if (argc == 1)
    {
        output_message(STRING_INVALID_SYNTAX);
        output_message(STRING_REG_HELP);
        return 1;
    }

    if (is_help_switch(argvW[1]))
    {
        output_message(STRING_USAGE);
        return 0;
    }

    op = get_operation(argvW[1], &op_help);

    if (op == REG_INVALID)
    {
        output_message(STRING_INVALID_OPTION, argvW[1]);
        output_message(STRING_REG_HELP);
        return 1;
    }
    else if (argc == 2) /* Valid operation, no arguments supplied */
        goto invalid;
#ifdef __LIBERNT__
    lstrcpynW(operation_name, argvW[1], ARRAY_SIZE(operation_name));
    wcsupr(operation_name);
#endif

    if (is_help_switch(argvW[2]))
    {
        if (argc > 3) goto invalid;

        output_message(op_help);
        if (op != REG_LOAD && op != REG_UNLOAD)
            output_message(STRING_REG_VIEW_USAGE);
        return 0;
    }

    if (op == REG_ADD)
        return reg_add(argc, argvW);

#ifdef __LIBERNT__
    if (op == REG_COMPARE)
        return reg_compare(argc, argvW);

#endif
    if (op == REG_COPY)
        return reg_copy(argc, argvW);

    if (op == REG_DELETE)
        return reg_delete(argc, argvW);

    if (op == REG_EXPORT)
        return reg_export(argc, argvW);

    if (op == REG_IMPORT)
        return reg_import(argc, argvW);

    if (op == REG_LOAD)
        return reg_load(argc, argvW);

    if (op == REG_UNLOAD)
        return reg_unload(argc, argvW);

    return reg_query(argc, argvW);

invalid:
    output_message(STRING_INVALID_SYNTAX);
    output_message(STRING_FUNC_HELP, wcsupr(argvW[1]));
    return 1;
}
