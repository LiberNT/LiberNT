/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the attributes of the row that output scrolls into the bottom of a screen buffer
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"

static void
CheckRow(HANDLE Buffer, SHORT Width, SHORT Row, SHORT From, WORD Expected, PCSTR What)
{
    WORD Attributes[512];
    COORD Start = { From, Row };
    DWORD Read = 0, i, Wrong = 0;

    ok(Width - From <= ARRAYSIZE(Attributes), "the buffer is %d columns wide\n", Width);
    if (Width - From > ARRAYSIZE(Attributes))
        return;
    ok(ReadConsoleOutputAttribute(Buffer, Attributes, Width - From, Start, &Read),
       "ReadConsoleOutputAttribute failed with error %lu\n", GetLastError());
    ok(Read == (DWORD)(Width - From), "read %lu attributes of %d\n", Read, Width - From);
    for (i = 0; i < Read; i++)
    {
        if (Attributes[i] != Expected && !Wrong++)
            ok(FALSE, "%s: column %lu of row %d has attribute %#x, expected %#x\n",
               What, From + i, Row, Attributes[i], Expected);
    }
}

static void
TestScroll(HANDLE Buffer, WORD FillAttribute, WORD TextAttribute, PCSTR What)
{
    CONSOLE_SCREEN_BUFFER_INFO Info;
    COORD Origin = { 0, 0 };
    DWORD Written, Line;
    SHORT Width, Height;

    ok(GetConsoleScreenBufferInfo(Buffer, &Info), "GetConsoleScreenBufferInfo failed with error %lu\n", GetLastError());
    Width = Info.dwSize.X;
    Height = Info.dwSize.Y;
    ok(FillConsoleOutputCharacterW(Buffer, L' ', Width * Height, Origin, &Written),
       "FillConsoleOutputCharacterW failed with error %lu\n", GetLastError());
    ok(FillConsoleOutputAttribute(Buffer, FillAttribute, Width * Height, Origin, &Written),
       "FillConsoleOutputAttribute failed with error %lu\n", GetLastError());
    ok(SetConsoleTextAttribute(Buffer, TextAttribute), "SetConsoleTextAttribute failed with error %lu\n", GetLastError());
    ok(SetConsoleCursorPosition(Buffer, Origin), "SetConsoleCursorPosition failed with error %lu\n", GetLastError());

    for (Line = 0; Line < (DWORD)Height + 2; Line++)
        ok(WriteConsoleW(Buffer, L"x\n", 2, &Written, NULL) && Written == 2,
           "WriteConsoleW failed with error %lu\n", GetLastError());

    ok(GetConsoleScreenBufferInfo(Buffer, &Info), "GetConsoleScreenBufferInfo failed with error %lu\n", GetLastError());
    ok(Info.dwCursorPosition.Y == Height - 1, "%s: the cursor is on row %d of %d\n", What, Info.dwCursorPosition.Y, Height);
    CheckRow(Buffer, Width, Height - 2, 1, TextAttribute, What);
    CheckRow(Buffer, Width, Height - 1, 0, TextAttribute, What);
}

START_TEST(ConsoleScrollFill)
{
    CONSOLE_SCREEN_BUFFER_INFO Info;
    HANDLE Original, Buffer;
    COORD Size;

    Original = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           NULL, OPEN_EXISTING, 0, NULL);
    if (Original == INVALID_HANDLE_VALUE)
    {
        skip("No console (error %lu)\n", GetLastError());
        return;
    }

    Buffer = CreateConsoleScreenBuffer(GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                       NULL, CONSOLE_TEXTMODE_BUFFER, NULL);
    ok(Buffer != INVALID_HANDLE_VALUE, "CreateConsoleScreenBuffer failed with error %lu\n", GetLastError());
    if (Buffer == INVALID_HANDLE_VALUE)
    {
        CloseHandle(Original);
        return;
    }
    ok(GetConsoleScreenBufferInfo(Buffer, &Info), "GetConsoleScreenBufferInfo failed with error %lu\n", GetLastError());
    Size.X = Info.srWindow.Right - Info.srWindow.Left + 1;
    Size.Y = Info.srWindow.Bottom - Info.srWindow.Top + 1;
    ok(SetConsoleScreenBufferSize(Buffer, Size), "SetConsoleScreenBufferSize failed with error %lu\n", GetLastError());

    TestScroll(Buffer, 0x1e, 0x1e, "inactive, same attribute");
    TestScroll(Buffer, 0x1e, 0x2f, "inactive, other attribute");

    ok(SetConsoleActiveScreenBuffer(Buffer), "SetConsoleActiveScreenBuffer failed with error %lu\n", GetLastError());
    TestScroll(Buffer, 0x1e, 0x1e, "active, same attribute");
    TestScroll(Buffer, 0x1e, 0x2f, "active, other attribute");
    SetConsoleActiveScreenBuffer(Original);
    CloseHandle(Buffer);
    CloseHandle(Original);
}
