/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the error console functions give for a handle that is not a console
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef BOOL (*CONSOLE_CALL)(HANDLE Handle);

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

static BOOL CallSetConsoleCursorPosition(HANDLE Handle)
{
    COORD Position = { 0, 0 };
    return SetConsoleCursorPosition(Handle, Position);
}

static BOOL CallSetConsoleTextAttribute(HANDLE Handle)
{
    return SetConsoleTextAttribute(Handle, FOREGROUND_RED);
}

static BOOL CallFillConsoleOutputCharacterW(HANDLE Handle)
{
    COORD Position = { 0, 0 };
    DWORD Written;
    return FillConsoleOutputCharacterW(Handle, L' ', 1, Position, &Written);
}

static BOOL CallReadConsoleOutputCharacterW(HANDLE Handle)
{
    COORD Position = { 0, 0 };
    WCHAR Text[4];
    DWORD Read;
    return ReadConsoleOutputCharacterW(Handle, Text, RTL_NUMBER_OF(Text), Position, &Read);
}

static BOOL CallWriteConsoleW(HANDLE Handle)
{
    DWORD Written;
    return WriteConsoleW(Handle, L"x", 1, &Written, NULL);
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

static BOOL CallFlushConsoleInputBuffer(HANDLE Handle)
{
    return FlushConsoleInputBuffer(Handle);
}

static const struct
{
    PCSTR Name;
    CONSOLE_CALL Call;
} Calls[] =
{
    { "GetConsoleMode", CallGetConsoleMode },
    { "SetConsoleMode", CallSetConsoleMode },
    { "GetConsoleScreenBufferInfo", CallGetConsoleScreenBufferInfo },
    { "GetConsoleScreenBufferInfoEx", CallGetConsoleScreenBufferInfoEx },
    { "GetConsoleCursorInfo", CallGetConsoleCursorInfo },
    { "SetConsoleCursorPosition", CallSetConsoleCursorPosition },
    { "SetConsoleTextAttribute", CallSetConsoleTextAttribute },
    { "FillConsoleOutputCharacterW", CallFillConsoleOutputCharacterW },
    { "ReadConsoleOutputCharacterW", CallReadConsoleOutputCharacterW },
    { "WriteConsoleW", CallWriteConsoleW },
    { "GetNumberOfConsoleInputEvents", CallGetNumberOfConsoleInputEvents },
    { "PeekConsoleInputW", CallPeekConsoleInputW },
    { "FlushConsoleInputBuffer", CallFlushConsoleInputBuffer },
};

static void TestHandle(PCSTR Kind, HANDLE Handle, DWORD WriteError)
{
    ULONG Index;

    ok(Handle != NULL && Handle != INVALID_HANDLE_VALUE, "No %s handle to test\n", Kind);
    if (Handle == NULL || Handle == INVALID_HANDLE_VALUE)
        return;

    for (Index = 0; Index < RTL_NUMBER_OF(Calls); Index++)
    {
        BOOL Result;
        DWORD Error;

        SetLastError(0xdeadbeef);
        Result = Calls[Index].Call(Handle);
        Error = GetLastError();
        ok(!Result, "%s on a %s handle succeeded\n", Calls[Index].Name, Kind);
        if (Calls[Index].Call == CallWriteConsoleW)
            ok(Error == WriteError, "%s on a %s handle failed with %lu, expected %lu\n", Calls[Index].Name, Kind, Error, WriteError);
        else
            ok(Error == ERROR_INVALID_HANDLE, "%s on a %s handle failed with %lu\n", Calls[Index].Name, Kind, Error);
    }
}

START_TEST(ConsoleNotConsoleHandle)
{
    WCHAR Directory[MAX_PATH], Path[MAX_PATH];
    HANDLE File, Null, PipeRead, PipeWrite, Event;

    ok(GetTempPathW(RTL_NUMBER_OF(Directory), Directory) != 0, "GetTempPathW failed with %lu\n", GetLastError());
    ok(GetTempFileNameW(Directory, L"cnc", 0, Path) != 0, "GetTempFileNameW failed with %lu\n", GetLastError());
    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, NULL);
    TestHandle("disk file", File, ERROR_INVALID_HANDLE);
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);

    Null = CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    TestHandle("NUL device", Null, ERROR_INVALID_FUNCTION);
    if (Null != INVALID_HANDLE_VALUE)
        CloseHandle(Null);

    ok(CreatePipe(&PipeRead, &PipeWrite, NULL, 0), "CreatePipe failed with %lu\n", GetLastError());
    TestHandle("pipe read", PipeRead, ERROR_INVALID_FUNCTION);
    TestHandle("pipe write", PipeWrite, ERROR_INVALID_FUNCTION);
    CloseHandle(PipeRead);
    CloseHandle(PipeWrite);

    Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    TestHandle("event", Event, ERROR_INVALID_HANDLE);
    if (Event)
        CloseHandle(Event);
}
