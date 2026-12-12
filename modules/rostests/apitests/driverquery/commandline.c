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

static UINT
CountCsvFields(PCSTR Row)
{
    BOOL Quoted = FALSE;
    UINT Fields = 1;

    for (; *Row && (Quoted || (*Row != '\r' && *Row != '\n')); ++Row)
    {
        if (*Row == '"')
            Quoted = !Quoted;
        else if (!Quoted && *Row == ',')
            ++Fields;
    }
    return Quoted ? 0 : Fields;
}

static PCSTR
NextCsvField(PCSTR Field)
{
    PCSTR End;

    if (*Field++ != '"')
        return NULL;
    while ((End = strchr(Field, '"')) != NULL)
    {
        if (End[1] != '"')
            return End[1] == ',' ? End + 2 : NULL;
        Field = End + 2;
    }
    return NULL;
}

START_TEST(verbose)
{
    static const char CsvHeader[] =
        "\"Module Name\",\"Display Name\",\"Description\",\"Driver Type\",\"Start Mode\","
        "\"State\",\"Status\",\"Accept Stop\",\"Accept Pause\",\"Paged Pool(bytes)\","
        "\"Code(bytes)\",\"BSS(bytes)\",\"Link Date\",\"Path\",\"Init(bytes)\"";
    PCSTR First, Next, Display, Description, Type;
    DWORD Result;

    Result = RunDriverQuery(L"/v /fo csv", Report, sizeof(Report));
    ok(Result == 0, "driverquery /V /FO CSV returned %lu\n", Result);
    First = SkipNewlines(Report);
    Next = strpbrk(First, "\r\n");
    ok(HasTwoLines(First), "Verbose CSV output lacks a driver row\n");
    if (IsEnglish())
        ok(!strncmp(First, CsvHeader, sizeof(CsvHeader) - 1) &&
           (First[sizeof(CsvHeader) - 1] == '\r' || First[sizeof(CsvHeader) - 1] == '\n'),
           "The verbose CSV headings are missing or out of order\n");
    if (Next && *SkipNewlines(Next))
    {
        Next = SkipNewlines(Next);
        ok(CountCsvFields(Next) == 15, "Expected 15 CSV fields in the first driver row\n");
        Display = NextCsvField(Next);
        Description = Display ? NextCsvField(Display) : NULL;
        Type = Description ? NextCsvField(Description) : NULL;
        ok(Type && Description - Display == Type - Description &&
           !memcmp(Display, Description, Description - Display),
           "The first driver row has a different description and display name\n");
    }

    Result = RunDriverQuery(L"/FO CSV /v /NH", Report, sizeof(Report));
    ok(Result == 0, "driverquery /FO CSV /V /NH returned %lu\n", Result);
    First = SkipNewlines(Report);
    ok(*First == '"', "Headerless verbose CSV lacks a driver row\n");
    ok(CountCsvFields(First) == 15, "Expected 15 fields in a headerless verbose CSV row\n");
    if (IsEnglish())
        ok(strncmp(First, CsvHeader, sizeof(CsvHeader) - 1) != 0, "Headerless verbose CSV printed its header\n");

    Result = RunDriverQuery(L"/FO LIST /V", Report, sizeof(Report));
    ok(Result == 0, "driverquery /FO LIST /V returned %lu\n", Result);
    ok(HasTwoLines(SkipNewlines(Report)), "Verbose list contains fewer than two lines\n");
    if (IsEnglish())
        ok(strstr(Report, "Description:") && strstr(Report, "Start Mode:") &&
           strstr(Report, "Accept Pause:") && strstr(Report, "Path:") && strstr(Report, "Init(bytes):"),
           "Verbose list field names are missing\n");

    Result = RunDriverQuery(L"/V /FO TABLE", Report, sizeof(Report));
    ok(Result == 0, "driverquery /V /FO TABLE returned %lu\n", Result);
    ok(HasTwoLines(SkipNewlines(Report)), "Verbose table contains fewer than two lines\n");
    if (IsEnglish())
        ok(strstr(Report, "Description") && strstr(Report, "Start Mode") &&
           strstr(Report, "Accept Stop") && strstr(Report, "Paged Pool(bytes)") && strstr(Report, "Init(bytes)"),
           "Verbose table headings are missing\n");

    Result = RunDriverQuery(L"/V /FO CSV /V", Report, sizeof(Report));
    ok(Result == 1, "driverquery accepted a duplicate /V, returning %lu\n", Result);
    ok(*Report != 0, "A duplicate /V produced no error text\n");

    Result = RunDriverQuery(L"/V /SI", Report, sizeof(Report));
    ok(Result == 1, "driverquery accepted /V with /SI, returning %lu\n", Result);
    ok(*Report != 0, "/V with /SI produced no error text\n");
}
