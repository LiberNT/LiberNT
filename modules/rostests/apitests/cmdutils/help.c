/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise help.exe independently of the command interpreter's HELP command
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "run.h"

START_TEST(help)
{
    static const PCWSTR Topics[] = { L"AtTrIb", L"xcopy" };
    static CHAR Usage[sizeof(Output)];
    ULONG Index;
    DWORD Result;

    for (Index = 0; Index < ARRAYSIZE(Topics); ++Index)
    {
        Result = RunTool(Topics[Index], L"/?", NULL);
        ok(Result == 0 && OutputLength, "%ls /? returned %lu, %lu bytes\n", Topics[Index], Result, OutputLength);
        if (Result || !OutputLength)
            continue;
        memcpy(Usage, Output, OutputLength + 1);
        Result = RunTool(L"help", Topics[Index], NULL);
        ok(Result == 1, "help %ls returned %lu\n", Topics[Index], Result);
        ok(!strcmp(Usage, Output), "help %ls differs from /?\n", Topics[Index]);
        ok(!Errors[0], "help %ls reported %s\n", Topics[Index], Errors);
    }
    Result = RunTool(L"help", L"dir", NULL);
    ok(Result == 1 && OutputLength && !Errors[0], "help dir returned %lu, %lu bytes, %s\n", Result, OutputLength, Errors);
    if (IsEnglish())
        ok(strstr(Output, "DIR") != NULL, "Missing DIR synopsis\n");

    Result = RunTool(L"help", L"no-such-topic", NULL);
    ok(!Result && !Errors[0] && strstr(Output, "no-such-topic"), "Unknown topic returned %lu: %s\n", Result, Output);
    Result = RunTool(L"help", L"", NULL);
    ok(Result == 1, "The command index returned %lu\n", Result);
    ok(OutputLength && !Errors[0], "Empty command index or unexpected errors: %s\n", Errors);
    if (IsEnglish())
    {
        ok(strstr(Output, "ATTRIB") != NULL, "Missing ATTRIB topic\n");
        ok(strstr(Output, "XCOPY") != NULL, "Missing XCOPY topic\n");
        ok(strstr(Output, "DOSKEY") != NULL, "Missing DOSKEY topic\n");
    }
}
