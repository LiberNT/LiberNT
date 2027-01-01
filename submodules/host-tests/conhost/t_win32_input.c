/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The console host reads the key records a terminal sends in win32-input-mode
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define main conhost_main
#define wmain conhost_wmain
#include "base/system/conhost/conhost.c"
#undef main
#undef wmain
#include <hostcheck.h>

static size_t Widen(const char *Text, WCHAR *Buffer, size_t Size)
{
    size_t Length = strlen(Text);

    if (Length > Size)
        Length = Size;
    for (size_t Index = 0; Index < Length; Index++)
        Buffer[Index] = (unsigned char)Text[Index];
    return Length;
}

static unsigned Parse(const char *Text, INPUT_RECORD *Record, BOOL *Partial)
{
    WCHAR Buffer[256];
    size_t Length = Widen(Text, Buffer, ARRAY_SIZE(Buffer));

    memset(Record, 0xcc, sizeof(*Record));
    *Partial = 2;
    return parse_win32_input(Buffer, Length, Record, Partial);
}

static void CheckRecord(const char *Text, unsigned Length, WORD Vk, WORD Scan, WCHAR Char, BOOL Down, DWORD State,
                        WORD Repeat)
{
    INPUT_RECORD Record;
    BOOL Partial;
    unsigned Result = Parse(Text, &Record, &Partial);
    const KEY_EVENT_RECORD *Key = &Record.Event.KeyEvent;

    HOST_CHECK_MSG(Result == Length, "%s: consumed %u, expected %u", Text + 1, Result, Length);
    HOST_CHECK_MSG(Partial == FALSE, "%s: reported as partial", Text + 1);
    if (Result != Length)
        return;
    HOST_CHECK_MSG(Record.EventType == KEY_EVENT, "%s: event type %u", Text + 1, Record.EventType);
    HOST_CHECK_MSG(Key->wVirtualKeyCode == Vk, "%s: virtual key %u", Text + 1, Key->wVirtualKeyCode);
    HOST_CHECK_MSG(Key->wVirtualScanCode == Scan, "%s: scan code %u", Text + 1, Key->wVirtualScanCode);
    HOST_CHECK_MSG(Key->uChar.UnicodeChar == Char, "%s: character %u", Text + 1, Key->uChar.UnicodeChar);
    HOST_CHECK_MSG(Key->bKeyDown == Down, "%s: key down %d", Text + 1, Key->bKeyDown);
    HOST_CHECK_MSG(Key->dwControlKeyState == State, "%s: control state %lu", Text + 1, (unsigned long)Key->dwControlKeyState);
    HOST_CHECK_MSG(Key->wRepeatCount == Repeat, "%s: repeat %u", Text + 1, Key->wRepeatCount);
}

static void CheckRejected(const char *Text, BOOL Partial)
{
    INPUT_RECORD Record;
    BOOL Reported;
    unsigned Result = Parse(Text, &Record, &Reported);

    HOST_CHECK_MSG(Result == 0, "%s: accepted with length %u", Text + 1, Result);
    HOST_CHECK_MSG(Reported == Partial, "%s: partial %d, expected %d", Text + 1, Reported, Partial);
}

static void TestRecords(void)
{
    CheckRecord("\x1b[13;28;13;1;32;1_", 18, VK_RETURN, 28, L'\r', TRUE, NUMLOCK_ON, 1);
    CheckRecord("\x1b[13;28;13;0;32;1_", 18, VK_RETURN, 28, L'\r', FALSE, NUMLOCK_ON, 1);
    CheckRecord("\x1b[16;42;0;1;16;1_x", 17, VK_SHIFT, 42, 0, TRUE, SHIFT_PRESSED, 1);
    CheckRecord("\x1b[87;17;119;1_", 14, 'W', 17, L'w', TRUE, 0, 1);
    CheckRecord("\x1b[_", 3, 0, 0, 0, FALSE, 0, 1);
    CheckRecord("\x1b[;;;;;_", 8, 0, 0, 0, FALSE, 0, 1);
    CheckRecord("\x1b[;;8364;1;;3_", 14, 0, 0, 0x20ac, TRUE, 0, 3);
    CheckRecord("\x1b[0;0;55357;1;0;0_", 18, 0, 0, 0xd83d, TRUE, 0, 0);
    CheckRecord("\x1b[65;30;97;2;0;1_", 17, 'A', 30, L'a', TRUE, 0, 1);
    CheckRecord("\x1b[65535;65535;65535;4294967295;4294967295;65535_", 48, 0xffff, 0xffff, 0xffff, TRUE, 0xffffffff,
                0xffff);
    CheckRecord("\x1b[00065;030;097;1;0;1_", 22, 'A', 30, L'a', TRUE, 0, 1);
}

static void TestRejected(void)
{
    CheckRejected("", FALSE);
    CheckRejected("A", FALSE);
    CheckRejected("\x1bOA", FALSE);
    CheckRejected("\x1b[A", FALSE);
    CheckRejected("\x1b[1;5C", FALSE);
    CheckRejected("\x1b[3~", FALSE);
    CheckRejected("\x1b[?9001h", FALSE);
    CheckRejected("\x1b[1;2;3;4;5;6;7_", FALSE);
    CheckRejected("\x1b[65536;0;0;1;0;1_", FALSE);
    CheckRejected("\x1b[0;65536;0;1;0;1_", FALSE);
    CheckRejected("\x1b[0;0;65536;1;0;1_", FALSE);
    CheckRejected("\x1b[0;0;0;4294967296;0;1_", FALSE);
    CheckRejected("\x1b[0;0;0;1;4294967296;1_", FALSE);
    CheckRejected("\x1b[0;0;0;1;0;65536_", FALSE);
    CheckRejected("\x1b[0;0;0;1;0;99999999999_", FALSE);
    CheckRejected("\x1b[1;-2_", FALSE);
    CheckRejected("\x1b[1 ;2_", FALSE);
    CheckRejected("\x1b\x1b[1_", FALSE);
}

static void TestSplit(void)
{
    static const char *const Sequences[] =
    {
        "\x1b[13;28;13;1;32;1_", "\x1b[_", "\x1b[;;;;;_", "\x1b[65535;65535;65535;4294967295;4294967295;65535_",
    };

    for (size_t Sequence = 0; Sequence < ARRAY_SIZE(Sequences); Sequence++)
    {
        const char *Text = Sequences[Sequence];
        size_t Length = strlen(Text);

        for (size_t Split = 1; Split < Length; Split++)
        {
            WCHAR Buffer[64];
            INPUT_RECORD Record;
            BOOL Partial = 2;
            unsigned Result;

            Widen(Text, Buffer, Split);
            Result = parse_win32_input(Buffer, Split, &Record, &Partial);
            HOST_CHECK_MSG(Result == 0 && Partial == TRUE, "%s cut after %zu characters: %u, partial %d", Text + 1, Split, Result,
                  Partial);
            HOST_CHECK_MSG(Split < WIN32_INPUT_MAX_LENGTH, "%s is longer than the held prefix", Text + 1);
        }
    }
}

static void TestLength(void)
{
    char Text[WIN32_INPUT_MAX_LENGTH + 8];
    INPUT_RECORD Record;
    BOOL Partial;

    memset(Text, '0', sizeof(Text));
    Text[0] = 0x1b;
    Text[1] = '[';
    Text[WIN32_INPUT_MAX_LENGTH - 1] = '_';
    Text[WIN32_INPUT_MAX_LENGTH] = 0;
    HOST_CHECK_MSG(Parse(Text, &Record, &Partial) == WIN32_INPUT_MAX_LENGTH, "the longest record was refused");
    Text[WIN32_INPUT_MAX_LENGTH - 1] = 0;
    HOST_CHECK_MSG(Parse(Text, &Record, &Partial) == 0 && Partial == TRUE, "a prefix of the longest record was not held");
    Text[WIN32_INPUT_MAX_LENGTH - 1] = '0';
    HOST_CHECK_MSG(Parse(Text, &Record, &Partial) == 0 && Partial == FALSE, "a prefix as long as the limit was held");
    Text[WIN32_INPUT_MAX_LENGTH] = '_';
    Text[WIN32_INPUT_MAX_LENGTH + 1] = 0;
    HOST_CHECK_MSG(Parse(Text, &Record, &Partial) == 0 && Partial == FALSE, "a record longer than the limit was accepted");
}

int main(void)
{
    TestRecords();
    TestRejected();
    TestSplit();
    TestLength();
    return HOST_CHECK_DONE();
}
