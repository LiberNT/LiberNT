/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that tasklist pads its columns by the width of the system OEM code page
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
    CHAR Fields[MAX_COLUMNS][MAX_FIELD];
} TABLE;

typedef struct _CHILD_NAME
{
    CHAR Text[64];
    SIZE_T Length;
    SIZE_T Columns;
} CHILD_NAME;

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
SplitLine(PCSTR What, PCSTR Line, TABLE *Table)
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
        StringCchCopyNA(Table->Fields[c], MAX_FIELD, Line + Start, End - Start);
    }
}

static BOOL
ReadTable(PCWSTR Arguments, PCSTR What, const CHILD_NAME *Name, DWORD Pid, BOOL CheckHeader, TABLE *Table)
{
    static CHAR Output[16384];
    CHAR Normalized[512];
    CHAR Text[32];
    DWORD Length, ExitCode = 1;
    PSTR Cursor, Line, Header = NULL, Separator = NULL, Data = NULL, Extra = NULL;
    SIZE_T i, NameWidth, Pad, PidWidth;
    BOOL NameMatches, Aligned;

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
    ok(Header && Separator && Data, "%s: expected a header, a separator and a process line\n", What);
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
    ok(Table->Columns[0].Start == 0, "%s: unexpected separator line '%s'\n", What, Separator);
    if (Table->Columns[0].Start != 0)
        return FALSE;

    if (CheckHeader)
    {
        SplitLine(What, Header, Table);
        for (i = 0; i < Table->ColumnCount; i++)
            ok(Table->Fields[i][0] != '\0', "%s: column %Iu has no heading\n", What, i);
    }

    NameWidth = Table->Columns[0].End;
    Pad = NameWidth > Name->Columns ? NameWidth - Name->Columns : 0;
    NameMatches = strncmp(Data, Name->Text, Name->Length) == 0;
    ok(NameMatches, "%s: the process line does not start with the image name\n", What);
    for (i = 0; i < Pad; i++)
    {
        if (Data[Name->Length + i] != ' ')
            break;
    }
    ok(i == Pad, "%s: %Iu spaces after the image name, expected %Iu\n", What, i, Pad);
    if (i != Pad || !NameMatches)
        return FALSE;
    if (FAILED(StringCchPrintfA(Normalized, ARRAYSIZE(Normalized), "%*s%s", (INT)NameWidth, "",
                                Data + Name->Length + Pad)))
    {
        ok(0, "%s: process line too long\n", What);
        return FALSE;
    }
    for (i = 0; i < NameWidth; i++)
        Normalized[i] = 'x';

    PidWidth = Table->Columns[1].End - Table->Columns[1].Start;
    StringCchPrintfA(Text, ARRAYSIZE(Text), "%*lu", (INT)PidWidth, Pid);
    Aligned = strlen(Normalized) >= Table->Columns[1].End && Normalized[NameWidth] == ' ' &&
              !strncmp(Normalized + Table->Columns[1].Start, Text, PidWidth);
    ok(Aligned, "%s: PID %lu is not right-aligned in its column: '%s'\n", What, Pid, Normalized);
    if (!Aligned)
        return FALSE;
    SplitLine(What, Normalized, Table);
    return TRUE;
}

static void
TestChild(DWORD Pid, const CHILD_NAME *Name, DWORD Session, UINT CodePage)
{
    WCHAR Arguments[64];
    CHAR What[32];
    CHAR Text[32];
    TABLE Table;
    UINT Last;
    SIZE_T Length;

    StringCchPrintfA(What, ARRAYSIZE(What), "default, code page %u", CodePage);
    StringCchPrintfW(Arguments, ARRAYSIZE(Arguments), L"/fi \"PID eq %lu\"", Pid);
    if (ReadTable(Arguments, What, Name, Pid, CodePage == 932, &Table))
    {
        Last = Table.ColumnCount - 1;
        StringCchPrintfA(Text, ARRAYSIZE(Text), "%lu", Session);
        ok(!strcmp(Table.Fields[Last - 1], Text), "%s: session '%s', not '%s'\n", What, Table.Fields[Last - 1],
           Text);
        Length = strlen(Table.Fields[Last]);
        ok(Length > 2 && !strcmp(Table.Fields[Last] + Length - 2, " K"), "%s: memory usage '%s'\n", What,
           Table.Fields[Last]);
    }

    StringCchPrintfA(What, ARRAYSIZE(What), "/svc, code page %u", CodePage);
    StringCchPrintfW(Arguments, ARRAYSIZE(Arguments), L"/svc /fi \"PID eq %lu\"", Pid);
    if (ReadTable(Arguments, What, Name, Pid, CodePage == 932, &Table))
    {
        ok(Table.ColumnCount == 3, "%s: %u columns\n", What, Table.ColumnCount);
        ok(Table.Fields[2][0] != '\0', "%s: no services field\n", What);
    }
}

static BOOL
GetChildName(UINT CodePage, CHILD_NAME *Name)
{
    INT Length;
    SIZE_T i;

    Length = WideCharToMultiByte(CodePage, 0, ChildName, -1, Name->Text, sizeof(Name->Text), NULL, NULL);
    ok(Length > 1, "The child name cannot be converted to code page %u: %lu\n", CodePage, GetLastError());
    if (Length <= 1)
        return FALSE;
    Name->Length = Length - 1;

    Name->Columns = 0;
    for (i = 0; ChildName[i]; i++)
    {
        Length = WideCharToMultiByte(CP_OEMCP, 0, &ChildName[i], 1, NULL, 0, NULL, NULL);
        ok(Length > 0, "Character %Iu of the child name cannot be converted to the OEM code page: %lu\n", i,
           GetLastError());
        if (Length <= 0)
            return FALSE;
        Name->Columns += Length;
    }
    return TRUE;
}

static BOOL
MakeChildImage(PWSTR Directory, SIZE_T DirectorySize, PWSTR Child, SIZE_T ChildSize)
{
    WCHAR TempPath[MAX_PATH], Self[MAX_PATH];
    DWORD Length;
    UINT Attempt;

    Length = GetTempPathW(ARRAYSIZE(TempPath), TempPath);
    ok(Length != 0 && Length < ARRAYSIZE(TempPath), "GetTempPathW failed: %lu\n", GetLastError());
    if (Length == 0 || Length >= ARRAYSIZE(TempPath))
        return FALSE;
    Length = GetModuleFileNameW(NULL, Self, ARRAYSIZE(Self));
    ok(Length != 0 && Length < ARRAYSIZE(Self), "GetModuleFileNameW failed: %lu\n", GetLastError());
    if (Length == 0 || Length >= ARRAYSIZE(Self))
        return FALSE;

    for (Attempt = 0; Attempt < 100; Attempt++)
    {
        if (FAILED(StringCchPrintfW(Directory, DirectorySize, L"%stasklist%lu.%u", TempPath, GetCurrentProcessId(),
                                    Attempt)))
        {
            ok(0, "The temporary directory name is too long\n");
            return FALSE;
        }
        if (CreateDirectoryW(Directory, NULL))
            break;
        if (GetLastError() != ERROR_ALREADY_EXISTS)
        {
            ok(0, "CreateDirectoryW failed: %lu\n", GetLastError());
            return FALSE;
        }
    }
    ok(Attempt < 100, "No free temporary directory name\n");
    if (Attempt == 100)
        return FALSE;

    if (FAILED(StringCchPrintfW(Child, ChildSize, L"%s\\%s", Directory, ChildName)))
    {
        ok(0, "The child path is too long\n");
        RemoveDirectoryW(Directory);
        return FALSE;
    }
    if (!CopyFileW(Self, Child, TRUE))
    {
        ok(0, "The child image could not be made: %lu\n", GetLastError());
        RemoveDirectoryW(Directory);
        return FALSE;
    }
    return TRUE;
}

START_TEST(tasklist)
{
    static const UINT CodePages[] = { 932, 437 };
    WCHAR Directory[MAX_PATH], Child[MAX_PATH];
    STARTUPINFOW Si = { sizeof(Si) };
    PROCESS_INFORMATION Pi;
    CHILD_NAME Name;
    DWORD Session = 0;
    UINT OldCodePage = GetConsoleOutputCP();
    UINT i;

    if (!OldCodePage)
    {
        skip("No console: %lu\n", GetLastError());
        return;
    }
    if (!IsValidCodePage(932) || !IsValidCodePage(437))
    {
        skip("Code page 932 or 437 is not installed\n");
        return;
    }

    if (!MakeChildImage(Directory, ARRAYSIZE(Directory), Child, ARRAYSIZE(Child)))
        return;
    if (!CreateProcessW(Child, NULL, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &Si, &Pi))
    {
        ok(0, "The child could not be started: %lu\n", GetLastError());
        ok(DeleteFileW(Child), "DeleteFileW failed: %lu\n", GetLastError());
        ok(RemoveDirectoryW(Directory), "RemoveDirectoryW failed: %lu\n", GetLastError());
        return;
    }
    ok(ProcessIdToSessionId(Pi.dwProcessId, &Session), "ProcessIdToSessionId failed: %lu\n", GetLastError());

    for (i = 0; i < ARRAYSIZE(CodePages); i++)
    {
        if (!SetConsoleOutputCP(CodePages[i]))
        {
            ok(0, "SetConsoleOutputCP(%u) failed: %lu\n", CodePages[i], GetLastError());
            continue;
        }
        if (!GetChildName(CodePages[i], &Name))
            break;
        TestChild(Pi.dwProcessId, &Name, Session, CodePages[i]);
    }
    ok(SetConsoleOutputCP(OldCodePage), "SetConsoleOutputCP(%u) failed: %lu\n", OldCodePage, GetLastError());

    ok(TerminateProcess(Pi.hProcess, 0), "TerminateProcess failed: %lu\n", GetLastError());
    ok(WaitForSingleObject(Pi.hProcess, INFINITE) == WAIT_OBJECT_0, "Waiting for the child failed\n");
    CloseHandle(Pi.hThread);
    CloseHandle(Pi.hProcess);
    ok(DeleteFileW(Child), "DeleteFileW failed: %lu\n", GetLastError());
    ok(RemoveDirectoryW(Directory), "RemoveDirectoryW failed: %lu\n", GetLastError());
}
