/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test cmd.exe subcommand and registry key tab-completion
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#include <windows.h>
#include <apitest.h>
#include <wchar.h>
#include "complete.h"

#define MAX_TEST_ENTRIES 64

typedef struct _TEST_ENTRY
{
    WCHAR name[MAX_PATH];
    DWORD attributes;
} TEST_ENTRY;

typedef struct _TEST_COMPLETION_LIST
{
    TEST_ENTRY entries[MAX_TEST_ENTRIES];
    int count;
} TEST_COMPLETION_LIST;

static void AddTestEntry(void *context, const WCHAR *name, DWORD attributes)
{
    TEST_COMPLETION_LIST *list = context;
    int i;

    for (i = 0; i < list->count; i++) {
        if (!_wcsicmp(list->entries[i].name, name))
            return;
    }
    if (list->count >= MAX_TEST_ENTRIES)
        return;

    wcsncpy_s(list->entries[list->count].name, ARRAY_SIZE(list->entries[0].name), name, _TRUNCATE);
    list->entries[list->count].attributes = attributes;
    list->count++;
}

static BOOL ListContains(const TEST_COMPLETION_LIST *list, const WCHAR *name, DWORD *outAttributes)
{
    int i;

    for (i = 0; i < list->count; i++) {
        if (!_wcsicmp(list->entries[i].name, name)) {
            if (outAttributes)
                *outAttributes = list->entries[i].attributes;
            return TRUE;
        }
    }
    return FALSE;
}

static void PrepareSearch(const WCHAR *inputBuffer, int *searchPos, BOOL *userQuotes, WCHAR *searchStr, size_t searchStrCount)
{
    int len = (int)wcslen(inputBuffer);
    const WCHAR *p = inputBuffer;
    const WCHAR *lastParam = NULL;
    WCHAR lastStripped[1024] = L"";
    int cc = 0;
    BOOL needWildcard = TRUE;

    *userQuotes = FALSE;
    searchStr[0] = L'\0';

    while (*p) {
        const WCHAR *begin;
        size_t i = 0;

        while (*p && wcschr(WCMD_COMPLETE_PATH_DELIMS, *p) != NULL)
            p++;
        if (!*p)
            break;

        lastParam = p;
        begin = p;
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

        while (begin < p && i + 1 < ARRAY_SIZE(lastStripped)) {
            if (*begin != L'"')
                lastStripped[i++] = *begin;
            begin++;
        }
        lastStripped[i] = L'\0';
    }

    if (lastParam)
        cc = (int)(lastParam - inputBuffer);

    if (inputBuffer[cc] == L'"') {
        *userQuotes = TRUE;
        cc++;
    }

    if (lastStripped[0]) {
        wcsncpy_s(searchStr, searchStrCount, lastStripped, _TRUNCATE);
        if (wcschr(searchStr, L'?') || wcschr(searchStr, L'*'))
            needWildcard = FALSE;
    }

    if (!*userQuotes && len && wcschr(WCMD_COMPLETE_PATH_DELIMS, inputBuffer[len - 1])) {
        cc = len;
        searchStr[0] = L'\0';
        needWildcard = TRUE;
    }

    *searchPos = cc;
    if (needWildcard)
        wcsncat_s(searchStr, searchStrCount, L"*", _TRUNCATE);
}

static BOOL RunCompletion(const WCHAR *inputBuffer, TEST_COMPLETION_LIST *list, BOOL *wasSubcommand, BOOL *wasRegKey)
{
    int searchPos = 0;
    BOOL userQuotes = FALSE;
    WCHAR searchStr[1024];
    BOOL sub, reg = FALSE;

    ZeroMemory(list, sizeof(*list));
    PrepareSearch(inputBuffer, &searchPos, &userQuotes, searchStr, ARRAY_SIZE(searchStr));

    sub = WCMD_complete_subcommands(inputBuffer, searchPos, userQuotes, searchStr, AddTestEntry, list);
    if (!sub)
        reg = WCMD_complete_reg_keys(inputBuffer, searchPos, userQuotes, searchStr, AddTestEntry, list);

    if (wasSubcommand)
        *wasSubcommand = sub;
    if (wasRegKey)
        *wasRegKey = reg;
    return sub || reg;
}

static void TestFindCommandStart(void)
{
    const WCHAR *s;

    s = L"reg q";
    ok_int(WCMD_complete_find_command_start(s, 4), 0);

    s = L"  @reg q";
    ok_int(WCMD_complete_find_command_start(s, 7), 3);

    s = L"echo ok & reg e";
    ok_int(WCMD_complete_find_command_start(s, 14), 10);

    s = L"echo ok | reg e";
    ok_int(WCMD_complete_find_command_start(s, 14), 10);

    s = L"(reg e";
    ok_int(WCMD_complete_find_command_start(s, 5), 1);

    s = L"echo \"a&b\" & reg e";
    ok_int(WCMD_complete_find_command_start(s, 17), 13);

    s = L"echo \"a&b\"";
    ok_int(WCMD_complete_find_command_start(s, 10), 0);

    s = L"echo ok ^& reg e";
    ok_int(WCMD_complete_find_command_start(s, 15), 0);

    s = L"echo ok ^| reg e";
    ok_int(WCMD_complete_find_command_start(s, 15), 0);

    s = L"echo ok ^( reg e";
    ok_int(WCMD_complete_find_command_start(s, 15), 0);

    s = L"echo ok ^^& reg e";
    ok_int(WCMD_complete_find_command_start(s, 16), 12);

    s = L"echo \"a^\"& reg e";
    ok_int(WCMD_complete_find_command_start(s, 15), 11);
}

static void TestSubcommandCompletion(void)
{
    TEST_COMPLETION_LIST list;
    BOOL sub, reg;

    ok(RunCompletion(L"reg q", &list, &sub, &reg), "Expected 'reg q' to be handled\n");
    ok(sub && !reg, "Expected subcommand handler for 'reg q'\n");
    ok_int(list.count, 1);
    ok(ListContains(&list, L"query", NULL), "Expected 'query'\n");

    ok(RunCompletion(L"reg ", &list, &sub, &reg), "Expected 'reg ' to be handled\n");
    ok(sub && !reg, "Expected subcommand handler for 'reg '\n");
    ok_int(list.count, 6);
    ok(ListContains(&list, L"add", NULL), "Missing 'add'\n");
    ok(ListContains(&list, L"copy", NULL), "Missing 'copy'\n");
    ok(ListContains(&list, L"delete", NULL), "Missing 'delete'\n");
    ok(ListContains(&list, L"export", NULL), "Missing 'export'\n");
    ok(ListContains(&list, L"import", NULL), "Missing 'import'\n");
    ok(ListContains(&list, L"query", NULL), "Missing 'query'\n");

    ok(RunCompletion(L"REG.EXE D", &list, &sub, &reg), "Expected 'REG.EXE D' to be handled\n");
    ok_int(list.count, 1);
    ok(ListContains(&list, L"delete", NULL), "Expected 'delete'\n");

    ok(RunCompletion(L"C:\\Windows\\System32\\reg.exe a", &list, &sub, &reg), "Expected full path reg.exe\n");
    ok_int(list.count, 1);
    ok(ListContains(&list, L"add", NULL), "Expected 'add'\n");

    ok(RunCompletion(L"echo ok & reg e", &list, &sub, &reg), "Expected chained 'echo ok & reg e'\n");
    ok(sub && !reg, "Expected subcommand handler for chained reg\n");
    ok_int(list.count, 1);
    ok(ListContains(&list, L"export", NULL), "Expected 'export'\n");

    ok(RunCompletion(L"echo ok ^^& reg e", &list, &sub, &reg), "Expected escaped-caret chained reg\n");
    ok(sub && !reg, "Expected subcommand handler for '^^& reg e'\n");
    ok_int(list.count, 1);
    ok(ListContains(&list, L"export", NULL), "Expected 'export'\n");

    ok(!RunCompletion(L"echo ok ^& reg e", &list, &sub, &reg), "Caret-escaped '&' must not start a new command\n");
    ok_int(list.count, 0);

    ok(!RunCompletion(L"echo ok ^| reg e", &list, &sub, &reg), "Caret-escaped '|' must not start a new command\n");
    ok_int(list.count, 0);

    ok(RunCompletion(L"reg z", &list, &sub, &reg), "Unmatched reg subcommand should still be handled\n");
    ok(sub && !reg, "Expected subcommand handler for 'reg z'\n");
    ok_int(list.count, 0);

    ok(!RunCompletion(L"reg \"q", &list, &sub, &reg), "Quoted token should fall back to file completion\n");
    ok(!RunCompletion(L"reg import z", &list, &sub, &reg), "'reg import' argument should fall back to file completion\n");
}

static void TestRegistryKeyCompletion(void)
{
    TEST_COMPLETION_LIST list;
    BOOL sub, reg;
    DWORD attrs = 0;

    ok(RunCompletion(L"reg query hkl", &list, &sub, &reg), "Expected 'reg query hkl' to be handled\n");
    ok(!sub && reg, "Expected reg key handler for 'reg query hkl'\n");
    ok_int(list.count, 1);
    ok(ListContains(&list, L"HKLM", &attrs) && (attrs & FILE_ATTRIBUTE_DIRECTORY), "Expected HKLM\n");

    ok(RunCompletion(L"reg query HKEY_LOCAL_", &list, &sub, &reg), "Expected HKEY_LOCAL_MACHINE completion\n");
    ok_int(list.count, 1);
    ok(ListContains(&list, L"HKEY_LOCAL_MACHINE", NULL), "Expected HKEY_LOCAL_MACHINE\n");

    ok(RunCompletion(L"reg query HKLM\\Soft", &list, &sub, &reg), "Expected HKLM\\SOFTWARE completion\n");
    ok(!sub && reg, "Expected reg key handler for HKLM\\Soft\n");
    ok(ListContains(&list, L"SOFTWARE", &attrs) && (attrs & FILE_ATTRIBUTE_DIRECTORY), "Expected SOFTWARE\n");

    ok(RunCompletion(L"reg query HKLM\\", &list, &sub, &reg), "Expected HKLM\\ subkey enumeration\n");
    ok(ListContains(&list, L"SYSTEM", NULL), "HKLM\\ subkey list missing SYSTEM\n");
    ok(ListContains(&list, L"SOFTWARE", NULL), "HKLM\\ subkey list missing SOFTWARE\n");

    ok(RunCompletion(L"reg query \"HKLM\\SOFTWARE\\Microsoft\\Windows NT\\CurrentVer", &list, &sub, &reg),
       "Expected quoted CurrentVersion completion\n");
    ok(!sub && reg, "Expected reg key handler for quoted path\n");
    ok(ListContains(&list, L"CurrentVersion", NULL), "Expected CurrentVersion\n");

    ok(RunCompletion(L"reg copy HKLM\\NonExistentKey HKCU\\Soft", &list, &sub, &reg),
       "Expected 'reg copy' second key argument completion\n");
    ok(!sub && reg, "Expected reg key handler for 'reg copy' target key\n");
    ok(ListContains(&list, L"Software", NULL), "Expected Software under HKCU\n");

    ok(!RunCompletion(L"reg export HKLM\\NonExistentKey z", &list, &sub, &reg),
       "'reg export' file argument should fall back to file completion\n");

    ok(!RunCompletion(L"reg query /s", &list, &sub, &reg),
       "Switch argument should fall back instead of completing registry keys\n");

    ok(RunCompletion(L"echo ok & reg query hkl", &list, &sub, &reg), "Expected chained reg query\n");
    ok(!sub && reg && ListContains(&list, L"HKLM", NULL), "Expected HKLM in chained reg query\n");

    ok(RunCompletion(L"echo ok ^^& reg query hkl", &list, &sub, &reg), "Expected escaped-caret chained reg query\n");
    ok(!sub && reg && ListContains(&list, L"HKLM", NULL), "Expected HKLM in '^^& reg query'\n");

    ok(!RunCompletion(L"echo ok ^& reg query hkl", &list, &sub, &reg),
       "Caret-escaped '&' must not trigger reg key completion\n");
    ok(!RunCompletion(L"echo ok ^| reg query hkl", &list, &sub, &reg),
       "Caret-escaped '|' must not trigger reg key completion\n");
}

START_TEST(complete)
{
    TestFindCommandStart();
    TestSubcommandCompletion();
    TestRegistryKeyCompletion();
}
