/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the columns of the wmic table output
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "run.h"

#define MAX_COLUMNS 8

typedef struct _COLUMNS
{
    ULONG Count;
    ULONG Start[MAX_COLUMNS];
    ULONG Length[MAX_COLUMNS];
} COLUMNS, *PCOLUMNS;

static WCHAR Text[32 * 1024];

static VOID
SplitColumns(PCWSTR Line, ULONG Gap, PCOLUMNS Columns)
{
    ULONG i = 0, Spaces;

    Columns->Count = 0;
    while (Line[i] == L' ')
        i++;
    while (Line[i] && Columns->Count < MAX_COLUMNS)
    {
        Columns->Start[Columns->Count] = i;
        for (;;)
        {
            while (Line[i] && Line[i] != L' ')
                i++;
            for (Spaces = 0; Line[i + Spaces] == L' '; Spaces++);
            if (!Line[i + Spaces] || (Gap && Spaces >= Gap))
                break;
            i += Spaces;
        }
        Columns->Length[Columns->Count] = i - Columns->Start[Columns->Count];
        Columns->Count++;
        i += Spaces;
    }
}

static VOID
SplitValues(PCWSTR Line, ULONG Count, PCOLUMNS Columns)
{
    /* A single value can contain runs of spaces, so disable the gap delimiter. */
    SplitColumns(Line, Count == 1 ? 0 : 2, Columns);
}

static VOID
TestSplitValues(VOID)
{
    COLUMNS Values;

    SplitValues(L"  Example CPU  Model  ", 1, &Values);
    ok(Values.Count == 1, "CPU name split into %lu values\n", Values.Count);
    if (Values.Count == 1)
    {
        ok(Values.Start[0] == 2, "CPU name starts at %lu\n", Values.Start[0]);
        ok(Values.Length[0] == wcslen(L"Example CPU  Model"), "CPU name length is %lu\n", Values.Length[0]);
    }

    SplitValues(L"    ", 1, &Values);
    ok(Values.Count == 0, "Blank row has %lu values\n", Values.Count);

    SplitValues(L"12  34  ", 2, &Values);
    ok(Values.Count == 2, "Two-column row has %lu values\n", Values.Count);
    if (Values.Count == 2)
        ok(Values.Start[1] == 4 && Values.Length[1] == 2, "Second value starts at %lu, length %lu\n",
           Values.Start[1], Values.Length[1]);
}

static BOOL
RunWmic(PCWSTR Arguments, PWSTR *Header, PWSTR *Row)
{
    PWSTR Read, Write, Line;
    DWORD Result;
    int Length;

    *Header = NULL;
    *Row = NULL;
    Result = RunTool(L"wbem\\wmic", Arguments, NULL);
    ok(Result == 0, "wmic %ls returned %lu\n", Arguments, Result);
    if (OutputLength >= 2 && (BYTE)Output[0] == 0xFF && (BYTE)Output[1] == 0xFE)
    {
        Length = (int)min((OutputLength - 2) / sizeof(WCHAR), ARRAYSIZE(Text) - 1);
        memcpy(Text, Output + 2, Length * sizeof(WCHAR));
    }
    else
    {
        Length = MultiByteToWideChar(CP_OEMCP, 0, Output, (int)OutputLength, Text, ARRAYSIZE(Text) - 1);
    }
    Text[Length] = UNICODE_NULL;

    for (Read = Write = Text; *Read; Read++)
    {
        if (*Read != L'\r')
            *Write++ = *Read;
    }
    *Write = UNICODE_NULL;

    for (Line = Text; Line && *Line; )
    {
        PWSTR End = wcschr(Line, L'\n');

        if (End)
            *End++ = UNICODE_NULL;
        if (*Line)
        {
            if (!*Header)
                *Header = Line;
            else if (!*Row)
                *Row = Line;
        }
        Line = End;
    }
    ok(*Header != NULL && *Row != NULL, "wmic %ls wrote no table (%lu bytes): %ls, errors: %s\n",
       Arguments, OutputLength, Text, Errors);
    return *Header != NULL && *Row != NULL;
}

static VOID
CheckTable(PCWSTR Arguments, const PCWSTR *Names, ULONG Count, PCWSTR FirstValue)
{
    COLUMNS HeaderColumns, RowColumns;
    PWSTR Header, Row;
    ULONG i, Width;

    if (!RunWmic(Arguments, &Header, &Row))
        return;

    SplitColumns(Header, 1, &HeaderColumns);
    ok(HeaderColumns.Count == Count, "wmic %ls: %lu columns in \"%ls\"\n", Arguments, HeaderColumns.Count, Header);
    for (i = 0; i < min(HeaderColumns.Count, Count); i++)
    {
        ok(HeaderColumns.Length[i] == wcslen(Names[i]) &&
           _wcsnicmp(Header + HeaderColumns.Start[i], Names[i], HeaderColumns.Length[i]) == 0,
           "wmic %ls: column %lu of \"%ls\" is not %ls\n", Arguments, i, Header, Names[i]);
    }

    SplitValues(Row, HeaderColumns.Count, &RowColumns);
    ok(RowColumns.Count == Count, "wmic %ls: %lu values in \"%ls\"\n", Arguments, RowColumns.Count, Row);
    if (HeaderColumns.Count != Count || RowColumns.Count != Count)
        return;

    for (i = 0; i < Count; i++)
    {
        ok(RowColumns.Start[i] == HeaderColumns.Start[i], "wmic %ls: value %lu at %lu, column at %lu\n",
           Arguments, i, RowColumns.Start[i], HeaderColumns.Start[i]);
        if (i + 1 < Count)
        {
            Width = max(HeaderColumns.Length[i], RowColumns.Length[i]) + 2;
            ok(HeaderColumns.Start[i + 1] - HeaderColumns.Start[i] == Width, "wmic %ls: column %lu is %lu wide, not %lu\n",
               Arguments, i, HeaderColumns.Start[i + 1] - HeaderColumns.Start[i], Width);
        }
    }

    if (FirstValue)
    {
        ok(RowColumns.Length[0] == wcslen(FirstValue) && wcsncmp(Row, FirstValue, RowColumns.Length[0]) == 0,
           "wmic %ls: first value of \"%ls\" is not %ls\n", Arguments, Row, FirstValue);
    }
}

START_TEST(wmic)
{
    static const PCWSTR Os[] = { L"BuildNumber", L"Caption" };
    static const PCWSTR Processor[] = { L"Name" };
    static const PCWSTR Process[] = { L"ProcessId", L"ThreadCount" };
    WCHAR Arguments[128], Id[16], Tool[MAX_PATH];
    UINT Length;

    TestSplitValues();

    Length = GetSystemDirectoryW(Tool, ARRAYSIZE(Tool));
    ok(Length && Length < ARRAYSIZE(Tool) - 16, "GetSystemDirectoryW returned %u, error %lu\n", Length, GetLastError());
    if (!Length || Length >= ARRAYSIZE(Tool) - 16)
        return;
    wcscat(Tool, L"\\wbem\\wmic.exe");
    if (GetFileAttributesW(Tool) == INVALID_FILE_ATTRIBUTES)
    {
        skip("%ls is not installed\n", Tool);
        return;
    }

    CheckTable(L"os get Caption,BuildNumber", Os, ARRAYSIZE(Os), NULL);
    CheckTable(L"cpu get Name", Processor, ARRAYSIZE(Processor), NULL);

    _snwprintf(Id, ARRAYSIZE(Id), L"%lu", GetCurrentProcessId());
    Id[ARRAYSIZE(Id) - 1] = UNICODE_NULL;
    _snwprintf(Arguments, ARRAYSIZE(Arguments), L"process where ProcessId=%ls get ProcessId,ThreadCount", Id);
    Arguments[ARRAYSIZE(Arguments) - 1] = UNICODE_NULL;
    CheckTable(Arguments, Process, ARRAYSIZE(Process), Id);
}
