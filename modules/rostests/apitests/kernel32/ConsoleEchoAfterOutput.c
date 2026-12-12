/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a pending line read echoes at the cursor left by other output
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"
#include <winuser.h>

#define COOKED_MODE (ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT | ENABLE_PROCESSED_INPUT)

static HANDLE Input;
static HANDLE Output;

typedef struct _READ_LINE
{
    WCHAR Buffer[16];
    DWORD Count;
    BOOL Result;
} READ_LINE;

static DWORD WINAPI ReadLineThread(PVOID Parameter)
{
    READ_LINE *Line = Parameter;

    Line->Result = ReadConsoleW(Input, Line->Buffer, ARRAYSIZE(Line->Buffer) - 1, &Line->Count, NULL);
    return 0;
}

static void TypeKeys(PCWSTR Chars, WORD Key)
{
    INPUT_RECORD Records[16];
    DWORD Index, Count = (DWORD)wcslen(Chars), Written;

    ZeroMemory(Records, sizeof(Records));
    for (Index = 0; Index < Count; Index++)
    {
        Records[Index * 2].EventType = KEY_EVENT;
        Records[Index * 2].Event.KeyEvent.bKeyDown = TRUE;
        Records[Index * 2].Event.KeyEvent.wRepeatCount = 1;
        Records[Index * 2].Event.KeyEvent.wVirtualKeyCode = Key ? Key : (WORD)towupper(Chars[Index]);
        Records[Index * 2].Event.KeyEvent.uChar.UnicodeChar = Chars[Index];
        Records[Index * 2 + 1] = Records[Index * 2];
        Records[Index * 2 + 1].Event.KeyEvent.bKeyDown = FALSE;
    }
    ok(WriteConsoleInputW(Input, Records, Count * 2, &Written) && Written == Count * 2,
       "WriteConsoleInputW failed with error %lu\n", GetLastError());
}

static void WaitForConsumed(HANDLE Thread)
{
    DWORD Events;

    while (GetNumberOfConsoleInputEvents(Input, &Events) && Events &&
           WaitForSingleObject(Thread, 0) == WAIT_TIMEOUT)
        SwitchToThread();
}

static COORD GetCursorPosition(void)
{
    CONSOLE_SCREEN_BUFFER_INFO Info;
    COORD Cursor = { -1, -1 };

    if (GetConsoleScreenBufferInfo(Output, &Info))
        Cursor = Info.dwCursorPosition;
    return Cursor;
}

static void CheckRow(SHORT Row, PCWSTR Expected, PCSTR Step)
{
    WCHAR Text[16];
    COORD Origin = { 0, Row };
    DWORD Length = (DWORD)wcslen(Expected), Read = 0;

    ZeroMemory(Text, sizeof(Text));
    ok(ReadConsoleOutputCharacterW(Output, Text, Length + 1, Origin, &Read) && Read == Length + 1,
       "%s: ReadConsoleOutputCharacterW failed with error %lu\n", Step, GetLastError());
    ok(!wcsncmp(Text, Expected, Length) && Text[Length] == L' ',
       "%s: row %d is \"%S\", expected \"%S\"\n", Step, Row, Text, Expected);
}

static void CheckCursor(SHORT X, SHORT Y, PCSTR Step)
{
    COORD Cursor = GetCursorPosition();

    ok(Cursor.X == X && Cursor.Y == Y, "%s: cursor at %d,%d, expected %d,%d\n", Step, Cursor.X, Cursor.Y, X, Y);
}

START_TEST(ConsoleEchoAfterOutput)
{
    CONSOLE_SCREEN_BUFFER_INFO Info;
    HANDLE Previous, Thread;
    READ_LINE Line = { { 0 } };
    COORD Origin = { 0, 0 };
    DWORD Mode, Written;
    SHORT Width;

    Input = CreateFileW(L"CONIN$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                        OPEN_EXISTING, 0, NULL);
    Previous = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                           OPEN_EXISTING, 0, NULL);
    if (Input == INVALID_HANDLE_VALUE || Previous == INVALID_HANDLE_VALUE)
    {
        skip("No console\n");
        return;
    }
    Output = CreateConsoleScreenBuffer(GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                                       CONSOLE_TEXTMODE_BUFFER, NULL);
    ok(Output != INVALID_HANDLE_VALUE, "CreateConsoleScreenBuffer failed with error %lu\n", GetLastError());
    if (Output == INVALID_HANDLE_VALUE)
        return;
    ok(SetConsoleActiveScreenBuffer(Output), "SetConsoleActiveScreenBuffer failed with error %lu\n", GetLastError());
    ok(GetConsoleScreenBufferInfo(Output, &Info), "GetConsoleScreenBufferInfo failed with error %lu\n", GetLastError());
    Width = Info.dwSize.X;
    ok(SetConsoleCursorPosition(Output, Origin), "SetConsoleCursorPosition failed with error %lu\n", GetLastError());
    GetConsoleMode(Input, &Mode);
    ok(SetConsoleMode(Input, COOKED_MODE | ENABLE_INSERT_MODE | ENABLE_EXTENDED_FLAGS),
       "SetConsoleMode failed with error %lu\n", GetLastError());
    FlushConsoleInputBuffer(Input);

    TypeKeys(L"abc", 0);
    Thread = CreateThread(NULL, 0, ReadLineThread, &Line, 0, NULL);
    ok(Thread != NULL, "CreateThread failed with error %lu\n", GetLastError());
    if (Thread)
    {
        WaitForConsumed(Thread);
        CheckRow(0, L"abc", "typed");
        CheckCursor(3, 0, "typed");

        ok(WriteConsoleW(Output, L"XYZ\r\n", 5, &Written, NULL) && Written == 5,
           "WriteConsoleW failed with error %lu\n", GetLastError());
        CheckRow(0, L"abcXYZ", "other output");
        CheckCursor(0, 1, "other output");

        TypeKeys(L"d", 0);
        WaitForConsumed(Thread);
        CheckRow(0, L"abcXYZ", "typed after output");
        CheckRow(1, L"d", "typed after output");
        CheckCursor(1, 1, "typed after output");

        TypeKeys(L"\b\b", VK_BACK);
        WaitForConsumed(Thread);
        CheckRow(0, L"abcXYZ", "erased after output");
        CheckRow(1, L"", "erased after output");
        CheckCursor(Width - 1, 0, "erased after output");

        TypeKeys(L"\r", VK_RETURN);
        ok(WaitForSingleObject(Thread, 5000) == WAIT_OBJECT_0, "ReadConsoleW did not return\n");
        CloseHandle(Thread);
        ok(Line.Result && Line.Count == 4 && !wcsncmp(Line.Buffer, L"ab\r\n", 4),
           "ReadConsoleW returned %lu characters \"%S\"\n", Line.Count, Line.Buffer);
    }

    SetConsoleMode(Input, Mode);
    SetConsoleActiveScreenBuffer(Previous);
    CloseHandle(Output);
    CloseHandle(Previous);
    CloseHandle(Input);
}
