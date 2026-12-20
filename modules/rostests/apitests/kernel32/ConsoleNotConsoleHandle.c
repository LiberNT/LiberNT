/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the error console functions give for a handle that is not a console
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef BOOL (*CONSOLE_CALL)(HANDLE Handle);

#define CALL_ANY    0
#define CALL_OUTPUT 1
#define CALL_INPUT  2

static BOOL CallGetConsoleMode(HANDLE Handle)
{
    DWORD Mode;
    return GetConsoleMode(Handle, &Mode);
}

static BOOL CallSetConsoleMode(HANDLE Handle)
{
    return SetConsoleMode(Handle, ENABLE_PROCESSED_OUTPUT);
}

static BOOL CallGetConsoleScreenBufferInfo(HANDLE Handle)
{
    CONSOLE_SCREEN_BUFFER_INFO Info;
    return GetConsoleScreenBufferInfo(Handle, &Info);
}

static BOOL CallGetConsoleScreenBufferInfoEx(HANDLE Handle)
{
    CONSOLE_SCREEN_BUFFER_INFOEX Info = { sizeof(Info) };
    return GetConsoleScreenBufferInfoEx(Handle, &Info);
}

static BOOL CallGetConsoleCursorInfo(HANDLE Handle)
{
    CONSOLE_CURSOR_INFO Info;
    return GetConsoleCursorInfo(Handle, &Info);
}

static BOOL CallSetConsoleCursorInfo(HANDLE Handle)
{
    CONSOLE_CURSOR_INFO Info = { 25, TRUE };
    return SetConsoleCursorInfo(Handle, &Info);
}

static BOOL CallSetConsoleCursorPosition(HANDLE Handle)
{
    COORD Position = { 0, 0 };
    return SetConsoleCursorPosition(Handle, Position);
}

static BOOL CallSetConsoleTextAttribute(HANDLE Handle)
{
    return SetConsoleTextAttribute(Handle, FOREGROUND_RED);
}

static BOOL CallSetConsoleScreenBufferSize(HANDLE Handle)
{
    COORD Size = { 80, 300 };
    return SetConsoleScreenBufferSize(Handle, Size);
}

static BOOL CallSetConsoleWindowInfo(HANDLE Handle)
{
    SMALL_RECT Window = { 0, 0, 10, 10 };
    return SetConsoleWindowInfo(Handle, TRUE, &Window);
}

static BOOL CallGetLargestConsoleWindowSize(HANDLE Handle)
{
    COORD Size = GetLargestConsoleWindowSize(Handle);
    return Size.X != 0 || Size.Y != 0;
}

static BOOL CallFillConsoleOutputCharacterW(HANDLE Handle)
{
    COORD Position = { 0, 0 };
    DWORD Written;
    return FillConsoleOutputCharacterW(Handle, L' ', 1, Position, &Written);
}

static BOOL CallFillConsoleOutputAttribute(HANDLE Handle)
{
    COORD Position = { 0, 0 };
    DWORD Written;
    return FillConsoleOutputAttribute(Handle, FOREGROUND_RED, 1, Position, &Written);
}

static BOOL CallReadConsoleOutputCharacterW(HANDLE Handle)
{
    COORD Position = { 0, 0 };
    WCHAR Text[4];
    DWORD Read;
    return ReadConsoleOutputCharacterW(Handle, Text, RTL_NUMBER_OF(Text), Position, &Read);
}

static BOOL CallWriteConsoleOutputCharacterW(HANDLE Handle)
{
    COORD Position = { 0, 0 };
    DWORD Written;
    return WriteConsoleOutputCharacterW(Handle, L"x", 1, Position, &Written);
}

static BOOL CallReadConsoleOutputW(HANDLE Handle)
{
    CHAR_INFO Cells[4];
    COORD Size = { 2, 2 }, Origin = { 0, 0 };
    SMALL_RECT Region = { 0, 0, 1, 1 };
    return ReadConsoleOutputW(Handle, Cells, Size, Origin, &Region);
}

static BOOL CallWriteConsoleOutputW(HANDLE Handle)
{
    CHAR_INFO Cells[4] = { { { L'x' }, FOREGROUND_RED } };
    COORD Size = { 2, 2 }, Origin = { 0, 0 };
    SMALL_RECT Region = { 0, 0, 1, 1 };
    return WriteConsoleOutputW(Handle, Cells, Size, Origin, &Region);
}

static BOOL CallScrollConsoleScreenBufferW(HANDLE Handle)
{
    SMALL_RECT Scroll = { 0, 1, 10, 2 };
    COORD Destination = { 0, 0 };
    CHAR_INFO Fill = { { L' ' }, FOREGROUND_RED };
    return ScrollConsoleScreenBufferW(Handle, &Scroll, NULL, Destination, &Fill);
}

static BOOL CallSetConsoleActiveScreenBuffer(HANDLE Handle)
{
    return SetConsoleActiveScreenBuffer(Handle);
}

static DWORD LastWritten;

static BOOL CallWriteConsoleW(HANDLE Handle)
{
    LastWritten = 0xdeadbeef;
    return WriteConsoleW(Handle, L"x", 1, &LastWritten, NULL);
}

static BOOL CallWriteConsoleA(HANDLE Handle)
{
    LastWritten = 0xdeadbeef;
    return WriteConsoleA(Handle, "x", 1, &LastWritten, NULL);
}

static BOOL CallGetNumberOfConsoleInputEvents(HANDLE Handle)
{
    DWORD Events;
    return GetNumberOfConsoleInputEvents(Handle, &Events);
}

static BOOL CallPeekConsoleInputW(HANDLE Handle)
{
    INPUT_RECORD Record;
    DWORD Read;
    return PeekConsoleInputW(Handle, &Record, 1, &Read);
}

static BOOL CallWriteConsoleInputW(HANDLE Handle)
{
    INPUT_RECORD Record = { 0 };
    DWORD Written;

    Record.EventType = FOCUS_EVENT;
    Record.Event.FocusEvent.bSetFocus = TRUE;
    return WriteConsoleInputW(Handle, &Record, 1, &Written);
}

static BOOL CallFlushConsoleInputBuffer(HANDLE Handle)
{
    return FlushConsoleInputBuffer(Handle);
}

static const struct
{
    PCSTR Name;
    CONSOLE_CALL Call;
    ULONG Kind;
} Calls[] =
{
    { "GetConsoleMode", CallGetConsoleMode, CALL_ANY },
    { "SetConsoleMode", CallSetConsoleMode, CALL_ANY },
    { "GetConsoleScreenBufferInfo", CallGetConsoleScreenBufferInfo, CALL_OUTPUT },
    { "GetConsoleScreenBufferInfoEx", CallGetConsoleScreenBufferInfoEx, CALL_OUTPUT },
    { "GetConsoleCursorInfo", CallGetConsoleCursorInfo, CALL_OUTPUT },
    { "SetConsoleCursorInfo", CallSetConsoleCursorInfo, CALL_OUTPUT },
    { "SetConsoleCursorPosition", CallSetConsoleCursorPosition, CALL_OUTPUT },
    { "SetConsoleTextAttribute", CallSetConsoleTextAttribute, CALL_OUTPUT },
    { "SetConsoleScreenBufferSize", CallSetConsoleScreenBufferSize, CALL_OUTPUT },
    { "SetConsoleWindowInfo", CallSetConsoleWindowInfo, CALL_OUTPUT },
    { "GetLargestConsoleWindowSize", CallGetLargestConsoleWindowSize, CALL_OUTPUT },
    { "FillConsoleOutputCharacterW", CallFillConsoleOutputCharacterW, CALL_OUTPUT },
    { "FillConsoleOutputAttribute", CallFillConsoleOutputAttribute, CALL_OUTPUT },
    { "ReadConsoleOutputCharacterW", CallReadConsoleOutputCharacterW, CALL_OUTPUT },
    { "WriteConsoleOutputCharacterW", CallWriteConsoleOutputCharacterW, CALL_OUTPUT },
    { "ReadConsoleOutputW", CallReadConsoleOutputW, CALL_OUTPUT },
    { "WriteConsoleOutputW", CallWriteConsoleOutputW, CALL_OUTPUT },
    { "ScrollConsoleScreenBufferW", CallScrollConsoleScreenBufferW, CALL_OUTPUT },
    { "SetConsoleActiveScreenBuffer", CallSetConsoleActiveScreenBuffer, CALL_OUTPUT },
    { "WriteConsoleW", CallWriteConsoleW, CALL_OUTPUT },
    { "WriteConsoleA", CallWriteConsoleA, CALL_OUTPUT },
    { "GetNumberOfConsoleInputEvents", CallGetNumberOfConsoleInputEvents, CALL_INPUT },
    { "PeekConsoleInputW", CallPeekConsoleInputW, CALL_INPUT },
    { "WriteConsoleInputW", CallWriteConsoleInputW, CALL_INPUT },
    { "FlushConsoleInputBuffer", CallFlushConsoleInputBuffer, CALL_INPUT },
};

static BOOL IsWriteConsole(CONSOLE_CALL Call)
{
    return Call == CallWriteConsoleW || Call == CallWriteConsoleA;
}

static void TestCalls(PCSTR Kind, HANDLE Handle, ULONG OnlyKind, DWORD WriteError)
{
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Calls); Index++)
    {
        BOOL Result;
        DWORD Error;

        if (OnlyKind != CALL_ANY && Calls[Index].Kind != OnlyKind)
            continue;
        SetLastError(0xdeadbeef);
        Result = Calls[Index].Call(Handle);
        Error = GetLastError();
        ok(!Result, "%s on a %s handle succeeded\n", Calls[Index].Name, Kind);
        if (IsWriteConsole(Calls[Index].Call))
        {
            ok(Error == WriteError, "%s on a %s handle failed with %lu, expected %lu\n", Calls[Index].Name, Kind, Error, WriteError);
            ok(LastWritten == 0xdeadbeef, "%s on a %s handle wrote %lu\n", Calls[Index].Name, Kind, LastWritten);
        }
        else
            ok(Error == ERROR_INVALID_HANDLE, "%s on a %s handle failed with %lu\n", Calls[Index].Name, Kind, Error);
    }
}

static void TestLargeWrite(HANDLE Input)
{
    const DWORD Length = 9 * 1024 * 1024;
    PWCHAR Buffer;
    DWORD Written, Error, Index;
    BOOL Result;

    Buffer = HeapAlloc(GetProcessHeap(), 0, Length * sizeof(WCHAR));
    ok(Buffer != NULL, "HeapAlloc failed\n");
    if (!Buffer)
        return;
    for (Index = 0; Index < Length; Index++)
        Buffer[Index] = L'x';
    Written = 0xdeadbeef;
    SetLastError(0xdeadbeef);
    Result = WriteConsoleW(Input, Buffer, Length, &Written, NULL);
    Error = GetLastError();
    ok(!Result, "WriteConsoleW of %lu characters on a console input handle succeeded\n", Length);
    ok(Error == ERROR_INVALID_HANDLE, "WriteConsoleW of %lu characters on a console input handle failed with %lu\n", Length, Error);
    ok(Written == 0xdeadbeef, "WriteConsoleW of %lu characters on a console input handle wrote %lu\n", Length, Written);
    HeapFree(GetProcessHeap(), 0, Buffer);
}

static void TestConsoleHandles(HANDLE Input, HANDLE Output)
{
    INPUT_RECORD Record;
    CONSOLE_SCREEN_BUFFER_INFO Info;
    DWORD Written, Events;
    BOOL Result;

    ok(FlushConsoleInputBuffer(Input), "FlushConsoleInputBuffer on console input failed with %lu\n", GetLastError());
    ZeroMemory(&Record, sizeof(Record));
    Record.EventType = KEY_EVENT;
    Record.Event.KeyEvent.bKeyDown = TRUE;
    Record.Event.KeyEvent.wRepeatCount = 1;
    Record.Event.KeyEvent.wVirtualKeyCode = 'A';
    Record.Event.KeyEvent.uChar.UnicodeChar = L'a';
    Written = 0xdeadbeef;
    SetLastError(0xdeadbeef);
    Result = WriteConsoleInputW(Input, &Record, 1, &Written);
    ok(Result, "WriteConsoleInputW on console input failed with %lu\n", GetLastError());
    ok(Written == 1, "WriteConsoleInputW on console input wrote %lu records\n", Written);
    Events = 0;
    ok(GetNumberOfConsoleInputEvents(Input, &Events), "GetNumberOfConsoleInputEvents failed with %lu\n", GetLastError());
    ok(Events == 1, "console input holds %lu events after one was written\n", Events);
    ok(FlushConsoleInputBuffer(Input), "FlushConsoleInputBuffer on console input failed with %lu\n", GetLastError());

    Written = 0xdeadbeef;
    SetLastError(0xdeadbeef);
    Result = WriteConsoleW(Output, L".", 1, &Written, NULL);
    ok(Result, "WriteConsoleW on console output failed with %lu\n", GetLastError());
    ok(Written == 1, "WriteConsoleW on console output wrote %lu characters\n", Written);
    ok(GetConsoleScreenBufferInfo(Output, &Info), "GetConsoleScreenBufferInfo on console output failed with %lu\n", GetLastError());
}

static void TestHandle(PCSTR Kind, HANDLE Handle, DWORD WriteError)
{
    ok(Handle != NULL && Handle != INVALID_HANDLE_VALUE, "No %s handle to test\n", Kind);
    if (Handle == NULL || Handle == INVALID_HANDLE_VALUE)
        return;
    TestCalls(Kind, Handle, CALL_ANY, WriteError);
}

START_TEST(ConsoleNotConsoleHandle)
{
    WCHAR Directory[MAX_PATH], Path[MAX_PATH], Name[64];
    HANDLE File, Null, PipeRead, PipeWrite, Event, Folder, Mailslot, Input, Output;
    DWORD Mode, Length;

    Length = GetTempPathW(RTL_NUMBER_OF(Directory), Directory);
    if (Length == 0 || Length >= RTL_NUMBER_OF(Directory))
    {
        ok(0, "GetTempPathW returned %lu, error %lu\n", Length, GetLastError());
        return;
    }
    if (!GetTempFileNameW(Directory, L"cnc", 0, Path))
    {
        ok(0, "GetTempFileNameW failed with %lu\n", GetLastError());
        return;
    }
    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, NULL);
    TestHandle("disk file", File, ERROR_INVALID_HANDLE);
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
    else
        DeleteFileW(Path);

    Folder = CreateFileW(Directory, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                         OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    TestHandle("directory", Folder, ERROR_INVALID_HANDLE);
    if (Folder != INVALID_HANDLE_VALUE)
        CloseHandle(Folder);

    Null = CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    TestHandle("NUL device", Null, ERROR_INVALID_FUNCTION);
    if (Null != INVALID_HANDLE_VALUE)
        CloseHandle(Null);

    if (CreatePipe(&PipeRead, &PipeWrite, NULL, 0))
    {
        TestHandle("pipe read", PipeRead, ERROR_INVALID_FUNCTION);
        TestHandle("pipe write", PipeWrite, ERROR_INVALID_FUNCTION);
        CloseHandle(PipeRead);
        CloseHandle(PipeWrite);
    }
    else
    {
        ok(0, "CreatePipe failed with %lu\n", GetLastError());
    }

    StringCchPrintfW(Name, RTL_NUMBER_OF(Name), L"\\\\.\\mailslot\\ConsoleNotConsoleHandle%lu", GetCurrentProcessId());
    Mailslot = CreateMailslotW(Name, 0, 0, NULL);
    TestHandle("mailslot", Mailslot, ERROR_INVALID_FUNCTION);
    if (Mailslot != INVALID_HANDLE_VALUE)
        CloseHandle(Mailslot);

    Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    TestHandle("event", Event, ERROR_INVALID_HANDLE);
    if (Event)
        CloseHandle(Event);

    TestCalls("NULL", NULL, CALL_ANY, ERROR_INVALID_HANDLE);
    TestCalls("INVALID_HANDLE_VALUE", INVALID_HANDLE_VALUE, CALL_ANY, ERROR_INVALID_HANDLE);

    Input = CreateFileW(L"CONIN$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    Output = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (Input == INVALID_HANDLE_VALUE || Output == INVALID_HANDLE_VALUE || !GetConsoleMode(Output, &Mode))
    {
        skip("The test process has no console\n");
    }
    else
    {
        TestCalls("console input", Input, CALL_OUTPUT, ERROR_INVALID_HANDLE);
        TestLargeWrite(Input);
        TestCalls("console output", Output, CALL_INPUT, ERROR_INVALID_HANDLE);
        TestConsoleHandles(Input, Output);
    }
    if (Input != INVALID_HANDLE_VALUE)
        CloseHandle(Input);
    if (Output != INVALID_HANDLE_VALUE)
        CloseHandle(Output);
}
