/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The French layout types the characters of a French keyboard
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/keyboard/kbdfr/kbdfr.c"
#include "layout.h"

int main(void)
{
    const KBDTABLES *Layout = KbdLayerDescriptor();

    CheckCommonKeys(Layout);
    CheckRow(Layout, "plain", PLAIN, 0x02, L"&\x00e9\"'(-\x00e8_\x00e7\x00e0)=");
    CheckRow(Layout, "plain", PLAIN, 0x10, L"azertyuiop\x01$");
    CheckRow(Layout, "plain", PLAIN, 0x1E, L"qsdfghjklm\x00f9\x00b2");
    CheckRow(Layout, "plain", PLAIN, 0x2B, L"*wxcvbn,;:!");
    CheckRow(Layout, "plain", PLAIN, 0x56, L"<");
    CheckRow(Layout, "Shift", SHIFT, 0x02, L"1234567890\x00b0+");
    CheckRow(Layout, "Shift", SHIFT, 0x10, L"AZERTYUIOP\x01\x00a3");
    CheckRow(Layout, "Shift", SHIFT, 0x1E, L"QSDFGHJKLM%\x02");
    CheckRow(Layout, "Shift", SHIFT, 0x2B, L"\x00b5WXCVBN?./\x00a7");
    CheckRow(Layout, "Shift", SHIFT, 0x56, L">");
    CheckRow(Layout, "AltGr", ALTGR, 0x02, L"\x02\x01#{[|\x01\\^@]}");
    CheckRow(Layout, "AltGr", ALTGR, 0x10, L"\x02\x02\x20ac\x02\x02\x02\x02\x02\x02\x02\x02\x00a4");
    CheckRow(Layout, "Ctrl", CONTROL, 0x1A, L"\x1b\x1d");
    CheckRow(Layout, "Ctrl", CONTROL, 0x2B, L"\x1c");
    CheckRow(Layout, "Ctrl", CONTROL, 0x56, L"\x1c");
    CheckRow(Layout, "Ctrl", CONTROL, 0x29, L"\x02");
    CheckRow(Layout, "Ctrl Shift", CONTROL | SHIFT, 0x06, L"\x1b\x1f\x02\x1c\x1e");

    CheckKey(Layout, "circumflex", PLAIN, 0x1A, DEAD | 0x5E);
    CheckKey(Layout, "diaeresis", SHIFT, 0x1A, DEAD | 0xA8);
    CheckKey(Layout, "tilde", ALTGR, 0x03, DEAD | 0x7E);
    CheckKey(Layout, "grave", ALTGR, 0x08, DEAD | 0x60);
    CheckAccent(Layout, 0x5E, L"aeiouAEIOU ", L"\x00e2\x00ea\x00ee\x00f4\x00fb\x00c2\x00ca\x00ce\x00d4\x00db^");
    CheckAccent(Layout, 0xA8, L"aeiouyAEIOU ", L"\x00e4\x00eb\x00ef\x00f6\x00fc\x00ff\x00c4\x00cb\x00cf\x00d6\x00dc\x00a8");
    CheckAccent(Layout, 0x7E, L"anoANO ", L"\x00e3\x00f1\x00f5\x00c3\x00d1\x00d5~");
    CheckAccent(Layout, 0x60, L"aeiouAEIOU ", L"\x00e0\x00e8\x00ec\x00f2\x00f9\x00c0\x00c8\x00cc\x00d2\x00d9`");

    CheckCapsLock(Layout, L"\x02\x03\x04\x05\x06\x07\x08\x09\x0a\x0b\x0c\x0d\x10\x1a\x1b\x27\x28\x2b\x2c\x32\x33\x34\x35", TRUE);
    CheckCapsLock(Layout, L"\x01\x0e\x29\x39\x56", FALSE);
    return HOST_CHECK_DONE();
}
