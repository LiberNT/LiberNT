/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the chkdsk command
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "run.h"

static VOID
CheckCase(PCWSTR Arguments, DWORD ExpectedResult, BOOL ExpectUsage)
{
    DWORD Result;
    BOOL Usage;

    Result = RunTool(L"chkdsk", Arguments, NULL);
    ok(Result == ExpectedResult, "chkdsk %ls returned %lu\n", Arguments, Result);
    ok(Output[0] != '\0', "chkdsk %ls wrote nothing\n", Arguments);
    ok(!Errors[0], "chkdsk %ls reported '%s'\n", Arguments, Errors);
    if (!IsEnglish())
        return;
    Usage = strstr(Output, "Usage:") != NULL || strstr(Output, "CHKDSK") != NULL;
    ok(Usage == ExpectUsage, "chkdsk %ls usage=%d output '%.80s'\n", Arguments, Usage, Output);
}

START_TEST(chkdsk)
{
    CheckCase(L"/?", 3, TRUE);
    CheckCase(L"/? x", 3, TRUE);
    CheckCase(L"Q: /?", 3, TRUE);
    CheckCase(L"x /?", 3, TRUE);
    CheckCase(L"/? /Z", 3, FALSE);
    CheckCase(L"/? /Vextra", 3, FALSE);
    CheckCase(L"/Vextra /?", 3, FALSE);
    CheckCase(L"/? x y", 3, FALSE);
    CheckCase(L"x y /?", 3, FALSE);
    CheckCase(L"/? /F /R", 3, TRUE);
    CheckCase(L"/R /F /?", 3, TRUE);
    CheckCase(L"/? /C /C", 3, FALSE);
    CheckCase(L"x", 3, FALSE);
    CheckCase(L"/Z", 3, FALSE);
    CheckCase(L"/Z /?", 3, FALSE);
    CheckCase(L"-?", 3, FALSE);
    CheckCase(L"-F Q:", 3, FALSE);
}
