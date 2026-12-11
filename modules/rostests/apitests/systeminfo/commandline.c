/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the installed systeminfo command
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <windef.h>
#include <winbase.h>
#include <winnls.h>
#include <stdio.h>
#include <string.h>

static HANDLE
CreateOutputFile(PCWSTR Temp, SECURITY_ATTRIBUTES *Security)
{
    WCHAR Path[MAX_PATH];
    HANDLE File;

    if (!GetTempFileNameW(Temp, L"sys", 0, Path))
        return INVALID_HANDLE_VALUE;
    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       Security, OPEN_EXISTING, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    if (File == INVALID_HANDLE_VALUE)
        DeleteFileW(Path);
    return File;
}

static VOID
ReadOutputFile(HANDLE File, PSTR Output, DWORD OutputSize)
{
    LARGE_INTEGER Start;
    DWORD Length;

    Start.QuadPart = 0;
    if (SetFilePointerEx(File, Start, NULL, FILE_BEGIN) &&
        ReadFile(File, Output, OutputSize - 1, &Length, NULL))
        Output[Length] = 0;
}

static DWORD
RunSystemInfo(PCWSTR Arguments, PSTR Output, DWORD OutputSize)
{
    SECURITY_ATTRIBUTES Security = { sizeof(Security), NULL, TRUE };
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    WCHAR System[MAX_PATH], Temp[MAX_PATH], Command[MAX_PATH + 64];
    HANDLE StandardOutput, StandardError;
    DWORD Result = MAXDWORD;
    UINT Size;
    BOOL Started;

    Output[0] = 0;
    Size = GetSystemDirectoryW(System, ARRAYSIZE(System));
    if (!Size || Size >= ARRAYSIZE(System))
        return Result;
    Size = GetTempPathW(ARRAYSIZE(Temp), Temp);
    if (!Size || Size >= ARRAYSIZE(Temp))
        return Result;

    StandardOutput = CreateOutputFile(Temp, &Security);
    if (StandardOutput == INVALID_HANDLE_VALUE)
        return Result;
    StandardError = CreateOutputFile(Temp, &Security);
    if (StandardError == INVALID_HANDLE_VALUE)
    {
        CloseHandle(StandardOutput);
        return Result;
    }

    _snwprintf(Command, ARRAYSIZE(Command), L"\"%ls\\systeminfo.exe\" %ls", System, Arguments);
    Command[ARRAYSIZE(Command) - 1] = 0;
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    Startup.hStdOutput = StandardOutput;
    Startup.hStdError = StandardError;
    Started = CreateProcessW(NULL, Command, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &Startup, &Process);
    if (Started)
    {
        WaitForSingleObject(Process.hProcess, INFINITE);
        GetExitCodeProcess(Process.hProcess, &Result);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
        ReadOutputFile(StandardOutput, Output, OutputSize);
        if (Result && !Output[0])
            ReadOutputFile(StandardError, Output, OutputSize);
    }
    else
    {
        trace("Could not start systeminfo, error %lu\n", GetLastError());
    }
    CloseHandle(StandardError);
    CloseHandle(StandardOutput);
    return Result;
}

static BOOL
IsEnglish(VOID)
{
    return PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_ENGLISH;
}

static VOID
CheckList(PCSTR Output)
{
    ok(strstr(Output, "Host Name:") != NULL, "Host Name field is absent\n");
    ok(strstr(Output, "OS Name:") != NULL, "OS Name field is absent\n");
    ok(strstr(Output, "System Directory:") != NULL, "System Directory field is absent\n");
}

static ULONGLONG
ReadMegabytes(PCSTR Output, PCSTR Field)
{
    const char *Text = strstr(Output, Field);
    ULONGLONG Value = 0;

    if (!Text)
        return ~(ULONGLONG)0;
    Text += strlen(Field);
    while (*Text == ' ')
        ++Text;
    if (*Text < '0' || *Text > '9')
        return ~(ULONGLONG)0;

    while ((*Text >= '0' && *Text <= '9') || *Text == ' ' || *Text == ',' ||
           *Text == '.' || (unsigned char)*Text == 0xa0)
    {
        if (*Text >= '0' && *Text <= '9')
            Value = Value * 10 + (*Text - '0');
        ++Text;
    }
    return strncmp(Text, "MB", 2) ? ~(ULONGLONG)0 : Value;
}

START_TEST(installation)
{
    CHAR Output[8192];
    DWORD Result;

    Result = RunSystemInfo(L"/?", Output, sizeof(Output));
    ok(Result == 0, "systeminfo /? returned %lu\n", Result);
    ok(*Output != 0, "systeminfo /? produced no output\n");

    Result = RunSystemInfo(L"", Output, sizeof(Output));
    ok(Result == 0, "systeminfo returned %lu\n", Result);
    ok(*Output != 0, "systeminfo produced no output\n");
    if (Result == 0 && IsEnglish())
        CheckList(Output);
}

START_TEST(arguments)
{
    CHAR Output[8192];
    DWORD Result;

    Result = RunSystemInfo(L"/FO LIST", Output, sizeof(Output));
    ok(Result == 0, "systeminfo /FO LIST returned %lu\n", Result);
    if (Result == 0 && IsEnglish())
        CheckList(Output);

    Result = RunSystemInfo(L"/fo list", Output, sizeof(Output));
    ok(Result == 0, "systeminfo /fo list returned %lu\n", Result);
    if (Result == 0 && IsEnglish())
        CheckList(Output);

    Result = RunSystemInfo(L"/FO unknown", Output, sizeof(Output));
    ok(Result == 1, "systeminfo /FO unknown returned %lu\n", Result);
    ok(*Output != 0, "systeminfo /FO unknown produced no error text\n");

    Result = RunSystemInfo(L"/FO", Output, sizeof(Output));
    ok(Result == 1, "systeminfo /FO returned %lu\n", Result);
    ok(*Output != 0, "systeminfo /FO produced no error text\n");
}

START_TEST(memory)
{
    MEMORYSTATUSEX Status = { sizeof(Status) };
    CHAR Output[8192];
    DWORD Result;
    ULONGLONG Physical, CommitLimit, Actual;
    BOOL Success;

    if (!IsEnglish())
    {
        skip("The memory field names require an English user interface\n");
        return;
    }
    Success = GlobalMemoryStatusEx(&Status);
    ok(Success, "GlobalMemoryStatusEx failed with %lu\n", GetLastError());
    if (!Success)
        return;
    Result = RunSystemInfo(L"", Output, sizeof(Output));
    ok(Result == 0, "systeminfo returned %lu\n", Result);
    if (Result != 0)
        return;

    Physical = Status.ullTotalPhys >> 20;
    CommitLimit = Status.ullTotalPageFile >> 20;
    Actual = ReadMegabytes(Output, "Total Physical Memory:");
    ok(Actual == Physical || Actual == Physical + 1,
       "Physical memory was %I64u MB, GlobalMemoryStatusEx reported %I64u MiB\n", Actual, Physical);
    Actual = ReadMegabytes(Output, "Virtual Memory: Max Size:");
    ok(Actual == CommitLimit || Actual == CommitLimit + 1,
       "Commit limit was %I64u MB, GlobalMemoryStatusEx reported %I64u MiB\n", Actual, CommitLimit);
}

static UINT
CountCsvFields(PCSTR *Cursor)
{
    PCSTR Text = *Cursor;
    UINT Count = 0;

    for (;;)
    {
        if (*Text++ != '"')
            return 0;
        for (;;)
        {
            Text = strchr(Text, '"');
            if (!Text)
                return 0;
            if (*++Text != '"')
                break;
            ++Text;
        }
        ++Count;
        if (*Text != ',')
            break;
        ++Text;
    }
    if (*Text == '\r')
        ++Text;
    if (*Text == '\n')
        ++Text;
    else if (*Text)
        return 0;
    *Cursor = Text;
    return Count;
}

START_TEST(csv)
{
    static const CHAR Heading[] = "\"Host Name\",\"OS Name\"";
    CHAR Output[32768];
    PCSTR Text;
    DWORD Result;
    UINT Headers, Values;

    Result = RunSystemInfo(L"/fo csv", Output, sizeof(Output));
    ok_eq_ulong(Result, 0);
    if (Result != 0)
        return;
    if (IsEnglish())
        ok(!strncmp(Output, Heading, sizeof(Heading) - 1), "The CSV headings are absent\n");
    Text = Output;
    Headers = CountCsvFields(&Text);
    Values = CountCsvFields(&Text);
    ok(Headers > 3, "The CSV header contains %u quoted fields\n", Headers);
    ok_eq_uint(Values, Headers);
    ok(*Text == 0, "The CSV report contains more than two records\n");
}

static UINT
CountTableLines(PCSTR Text)
{
    UINT Lines = 0;
    BOOL Nonempty = FALSE;

    for (; *Text; ++Text)
    {
        if (*Text == '\n')
        {
            Lines += Nonempty;
            Nonempty = FALSE;
        }
        else if (*Text != ' ' && *Text != '\t' && *Text != '\r')
            Nonempty = TRUE;
    }
    return Lines + Nonempty;
}

START_TEST(table)
{
    CHAR Output[32768];
    DWORD Result;

    Result = RunSystemInfo(L"/FO TABLE", Output, sizeof(Output));
    ok_eq_ulong(Result, 0);
    if (Result != 0)
        return;
    ok_eq_uint(CountTableLines(Output), 3);
    if (IsEnglish())
    {
        ok(strstr(Output, "Host Name") != NULL, "The Host Name heading is absent\n");
        ok(strstr(Output, "System Directory") != NULL, "The System Directory heading is absent\n");
    }
}

START_TEST(headers)
{
    static const PCWSTR Invalid[] =
    {
        L"/nh",
        L"/FO LIST /NH",
        L"/FO CSV /FO TABLE",
        L"/FO CSV /NH /NH"
    };
    CHAR Output[32768];
    PCSTR Text;
    DWORD Result;
    UINT Index;

    Result = RunSystemInfo(L"/nh /FO CSV", Output, sizeof(Output));
    ok_eq_ulong(Result, 0);
    if (Result == 0)
    {
        Text = Output;
        ok(CountCsvFields(&Text) > 3, "The headerless CSV record is absent\n");
        ok(*Text == 0, "The headerless CSV contains additional records\n");
        if (IsEnglish())
            ok(strncmp(Output, "\"Host Name\"", sizeof("\"Host Name\"") - 1) != 0,
               "The CSV contains headings with /NH\n");
    }

    Result = RunSystemInfo(L"/FO TABLE /nh", Output, sizeof(Output));
    ok_eq_ulong(Result, 0);
    if (Result == 0)
        ok_eq_uint(CountTableLines(Output), 1);

    for (Index = 0; Index < ARRAYSIZE(Invalid); ++Index)
    {
        Result = RunSystemInfo(Invalid[Index], Output, sizeof(Output));
        ok_eq_ulong(Result, 1);
        ok(*Output != 0, "systeminfo %ls produced no error text\n", Invalid[Index]);
    }
}

static PCSTR
FindReportValue(PCSTR Report, PCSTR Label)
{
    PCSTR Value = strstr(Report, Label);
    if (!Value)
        return "";
    Value += strlen(Label);
    while (*Value == ' ' || *Value == '\t')
        ++Value;
    return Value;
}

START_TEST(reportshape)
{
    static const char Usage[] = "SYSTEMINFO [/S system [/U username [/P [password]]]] [/FO format] [/NH]";
    static const char Invalid[] = "ERROR: Invalid syntax. 'invalid' value is not allowed for '/FO' option.\r\n"
                                  "Type \"SYSTEMINFO /?\" for usage.\r\n";
    static const char ListHeader[] = "ERROR: Invalid syntax. /NH option is allowed only for \"TABLE\" and \"CSV\" formats.\r\n"
                                    "Type \"SYSTEMINFO /?\" for usage.\r\n";
    CHAR Output[8192];
    PCSTR Value, Build, End, Processors;
    unsigned Major, Minor, Number, Repeated, Count;
    int Prefix, Row, Parsed;
    DWORD Result;

    if (!IsEnglish())
    {
        skip("Report text requires an English user interface.\n");
        return;
    }

    Result = RunSystemInfo(L"/?", Output, sizeof(Output));
    Value = Output + strspn(Output, "\r\n");
    ok(Result == 0 && !strncmp(Value, Usage, strlen(Usage)), "Usage returned %lu: %.120s\n", Result, Value);
    Result = RunSystemInfo(L"/FO invalid", Output, sizeof(Output));
    ok(Result == 1 && !strcmp(Output, Invalid), "Invalid format returned %lu: %s\n", Result, Output);
    Result = RunSystemInfo(L"/FO LIST /NH", Output, sizeof(Output));
    ok(Result == 1 && !strcmp(Output, ListHeader), "LIST with /NH returned %lu: %s\n", Result, Output);

    Result = RunSystemInfo(L"/FO LIST", Output, sizeof(Output));
    ok(Result == 0, "LIST returned %lu.\n", Result);
    if (Result)
        return;

    Value = FindReportValue(Output, "OS Version:");
    Prefix = 0;
    Parsed = sscanf(Value, "%u.%u.%u %n", &Major, &Minor, &Number, &Prefix);
    End = Value + strcspn(Value, "\r\n");
    Build = strstr(Value + Prefix, " Build ");
    ok(Parsed == 3 && Prefix && Build && Build > Value + Prefix && Build < End,
       "Unexpected OS Version: %.80s\n", Value);
    if (Parsed == 3 && Build && Build < End)
    {
        Row = 0;
        Parsed = sscanf(Build + 7, "%u%n", &Repeated, &Row);
        ok(Parsed == 1 && Repeated == Number && Build + 7 + Row == End,
           "OS Version build did not match: %.80s\n", Value);
    }

    Processors = FindReportValue(Output, "Processor(s):");
    Prefix = 0;
    Parsed = sscanf(Processors, "%u Processor(s) Installed.%n", &Count, &Prefix);
    ok(Parsed == 1 && Count && Prefix, "Unexpected Processor(s): %.90s\n", Processors);
    if (Parsed == 1 && Count && Prefix)
    {
        Value = Processors + Prefix;
        for (unsigned i = 1; i <= Count; ++i)
        {
            unsigned Index;
            Row = 0;
            Parsed = sscanf(Value, "\r\n [%u]: %n", &Index, &Row);
            ok(Parsed == 1 && Index == i && Row && Value[Row] != '\r' && Value[Row] != '\n',
               "Missing processor %u detail: %.100s\n", i, Value);
            if (Parsed != 1 || Index != i || !Row)
                break;
            Value += Row + strcspn(Value + Row, "\r\n");
        }
    }
}
