/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which console input handle keeps the rest of a line read in part
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <winuser.h>

static HANDLE Typist;

static HANDLE
OpenInput(VOID)
{
    HANDLE Input = CreateFileW(L"CONIN$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                               OPEN_EXISTING, 0, NULL);

    ok(Input != INVALID_HANDLE_VALUE, "Opening CONIN$ failed with error %lu\n", GetLastError());
    return Input;
}

static BOOL
Type(PCWSTR Keys)
{
    INPUT_RECORD Record;
    DWORD Written;

    for (; *Keys; ++Keys)
    {
        ZeroMemory(&Record, sizeof(Record));
        Record.EventType = KEY_EVENT;
        Record.Event.KeyEvent.bKeyDown = TRUE;
        Record.Event.KeyEvent.wRepeatCount = 1;
        Record.Event.KeyEvent.wVirtualKeyCode = *Keys == L'\r' ? VK_RETURN : LOBYTE(VkKeyScanW(*Keys));
        Record.Event.KeyEvent.uChar.UnicodeChar = *Keys;
        if (!WriteConsoleInputW(Typist, &Record, 1, &Written) || Written != 1)
            return FALSE;
        Record.Event.KeyEvent.bKeyDown = FALSE;
        if (!WriteConsoleInputW(Typist, &Record, 1, &Written) || Written != 1)
            return FALSE;
    }
    return TRUE;
}

static PCSTR
ShowText(PCWSTR Text, DWORD Length)
{
    static CHAR Shown[128];
    DWORD Used = 0, Index;

    for (Index = 0; Index < Length && Used + 8 < sizeof(Shown); ++Index)
    {
        if (Text[Index] == L'\r')
            Used += sprintf(Shown + Used, "\\r");
        else if (Text[Index] == L'\n')
            Used += sprintf(Shown + Used, "\\n");
        else if (Text[Index] >= 0x20 && Text[Index] < 0x7F)
            Shown[Used++] = (CHAR)Text[Index];
        else
            Used += sprintf(Shown + Used, "\\x%04x", Text[Index]);
    }
    Shown[Used] = 0;
    return Shown;
}

static VOID
CheckRead(PCSTR Step, HANDLE Input, DWORD Size, PCWSTR Expected)
{
    WCHAR Buffer[32];
    DWORD Read = 0;
    BOOL Success;

    ok(Size < ARRAYSIZE(Buffer), "%s: the buffer is too small\n", Step);
    Success = ReadConsoleW(Input, Buffer, Size, &Read, NULL);
    ok(Success, "%s: ReadConsoleW failed with error %lu\n", Step, GetLastError());
    if (Read > Size)
        Read = Size;
    ok(Read == wcslen(Expected) && !wcsncmp(Buffer, Expected, Read), "%s: read '%s'\n", Step, ShowText(Buffer, Read));
}

static VOID
TestSameHandle(VOID)
{
    HANDLE Input = OpenInput();

    if (Input == INVALID_HANDLE_VALUE)
        return;
    ok(FlushConsoleInputBuffer(Typist), "FlushConsoleInputBuffer failed with error %lu\n", GetLastError());
    ok(Type(L"ab\r"), "The first line was not typed: %lu\n", GetLastError());
    CheckRead("same handle, first read", Input, 1, L"a");
    ok(Type(L"cd\r"), "The second line was not typed: %lu\n", GetLastError());
    CheckRead("same handle, second read", Input, 16, L"b\r\n");
    CheckRead("same handle, third read", Input, 16, L"cd\r\n");
    CloseHandle(Input);
}

static VOID
TestClosedHandle(VOID)
{
    HANDLE First = OpenInput(), Second;

    if (First == INVALID_HANDLE_VALUE)
        return;
    ok(FlushConsoleInputBuffer(Typist), "FlushConsoleInputBuffer failed with error %lu\n", GetLastError());
    ok(Type(L"ab\r"), "The first line was not typed: %lu\n", GetLastError());
    CheckRead("closed handle, first read", First, 1, L"a");
    CloseHandle(First);
    ok(Type(L"cd\r"), "The second line was not typed: %lu\n", GetLastError());
    Second = OpenInput();
    if (Second == INVALID_HANDLE_VALUE)
        return;
    CheckRead("closed handle, read on a new handle", Second, 16, L"cd\r\n");
    CloseHandle(Second);
}

static VOID
TestTwoHandles(VOID)
{
    HANDLE First = OpenInput(), Second = OpenInput();

    if (First == INVALID_HANDLE_VALUE || Second == INVALID_HANDLE_VALUE)
    {
        if (First != INVALID_HANDLE_VALUE)
            CloseHandle(First);
        if (Second != INVALID_HANDLE_VALUE)
            CloseHandle(Second);
        return;
    }
    ok(FlushConsoleInputBuffer(Typist), "FlushConsoleInputBuffer failed with error %lu\n", GetLastError());
    ok(Type(L"ab\r"), "The first line was not typed: %lu\n", GetLastError());
    CheckRead("two handles, first read", First, 1, L"a");
    ok(Type(L"cd\r"), "The second line was not typed: %lu\n", GetLastError());
    CheckRead("two handles, read on the other handle", Second, 16, L"cd\r\n");
    ok(Type(L"ef\r"), "The third line was not typed: %lu\n", GetLastError());
    CheckRead("two handles, read on the first handle", First, 16, L"b\r\n");
    CloseHandle(Second);
    CloseHandle(First);
}

static VOID
TestDuplicatedHandle(VOID)
{
    HANDLE First = OpenInput(), Copy = NULL;

    if (First == INVALID_HANDLE_VALUE)
        return;
    if (!DuplicateHandle(GetCurrentProcess(), First, GetCurrentProcess(), &Copy, 0, FALSE, DUPLICATE_SAME_ACCESS))
    {
        ok(0, "DuplicateHandle failed with error %lu\n", GetLastError());
        CloseHandle(First);
        return;
    }
    ok(FlushConsoleInputBuffer(Typist), "FlushConsoleInputBuffer failed with error %lu\n", GetLastError());
    ok(Type(L"ab\r"), "The first line was not typed: %lu\n", GetLastError());
    CheckRead("duplicated handle, first read", First, 1, L"a");
    CloseHandle(First);
    ok(Type(L"cd\r"), "The second line was not typed: %lu\n", GetLastError());
    CheckRead("duplicated handle, read on the copy", Copy, 16, L"b\r\n");
    CloseHandle(Copy);
}

START_TEST(ConsoleReadRemainder)
{
    DWORD Mode;

    Typist = OpenInput();
    if (Typist == INVALID_HANDLE_VALUE)
        return;
    if (!GetConsoleMode(Typist, &Mode) || !(Mode & ENABLE_LINE_INPUT))
    {
        skip("The console input is not in line mode: 0x%lx\n", Mode);
        CloseHandle(Typist);
        return;
    }
    TestSameHandle();
    TestClosedHandle();
    TestTwoHandles();
    TestDuplicatedHandle();
    FlushConsoleInputBuffer(Typist);
    CloseHandle(Typist);
}
