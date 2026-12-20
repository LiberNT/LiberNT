/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test the session list qwinsta shows against WTSEnumerateSessionsW
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <apitest.h>
#include <stdio.h>
#include <stdlib.h>
#include <wtsapi32.h>

#define ID_END 53
#define STATE_COLUMN 56
#define LINE_WIDTH 84

static const char *States[] =
{
    "Active", "Conn", "ConnQ", "Shadow", "Disc", "Idle", "Listen", "Reset", "Down", "Init"
};

static DWORD
RunQwinsta(const char *Arguments, char *Output, DWORD Size)
{
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes), NULL, TRUE };
    PROCESS_INFORMATION Process;
    STARTUPINFOA Startup = { sizeof(Startup) };
    HANDLE Read, Write;
    char Command[256];
    DWORD Length = 0, Bytes, Code = MAXDWORD;

    Output[0] = 0;
    if (!CreatePipe(&Read, &Write, &Attributes, 0))
        return Code;
    SetHandleInformation(Read, HANDLE_FLAG_INHERIT, 0);
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdOutput = Write;
    Startup.hStdError = Write;
    Startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    _snprintf(Command, sizeof(Command), "qwinsta.exe %s", Arguments);
    Command[sizeof(Command) - 1] = 0;
    if (CreateProcessA(NULL, Command, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &Startup, &Process))
    {
        CloseHandle(Write);
        Write = NULL;
        while (Length + 1 < Size && ReadFile(Read, Output + Length, Size - Length - 1, &Bytes, NULL) && Bytes)
            Length += Bytes;
        Output[Length] = 0;
        WaitForSingleObject(Process.hProcess, 30000);
        GetExitCodeProcess(Process.hProcess, &Code);
        CloseHandle(Process.hProcess);
        CloseHandle(Process.hThread);
    }
    else
    {
        trace("qwinsta.exe could not start: %lu\n", GetLastError());
    }
    if (Write)
        CloseHandle(Write);
    CloseHandle(Read);
    return Code;
}

/* A session row has its ID right-aligned to column 53 and its state from column 56 */
static BOOL
ParseRow(const char *Line, size_t Length, DWORD *Id, char *State, size_t StateSize, char *Name, size_t NameSize,
         BOOL *Current)
{
    size_t Start = ID_END, End, Index;

    if (Length < STATE_COLUMN + 1 || Line[ID_END] < '0' || Line[ID_END] > '9' || Line[ID_END + 1] != ' ')
        return FALSE;
    while (Start > 0 && Line[Start - 1] >= '0' && Line[Start - 1] <= '9')
        Start--;
    if (Start == 0 || Line[Start - 1] != ' ')
        return FALSE;
    *Id = strtoul(Line + Start, NULL, 10);
    for (End = STATE_COLUMN; End < Length && Line[End] != ' '; End++)
        ;
    _snprintf(State, StateSize, "%.*s", (int)(End - STATE_COLUMN), Line + STATE_COLUMN);
    State[StateSize - 1] = 0;
    for (Index = 1; Index < Length && Line[Index] != ' ' && Index - 1 < NameSize - 1; Index++)
        Name[Index - 1] = Line[Index];
    Name[Index - 1] = 0;
    *Current = Line[0] == '>';
    return TRUE;
}

typedef struct _ROWS
{
    DWORD Count, CurrentCount, Width;
    DWORD Id[64];
    char State[64][16];
    char Name[64][32];
    BOOL Current[64];
} ROWS;

static VOID
ParseRows(const char *Output, ROWS *Rows)
{
    const char *Line = Output, *End;
    size_t Length;

    ZeroMemory(Rows, sizeof(*Rows));
    while (*Line)
    {
        End = strchr(Line, '\n');
        Length = End ? (size_t)(End - Line) : strlen(Line);
        if (Length && Line[Length - 1] == '\r')
            Length--;
        if (Rows->Count < ARRAYSIZE(Rows->Id) &&
            ParseRow(Line, Length, &Rows->Id[Rows->Count], Rows->State[Rows->Count], sizeof(Rows->State[0]),
                     Rows->Name[Rows->Count], sizeof(Rows->Name[0]), &Rows->Current[Rows->Count]))
        {
            if (Rows->Current[Rows->Count])
                Rows->CurrentCount++;
            if (!Rows->Width)
                Rows->Width = (DWORD)Length;
            Rows->Count++;
        }
        if (!End)
            break;
        Line = End + 1;
    }
}

/* Each display option has its own layout, as measured on Windows 11 */
typedef struct _LAYOUT
{
    const char *Arguments;
    DWORD RowWidth;
    DWORD StateColumn;
    const char *Value;
    DWORD ValueColumn;
    DWORD ExtraLines;
    BOOL Marked;
} LAYOUT;

static const LAYOUT Layouts[] =
{
    { "/mode", 86, 27, "none", 68, 0, TRUE },
    { "/flow", 87, 27, NULL, 0, 0, TRUE },
    { "/connect", 82, 27, "cts", 60, 0, TRUE },
    { "/flow /connect", 86, 0, "cts", 64, 0, TRUE },
    { "/mode /flow /connect", 86, 27, "none", 68, 2, TRUE },
    { "/vm", 81, 62, NULL, 0, 0, FALSE },
    { "/vm /mode", 81, 62, NULL, 0, 0, FALSE },
};

static VOID
CheckLayout(const LAYOUT *Layout, DWORD Sessions, DWORD Current)
{
    static char Output[16384];
    char *Line, *Next;
    DWORD Code, Rows = 0, Extra = 0, Marked = 0, Length, Id;
    BOOL Header = TRUE;

    Code = RunQwinsta(Layout->Arguments, Output, sizeof(Output));
    ok(Code == 0, "qwinsta %s exited with %lu\n", Layout->Arguments, Code);
    for (Line = Output; *Line; Line = Next)
    {
        Next = strchr(Line, '\n');
        Next = Next ? Next + 1 : Line + strlen(Line);
        Length = (DWORD)(Next - Line);
        while (Length && (Line[Length - 1] == '\n' || Line[Length - 1] == '\r'))
            Length--;
        if (Header)
        {
            Header = FALSE;
            continue;
        }
        if (Length >= 34 && Line[33] != ' ' && !strncmp(Line, "                                 ", 33))
        {
            Extra++;
            continue;
        }
        Rows++;
        ok(Length == Layout->RowWidth, "qwinsta %s: a row is %lu characters wide\n", Layout->Arguments, Length);
        if (Line[0] == '>')
            Marked++;
        if (Layout->StateColumn)
            ok(Length > Layout->StateColumn && Line[Layout->StateColumn] != ' ' && Line[Layout->StateColumn - 1] == ' ',
               "qwinsta %s: no state at column %lu\n", Layout->Arguments, Layout->StateColumn);
        if (Layout->Value)
            ok(Length > Layout->ValueColumn &&
               !strncmp(Line + Layout->ValueColumn, Layout->Value, strlen(Layout->Value)),
               "qwinsta %s: no '%s' at column %lu\n", Layout->Arguments, Layout->Value, Layout->ValueColumn);
        if (!Layout->Marked && Length > 58)
        {
            Id = strtoul(Line + 52, NULL, 10);
            ok(Line[58] >= '0' && Line[58] <= '9' && Line[59] == ' ', "qwinsta %s: no session ID ending at column 58\n",
               Layout->Arguments);
            trace("qwinsta %s: session %lu\n", Layout->Arguments, Id);
        }
    }
    ok(Rows == Sessions, "qwinsta %s shows %lu sessions, WTSEnumerateSessionsA %lu\n", Layout->Arguments, Rows, Sessions);
    ok(Extra == Rows * Layout->ExtraLines, "qwinsta %s shows %lu extra lines\n", Layout->Arguments, Extra);
    ok(Marked == (Layout->Marked && Current != MAXDWORD ? 1u : 0u), "qwinsta %s marks %lu rows\n", Layout->Arguments,
       Marked);
}

START_TEST(Qwinsta)
{
    static char Output[16384];
    WTS_SESSION_INFOA *Sessions;
    DWORD Count, Index, Row, Code, Current = MAXDWORD;
    char Name[32], Arguments[32];
    ROWS Rows;
    BOOL Found;

    ok(ProcessIdToSessionId(GetCurrentProcessId(), &Current), "ProcessIdToSessionId failed: %lu\n", GetLastError());
    Code = RunQwinsta("", Output, sizeof(Output));
    ok(Code != MAXDWORD, "qwinsta.exe could not run\n");
    if (Code == MAXDWORD)
        return;
    ok(Code == 0, "qwinsta exited with %lu\n", Code);
    ParseRows(Output, &Rows);
    ok(Rows.Width == LINE_WIDTH, "a row is %lu characters wide\n", Rows.Width);
    ok(Rows.CurrentCount == 1, "%lu rows are marked as the current session\n", Rows.CurrentCount);
    if (!WTSEnumerateSessionsA(WTS_CURRENT_SERVER_HANDLE, 0, 1, &Sessions, &Count))
    {
        ok(0, "WTSEnumerateSessionsA failed: %lu\n", GetLastError());
        return;
    }
    ok(Rows.Count == Count, "qwinsta shows %lu sessions, WTSEnumerateSessionsA %lu\n", Rows.Count, Count);
    for (Index = 0; Index < Count; Index++)
    {
        lstrcpynA(Name, Sessions[Index].pWinStationName ? Sessions[Index].pWinStationName : "", sizeof(Name));
        _strlwr(Name);
        for (Row = 0, Found = FALSE; Row < Rows.Count && !Found; Row++)
        {
            if (Rows.Id[Row] != Sessions[Index].SessionId)
                continue;
            Found = TRUE;
            ok(Sessions[Index].State < ARRAYSIZE(States) && !strcmp(Rows.State[Row], States[Sessions[Index].State]),
               "session %lu is shown as '%s', its state is %d\n", Sessions[Index].SessionId, Rows.State[Row],
               Sessions[Index].State);
            ok(!strcmp(Rows.Name[Row], Name), "session %lu is named '%s', not '%s'\n", Sessions[Index].SessionId,
               Rows.Name[Row], Name);
            ok(Rows.Current[Row] == (Sessions[Index].SessionId == Current), "session %lu: current mark %d\n",
               Sessions[Index].SessionId, Rows.Current[Row]);
        }
        ok(Found, "session %lu '%s' is not shown\n", Sessions[Index].SessionId, Name);
    }
    WTSFreeMemory(Sessions);

    _snprintf(Arguments, sizeof(Arguments), "%lu", Current);
    Code = RunQwinsta(Arguments, Output, sizeof(Output));
    ParseRows(Output, &Rows);
    ok(Code == 0, "qwinsta %s exited with %lu\n", Arguments, Code);
    ok(Rows.Count == 1 && Rows.Id[0] == Current && Rows.Current[0], "qwinsta %s shows %lu rows, the first %lu\n",
       Arguments, Rows.Count, Rows.Id[0]);

    Code = RunQwinsta("999999", Output, sizeof(Output));
    ParseRows(Output, &Rows);
    ok(Code == 0, "qwinsta of a missing session exited with %lu\n", Code);
    ok(Rows.Count == 0, "qwinsta of a missing session shows %lu rows\n", Rows.Count);
    ok(Output[0] != 0, "qwinsta of a missing session says nothing\n");

    Code = RunQwinsta("/server:localhost", Output, sizeof(Output));
    ParseRows(Output, &Rows);
    ok(Code == 0, "qwinsta /server:localhost exited with %lu\n", Code);
    ok(Rows.Count != 0 && Rows.CurrentCount == 0, "qwinsta /server:localhost shows %lu rows, %lu marked\n",
       Rows.Count, Rows.CurrentCount);

    for (Index = 0; Index < ARRAYSIZE(Layouts); Index++)
        CheckLayout(&Layouts[Index], Count, Current);

    Code = RunQwinsta("/x", Output, sizeof(Output));
    ParseRows(Output, &Rows);
    ok(Code == 1, "qwinsta /x exited with %lu\n", Code);
    ok(Rows.Count == 0, "qwinsta /x shows %lu rows\n", Rows.Count);

    Code = RunQwinsta("/?", Output, sizeof(Output));
    ok(Code == 0, "qwinsta /? exited with %lu\n", Code);
}

typedef struct _COUNTER
{
    DWORD Id;
    BOOLEAN Result;
    DWORD Value;
    LARGE_INTEGER StartTime;
} COUNTER;

typedef BOOLEAN (WINAPI *GET_COUNTERS)(HANDLE, ULONG, COUNTER *);

/* The three totals of /COUNTER follow the list; their text is localized, so only the numbers are read */
static DWORD
ParseTotals(const char *Output, DWORD *Totals)
{
    const char *Line = Output, *End, *Colon;
    DWORD Found = 0;

    while (*Line)
    {
        End = strchr(Line, '\n');
        Colon = strchr(Line, ':');
        if (Colon && (!End || Colon < End) && Colon[1] == ' ' && Colon[2] >= '0' && Colon[2] <= '9')
        {
            if (Found < 3)
                Totals[Found] = strtoul(Colon + 2, NULL, 10);
            Found++;
        }
        if (!End)
            break;
        Line = End + 1;
    }
    return Found;
}

START_TEST(QwinstaCounter)
{
    static char Output[16384];
    COUNTER Counters[4];
    GET_COUNTERS GetCounters;
    DWORD Totals[3] = { 0 }, Code, Row, Listed = 0, Disconnected = 0;
    ROWS Rows;

    Code = RunQwinsta("/counter", Output, sizeof(Output));
    ok(Code == 0, "qwinsta /counter exited with %lu\n", Code);
    ParseRows(Output, &Rows);
    ok(Rows.Count > 0, "qwinsta /counter shows no session\n");
    ok(ParseTotals(Output, Totals) == 3, "qwinsta /counter does not end with three totals:\n%s\n", Output);
    for (Row = 0; Row < Rows.Count; Row++)
    {
        if (Rows.Id[Row] >= 65536)
            continue;
        Listed++;
        if (Rows.Id[Row] && !strcmp(Rows.State[Row], "Disc"))
            Disconnected++;
    }
    ok(Totals[0] >= Listed, "%lu sessions were created, %lu are listed\n", Totals[0], Listed);
    ok(Totals[1] >= Disconnected, "%lu sessions were disconnected, %lu are listed as disconnected\n", Totals[1],
       Disconnected);

    GetCounters = (GET_COUNTERS)(void *)GetProcAddress(LoadLibraryW(L"winsta.dll"), "WinStationGetTermSrvCountersValue");
    ok(GetCounters != NULL, "winsta.dll has no WinStationGetTermSrvCountersValue\n");
    if (!GetCounters)
        return;
    ZeroMemory(Counters, sizeof(Counters));
    Counters[0].Id = 1;
    Counters[1].Id = 2;
    Counters[2].Id = 3;
    Counters[3].Id = 0x63;
    Counters[3].Result = TRUE;
    ok(GetCounters(NULL, ARRAYSIZE(Counters), Counters), "WinStationGetTermSrvCountersValue failed: %lu\n",
       GetLastError());
    for (Row = 0; Row < 3; Row++)
    {
        ok(Counters[Row].Id == Row + 1 && Counters[Row].Result, "counter %lu: ID %lu, result %d\n", Row + 1,
           Counters[Row].Id, Counters[Row].Result);
        ok(Counters[Row].Value >= Totals[Row], "counter %lu is %lu, qwinsta showed %lu\n", Row + 1,
           Counters[Row].Value, Totals[Row]);
        ok(!Counters[Row].StartTime.QuadPart, "counter %lu has a start time\n", Row + 1);
    }
    ok(Counters[3].Id == 0x63 && !Counters[3].Result, "an unknown counter comes back as ID %lu, result %d\n",
       Counters[3].Id, Counters[3].Result);
}
