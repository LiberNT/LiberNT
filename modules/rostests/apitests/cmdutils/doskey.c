/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise DOSKEY macro creation, listing and removal on a shared console
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "run.h"

static VOID
CheckMacros(PCWSTR Arguments, PCSTR Expected)
{
    DWORD Result;
    BOOL Ran = RunToolWithKeys(L"doskey", Arguments, L"", L"", &Result);

    ok(Ran && Result == 0, "doskey %ls returned %lu\n", Arguments, Result);
    ok(!strcmp(Output, Expected), "doskey %ls wrote '%s', expected '%s'\n", Arguments, Output, Expected);
    ok(!Errors[0], "doskey %ls reported '%s'\n", Arguments, Errors);
}

START_TEST(doskey)
{
    WCHAR Folder[MAX_PATH];
    DWORD Result;

    if (!GetConsoleCP())
    {
        skip("An attached console is required\n");
        return;
    }
    CheckMacros(L"/exename=lnt-test.exe greet=echo hello $*", "");
    CheckMacros(L"/macros:lnt-test.exe", "greet=echo hello $*\r\n");
    CheckMacros(L"/EXENAME=lnt-other.exe greet=echo other", "");
    CheckMacros(L"/EXENAME=lnt-test.exe greet=echo a=b", "");
    CheckMacros(L"/EXENAME=lnt-test.exe /MACROS", "greet=echo a=b\r\n");
    CheckMacros(L"/exename=lnt-test.exe greet=", "");
    CheckMacros(L"/macros:lnt-test.exe", "");
    CheckMacros(L"/macros:lnt-other.exe", "greet=echo other\r\n");
    CheckMacros(L"/exename=lnt-other.exe greet=", "");
    if (CreateTestFolder(Folder))
    {
        CreateTestFile(Folder, L"macros.txt", "greet=echo new value\r\n");
        EnterTestFolder(Folder);
        CheckMacros(L"/exename=lnt-test.exe /macrofile=macros.txt", "");
        CheckMacros(L"/m:lnt-test.exe", "greet=echo new value\r\n");
        CheckMacros(L"/exename=lnt-test.exe greet=", "");
        LeaveTestFolder();
        DeleteTestFolder(Folder);
    }
    Result = RunTool(L"doskey", L"/invalid", NULL);
    ok(!Result && !Errors[0] && OutputLength, "Invalid switch returned %lu: %s\n", Result, Errors);
    if (IsEnglish())
        ok(!strcmp(Output, "Invalid macro definition.\r\n"), "Unexpected diagnostic: %s\n", Output);
}
