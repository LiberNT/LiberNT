/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test single-character and empty search qualifiers passed to where
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "run.h"

#define MISSING_PATH_PATTERN "ERROR: Missing pattern in \"path:pattern\".\r\n"
#define MISSING_ENV_PATTERN "ERROR: Missing pattern in \"$env:pattern\".\r\n"
#define PATH_WITH_RECURSION "ERROR: \"path:pattern\" format cannot be used with /R.\r\n"
#define ENV_WITH_RECURSION "ERROR: \"$env:pattern\" cannot be used with /R.\r\n"
#define INVALID_PATH_PATTERN "ERROR: Invalid pattern is specified in \"path:pattern\".\r\n"
#define NO_MATCHES "INFO: Could not find files for the given pattern(s).\r\n"

START_TEST(where_qualified)
{
    static const TOOL_TEST NoPatternTests[] =
    {
        { L"/f \"sub folder:\"", 2, "", MISSING_PATH_PATTERN },
        { L"/q \"sub folder:\"", 2, "", MISSING_PATH_PATTERN },
        { L"/f \"sub folder:\" where-qualifier.txt", 2, "", MISSING_PATH_PATTERN },
        { L"/f where-qualifier.txt \"sub folder:\"", 2, "", MISSING_PATH_PATTERN },
        { L"/f : where-qualifier.txt", 2, "", MISSING_PATH_PATTERN },
        { L"/f C: where-qualifier.txt", 2, "", MISSING_PATH_PATTERN },
        { L"/f $PATH: where-qualifier.txt", 2, "", MISSING_ENV_PATTERN },
        { L"/f $: where-qualifier.txt", 2, "", MISSING_ENV_PATTERN },
        { L"/q where-qualifier.txt $PATH:", 2, "", MISSING_ENV_PATTERN },
        { L"/f /r . \"sub folder:\"", 2, "", PATH_WITH_RECURSION },
        { L"/f /r . where-qualifier.txt C:where-qualifier.txt", 2, "", PATH_WITH_RECURSION },
        { L"/q /r . where-qualifier.txt C:where-qualifier.txt", 2, "", PATH_WITH_RECURSION },
        { L"/f /r . where-qualifier.txt $PATH:where-qualifier.txt", 2, "", ENV_WITH_RECURSION },
        { L"/q /r . where-qualifier.txt $PATH:where-qualifier.txt", 2, "", ENV_WITH_RECURSION },
        { L"/q /r . where-qualifier.txt $PATH:", 2, "", ENV_WITH_RECURSION },
        { L"/f :where-qualifier.txt", 1, "", NO_MATCHES },
    };
    static const struct
    {
        PCWSTR Format;
        PCSTR Errors;
    } InvalidPatterns[] =
    {
        { L"/f \"%.2ls/nonexistent/where-qualifier.txt\" where-qualifier.txt", INVALID_PATH_PATTERN },
        { L"/f where-qualifier.txt \"sub folder:\" \"%ls\\where-qualifier.txt\"", MISSING_PATH_PATTERN },
        { L"/f where-qualifier.txt \"%ls\\where-qualifier.txt\" \"sub folder:\"", INVALID_PATH_PATTERN },
    };
    static const PCWSTR CurrentDirectoryCases[] =
    {
        L"/f .:where-qualifier.txt",
        L"/f .\\:where-qualifier.txt",
    };
    WCHAR Folder[MAX_PATH], Arguments[MAX_PATH * 2];
    CHAR Path[4 * MAX_PATH], Expected[sizeof(Path) + 40];
    TOOL_TEST Test;
    ULONG Index;
    int Length;

    if (!CreateTestFolder(Folder))
        return;
    Length = WideCharToMultiByte(CP_ACP, 0, Folder, -1, Path, ARRAYSIZE(Path), NULL, NULL);
    ok(Length > 0, "Could not convert the where fixture path\n");
    if (!Length)
    {
        DeleteTestFolder(Folder);
        return;
    }

    CreateTestFile(Folder, L"where-qualifier.txt", "root");
    CreateTestFile(Folder, L"C", NULL);
    CreateTestFile(Folder, L"C\\where-qualifier.txt", "subdirectory");
    EnterTestFolder(Folder);
    CheckTool(L"where", NoPatternTests, ARRAYSIZE(NoPatternTests));
    for (Index = 0; Index < ARRAYSIZE(InvalidPatterns); ++Index)
    {
        _snwprintf(Arguments, ARRAYSIZE(Arguments), InvalidPatterns[Index].Format, Folder);
        Test = (TOOL_TEST){ Arguments, 2, "", InvalidPatterns[Index].Errors };
        CheckTool(L"where", &Test, 1);
    }

    sprintf(Expected, "\"%s\\where-qualifier.txt\"\r\n", Path);
    for (Index = 0; Index < ARRAYSIZE(CurrentDirectoryCases); ++Index)
    {
        Test = (TOOL_TEST){ CurrentDirectoryCases[Index], 0, Expected, "" };
        CheckTool(L"where", &Test, 1);
    }

    sprintf(Expected, "\"%s\\C\\where-qualifier.txt\"\r\n", Path);
    Test = (TOOL_TEST){ L"/f C:where-qualifier.txt", 0, Expected, "" };
    CheckTool(L"where", &Test, 1);
    Test = (TOOL_TEST){ L"/f /r C where-qualifier.txt", 0, Expected, "" };
    CheckTool(L"where", &Test, 1);

    LeaveTestFolder();
    DeleteTestFolder(Folder);
}
