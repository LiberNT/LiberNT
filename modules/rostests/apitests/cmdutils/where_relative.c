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
