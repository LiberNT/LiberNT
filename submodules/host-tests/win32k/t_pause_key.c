/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Pause key arrives as E1 1D 45 and Num Lock as 45 alone
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/rit.c"
#include <hostrt.h>

static KEYBDINPUT Keys[8];
static ULONG KeyCount;

BOOLEAN NTAPI W32kIsUserLockedExclusive(VOID) { return TRUE; }
BOOLEAN NTAPI W32kIsUserLocked(VOID) { return TRUE; }

VOID W32kKeyEvent(const KEYBDINPUT *Key, HANDLE Device, USHORT RawFlags)
{
    (VOID)Device;
    (VOID)RawFlags;
    HOST_CHECK(KeyCount < RTL_NUMBER_OF(Keys));
    Keys[KeyCount++] = *Key;
}

static VOID Record(PW32K_RAW_DEVICE Device, USHORT MakeCode, USHORT Flags)
{
    KEYBOARD_INPUT_DATA Data = { 0 };

    Data.MakeCode = MakeCode;
    Data.Flags = Flags;
    W32kRawKeyboardRecord(Device, &Data);
}

static VOID CheckKey(ULONG Index, WORD VirtualKey, WORD Scan, DWORD Flags)
{
    HOST_CHECK_MSG(Keys[Index].wVk == VirtualKey && Keys[Index].wScan == Scan && Keys[Index].dwFlags == Flags,
                   "key %u: %#x, scan %#x, flags %#x", (unsigned)Index, Keys[Index].wVk, Keys[Index].wScan, (unsigned)Keys[Index].dwFlags);
}

int main(void)
{
    static W32K_RAW_DEVICE Device, Other;

    Record(&Device, 0x1D, KEY_E1);
    HOST_CHECK(KeyCount == 0);
    Record(&Other, 0x45, 0);
    Record(&Device, 0x45, 0);
    Record(&Device, 0x1D, KEY_E1 | KEY_BREAK);
    Record(&Device, 0x45, KEY_BREAK);
    Record(&Device, 0x45, 0);
    Record(&Device, 0x1D, KEY_E1);
    Record(&Device, 0x1E, 0);
    Record(&Device, 0x45, 0);
    HOST_CHECK_MSG(KeyCount == 6, "%u keys", (unsigned)KeyCount);
    CheckKey(0, 0, 0x45, KEYEVENTF_SCANCODE);
    CheckKey(1, VK_PAUSE, 0x45, 0);
    CheckKey(2, VK_PAUSE, 0x45, KEYEVENTF_KEYUP);
    CheckKey(3, 0, 0x45, KEYEVENTF_SCANCODE);
    CheckKey(4, 0, 0x1E, KEYEVENTF_SCANCODE);
    CheckKey(5, 0, 0x45, KEYEVENTF_SCANCODE);
    return HOST_CHECK_DONE();
}
