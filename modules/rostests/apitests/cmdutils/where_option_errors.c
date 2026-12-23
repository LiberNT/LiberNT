/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test WHERE argument validation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "run.h"

#define EMPTY_PATTERN "ERROR: Value for default option cannot be empty.\r\nType \"WHERE /?\" for usage.\r\n"
#define EMPTY_RECURSIVE "ERROR: Value for '/R' option cannot be empty.\r\nType \"WHERE /?\" for usage.\r\n"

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
    };
    WCHAR Folder[MAX_PATH];

    if (!CreateTestFolder(Folder))
        return;
    CreateTestFile(Folder, L"where-option-fixture.txt", "match");
    EnterTestFolder(Folder);
    CheckTool(L"where", Tests, ARRAYSIZE(Tests));
    LeaveTestFolder();
    DeleteTestFolder(Folder);
}
