/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise the marker and process forms used by the application launchers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "run.h"
#include <strsafe.h>

START_TEST(dbgprint)
{
    static const TOOL_TEST Cases[] =
    {
        { L"TRACE_MARKER one \"two three\"", 0, "TRACE_MARKER one two three\r\n\r\n", "" },
        { L"--process \"echo TRACE_CHILD\"", 0, "TRACE_CHILD\r\n", "" },
        { L"--process \"echo TRACE_ERR 1>&2\"", 0, "", "TRACE_ERR \r\n" },
        { L"--process \"echo TRACE_FIRST & echo TRACE_LAST\"", 0, "TRACE_FIRST \r\nTRACE_LAST\r\n", "" },
        { L"--process \"cmd.exe /d /c exit 42\"", 42, "", "" },
    };
    static const WCHAR Prefix[] = L"--process \"echo ";
    static const WCHAR Suffix[] = L"_TRACE_END\"";
    enum { PayloadLength = 1200 };
    WCHAR Arguments[ARRAYSIZE(Prefix) - 1 + PayloadLength + ARRAYSIZE(Suffix)];
    WCHAR Path[MAX_PATH];
    UINT Length = GetSystemDirectoryW(Path, ARRAYSIZE(Path));
    DWORD Result;
    ULONG Index;

    if (!Length || Length >= ARRAYSIZE(Path) || FAILED(StringCchCatW(Path, ARRAYSIZE(Path), L"\\dbgprint.exe")))
    {
        ok(0, "Cannot build the path to dbgprint.exe\n");
        return;
    }
    if (GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND)
    {
        skip("The LiberNT debug output utility is unavailable\n");
        return;
    }
    CheckTool(L"dbgprint", Cases, ARRAYSIZE(Cases));

    /* A line longer than a single DbgPrintEx message must still reach stdout intact. */
    wcscpy(Arguments, Prefix);
    for (Index = 0; Index < PayloadLength; ++Index)
        Arguments[ARRAYSIZE(Prefix) - 1 + Index] = L'A' + Index % 26;
    wcscpy(Arguments + ARRAYSIZE(Prefix) - 1 + Index, Suffix);
    Result = RunTool(L"dbgprint", Arguments, NULL);
    ok(!Result && !*Errors, "Long line returned %lu, stderr '%s'\n", Result, Errors);
    for (Index = 0; Index < PayloadLength && Output[Index] == 'A' + Index % 26; ++Index)
        ;
    ok(Index == PayloadLength && !strcmp(Output + Index, "_TRACE_END\r\n"), "Line diverged at byte %lu, length %lu\n",
       Index, OutputLength);
}
