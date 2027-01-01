/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Swiss French layout types the characters of a Swiss French keyboard
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/keyboard/kbdsf/kbdsf.c"
#include "layout.h"

int main(void)
{
    const KBDTABLES *Layout = KbdLayerDescriptor();

    CheckCommonKeys(Layout);
    CheckRow(Layout, "plain", PLAIN, 0x02, L"1234567890'\x01");
    CheckRow(Layout, "plain", PLAIN, 0x10, L"qwertzuiop\x00e8\x01");
    CheckRow(Layout, "plain", PLAIN, 0x1E, L"asdfghjkl\x00e9\x00e0\x00a7");
    CheckRow(Layout, "plain", PLAIN, 0x2B, L"$yxcvbnm,.-");
    CheckRow(Layout, "plain", PLAIN, 0x56, L"<");
    CheckRow(Layout, "Shift", SHIFT, 0x02, L"+\"*\x00e7%&/()=?\x01");
    CheckRow(Layout, "Shift", SHIFT, 0x10, L"QWERTZUIOP\x00fc!");
    CheckRow(Layout, "Shift", SHIFT, 0x1E, L"ASDFGHJKL\x00f6\x00e4\x00b0");
    CheckRow(Layout, "Shift", SHIFT, 0x2B, L"\x00a3YXCVBNM;:_");
    CheckRow(Layout, "Shift", SHIFT, 0x56, L">");
    CheckRow(Layout, "AltGr", ALTGR, 0x02, L"\x00a6@#\x00b0\x00a7\x00ac|\x00a2\x02\x02\x01\x01");
    CheckRow(Layout, "AltGr", ALTGR, 0x10, L"\x02\x02\x20ac\x02\x02\x02\x02\x02\x02\x02[]");
    CheckRow(Layout, "AltGr", ALTGR, 0x27, L"\x02{\x02");
    CheckRow(Layout, "AltGr", ALTGR, 0x2B, L"}\x02\x02\x02\x02\x02\x02\x02\x02\x02\x02");
    CheckRow(Layout, "AltGr", ALTGR, 0x56, L"\\");
    CheckRow(Layout, "Ctrl", CONTROL, 0x1A, L"\x1b\x1d");
    CheckRow(Layout, "Ctrl", CONTROL, 0x27, L"\x02\x02\x02");
    CheckRow(Layout, "Ctrl", CONTROL, 0x2B, L"\x1c");
    CheckRow(Layout, "Ctrl", CONTROL, 0x35, L"\x1f");
    CheckRow(Layout, "Ctrl", CONTROL, 0x56, L"\x1c");
    CheckRow(Layout, "Ctrl Shift", CONTROL | SHIFT, 0x06, L"\x02\x1e\x02");

    CheckKey(Layout, "circumflex", PLAIN, 0x0D, DEAD | 0x5E);
    CheckKey(Layout, "grave", SHIFT, 0x0D, DEAD | 0x60);
    CheckKey(Layout, "tilde", ALTGR, 0x0D, DEAD | 0x7E);
    CheckKey(Layout, "acute", ALTGR, 0x0C, DEAD | 0xB4);
    CheckKey(Layout, "diaeresis", PLAIN, 0x1B, DEAD | 0xA8);
    CheckAccent(Layout, 0x5E, L"aeiouAEIOU ", L"\x00e2\x00ea\x00ee\x00f4\x00fb\x00c2\x00ca\x00ce\x00d4\x00db^");
    CheckAccent(Layout, 0x60, L"aeiouAEIOU ", L"\x00e0\x00e8\x00ec\x00f2\x00f9\x00c0\x00c8\x00cc\x00d2\x00d9`");
    CheckAccent(Layout, 0x7E, L"anoANO ", L"\x00e3\x00f1\x00f5\x00c3\x00d1\x00d5~");
    CheckAccent(Layout, 0xB4, L"aeiouyAEIOUY ", L"\x00e1\x00e9\x00ed\x00f3\x00fa\x00fd\x00c1\x00c9\x00cd\x00d3\x00da\x00dd\x00b4");
    CheckAccent(Layout, 0xA8, L"aeiouyAEIOU ", L"\x00e4\x00eb\x00ef\x00f6\x00fc\x00ff\x00c4\x00cb\x00cf\x00d6\x00dc\"");

    CheckCapsLock(Layout, L"\x10\x15\x1e\x2c\x32", TRUE);
    CheckCapsLock(Layout, L"\x01\x02\x03\x05\x0c\x0d\x1a\x1b\x27\x28\x29\x2b\x33\x35\x39\x56", FALSE);
    return HOST_CHECK_DONE();
}
