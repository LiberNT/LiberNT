/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the console input records of an injected Unicode key
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <winuser.h>

static void ReadToSentinel(HANDLE Input, WCHAR Expected, ULONG *Downs, ULONG *Others)
{
    INPUT_RECORD Record;
    DWORD Read;

    for (;;)
    {
        KEY_EVENT_RECORD *Key = &Record.Event.KeyEvent;

        if (!ReadConsoleInputW(Input, &Record, 1, &Read) || Read != 1)
        {
            ok(FALSE, "ReadConsoleInputW failed with error %lu\n", GetLastError());
            return;
        }
        if (Record.EventType != KEY_EVENT)
            continue;

        trace("down %d vk 0x%x scan 0x%x char 0x%x\n",
              Key->bKeyDown, Key->wVirtualKeyCode, Key->wVirtualScanCode, Key->uChar.UnicodeChar);
        if (Key->wVirtualKeyCode == VK_RETURN)
        {
            if (Key->bKeyDown)
                return;
            continue;
        }
        if (Key->uChar.UnicodeChar == Expected)
            *Downs += Key->bKeyDown ? 1 : 0;
        else if (Key->uChar.UnicodeChar != 0)
            (*Others)++;
    }
}

static void SetKey(INPUT *Input, WORD Vk, WORD Scan, DWORD Flags)
{
    ZeroMemory(Input, sizeof(*Input));
    Input->type = INPUT_KEYBOARD;
    Input->ki.wVk = Vk;
    Input->ki.wScan = Scan;
    Input->ki.dwFlags = Flags;
}

static void TestPacket(HANDLE Input, HWND Window, WCHAR Char)
{
    ULONG Downs = 0, Others = 0;
    INPUT Keys[4];

    SetKey(&Keys[0], 0, Char, KEYEVENTF_UNICODE);
    SetKey(&Keys[1], 0, Char, KEYEVENTF_UNICODE | KEYEVENTF_KEYUP);
    SetKey(&Keys[2], VK_RETURN, 0x1c, 0);
    SetKey(&Keys[3], VK_RETURN, 0x1c, KEYEVENTF_KEYUP);

    FlushConsoleInputBuffer(Input);
    if (GetForegroundWindow() != Window)
    {
        skip("The console window is not in the foreground\n");
        return;
    }
    ok(SendInput(ARRAYSIZE(Keys), Keys, sizeof(Keys[0])) == ARRAYSIZE(Keys),
       "SendInput failed with error %lu\n", GetLastError());
    ReadToSentinel(Input, Char, &Downs, &Others);

    ok(Downs == 1, "0x%x: got %lu key down records\n", Char, Downs);
    ok(Others == 0, "0x%x: got %lu records with another character\n", Char, Others);
}

START_TEST(ConsoleUnicodeInput)
{
    HWND Window = GetConsoleWindow();
    WCHAR Class[64] = { 0 };
    HANDLE Input;
    DWORD Mode;

    if (!Window || !GetClassNameW(Window, Class, ARRAYSIZE(Class)) || !wcscmp(Class, L"PseudoConsoleWindow"))
    {
        skip("No console window\n");
        return;
    }

    Input = CreateFileW(L"CONIN$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                        OPEN_EXISTING, 0, NULL);
    ok(Input != INVALID_HANDLE_VALUE, "CreateFileW failed with error %lu\n", GetLastError());
    if (Input == INVALID_HANDLE_VALUE)
        return;

    ok(GetConsoleMode(Input, &Mode), "GetConsoleMode failed with error %lu\n", GetLastError());
    ok(SetConsoleMode(Input, 0), "SetConsoleMode failed with error %lu\n", GetLastError());
    SetForegroundWindow(Window);
    TestPacket(Input, Window, 0x00e1);
    TestPacket(Input, Window, 0x1ec7);
    SetConsoleMode(Input, Mode);
    CloseHandle(Input);
}
