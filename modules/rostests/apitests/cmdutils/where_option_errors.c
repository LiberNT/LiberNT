/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test WHERE argument validation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "run.h"

#define EMPTY_PATTERN "ERROR: Value for default option cannot be empty.\r\nType \"WHERE /?\" for usage.\r\n"
#define EMPTY_RECURSIVE "ERROR: Value for '/R' option cannot be empty.\r\nType \"WHERE /?\" for usage.\r\n"
#define FILE_NOT_FOUND "ERROR: The system cannot find the file specified.\r\r\n"
#define PATH_NOT_FOUND "ERROR: The system cannot find the path specified.\r\r\n"
#define INVALID_DIRECTORY "ERROR: Invalid directory specified.\r\n"
#define INVALID_OPTION(Option) "ERROR: Invalid argument or option - '" Option "'.\r\nType \"WHERE /?\" for usage help.\r\n"
#define MISSING_RECURSIVE "ERROR: Invalid syntax. Value expected for '/R'.\r\nType \"WHERE /?\" for usage.\r\n"
#define MISSING_DEFAULT "ERROR: Invalid syntax. Default argument is missing.\r\nType \"WHERE /?\" for usage.\r\n"

START_TEST(where_option_errors)
{
    static const TOOL_TEST Tests[] =
    {
        { L"\"\"", 2, "", EMPTY_PATTERN },
        { L"\" \"", 2, "", EMPTY_PATTERN },
        { L"\"\t\"", 2, "", EMPTY_PATTERN },
        { L"\" \t \"", 2, "", EMPTY_PATTERN },
        { L"\"\" \"\"", 2, "", EMPTY_PATTERN },
        { L"/F \"\" where-option-fixture.txt", 2, "", EMPTY_PATTERN },
        { L"/F where-option-fixture.txt \"\"", 2, "", EMPTY_PATTERN },
        { L"/Q \"\" where-option-fixture.txt", 2, "", EMPTY_PATTERN },
        { L"/R . \"\"", 2, "", EMPTY_PATTERN },
        { L"/? \"\"", 2, "", EMPTY_PATTERN },
        { L"\"\" /invalid", 2, "", EMPTY_PATTERN },
        { L"/invalid \"\"", 2, "", EMPTY_PATTERN },
        { L"/Q /R does-not-exist \"\"", 2, "", EMPTY_PATTERN },
        { L"/Q /R \"\" where-option-fixture.txt", 2, "", EMPTY_RECURSIVE },
        { L"/Q /R \" . \" where-option-fixture.txt", 0, "", "" },
        { L"/Q \" where-option-fixture.txt\"", 0, "", "" },
        { L"/Q \"where-option-fixture.txt \"", 0, "", "" },
        { L"/Q where-option-fixture.txt", 0, "", "" },
        { L"/Q /R does-not-exist where-option-fixture.txt", 2, "", FILE_NOT_FOUND },
        { L"/R does-not-exist where-option-fixture.txt", 2, "", FILE_NOT_FOUND },
        { L"/Q /R does-not-exist $PATH:where-option-fixture.txt", 2, "", FILE_NOT_FOUND },
        { L"/Q /R no-such-dir\\no-such-child where-option-fixture.txt", 2, "", PATH_NOT_FOUND },
        { L"/Q /R where-option-fixture.txt where-option-fixture.txt", 2, "", INVALID_DIRECTORY },
        { L"/Q /R \" where-option-fixture.txt \" where-option-fixture.txt", 2, "", INVALID_DIRECTORY },
        { L"/Q /R \"missing;dir\" where-option-fixture.txt", 2, "", FILE_NOT_FOUND },
        { L"/Q /R \"semi;dir\" where-option-semi.txt", 0, "", "" },
        { L"/Q /R . where-option-fixture.txt", 0, "", "" },
        { L"/Q /invalid", 2, "", INVALID_OPTION("/invalid") },
        { L"/Q /X where-option-fixture.txt", 2, "", INVALID_OPTION("/X") },
        { L"/Q / where-option-fixture.txt", 2, "", INVALID_OPTION("/") },
        { L"\" /Q \" where-option-fixture.txt", 2, "", INVALID_OPTION("/Q") },
        { L"\"\t/Q\t\" where-option-fixture.txt", 2, "", INVALID_OPTION("/Q") },
        { L"/Q -X", 0, "", "" },
        { L"/Q -", 0, "", "" },
        { L"/Q /R", 2, "", MISSING_RECURSIVE },
        { L"/R /Q where-option-fixture.txt", 2, "", MISSING_RECURSIVE },
        { L"/Q /R /R \"\"", 2, "", MISSING_RECURSIVE },
        { L"/F", 2, "", MISSING_DEFAULT },
        { L"/Q", 2, "", MISSING_DEFAULT },
        { L"/T", 2, "", MISSING_DEFAULT },
        { L"/R .", 2, "", MISSING_DEFAULT },
        { L"/Q /R does-not-exist", 2, "", MISSING_DEFAULT },
    };
    WCHAR Folder[MAX_PATH];

    if (!CreateTestFolder(Folder))
        return;
    CreateTestFile(Folder, L"where-option-fixture.txt", "match");
    CreateTestFile(Folder, L"-X", "dash match");
    CreateTestFile(Folder, L"-", "dash match");
    CreateTestFile(Folder, L"semi;dir", NULL);
    CreateTestFile(Folder, L"semi;dir\\where-option-semi.txt", "match");
    EnterTestFolder(Folder);
    CheckTool(L"where", Tests, ARRAYSIZE(Tests));
    ok(DeleteFileW(L"semi;dir\\where-option-semi.txt"), "Could not delete test file: %lu\n", GetLastError());
    ok(RemoveDirectoryW(L"semi;dir"), "Could not remove test directory: %lu\n", GetLastError());
    LeaveTestFolder();
    DeleteTestFolder(Folder);
}
