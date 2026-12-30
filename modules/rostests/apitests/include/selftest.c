/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Run the tests built into a debug build of an application
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define STANDALONE
#define main RunNamedTest
#include <apitest.h>
#undef main
#undef winetest_testlist
#include <shellapi.h>

int SelfTest(void)
{
    char word[64] = "";
    char *words[] = { (char *)"selftest", word, NULL };
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    const struct test *test;
    int count, failed = 0;
    WCHAR **line = CommandLineToArgvW(GetCommandLineW(), &count);

    if (!line || count < 2 || lstrcmpiW(line[1], L"/selftest"))
    {
        LocalFree(line);
        return -1;
    }
    if ((!out || out == INVALID_HANDLE_VALUE) && AttachConsole(ATTACH_PARENT_PROCESS))
        freopen("CONOUT$", "w", stdout);
    if (count > 2)
    {
        WideCharToMultiByte(CP_ACP, 0, line[2], -1, word, sizeof(word) - 1, NULL, NULL);
        return RunNamedTest(2, words);
    }
    for (test = winetest_testlist; test->name; test++)
    {
        lstrcpynA(word, test->name, sizeof(word));
        failed += RunNamedTest(2, words);
    }
    return failed;
}
