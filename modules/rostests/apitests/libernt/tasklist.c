/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that tasklist keeps its columns aligned in display columns
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <strsafe.h>

#define MAX_COLUMNS 16
#define MAX_FIELD 128

static const WCHAR ChildName[] = L"a\x65e5\x672c\x8a9e\x306e\x30d7\x30ed\x30bb\x30b9\x540d\x79f0.exe";

typedef struct _COLUMN
{
    SIZE_T Start;
    SIZE_T End;
} COLUMN;

typedef struct _TABLE
{
    COLUMN Columns[MAX_COLUMNS];
    UINT ColumnCount;
    CHAR Fields[2][MAX_COLUMNS][MAX_FIELD];
} TABLE;

static BOOL
RunTasklist(PCWSTR Arguments, PSTR Output, DWORD OutputSize, PDWORD OutputLength, PDWORD ExitCode)
{
    WCHAR CommandLine[MAX_PATH * 2];
    WCHAR SystemDir[MAX_PATH];
    SECURITY_ATTRIBUTES Sa = { sizeof(Sa), NULL, TRUE };
    STARTUPINFOW Si = { sizeof(Si) };
    PROCESS_INFORMATION Pi;
    HANDLE ReadPipe, WritePipe;
    CHAR Discard[512];
    DWORD Read, Total = 0, Error;
    BOOL Ok;

    if (!GetSystemDirectoryW(SystemDir, ARRAYSIZE(SystemDir)))
        return FALSE;
    if (FAILED(StringCchPrintfW(CommandLine, ARRAYSIZE(CommandLine), L"\"%s\\tasklist.exe\" %s", SystemDir,
                                Arguments)))
        return FALSE;

    if (!CreatePipe(&ReadPipe, &WritePipe, &Sa, 0))
        return FALSE;
    SetHandleInformation(ReadPipe, HANDLE_FLAG_INHERIT, 0);

    Si.dwFlags = STARTF_USESTDHANDLES;
    Si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    Si.hStdOutput = WritePipe;
    Si.hStdError = WritePipe;
    Ok = CreateProcessW(NULL, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &Si, &Pi);
    Error = GetLastError();
    CloseHandle(WritePipe);
    if (!Ok)
    {
        CloseHandle(ReadPipe);
        SetLastError(Error);
        return FALSE;
    }

    for (;;)
    {
        PSTR Buffer = Total < OutputSize - 1 ? Output + Total : Discard;
        DWORD Size = Total < OutputSize - 1 ? OutputSize - 1 - Total : sizeof(Discard);

        if (!ReadFile(ReadPipe, Buffer, Size, &Read, NULL) || Read == 0)
            break;
        if (Buffer != Discard)
            Total += Read;
        else
            Total = OutputSize;
    }
    ok(Total < OutputSize, "tasklist wrote more than %lu bytes\n", OutputSize - 1);
    if (Total >= OutputSize)
        Total = OutputSize - 1;
    Output[Total] = '\0';
    *OutputLength = Total;

    ok(WaitForSingleObject(Pi.hProcess, INFINITE) == WAIT_OBJECT_0, "Waiting for tasklist failed: %lu\n",
       GetLastError());
    ok(GetExitCodeProcess(Pi.hProcess, ExitCode), "GetExitCodeProcess failed: %lu\n", GetLastError());
    CloseHandle(Pi.hThread);
    CloseHandle(Pi.hProcess);
    CloseHandle(ReadPipe);
    return TRUE;
}

static PSTR
NextLine(PSTR *Cursor)
{
    PSTR Line = *Cursor;
    PSTR End;

    if (!Line || !*Line)
        return NULL;
    End = strchr(Line, '\n');
    if (End)
    {
        *End = '\0';
        *Cursor = End + 1;
    }
    else
    {
        *Cursor = NULL;
    }
    End = Line + strlen(Line);
    while (End > Line && (End[-1] == '\r' || End[-1] == ' '))
        *--End = '\0';
    return Line;
}

static void
SplitLine(PCSTR What, PCSTR Line, TABLE *Table, UINT Row)
{
    SIZE_T Length = strlen(Line);
    SIZE_T i, Start, End;
    UINT c;

    for (i = 0; i < Length; i++)
    {
        if (Line[i] == ' ')
            continue;
        for (c = 0; c < Table->ColumnCount; c++)
        {
            if (i >= Table->Columns[c].Start && i < Table->Columns[c].End)
                break;
        }
        ok(c < Table->ColumnCount, "%s: byte %Iu is outside the columns of the separator line: '%s'\n", What, i,
           Line);
        if (c == Table->ColumnCount)
            break;
    }
    for (c = 0; c < Table->ColumnCount; c++)
    {
        Start = min(Table->Columns[c].Start, Length);
        End = min(Table->Columns[c].End, Length);
        while (Start < End && Line[Start] == ' ')
            Start++;
        while (End > Start && Line[End - 1] == ' ')
            End--;
        StringCchCopyNA(Table->Fields[Row][c], MAX_FIELD, Line + Start, End - Start);
    }
}

static BOOL
ReadTable(PCWSTR Arguments, PCSTR What, TABLE *Table)
{
    static CHAR Output[16384];
    DWORD Length, ExitCode = 1;
    PSTR Cursor, Line, Header = NULL, Separator = NULL, Data = NULL, Extra = NULL;
    SIZE_T i;

    if (!RunTasklist(Arguments, Output, sizeof(Output), &Length, &ExitCode))
    {
        ok(0, "%s: tasklist.exe could not be started: %lu\n", What, GetLastError());
        return FALSE;
    }
    ok(ExitCode == 0, "%s: tasklist exited with %lu\n", What, ExitCode);

    Cursor = Output;
    while ((Line = NextLine(&Cursor)) != NULL)
    {
        if (!*Line)
            continue;
        if (!Header)
            Header = Line;
        else if (!Separator)
            Separator = Line;
        else if (!Data)
            Data = Line;
        else if (!Extra)
            Extra = Line;
    }
    ok(Header && Separator && Data, "%s: expected a header, a separator and a process line, got '%s'\n", What,
       Output);
    ok(!Extra, "%s: unexpected line '%s'\n", What, Extra ? Extra : "");
    if (!Header || !Separator || !Data)
        return FALSE;

    ok(Separator[0] == '=', "%s: unexpected separator line '%s'\n", What, Separator);
    Table->ColumnCount = 0;
    for (i = 0; Separator[i]; )
    {
        if (Separator[i] != '=')
        {
            ok(Separator[i] == ' ', "%s: unexpected separator line '%s'\n", What, Separator);
            i++;
            continue;
        }
        if (Table->ColumnCount == MAX_COLUMNS)
            break;
        Table->Columns[Table->ColumnCount].Start = i;
        while (Separator[i] == '=')
            i++;
        Table->Columns[Table->ColumnCount].End = i;
        Table->ColumnCount++;
    }
    ok(Table->ColumnCount >= 3, "%s: only %u columns in '%s'\n", What, Table->ColumnCount, Separator);
    if (Table->ColumnCount < 3)
        return FALSE;

    SplitLine(What, Header, Table, 0);
    SplitLine(What, Data, Table, 1);
    for (i = 0; i < Table->ColumnCount; i++)
        ok(Table->Fields[0][i][0] != '\0', "%s: column %Iu has no heading: '%s'\n", What, i, Header);
    return TRUE;
}

static void
TestChild(DWORD Pid, PCSTR Name, DWORD Session)
{
    WCHAR Arguments[64];
    CHAR Text[32];
    TABLE Table;
    UINT Last;
    SIZE_T Length;

    StringCchPrintfW(Arguments, ARRAYSIZE(Arguments), L"/fi \"PID eq %lu\"", Pid);
    if (ReadTable(Arguments, "default", &Table))
    {
        Last = Table.ColumnCount - 1;
        ok(!strcmp(Table.Fields[1][0], Name), "default: image name '%s', not '%s'\n", Table.Fields[1][0], Name);
        StringCchPrintfA(Text, ARRAYSIZE(Text), "%lu", Pid);
        ok(!strcmp(Table.Fields[1][1], Text), "default: PID '%s', not '%s'\n", Table.Fields[1][1], Text);
        StringCchPrintfA(Text, ARRAYSIZE(Text), "%lu", Session);
        ok(!strcmp(Table.Fields[1][Last - 1], Text), "default: session '%s', not '%s'\n",
           Table.Fields[1][Last - 1], Text);
        Length = strlen(Table.Fields[1][Last]);
        ok(Length > 2 && !strcmp(Table.Fields[1][Last] + Length - 2, " K"), "default: memory usage '%s'\n",
           Table.Fields[1][Last]);
    }

    StringCchPrintfW(Arguments, ARRAYSIZE(Arguments), L"/svc /fi \"PID eq %lu\"", Pid);
    if (ReadTable(Arguments, "/svc", &Table))
    {
        ok(Table.ColumnCount == 3, "/svc: %u columns\n", Table.ColumnCount);
        ok(!strcmp(Table.Fields[1][0], Name), "/svc: image name '%s', not '%s'\n", Table.Fields[1][0], Name);
        StringCchPrintfA(Text, ARRAYSIZE(Text), "%lu", Pid);
        ok(!strcmp(Table.Fields[1][1], Text), "/svc: PID '%s', not '%s'\n", Table.Fields[1][1], Text);
        ok(Table.Fields[1][2][0] != '\0', "/svc: no services field\n");
    }
}

START_TEST(tasklist)
{
    WCHAR Self[MAX_PATH], Child[MAX_PATH];
    CHAR Name[64];
    STARTUPINFOW Si = { sizeof(Si) };
    PROCESS_INFORMATION Pi;
    DWORD Session = 0;
    UINT OldCodePage = GetConsoleOutputCP();
    DWORD Length;

    if (!OldCodePage || !SetConsoleOutputCP(932))
    {
        skip("Code page 932 cannot be set on the console: %lu\n", GetLastError());
        return;
    }
    ok(WideCharToMultiByte(932, 0, ChildName, -1, Name, sizeof(Name), NULL, NULL) == 26,
       "The child name does not take 25 bytes in code page 932\n");

    Length = GetTempPathW(ARRAYSIZE(Child), Child);
    ok(Length != 0 && Length < ARRAYSIZE(Child), "GetTempPathW failed: %lu\n", GetLastError());
    ok(GetModuleFileNameW(NULL, Self, ARRAYSIZE(Self)) != 0, "GetModuleFileNameW failed: %lu\n", GetLastError());
    if (!Length || Length >= ARRAYSIZE(Child) || FAILED(StringCchCatW(Child, ARRAYSIZE(Child), ChildName)) ||
        !CopyFileW(Self, Child, FALSE))
    {
        ok(0, "The child image could not be made: %lu\n", GetLastError());
        SetConsoleOutputCP(OldCodePage);
        return;
    }
    if (!CreateProcessW(Child, NULL, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &Si, &Pi))
    {
        ok(0, "The child could not be started: %lu\n", GetLastError());
        DeleteFileW(Child);
        SetConsoleOutputCP(OldCodePage);
        return;
    }
    ok(ProcessIdToSessionId(Pi.dwProcessId, &Session), "ProcessIdToSessionId failed: %lu\n", GetLastError());

    TestChild(Pi.dwProcessId, Name, Session);

    ok(TerminateProcess(Pi.hProcess, 0), "TerminateProcess failed: %lu\n", GetLastError());
    ok(WaitForSingleObject(Pi.hProcess, INFINITE) == WAIT_OBJECT_0, "Waiting for the child failed\n");
    CloseHandle(Pi.hThread);
    CloseHandle(Pi.hProcess);
    ok(DeleteFileW(Child), "DeleteFileW failed: %lu\n", GetLastError());
    SetConsoleOutputCP(OldCodePage);
}
