/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     WHERE environment search tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "run.h"

#define NO_MATCHES "INFO: Could not find files for the given pattern(s).\r\n"
#define MISSING_PATH "ERROR: Environment variable \"PATH\" is not found.\r\n" NO_MATCHES
#define TEST_VARIABLE L"LIBERNT_WHERE_TEST_PATH"

static BOOL
SaveVariable(PCWSTR Name, PWSTR *Value)
{
    DWORD Length;

    *Value = NULL;
    SetLastError(ERROR_SUCCESS);
    Length = GetEnvironmentVariableW(Name, NULL, 0);
    if (!Length)
        return GetLastError() == ERROR_ENVVAR_NOT_FOUND;
    *Value = malloc(Length * sizeof(WCHAR));
    if (!*Value)
        return FALSE;
    return GetEnvironmentVariableW(Name, *Value, Length) == Length - 1;
}

static BOOL
SetVariable(PCWSTR Name, PCWSTR Value)
{
    BOOL Success = SetEnvironmentVariableW(Name, Value);
    if (!Success && !Value && GetLastError() == ERROR_ENVVAR_NOT_FOUND)
        Success = TRUE;
    ok(Success, "could not set %ls: %lu\n", Name, GetLastError());
    return Success;
}

static VOID
Check(PCWSTR Arguments, DWORD Result, PCSTR OutputText, PCSTR ErrorText)
{
    TOOL_TEST Test = { Arguments, Result, OutputText, ErrorText };
    CheckTool(L"where", &Test, 1);
}

static VOID
TestPath(PCSTR Root, PCSTR Child, PCSTR Space)
{
    if (!SetVariable(L"PATHEXT", L".TXT") ||
        !SetVariable(TEST_VARIABLE, L".") ||
        !SetVariable(L"PATH", NULL))
        return;

    Check(L"/f where-env-root.txt", 1, "", MISSING_PATH);
    Check(L"/q where-env-root.txt", 1, "", "");
    Check(L"/f where-env-missing.txt", 1, "", MISSING_PATH);
    Check(L"/f .\\:where-env-root.txt", 0, Root, "");
    Check(L"/f $LIBERNT_WHERE_TEST_PATH:where-env-root.txt", 0, Root, "");
    Check(L"/f /r . where-env-root.txt", 0, Root, "");

    if (SetVariable(L"PATH", L""))
    {
        Check(L"/f where-env-root.txt", 1, "", MISSING_PATH);
        Check(L"/q where-env-root.txt", 1, "", "");
    }

    if (SetVariable(L"PATH", L"child"))
    {
        Check(L"/f where-env-root.txt", 0, Root, "");
        Check(L"/f where-env-child.txt", 0, Child, "");
    }
    if (SetVariable(L"PATH", L";"))
        Check(L"/f where-env-root.txt", 0, Root, "");

    if (SetVariable(L"PATH", L"space dir"))
        Check(L"/f where-env-child.txt", 0, Space, "");
    if (SetVariable(L"PATH", L"\"space dir\""))
        Check(L"/f where-env-child.txt", 1, "", NO_MATCHES);
    if (SetVariable(L"PATH", L"\"space dir\";child"))
        Check(L"/f where-env-child.txt", 0, Child, "");

    if (SetVariable(TEST_VARIABLE, L"space dir"))
        Check(L"/f $LIBERNT_WHERE_TEST_PATH:where-env-child.txt", 0, Space, "");
    if (SetVariable(TEST_VARIABLE, L"\"space dir\""))
        Check(L"/f $LIBERNT_WHERE_TEST_PATH:where-env-child.txt", 1, "", NO_MATCHES);
    if (SetVariable(TEST_VARIABLE, L"\"space dir\";child"))
        Check(L"/f $LIBERNT_WHERE_TEST_PATH:where-env-child.txt", 0, Child, "");
    if (SetVariable(TEST_VARIABLE, L";child;;CHILD"))
        Check(L"/f $LIBERNT_WHERE_TEST_PATH:where-env-child.txt", 0, Child, "");

    Check(L"/f \"space dir:where-env-child.txt\"", 0, Space, "");
}

static VOID
TestExtensions(PCSTR Root, PCSTR Suffix, PCSTR Plain)
{
    if (!SetVariable(L"PATH", L".") || !SetVariable(L"PATHEXT", NULL))
        return;
    Check(L"/f where-env-suffix", 1, "", NO_MATCHES);
    Check(L"/q where-env-suffix", 1, "", "");
    Check(L"/f where-env-suffix.cmd", 0, Suffix, "");
    Check(L"/f where-env-plain", 0, Plain, "");
    Check(L"/f where-env-root", 1, "", NO_MATCHES);

    if (SetVariable(L"PATHEXT", L""))
    {
        Check(L"/f where-env-suffix", 1, "", NO_MATCHES);
        Check(L"/f where-env-plain", 0, Plain, "");
    }

    if (SetVariable(L"PATHEXT", L".CMD"))
    {
        Check(L"/f where-env-suffix", 0, Suffix, "");
        Check(L"/q where-env-suffix", 0, "", "");
        Check(L"/f where-env-root", 1, "", NO_MATCHES);
    }
    if (SetVariable(L"PATHEXT", L".TXT"))
    {
        Check(L"/f where-env-root", 0, Root, "");
        Check(L"/f where-env-suffix", 1, "", NO_MATCHES);
        Check(L"/f where-env-suffix.cmd", 0, Suffix, "");
    }
    if (SetVariable(L"PATHEXT", L";;"))
        Check(L"/f where-env-suffix", 1, "", NO_MATCHES);
}

START_TEST(where_environment)
{
    static const PCWSTR Variables[] = { L"PATH", L"PATHEXT", TEST_VARIABLE };
    PWSTR Saved[ARRAYSIZE(Variables)] = { NULL };
    WCHAR Folder[MAX_PATH];
    CHAR Path[4 * MAX_PATH];
    CHAR Root[sizeof(Path) + 50], Child[sizeof(Path) + 50], Space[sizeof(Path) + 50];
    CHAR Suffix[sizeof(Path) + 50], Plain[sizeof(Path) + 50];
    ULONG Index;
    BOOL Success;
    int Length;

    for (Index = 0; Index < ARRAYSIZE(Variables); Index++)
    {
        Success = SaveVariable(Variables[Index], &Saved[Index]);
        ok(Success, "could not save %ls\n", Variables[Index]);
        if (!Success)
            goto FreeSaved;
    }

    if (!CreateTestFolder(Folder))
        goto FreeSaved;
    Length = WideCharToMultiByte(CP_ACP, 0, Folder, -1, Path, ARRAYSIZE(Path), NULL, NULL);
    ok(Length > 0, "could not convert the where fixture path\n");
    if (!Length)
        goto DeleteFolder;
    sprintf(Root, "\"%s\\where-env-root.txt\"\r\n", Path);
    sprintf(Child, "\"%s\\child\\where-env-child.txt\"\r\n", Path);
    sprintf(Space, "\"%s\\space dir\\where-env-child.txt\"\r\n", Path);
    sprintf(Suffix, "\"%s\\where-env-suffix.cmd\"\r\n", Path);
    sprintf(Plain, "\"%s\\where-env-plain\"\r\n", Path);

    CreateTestFile(Folder, L"where-env-root.txt", "root");
    CreateTestFile(Folder, L"where-env-suffix.cmd", "fixture");
    CreateTestFile(Folder, L"where-env-plain", "plain");
    CreateTestFile(Folder, L"child", NULL);
    CreateTestFile(Folder, L"space dir", NULL);
    CreateTestFile(Folder, L"child\\where-env-child.txt", "child");
    CreateTestFile(Folder, L"space dir\\where-env-child.txt", "space");

    EnterTestFolder(Folder);
    TestPath(Root, Child, Space);
    TestExtensions(Root, Suffix, Plain);
    LeaveTestFolder();
    for (Index = 0; Index < ARRAYSIZE(Variables); Index++)
        SetVariable(Variables[Index], Saved[Index]);

DeleteFolder:
    DeleteTestFolder(Folder);
FreeSaved:
    for (Index = 0; Index < ARRAYSIZE(Variables); Index++)
        free(Saved[Index]);
}
