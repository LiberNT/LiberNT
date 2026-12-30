/*
 * PROJECT:     LiberNT Terminal unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the win32-input-mode key records Terminal sends
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "terminal.h"
#include <apitest.h>

static void Write(Vt::Screen &screen, const char *text)
{
    screen.Write(text, strlen(text));
}

static void CheckMode()
{
    Vt::Screen screen(80, 25, 100);

    ok(!screen.Win32InputMode(), "win32-input-mode was on before the request\n");
    Write(screen, "\x1b[?9001h");
    ok(screen.Win32InputMode(), "win32-input-mode was not enabled\n");
    Write(screen, "\x1b[!p");
    ok(screen.Win32InputMode(), "a soft reset turned win32-input-mode off\n");
    Write(screen, "\x1b" "c");
    ok(!screen.Win32InputMode(), "a hard reset kept win32-input-mode\n");
    Write(screen, "\x1b[?9001h\x1b[?9001l");
    ok(!screen.Win32InputMode(), "win32-input-mode was not disabled\n");
    Write(screen, "\x1b[?1;9001h");
    ok(screen.Win32InputMode() && screen.ApplicationCursorKeys(), "a combined mode request was not applied\n");
    Write(screen, "\x1b[?9001l\x1b[9001h");
    ok(!screen.Win32InputMode(), "an ANSI mode 9001 changed the private mode\n");
}

static void CheckRecords()
{
    ok(Win32KeyInput::Record(VK_RETURN, 0x1c, L'\r', true, NUMLOCK_ON, 1) == "\x1b[13;28;13;1;32;1_",
       "incorrect Enter key-down record\n");
    ok(Win32KeyInput::Record(VK_RETURN, 0x1c, L'\r', false, NUMLOCK_ON, 1) == "\x1b[13;28;13;0;32;1_",
       "incorrect Enter key-up record\n");
    ok(Win32KeyInput::Record(VK_PACKET, 0, 0x20ac, true, 0, 3) == "\x1b[231;0;8364;1;0;3_",
       "incorrect record above the ASCII range\n");
    ok(Win32KeyInput::Record(0xff, 0xff, 0xffff, true, 0xffffffff, 0xffff) ==
       "\x1b[255;255;65535;1;4294967295;65535_", "incorrect record with the largest values\n");
    ok(Win32KeyInput::IsModifier(VK_LSHIFT) && Win32KeyInput::IsModifier(VK_RMENU) &&
       Win32KeyInput::IsModifier(VK_CAPITAL) && !Win32KeyInput::IsModifier('A') && !Win32KeyInput::IsModifier(VK_F1),
       "modifier keys are not recognised\n");
}

static void CheckPairing()
{
    Win32KeyInput keys;
    std::string record;

    ok(keys.NoCharacter().empty(), "a key-down was sent with no key pressed\n");
    ok(keys.Release('A', 30, 0).empty(), "a key-up was sent for a key never pressed\n");

    keys.Press('A', 30, SHIFT_PRESSED, 1);
    ok(keys.Pending(), "the key-down does not wait for its character\n");
    record = keys.Character(L'A', SHIFT_PRESSED);
    ok(record == "\x1b[65;30;65;1;16;1_", "letter key-down was %s\n", record.c_str() + 1);
    ok(!keys.Pending(), "the key-down still waits\n");
    record = keys.Release('A', 30, 0);
    ok(record == "\x1b[65;30;65;0;0;1_", "letter key-up was %s\n", record.c_str() + 1);
    ok(keys.Release('A', 30, 0).empty(), "a second key-up was sent\n");

    keys.Press(VK_UP, 72, ENHANCED_KEY, 3);
    record = keys.NoCharacter();
    ok(record == "\x1b[38;72;0;1;256;3_", "arrow key-down was %s\n", record.c_str() + 1);
    ok(keys.NoCharacter().empty(), "the arrow key-down was sent twice\n");
    record = keys.Release(VK_UP, 72, ENHANCED_KEY);
    ok(record == "\x1b[38;72;0;0;256;1_", "arrow key-up was %s\n", record.c_str() + 1);

    keys.Press(VK_OEM_7, 40, 0, 1);
    keys.DeadCharacter();
    ok(!keys.Pending(), "a dead key still waits\n");
    ok(keys.Release(VK_OEM_7, 40, 0).empty(), "a dead key sent a key-up\n");
    keys.Press('E', 18, 0, 1);
    record = keys.Character(0xe9, 0);
    ok(record == "\x1b[69;18;233;1;0;1_", "the composed key-down was %s\n", record.c_str() + 1);
    record = keys.Release('E', 18, 0);
    ok(record == "\x1b[69;18;233;0;0;1_", "the composed key-up was %s\n", record.c_str() + 1);

    record = keys.Character(0xd83d, 0);
    ok(record == "\x1b[0;0;55357;1;0;1_\x1b[0;0;55357;0;0;1_", "a character with no key was %s\n", record.c_str() + 1);

    keys.Press(VK_SHIFT, 42, SHIFT_PRESSED, 1);
    record = keys.NoCharacter();
    ok(record == "\x1b[16;42;0;1;16;1_", "Shift key-down was %s\n", record.c_str() + 1);
    keys.Press('B', 48, SHIFT_PRESSED, 1);
    record = keys.Character(L'B', SHIFT_PRESSED);
    ok(record == "\x1b[66;48;66;1;16;1_", "Shift+B key-down was %s\n", record.c_str() + 1);
    record = keys.Release(VK_SHIFT, 42, 0);
    ok(record == "\x1b[16;42;0;0;0;1_", "Shift key-up was %s\n", record.c_str() + 1);
    record = keys.Release('B', 48, 0);
    ok(record == "\x1b[66;48;66;0;0;1_", "B key-up after Shift was %s\n", record.c_str() + 1);

    keys.Press('C', 46, LEFT_CTRL_PRESSED, 1);
    record = keys.Character(3, LEFT_CTRL_PRESSED);
    ok(record == "\x1b[67;46;3;1;8;1_", "Ctrl+C key-down was %s\n", record.c_str() + 1);
    keys.Press('C', 46, LEFT_CTRL_PRESSED, 2);
    record = keys.Character(3, LEFT_CTRL_PRESSED);
    ok(record == "\x1b[67;46;3;1;8;2_", "the repeated Ctrl+C key-down was %s\n", record.c_str() + 1);
    record = keys.Release('C', 46, 0);
    ok(record == "\x1b[67;46;3;0;0;1_", "Ctrl+C key-up was %s\n", record.c_str() + 1);

    keys.Press(VK_SPACE, 57, LEFT_ALT_PRESSED, 1);
    keys.Cancel();
    ok(!keys.Pending() && keys.NoCharacter().empty(), "a cancelled key-down was sent\n");
    ok(keys.Release(VK_SPACE, 57, 0).empty(), "a cancelled key sent a key-up\n");

    keys.Press('D', 32, 0, 0);
    record = keys.Character(L'd', 0);
    ok(record == "\x1b[68;32;100;1;0;1_", "a key-down with no repeat count was %s\n", record.c_str() + 1);
    keys.Reset();
    ok(keys.Release('D', 32, 0).empty(), "a key-up was sent after the focus moved\n");

    keys.Press(0x100, 0, 0, 1);
    ok(!keys.Pending(), "a virtual key beyond the table was accepted\n");
    ok(keys.Release(0x100, 0, 0).empty(), "a key-up beyond the table was sent\n");
}

START_TEST(Win32Input)
{
    CheckMode();
    CheckRecords();
    CheckPairing();
}
