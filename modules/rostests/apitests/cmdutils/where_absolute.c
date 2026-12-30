/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test drive-qualified patterns passed to where
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "run.h"

#define NOT_FOUND "INFO: Could not find files for the given pattern(s).\r\n"
#define BAD_PATH "ERROR: Invalid pattern is specified in \"path:pattern\".\r\n"
#define BAD_RECURSIVE_PATH "ERROR: \"path:pattern\" format cannot be used with /R.\r\n"

START_TEST(where_absolute)
{
    static const struct
    {
        PCWSTR Format;
        PCSTR Error;
    } Invalid[] =
    {
        { L"/f \"%ls\\where absolute fixture.txt\"", BAD_PATH },
        { L"/q \"%ls\\where absolute fixture.txt\"", BAD_PATH },
        { L"/f \"%ls\\where absolute fixture.txt\" \"where absolute fixture.txt\"", BAD_PATH },
        { L"/f \"where absolute fixture.txt\" \"%ls\\where absolute fixture.txt\"", BAD_PATH },
        { L"/f /r . \"%ls\\where absolute fixture.txt\"", BAD_RECURSIVE_PATH },
        { L"/q /r . \"%ls\\where absolute fixture.txt\"", BAD_RECURSIVE_PATH },
    };
    WCHAR Folder[MAX_PATH], Arguments[MAX_PATH * 2];
    CHAR Expected[4 * MAX_PATH + 40];
    TOOL_TEST Test;
    DWORD Index;

    if (!CreateTestFolder(Folder))
        return;
    CreateTestFile(Folder, L"where absolute fixture.txt", "root");
    EnterTestFolder(Folder);
    for (Index = 0; Index < ARRAYSIZE(Invalid); ++Index)
    {
        _snwprintf(Arguments, ARRAYSIZE(Arguments), Invalid[Index].Format, Folder);
        Test = (TOOL_TEST){ Arguments, 2, "", Invalid[Index].Error };
        CheckTool(L"where", &Test, 1);
    }

    _snwprintf(Arguments, ARRAYSIZE(Arguments), L"/f \"%ls:where absolute fixture.txt\"", Folder);
    sprintf(Expected, "\"%ls\\where absolute fixture.txt\"\r\n", Folder);
    Test = (TOOL_TEST){ Arguments, 0, Expected, "" };
    CheckTool(L"where", &Test, 1);

    Test = (TOOL_TEST){ L"/f /r . \"where absolute fixture.txt\"", 0, Expected, "" };
    CheckTool(L"where", &Test, 1);

    _snwprintf(Arguments, ARRAYSIZE(Arguments), L"/f \"%.2lswhere absolute fixture.txt\"", Folder);
    Test = (TOOL_TEST){ Arguments, 1, "", NOT_FOUND };
    CheckTool(L"where", &Test, 1);

    LeaveTestFolder();
    DeleteTestFolder(Folder);
}
