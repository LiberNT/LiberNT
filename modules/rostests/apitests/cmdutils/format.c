/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the format command
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "run.h"

static VOID
CheckCase(PCWSTR Arguments, DWORD ExpectedResult, BOOL ExpectUsage)
{
    DWORD Result;
    BOOL Usage;

    Result = RunTool(L"format.com", Arguments, NULL);
    ok(Result == ExpectedResult, "format %ls returned %lu\n", Arguments, Result);
    ok(Output[0] != '\0', "format %ls wrote nothing\n", Arguments);
    ok(!Errors[0], "format %ls reported '%s'\n", Arguments, Errors);
    if (!IsEnglish())
        return;
    Usage = strstr(Output, "Usage:") != NULL || strstr(Output, "FORMAT") != NULL;
    ok(Usage == ExpectUsage, "format %ls usage=%d output '%.80s'\n", Arguments, Usage, Output);
}

START_TEST(format)
{
    CheckCase(L"/?", 0, TRUE);
    CheckCase(L"/? x", 0, TRUE);
    CheckCase(L"Q: /?", 0, TRUE);
    CheckCase(L"x /?", 0, TRUE);
    CheckCase(L"/? /Z", 4, FALSE);
    CheckCase(L"/Z", 4, FALSE);
    CheckCase(L"/Z /?", 4, FALSE);
    CheckCase(L"", 1, FALSE);
    CheckCase(L"-?", 1, FALSE);
    CheckCase(L"-Q Q:", 4, FALSE);
}
