/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the installed driverquery command
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <windef.h>
#include <winbase.h>
#include <winnls.h>
#include <stdio.h>
#include <string.h>

static DWORD
RunDriverQuery(PCWSTR Arguments, PSTR Output, DWORD OutputSize)
{
    SECURITY_ATTRIBUTES Security = { sizeof(Security), NULL, TRUE };
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    WCHAR System[MAX_PATH], Temp[MAX_PATH], Path[MAX_PATH], Command[MAX_PATH + 64];
    LARGE_INTEGER Start;
    HANDLE File;
    DWORD Length, Result = MAXDWORD;
    UINT Size;
    BOOL Started;

    Output[0] = 0;
    Size = GetSystemDirectoryW(System, ARRAYSIZE(System));
    if (!Size || Size >= ARRAYSIZE(System))
        return Result;
    Size = GetTempPathW(ARRAYSIZE(Temp), Temp);
    if (!Size || Size >= ARRAYSIZE(Temp) || !GetTempFileNameW(Temp, L"sys", 0, Path))
        return Result;

    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       &Security, OPEN_EXISTING, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    if (File == INVALID_HANDLE_VALUE)
    {
        DeleteFileW(Path);
        return Result;
    }

    _snwprintf(Command, ARRAYSIZE(Command), L"\"%ls\\driverquery.exe\" %ls", System, Arguments);
    Command[ARRAYSIZE(Command) - 1] = 0;
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    Startup.hStdOutput = Startup.hStdError = File;
    Started = CreateProcessW(NULL, Command, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &Startup, &Process);
    if (Started)
    {
        WaitForSingleObject(Process.hProcess, INFINITE);
        GetExitCodeProcess(Process.hProcess, &Result);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
        Start.QuadPart = 0;
        if (SetFilePointerEx(File, Start, NULL, FILE_BEGIN) &&
            ReadFile(File, Output, OutputSize - 1, &Length, NULL))
            Output[Length] = 0;
    }
    else
    {
        trace("Could not start driverquery, error %lu\n", GetLastError());
    }
    CloseHandle(File);
    return Result;
}

static CHAR Report[128 * 1024];

static PCSTR
SkipNewlines(PCSTR Text)
{
    return Text + strspn(Text, "\r\n");
}

static BOOL
HasTwoLines(PCSTR Text)
{
    PCSTR End = strpbrk(Text, "\r\n");
    return End && *SkipNewlines(End);
}

static BOOL
IsEnglish(VOID)
{
    return PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_ENGLISH;
}

START_TEST(installation)
{
    DWORD Result;

    Result = RunDriverQuery(L"/?", Report, sizeof(Report));
    ok(Result == 0, "driverquery /? returned %lu\n", Result);
    ok(strstr(Report, "DRIVERQUERY") != NULL, "driverquery /? produced no usage text\n");

    Result = RunDriverQuery(L"", Report, sizeof(Report));
    ok(Result == 0, "driverquery returned %lu\n", Result);
    ok(HasTwoLines(SkipNewlines(Report)), "The driver report contains fewer than two lines\n");
    if (IsEnglish())
        ok(strstr(Report, "Module Name") && strstr(Report, "Display Name") &&
           strstr(Report, "Driver Type") && strstr(Report, "Link Date"),
           "The table column headings are missing\n");
}

START_TEST(formats)
{
    static const char CsvHeader[] = "\"Module Name\",\"Display Name\",\"Driver Type\",\"Link Date\"";
    PCSTR First;
    DWORD Result;

    Result = RunDriverQuery(L"/fo list", Report, sizeof(Report));
    ok(Result == 0, "driverquery /fo list returned %lu\n", Result);
    ok(HasTwoLines(SkipNewlines(Report)), "The driver list contains fewer than two lines\n");
    if (IsEnglish())
        ok(strstr(Report, "Module Name:") && strstr(Report, "Display Name:") &&
           strstr(Report, "Driver Type:") && strstr(Report, "Link Date:"),
           "The driver list field names are missing\n");

    Result = RunDriverQuery(L"/FO CSV", Report, sizeof(Report));
    ok(Result == 0, "driverquery /FO CSV returned %lu\n", Result);
    First = SkipNewlines(Report);
    ok(HasTwoLines(First), "CSV output lacks a driver row\n");
    if (IsEnglish())
        ok(!strncmp(First, CsvHeader, sizeof(CsvHeader) - 1), "The CSV header is missing\n");

    Result = RunDriverQuery(L"/FO CSV /NH", Report, sizeof(Report));
    ok(Result == 0, "driverquery /FO CSV /NH returned %lu\n", Result);
    First = SkipNewlines(Report);
    ok(*First == '\"', "Headerless CSV lacks a driver row\n");
    if (IsEnglish())
        ok(strncmp(First, CsvHeader, sizeof(CsvHeader) - 1) != 0, "Headerless CSV printed the header\n");

    Result = RunDriverQuery(L"/NH", Report, sizeof(Report));
    ok(Result == 0, "driverquery /NH returned %lu\n", Result);
    First = SkipNewlines(Report);
    ok(*First != 0, "Headerless table lacks a driver row\n");
    if (IsEnglish())
        ok(strncmp(First, "Module Name", strlen("Module Name")) != 0,
           "Headerless table printed the headings\n");
}

START_TEST(options)
{
    static const PCWSTR Invalid[] = { L"/FO", L"/FO unknown", L"/FO LIST /NH" };
    DWORD Result;
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Invalid); ++Index)
    {
        Result = RunDriverQuery(Invalid[Index], Report, sizeof(Report));
        ok(Result == 1, "driverquery %s returned %lu\n", wine_dbgstr_w(Invalid[Index]), Result);
        ok(*Report != 0, "driverquery %s produced no error text\n", wine_dbgstr_w(Invalid[Index]));
    }
}
