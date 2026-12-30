/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test quoted metadata output from where
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "run.h"

static const WCHAR FileName[] = L"where fixture sample.txt";
static const CHAR FileContents[] = "sample\r\n";

static VOID
CheckDetailedMatch(PCSTR Path)
{
    static const PCWSTR Arguments[] =
    {
        L"/f /t \"where fixture sample.txt\"",
        L"/t /f \"where fixture sample.txt\"",
    };
    CHAR Expected[4 * MAX_PATH + 256];
    PCSTR Start;
    PSTR SizeEnd;
    DWORD Result, Index;
    BOOL Matched;
    int Length;

    Result = RunTool(L"where", L"/t \"where fixture sample.txt\"", NULL);
    ok(Result == 0, "where /t returned %lu\n", Result);
    ok(!Errors[0], "where /t reported '%s'\n", Errors);
    Start = strstr(Output, Path);
    Matched = Start && Start > Output && Start[-1] == ' ' &&
              !strcmp(Start + strlen(Path), "\r\n");
    ok(Matched, "where /t wrote '%s'\n", Output);
    if (!Matched)
        return;
    ok(strtoul(Output, &SizeEnd, 10) == sizeof(FileContents) - 1 &&
       SizeEnd > Output && SizeEnd < Start, "Unexpected size in '%s'\n", Output);

    Length = _snprintf(Expected, ARRAYSIZE(Expected), "%.*s\"%s\"\r\n", (int)(Start - Output), Output, Path);
    ok(Length > 0 && Length < (int)ARRAYSIZE(Expected), "Could not format the quoted detail line\n");
    if (Length <= 0 || Length >= (int)ARRAYSIZE(Expected))
        return;

    for (Index = 0; Index < ARRAYSIZE(Arguments); ++Index)
    {
        Result = RunTool(L"where", Arguments[Index], NULL);
        ok(Result == 0, "where %ls returned %lu\n", Arguments[Index], Result);
        ok(!Errors[0], "where %ls reported '%s'\n", Arguments[Index], Errors);
        ok(!strcmp(Output, Expected), "where %ls wrote '%s', expected '%s'\n", Arguments[Index], Output, Expected);
    }
}

START_TEST(where)
{
    static const TOOL_TEST QuietTests[] =
    {
        { L"/q /f /t \"where fixture sample.txt\"", 0, "", "" },
        { L"/q /f /t \"where fixture absent.txt\"", 1, "", "" },
    };
    WCHAR Folder[MAX_PATH], FullPath[MAX_PATH];
    CHAR Path[4 * MAX_PATH], Expected[sizeof(Path) + 4];
    DWORD Result;
    int Length;

    if (!CreateTestFolder(Folder))
        return;
    Length = _snwprintf(FullPath, ARRAYSIZE(FullPath), L"%ls\\%ls", Folder, FileName);
    if (Length > 0 && Length < (int)ARRAYSIZE(FullPath))
        Length = WideCharToMultiByte(CP_ACP, 0, FullPath, -1, Path, ARRAYSIZE(Path), NULL, NULL);
    else
        Length = 0;
    ok(Length > 0, "Could not convert the where fixture path\n");
    if (Length > 0)
    {
        CreateTestFile(Folder, FileName, FileContents);
        EnterTestFolder(Folder);
        sprintf(Expected, "\"%s\"\r\n", Path);
        Result = RunTool(L"where", L"/f \"where fixture sample.txt\"", NULL);
        ok(Result == 0, "where /f returned %lu\n", Result);
        ok(!Errors[0], "where /f reported '%s'\n", Errors);
        ok(!strcmp(Output, Expected), "where /f wrote '%s', expected '%s'\n", Output, Expected);
        CheckDetailedMatch(Path);
        CheckTool(L"where", QuietTests, ARRAYSIZE(QuietTests));
        LeaveTestFolder();
    }
    DeleteTestFolder(Folder);
}
