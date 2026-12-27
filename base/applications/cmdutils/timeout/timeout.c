/*
 * PROJECT:     LiberNT Timeout Utility
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Wait a number of seconds or until a key is pressed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include <libernt/lntcmd.h>
#include <wincon.h>

#include "resource.h"

#define TIMEOUT_FAILED 1
#define TIMEOUT_LONGEST 99999
#define TIMEOUT_FOREVER (-1)

typedef struct _TIMEOUT_ARGUMENTS
{
    PCWSTR Value;
    BOOL NoBreak;
    BOOL Help;
    ULONG Others;
} TIMEOUT_ARGUMENTS, *PTIMEOUT_ARGUMENTS;

static BOOL
Fail(_In_ UINT Id, _In_opt_ PCWSTR Option)
{
    PCWSTR Format = CmdLoadString(Id);
    size_t Length = Option ? wcscspn(Option, L":") : 0;

    CmdPrint(STD_ERROR_HANDLE, Format, (int)Length, Option ? Option : L"");
    free((PVOID)Format);
    if (Id != IDS_BAD_VALUE && Id != IDS_REDIRECTED)
        CmdPrintUsageHint(L"TIMEOUT");
    return FALSE;
}

/* An option is its name after / or -, in any case, alone or followed by a colon and its value */
static BOOL
IsOption(_In_ PCWSTR Argument, _In_ PCWSTR Name, _Out_ PCWSTR *Value)
{
    size_t Length = wcslen(Name);

    *Value = NULL;
    if ((Argument[0] != L'/' && Argument[0] != L'-') || _wcsnicmp(Argument + 1, Name, Length) != 0)
        return FALSE;
    if (Argument[1 + Length] == UNICODE_NULL)
        return TRUE;
    if (Argument[1 + Length] != L':')
        return FALSE;
    *Value = Argument + 2 + Length;
    return TRUE;
}

static BOOL
ParseArguments(_In_ int Count, _In_reads_(Count) PWSTR *Arguments, _Out_ PTIMEOUT_ARGUMENTS Parsed)
{
    PCWSTR Argument, Value;
    int Index;

    memset(Parsed, 0, sizeof(*Parsed));
    for (Index = 1; Index < Count; ++Index)
    {
        Argument = Arguments[Index];
        if (IsOption(Argument, L"?", &Value))
        {
            if (Value)
                return Fail(IDS_VALUE_UNEXPECTED, Argument);
            if (Parsed->Help)
                return Fail(IDS_REPEATED, Argument);
            Parsed->Help = TRUE;
        }
        else if (IsOption(Argument, L"nobreak", &Value))
        {
            if (Value)
                return Fail(IDS_VALUE_UNEXPECTED, Argument);
            if (Parsed->NoBreak)
                return Fail(IDS_REPEATED, Argument);
            Parsed->NoBreak = TRUE;
            ++Parsed->Others;
        }
        else if (IsOption(Argument, L"t", &Value))
        {
            if (!Value)
            {
                if (Index + 1 >= Count)
                    return Fail(IDS_VALUE_EXPECTED, Argument);
                Value = Arguments[++Index];
            }
            if (Value[wcsspn(Value, L" \t")] == UNICODE_NULL)
                return Fail(IDS_VALUE_EMPTY, Argument);
            if (Parsed->Value)
                return Fail(IDS_REPEATED, Argument);
            Parsed->Value = Value;
            ++Parsed->Others;
        }
        else
        {
            /* Anything else is the timeout itself, which /T also gives */
            if (Argument[wcsspn(Argument, L" \t")] == UNICODE_NULL)
                return Fail(IDS_DEFAULT_EMPTY, NULL);
            if (Parsed->Value)
                return Fail(IDS_DEFAULT_REPEATED, NULL);
            Parsed->Value = Argument;
            ++Parsed->Others;
        }
    }
    return TRUE;
}

static BOOL
ParseSeconds(_In_ PCWSTR Text, _Out_ PLONG Seconds)
{
    PWSTR End;
    long Value;

    errno = 0;
    Value = wcstol(Text, &End, 10);
    if (End == Text || errno == ERANGE || Value < TIMEOUT_FOREVER || Value > TIMEOUT_LONGEST)
        return FALSE;
    if (End[wcsspn(End, L" \t")] != UNICODE_NULL)
        return FALSE;
    *Seconds = Value;
    return TRUE;
}

static VOID
WriteString(_In_ UINT Id)
{
    PCWSTR Text = CmdLoadString(Id);

    CmdWrite(STD_OUTPUT_HANDLE, Text);
    free((PVOID)Text);
}

/* Reads the pending input; a key going down ends the wait */
static BOOL
KeyPressed(_In_ HANDLE Input)
{
    INPUT_RECORD Record;
    DWORD Count;

    while (GetNumberOfConsoleInputEvents(Input, &Count) && Count)
    {
        if (!ReadConsoleInputW(Input, &Record, 1, &Count) || !Count)
            return FALSE;
        if (Record.EventType == KEY_EVENT && Record.Event.KeyEvent.bKeyDown)
            return TRUE;
    }
    return FALSE;
}

static BOOL
WaitForKey(_In_ HANDLE Input, _In_ DWORD Milliseconds)
{
    ULONGLONG Deadline = GetTickCount64() + Milliseconds, Now;

    for (;;)
    {
        if (KeyPressed(Input))
            return TRUE;
        Now = GetTickCount64();
        if (Milliseconds != INFINITE && Now >= Deadline)
            return FALSE;
        if (WaitForSingleObject(Input, Milliseconds == INFINITE ? INFINITE : (DWORD)(Deadline - Now)) == WAIT_FAILED)
            return FALSE;
    }
}

static ULONG
CountDigits(_In_ ULONG Value)
{
    ULONG Digits = 1;

    while (Value >= 10)
    {
        Value /= 10;
        ++Digits;
    }
    return Digits;
}

/* Each second backs over the count and writes the next one; a console first moves the cursor behind the count */
static VOID
ShowSeconds(_In_ HANDLE Output, _In_ BOOL Console, _In_ COORD Where, _In_ ULONG Width, _In_ ULONG Seconds)
{
    CONSOLE_SCREEN_BUFFER_INFO Info;
    BOOL Moved = FALSE;
    COORD End = Where;
    ULONG Index;

    if (Console && GetConsoleScreenBufferInfo(Output, &Info))
    {
        End.X += (SHORT)Width;
        Moved = SetConsoleCursorPosition(Output, End);
    }
    for (Index = 0; Index < Width; ++Index)
        CmdWrite(STD_OUTPUT_HANDLE, L"\b");
    CmdPrint(STD_OUTPUT_HANDLE, L"%*lu", (int)Width, Seconds);
    if (Moved)
        SetConsoleCursorPosition(Output, Info.dwCursorPosition);
}

static int
Wait(_In_ LONG Seconds, _In_ BOOL NoBreak)
{
    HANDLE Input = GetStdHandle(STD_INPUT_HANDLE), Output = GetStdHandle(STD_OUTPUT_HANDLE);
    CONSOLE_SCREEN_BUFFER_INFO Info;
    ULONGLONG Start, Next, Now;
    ULONG Left, Width;
    COORD Where = { 0, 0 };
    BOOL Console;

    /* FIXME: the input typed after the key that ends the wait stays in the buffer */
    FlushConsoleInputBuffer(Input);
    CmdWrite(STD_OUTPUT_HANDLE, L"\n");
    if (Seconds == TIMEOUT_FOREVER)
    {
        WriteString(NoBreak ? IDS_PRESS_CTRL_C : IDS_PRESS_KEY);
        if (NoBreak)
        {
            for (;;)
                Sleep(INFINITE);
        }
        WaitForKey(Input, INFINITE);
        CmdWrite(STD_OUTPUT_HANDLE, L"\n");
        return 0;
    }

    WriteString(IDS_WAITING);
    Console = GetConsoleScreenBufferInfo(Output, &Info);
    if (Console)
        Where = Info.dwCursorPosition;
    Width = CountDigits((ULONG)Seconds);
    CmdPrint(STD_OUTPUT_HANDLE, L"%*lu", (int)Width, (ULONG)Seconds);
    WriteString(NoBreak ? IDS_SECONDS_CTRL_C : IDS_SECONDS_KEY);

    Start = GetTickCount64();
    for (Left = (ULONG)Seconds; Left; --Left)
    {
        Next = Start + (ULONGLONG)((ULONG)Seconds - Left + 1) * 1000;
        Now = GetTickCount64();
        if (NoBreak)
            Sleep(Next > Now ? (DWORD)(Next - Now) : 0);
        else if (WaitForKey(Input, Next > Now ? (DWORD)(Next - Now) : 0))
            break;
        ShowSeconds(Output, Console, Where, Width, Left - 1);
    }
    CmdWrite(STD_OUTPUT_HANDLE, L"\n");
    return 0;
}

int
wmain(int argc, WCHAR **argv)
{
    TIMEOUT_ARGUMENTS Arguments;
    PCWSTR Help;
    LONG Seconds;
    DWORD Mode;

    if (!ParseArguments(argc, argv, &Arguments))
        return TIMEOUT_FAILED;
    if (Arguments.Help)
    {
        if (Arguments.Others)
        {
            CmdFailSyntax(L"TIMEOUT");
            return TIMEOUT_FAILED;
        }
        Help = CmdLoadString(IDS_HELP);
        CmdWrite(STD_OUTPUT_HANDLE, Help);
        free((PVOID)Help);
        return 0;
    }
    if (!Arguments.Value)
    {
        CmdFailSyntax(L"TIMEOUT");
        return TIMEOUT_FAILED;
    }
    if (!ParseSeconds(Arguments.Value, &Seconds))
    {
        Fail(IDS_BAD_VALUE, NULL);
        return TIMEOUT_FAILED;
    }
    if (!GetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), &Mode))
    {
        Fail(IDS_REDIRECTED, NULL);
        return TIMEOUT_FAILED;
    }
    return Wait(Seconds, Arguments.NoBreak);
}
