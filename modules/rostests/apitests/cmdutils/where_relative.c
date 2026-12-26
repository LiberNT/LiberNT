/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test relative and mixed search patterns passed to where
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "run.h"

#define NOT_FOUND "INFO: Could not find files for the given pattern(s).\r\n"
#define PATTERN_NOT_FOUND(Pattern) "INFO: Could not find \"" Pattern "\".\r\n"

START_TEST(where_relative)
{
    static const TOOL_TEST NoMatches[] =
    {
        { L"/f \"sub folder\\where-relative-child.txt\"", 1, "", NOT_FOUND },
        { L"/f \"sub folder/where-relative-child.txt\"", 1, "", NOT_FOUND },
        { L"/f .\\where-relative-hit.txt", 1, "", NOT_FOUND },
        { L"/f /r . \"sub folder\\where-relative-child.txt\"", 1, "", NOT_FOUND },
        { L"/f where-relative-missing-a.txt where-relative-missing-b.txt", 1, "", NOT_FOUND },
        { L"/q \"sub folder\\where-relative-child.txt\"", 1, "", "" },
        { L"/q \"sub folder\\where-relative-child.txt\" where-relative-hit.txt", 0, "", "" },
    };
    static const struct
    {
        PCWSTR Arguments;
        PCSTR Errors;
    } Mixed[] =
    {
        { L"/f \"sub folder\\where-relative-child.txt\" where-relative-hit.txt",
          PATTERN_NOT_FOUND("sub folder\\where-relative-child.txt") },
        { L"/f where-relative-hit.txt \"sub folder\\where-relative-child.txt\"",
          PATTERN_NOT_FOUND("sub folder\\where-relative-child.txt") },
        { L"/f \"sub folder/where-relative-child.txt\" where-relative-hit.txt",
          PATTERN_NOT_FOUND("sub folder/where-relative-child.txt") },
        { L"/f /r . \"sub folder\\where-relative-child.txt\" where-relative-hit.txt",
          PATTERN_NOT_FOUND("sub folder\\where-relative-child.txt") },
        { L"/f where-relative-missing-a.txt where-relative-hit.txt",
          PATTERN_NOT_FOUND("where-relative-missing-a.txt") },
        { L"/f where-relative-hit.txt where-relative-missing-a.txt",
          PATTERN_NOT_FOUND("where-relative-missing-a.txt") },
        { L"/f where-relative-missing-a.txt where-relative-hit.txt where-relative-missing-a.txt",
          PATTERN_NOT_FOUND("where-relative-missing-a.txt") },
        { L"/f where-relative-missing-a.txt where-relative-hit.txt WHERE-RELATIVE-MISSING-A.TXT",
          PATTERN_NOT_FOUND("where-relative-missing-a.txt") },
        { L"/f where-relative-missing-b.txt where-relative-hit.txt where-relative-missing-a.txt",
          PATTERN_NOT_FOUND("where-relative-missing-b.txt") PATTERN_NOT_FOUND("where-relative-missing-a.txt") },
        { L"/f \"sub folder:where-relative-missing-a.txt\" where-relative-hit.txt",
          PATTERN_NOT_FOUND("sub folder:where-relative-missing-a.txt") },
        { L"/f \"sub folder:subdir/where-relative-child.txt\" where-relative-hit.txt",
          PATTERN_NOT_FOUND("sub folder:subdir/where-relative-child.txt") },
        { L"/f \"sub folder:subdir\\where-relative-child.txt\" where-relative-hit.txt",
          PATTERN_NOT_FOUND("sub folder:subdir\\where-relative-child.txt") },
        { L"/f where-relative-hit.txt where-relative-hit.txt", "" },
        { L"/f where-relative-hit.txt WHERE-RELATIVE-HIT.TXT", "" },
    };
    WCHAR Folder[MAX_PATH];
    CHAR Path[4 * MAX_PATH], Expected[2 * sizeof(Path) + 128];
    TOOL_TEST Test;
    DWORD Index;
    BOOL Created;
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

    EnterTestFolder(Folder);
    Created = CreateDirectoryW(L"sub folder", NULL);
    ok(Created, "Could not create search directory: %lu\n", GetLastError());
    if (Created)
    {
        CreateTestFile(Folder, L"where-relative-hit.txt", "root match");
        CreateTestFile(Folder, L"where-relative-child.txt", "different root file");
        CreateTestFile(Folder, L"sub folder\\where-relative-child.txt", "child match");

        CheckTool(L"where", NoMatches, ARRAYSIZE(NoMatches));
        sprintf(Expected, "\"%s\\where-relative-hit.txt\"\r\n", Path);
        for (Index = 0; Index < ARRAYSIZE(Mixed); ++Index)
        {
            Test = (TOOL_TEST){ Mixed[Index].Arguments, 0, Expected, Mixed[Index].Errors };
            CheckTool(L"where", &Test, 1);
        }

        sprintf(Expected, "\"%s\\where-relative-hit.txt\"\r\n\"%s\\where-relative-hit.txt\"\r\n", Path, Path);
        Test = (TOOL_TEST){ L"/f where-relative-hit.txt where-relative-h*.txt", 0, Expected, "" };
        CheckTool(L"where", &Test, 1);

        sprintf(Expected, "\"%s\\sub folder\\where-relative-child.txt\"\r\n", Path);
        Test = (TOOL_TEST){ L"/f \"sub folder:where-relative-child.txt\"", 0, Expected, "" };
        CheckTool(L"where", &Test, 1);
        Test = (TOOL_TEST){ L"/f /r \"sub folder\" where-relative-child.txt", 0, Expected, "" };
        CheckTool(L"where", &Test, 1);

        ok(DeleteFileW(L"sub folder\\where-relative-child.txt"), "Could not delete child fixture: %lu\n", GetLastError());
        ok(RemoveDirectoryW(L"sub folder"), "Could not remove search directory: %lu\n", GetLastError());
    }
    LeaveTestFolder();
    DeleteTestFolder(Folder);
}

START_TEST(where_recursive_case)
{
    static const struct
    {
        PCWSTR Arguments;
        PCSTR Match;
    } Tests[] =
    {
        { L"/r MIXEDCASE one.whr", "MIXEDCASE\\One.whr" },
        { L"/r MIXEDCAS two.whr", "MixedCas\\Two.whr" },
        { L"/r mixedcase one.whr", "mixedcase\\One.whr" },
        { L"/r MIXEDCAS.TXT one.whr", "MixedCas.txt\\One.whr" },
        { L"/r MIXEDCASE.A one.whr", "MIXEDCASE.A\\One.whr" },
        { L"/r MIXED.XYZW one.whr", "MIXED.XYZW\\One.whr" },
        { L"/r \"SUB DIR\" one.whr", "Sub Dir\\One.whr" },
        { L"/r MIXEDCASE\\MIXEDCAS two.whr", "MIXEDCASE\\MixedCas\\Two.whr" },
        { L"/r MIXEDCASE two.whr", "MIXEDCASE\\MixedCas\\Two.whr" },
    };
    WCHAR Folder[MAX_PATH];
    CHAR Expected[4 * MAX_PATH + 64];
    ULONG Index;

    if (!CreateTestFolder(Folder))
        return;
    CreateTestFile(Folder, L"MixedCase", NULL);
    CreateTestFile(Folder, L"MixedCase\\One.whr", "");
    CreateTestFile(Folder, L"MixedCas", NULL);
    CreateTestFile(Folder, L"MixedCas\\Two.whr", "");
    CreateTestFile(Folder, L"MixedCas.txt", NULL);
    CreateTestFile(Folder, L"MixedCas.txt\\One.whr", "");
    CreateTestFile(Folder, L"MixedCase.a", NULL);
    CreateTestFile(Folder, L"MixedCase.a\\One.whr", "");
    CreateTestFile(Folder, L"Mixed.xyzw", NULL);
    CreateTestFile(Folder, L"Mixed.xyzw\\One.whr", "");
    CreateTestFile(Folder, L"Sub Dir", NULL);
    CreateTestFile(Folder, L"Sub Dir\\One.whr", "");
    CreateTestFile(Folder, L"MixedCase\\MixedCas", NULL);
    CreateTestFile(Folder, L"MixedCase\\MixedCas\\Two.whr", "");
    EnterTestFolder(Folder);
    for (Index = 0; Index < ARRAYSIZE(Tests); ++Index)
    {
        DWORD Result = RunTool(L"where", Tests[Index].Arguments, NULL);

        sprintf(Expected, "%ls\\%s\r\n", Folder, Tests[Index].Match);
        ok(!Result, "where %ls returned %lu\n", Tests[Index].Arguments, Result);
        ok(!strcmp(Output, Expected), "where %ls wrote '%s', expected '%s'\n", Tests[Index].Arguments, Output, Expected);
        ok(!Errors[0], "where %ls reported '%s'\n", Tests[Index].Arguments, Errors);
    }
    LeaveTestFolder();
    DeleteTestFolder(Folder);
}
