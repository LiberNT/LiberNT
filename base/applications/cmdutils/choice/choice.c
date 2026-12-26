/*
 * PROJECT:     LiberNT Choice
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Waits for one key out of a set and returns its position
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include <libernt/lntcmd.h>
#include <wincon.h>
#include <winnls.h>
#include <winuser.h>

#include "resource.h"

#define CHOICE_TOOL L"CHOICE"
#define CHOICE_FAILED 255
#define MAX_SECONDS 9999

enum
{
    OptionHelp,
    OptionChoices,
    OptionNoList,
    OptionCase,
    OptionTimeout,
    OptionDefault,
    OptionMessage,
    OptionCount
};

static CMD_OPTION Options[OptionCount] =
{
    [OptionHelp] = { L"/?", CmdOptionSwitch },
    [OptionChoices] = { L"/C", CmdOptionValue, NULL, 0, TRUE },
    [OptionNoList] = { L"/N", CmdOptionSwitch },
    [OptionCase] = { L"/CS", CmdOptionSwitch },
    [OptionTimeout] = { L"/T", CmdOptionValue, NULL, 0, TRUE },
    [OptionDefault] = { L"/D", CmdOptionValue, NULL, 0, TRUE },
    [OptionMessage] = { L"/M", CmdOptionValue, NULL, 0, TRUE }
};

static PCWSTR Choices = L"YN";

typedef struct _KEY_READER
{
    HANDLE Input;
    ULONG Choice;
} KEY_READER, *PKEY_READER;

static WCHAR
FoldKey(_In_ WCHAR Key)
{
    if (!Options[OptionCase].Present && Key >= L'a' && Key <= L'z')
        Key -= L'a' - L'A';
    return Key;
}

/* Returns the position counted from 1, or 0 */
static ULONG
FindKey(_In_ WCHAR Key)
{
    ULONG Index;

    for (Index = 0; Choices[Index]; ++Index)
    {
        if (FoldKey(Choices[Index]) == FoldKey(Key))
            return Index + 1;
    }
    return 0;
}

static BOOL
IsKeyAllowed(_In_ WCHAR Key)
{
    return (Key >= L'a' && Key <= L'z') || (Key >= L'A' && Key <= L'Z') || (Key >= L'0' && Key <= L'9') ||
           (Key >= 0x7f && Key != 0xa0);
}

static BOOL
Fail(_In_ UINT Message, _In_ BOOL Hint)
{
    CmdPrintResource(STD_ERROR_HANDLE, Message);
    if (Hint)
        CmdPrintUsageHint(CHOICE_TOOL);
    return FALSE;
}

static BOOL
CheckChoices(VOID)
{
    ULONG Index;

    if (Options[OptionChoices].Present)
        Choices = Options[OptionChoices].Value;
    if (!*Choices)
        return Fail(IDS_NO_CHOICES, FALSE);
    for (Index = 0; Choices[Index]; ++Index)
    {
        if (!IsKeyAllowed(Choices[Index]))
            return Fail(IDS_BAD_CHARACTER, FALSE);
        if (FindKey(Choices[Index]) != Index + 1)
            return Fail(IDS_DUPLICATE, FALSE);
    }
    return TRUE;
}

static BOOL
CheckTimeout(_Out_ PLONG Seconds)
{
    PCWSTR Text = Options[OptionTimeout].Value, Key = Options[OptionDefault].Value;
    PWSTR End;

    *Seconds = 0;
    if (!Options[OptionDefault].Present)
        return !Options[OptionTimeout].Present || Fail(IDS_TIMEOUT_ALONE, TRUE);
    if (!Options[OptionTimeout].Present)
        return Fail(IDS_DEFAULT_ALONE, TRUE);

    Text += wcsspn(Text, L" \t");
    if (!*Text)
        return Fail(IDS_TIMEOUT_EMPTY, FALSE);

    _set_errno(0);
    *Seconds = wcstol(Text, &End, 10);
    if (End == Text || errno == ERANGE || End[wcsspn(End, L" \t")])
        return Fail(IDS_TIMEOUT_INVALID, FALSE);
    if (*Seconds < 0 || *Seconds > MAX_SECONDS)
        return Fail(IDS_TIMEOUT_RANGE, TRUE);
    if (!*Key)
        return Fail(IDS_DEFAULT_EMPTY, FALSE);
    if (Key[1])
        return Fail(IDS_DEFAULT_LONG, TRUE);
    return FindKey(*Key) || Fail(IDS_DEFAULT_UNKNOWN, TRUE);
}

static VOID
PrintPrompt(VOID)
{
    ULONG Index;

    if (Options[OptionMessage].Present)
        CmdPrint(STD_OUTPUT_HANDLE, L"%s ", Options[OptionMessage].Value);
    if (Options[OptionNoList].Present)
        return;
    for (Index = 0; Choices[Index]; ++Index)
        CmdPrint(STD_OUTPUT_HANDLE, L"%c%c", Index ? L',' : L'[', FoldKey(Choices[Index]));
    CmdWrite(STD_OUTPUT_HANDLE, L"]?");
}

static DWORD
RemainingTime(_In_ ULONGLONG Start, _In_ DWORD Timeout)
{
    ULONGLONG Elapsed = GetTickCount64() - Start;

    if (Timeout == INFINITE)
        return INFINITE;
    return Elapsed >= Timeout ? 0 : Timeout - (DWORD)Elapsed;
}

static ULONG
ReadConsoleKey(_In_ HANDLE Input, _In_ DWORD Timeout)
{
    ULONGLONG Start = GetTickCount64();
    INPUT_RECORD Record;
    ULONG Choice;
    DWORD Count;

    while (WaitForSingleObject(Input, RemainingTime(Start, Timeout)) == WAIT_OBJECT_0)
    {
        if (!ReadConsoleInputW(Input, &Record, 1, &Count) || !Count)
            break;
        if (Record.EventType != KEY_EVENT || !Record.Event.KeyEvent.bKeyDown || !Record.Event.KeyEvent.uChar.UnicodeChar)
            continue;
        Choice = FindKey(Record.Event.KeyEvent.uChar.UnicodeChar);
        if (Choice)
            return Choice;
        MessageBeep(MB_OK);
    }
    return 0;
}

static DWORD WINAPI
ReadFileKeys(_In_ PVOID Parameter)
{
    PKEY_READER Reader = Parameter;
    CHAR Bytes[2];
    DWORD Read, Used = 0;
    WCHAR Key;

    while (!Reader->Choice && ReadFile(Reader->Input, &Bytes[Used], 1, &Read, NULL) && Read)
    {
        if (!Used && IsDBCSLeadByteEx(GetOEMCP(), Bytes[0]))
        {
            Used = 1;
            continue;
        }
        if (MultiByteToWideChar(CP_OEMCP, 0, Bytes, Used + 1, &Key, 1) == 1)
            Reader->Choice = FindKey(Key);
        Used = 0;
    }
    return 0;
}

static ULONG
ReadFileKey(_In_ HANDLE Input, _In_ DWORD Timeout)
{
    static KEY_READER Reader;
    ULONGLONG Start = GetTickCount64();
    ULONG Choice = 0;
    HANDLE Thread;

    Reader.Input = Input;
    Thread = CreateThread(NULL, 0, ReadFileKeys, &Reader, 0, NULL);
    if (!Thread)
        return 0;
    if (WaitForSingleObject(Thread, Timeout) == WAIT_OBJECT_0)
    {
        Choice = Reader.Choice;
        if (!Choice && Timeout != INFINITE)
            Sleep(RemainingTime(Start, Timeout));
    }
    CloseHandle(Thread);
    return Choice;
}

static BOOL WINAPI
HandleBreak(_In_ DWORD Event)
{
    if (Event != CTRL_C_EVENT && Event != CTRL_BREAK_EVENT)
        return FALSE;
    CmdWrite(STD_OUTPUT_HANDLE, L"\n");
    ExitProcess(0);
}

static ULONG
ReadKey(_In_ DWORD Timeout)
{
    HANDLE Input = GetStdHandle(STD_INPUT_HANDLE);
    DWORD Mode;
    ULONG Choice;

    if (!Timeout)
        return FindKey(*Options[OptionDefault].Value);
    /* A positive /T leaves a pipe read pending until an answer or EOF. */
    if (GetFileType(Input) == FILE_TYPE_PIPE)
    {
        KEY_READER Reader = { Input };

        ReadFileKeys(&Reader);
        return Reader.Choice;
    }
    if (!GetConsoleMode(Input, &Mode))
    {
        Choice = ReadFileKey(Input, Timeout);
    }
    else
    {
        SetConsoleCtrlHandler(HandleBreak, TRUE);
        SetConsoleMode(Input, ENABLE_PROCESSED_INPUT);
        Choice = ReadConsoleKey(Input, Timeout);
        SetConsoleMode(Input, Mode);
    }
    if (!Choice && Timeout != INFINITE)
        return FindKey(*Options[OptionDefault].Value);
    return Choice;
}

int
wmain(int Count, WCHAR **Arguments)
{
    ULONG Choice;
    LONG Seconds;

    if (!CmdParseOptions(CHOICE_TOOL, Count, Arguments, Options, OptionCount, NULL))
        return CHOICE_FAILED;
    if (Options[OptionHelp].Present)
    {
        if (Count > 2)
        {
            CmdFailSyntax(CHOICE_TOOL);
            return CHOICE_FAILED;
        }
        CmdPrintResource(STD_OUTPUT_HANDLE, IDS_USAGE);
        return 0;
    }
    if (!CheckChoices() || !CheckTimeout(&Seconds))
        return CHOICE_FAILED;

    /* A key pressed before the question is not an answer to it */
    FlushConsoleInputBuffer(GetStdHandle(STD_INPUT_HANDLE));
    PrintPrompt();
    Choice = ReadKey(Options[OptionTimeout].Present ? Seconds * 1000 : INFINITE);
    if (!Choice)
    {
        Fail(IDS_NO_INPUT, FALSE);
        return CHOICE_FAILED;
    }
    CmdPrint(STD_OUTPUT_HANDLE, L"%c\n", FoldKey(Choices[Choice - 1]));
    return (int)Choice;
}
