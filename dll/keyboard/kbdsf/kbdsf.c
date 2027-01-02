/*
 * ReactOS French (Switzerland) ASCII Keyboard layout
 * Copyright (C) 2020 ReactOS
 * Author: David Abelenda <abelendadavid@msn.com>
 * License: LGPL, see: LGPL.txt
 *
 * Thanks to: http://www.win.tue.nl/~aeb/linux/kbd/scancodes-1.html
 * and http://www.unicode.org/charts/
 * Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#include <stdarg.h>
#include <windef.h>
#include <winuser.h>
#include <ndk/kbd.h>

#ifdef _MSC_VER
#pragma data_seg(".data")
#define LAYOUT_DATA static
#else
#define LAYOUT_DATA static __attribute__((section(".data")))
#endif

#define VK_NONE 0xFF
#define NUMPAD (KBDNUMPAD | KBDSPECIAL)
#define COMPOSE(Accent, Character, Composed) { MAKELONG(Character, Accent), Composed, 0 }
#define COLUMNS(Count, Table) { (PVK_TO_WCHARS1)Table, Count, sizeof(Table[0]) }

LAYOUT_DATA USHORT ScanCodes[] =
{
    VK_NONE, VK_ESCAPE, '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', VK_OEM_4, VK_OEM_6, VK_BACK,
    VK_TAB, 'Q', 'W', 'E', 'R', 'T', 'Z', 'U', 'I', 'O', 'P', VK_OEM_1, VK_OEM_3, VK_RETURN,
    VK_LCONTROL, 'A', 'S', 'D', 'F', 'G', 'H', 'J', 'K', 'L', VK_OEM_7, VK_OEM_5, VK_OEM_2,
    VK_LSHIFT, VK_OEM_8, 'Y', 'X', 'C', 'V', 'B', 'N', 'M', VK_OEM_COMMA, VK_OEM_PERIOD, VK_OEM_MINUS,
    VK_RSHIFT | KBDEXT,
    VK_MULTIPLY | KBDMULTIVK, VK_LMENU, VK_SPACE, VK_CAPITAL,
    VK_F1, VK_F2, VK_F3, VK_F4, VK_F5, VK_F6, VK_F7, VK_F8, VK_F9, VK_F10,
    VK_NUMLOCK | KBDEXT | KBDMULTIVK, VK_SCROLL | KBDMULTIVK,
    VK_HOME | NUMPAD, VK_UP | NUMPAD, VK_PRIOR | NUMPAD, VK_SUBTRACT,
    VK_LEFT | NUMPAD, VK_CLEAR | NUMPAD, VK_RIGHT | NUMPAD, VK_ADD,
    VK_END | NUMPAD, VK_DOWN | NUMPAD, VK_NEXT | NUMPAD, VK_INSERT | NUMPAD, VK_DELETE | NUMPAD,
    VK_SNAPSHOT, VK_NONE, VK_OEM_102, VK_F11, VK_F12,
    VK_CLEAR, VK_OEM_WSCTRL, VK_OEM_FINISH, VK_OEM_JUMP, VK_EREOF, VK_OEM_BACKTAB, VK_OEM_AUTO,
    VK_NONE, VK_NONE, VK_ZOOM, VK_HELP,
    VK_F13, VK_F14, VK_F15, VK_F16, VK_F17, VK_F18, VK_F19, VK_F20, VK_F21, VK_F22, VK_F23,
    VK_OEM_PA3, VK_NONE, VK_OEM_RESET, VK_NONE, VK_ABNT_C1, VK_NONE, VK_NONE, VK_F24,
    VK_NONE, VK_NONE, VK_NONE, VK_NONE, VK_OEM_PA1, VK_TAB, VK_NONE, VK_ABNT_C2
};

LAYOUT_DATA VSC_VK ExtendedScanCodes[] =
{
    { 0x10, VK_MEDIA_PREV_TRACK | KBDEXT },
    { 0x19, VK_MEDIA_NEXT_TRACK | KBDEXT },
    { 0x1D, VK_RCONTROL | KBDEXT },
    { 0x20, VK_VOLUME_MUTE | KBDEXT },
    { 0x21, VK_LAUNCH_APP2 | KBDEXT },
    { 0x22, VK_MEDIA_PLAY_PAUSE | KBDEXT },
    { 0x24, VK_MEDIA_STOP | KBDEXT },
    { 0x2E, VK_VOLUME_DOWN | KBDEXT },
    { 0x30, VK_VOLUME_UP | KBDEXT },
    { 0x32, VK_BROWSER_HOME | KBDEXT },
    { 0x35, VK_DIVIDE | KBDEXT },
    { 0x37, VK_SNAPSHOT | KBDEXT },
    { 0x38, VK_RMENU | KBDEXT },
    { 0x47, VK_HOME | KBDEXT },
    { 0x48, VK_UP | KBDEXT },
    { 0x49, VK_PRIOR | KBDEXT },
    { 0x4B, VK_LEFT | KBDEXT },
    { 0x4D, VK_RIGHT | KBDEXT },
    { 0x4F, VK_END | KBDEXT },
    { 0x50, VK_DOWN | KBDEXT },
    { 0x51, VK_NEXT | KBDEXT },
    { 0x52, VK_INSERT | KBDEXT },
    { 0x53, VK_DELETE | KBDEXT },
    { 0x5B, VK_LWIN | KBDEXT },
    { 0x5C, VK_RWIN | KBDEXT },
    { 0x5D, VK_APPS | KBDEXT },
    { 0x5F, VK_SLEEP | KBDEXT },
    { 0x65, VK_BROWSER_SEARCH | KBDEXT },
    { 0x66, VK_BROWSER_FAVORITES | KBDEXT },
    { 0x67, VK_BROWSER_REFRESH | KBDEXT },
    { 0x68, VK_BROWSER_STOP | KBDEXT },
    { 0x69, VK_BROWSER_FORWARD | KBDEXT },
    { 0x6A, VK_BROWSER_BACK | KBDEXT },
    { 0x6B, VK_LAUNCH_APP1 | KBDEXT },
    { 0x6C, VK_LAUNCH_MAIL | KBDEXT },
    { 0x6D, VK_LAUNCH_MEDIA_SELECT | KBDEXT },
    { 0x1C, VK_RETURN | KBDEXT },
    { 0x46, VK_CANCEL | KBDEXT },
    { 0 }
};

LAYOUT_DATA VSC_VK PauseScanCodes[] =
{
    { 0x1D, VK_PAUSE },
    { 0 }
};

LAYOUT_DATA VK_TO_BIT ModifierKeys[] =
{
    { VK_SHIFT, KBDSHIFT },
    { VK_CONTROL, KBDCTRL },
    { VK_MENU, KBDALT },
    { 0 }
};

LAYOUT_DATA MODIFIERS Modifiers =
{
    ModifierKeys,
    6,
    { 0, 1, 3, 4, SHFT_INVALID, SHFT_INVALID, 2 }
};

LAYOUT_DATA VK_TO_WCHARS3 ThreeColumns[] =
{
    { '1', 0, { '1', '+', 0x00A6 } },
    { '2', 0, { '2', '"', '@' } },
    { '3', 0, { '3', '*', '#' } },
    { '4', 0, { '4', 0x00E7, 0x00B0 } },
    { '5', 0, { '5', '%', 0x00A7 } },
    { '7', 0, { '7', '/', '|' } },
    { '8', 0, { '8', '(', 0x00A2 } },
    { VK_OEM_4, 0, { '\'', '?', WCH_DEAD } },
    { VK_NONE, 0, { WCH_NONE, WCH_NONE, 0x00B4 } },
    { VK_OEM_6, 0, { WCH_DEAD, WCH_DEAD, WCH_DEAD } },
    { VK_NONE, 0, { '^', '`', '~' } },
    { 'E', CAPLOK, { 'e', 'E', 0x20AC } },
    { VK_OEM_5, 0, { 0x00E0, 0x00E4, '{' } },
    { 0 }
};

LAYOUT_DATA VK_TO_WCHARS4 FourColumns[] =
{
    { VK_OEM_1, 0, { 0x00E8, 0x00FC, '[', 0x1B } },
    { VK_OEM_3, 0, { WCH_DEAD, '!', ']', 0x1D } },
    { VK_NONE, 0, { 0x00A8, WCH_NONE, WCH_NONE, WCH_NONE } },
    { VK_OEM_8, 0, { '$', 0x00A3, '}', 0x1C } },
    { VK_OEM_MINUS, 0, { '-', '_', WCH_NONE, 0x1F } },
    { VK_OEM_102, 0, { '<', '>', '\\', 0x1C } },
    { VK_BACK, 0, { '\b', '\b', WCH_NONE, 0x7F } },
    { VK_ESCAPE, 0, { 0x1B, 0x1B, WCH_NONE, 0x1B } },
    { VK_RETURN, 0, { '\r', '\r', WCH_NONE, '\n' } },
    { VK_SPACE, 0, { ' ', ' ', WCH_NONE, ' ' } },
    { VK_CANCEL, 0, { 0x03, 0x03, WCH_NONE, 0x03 } },
    { 0 }
};

LAYOUT_DATA VK_TO_WCHARS5 FiveColumns[] =
{
    { '6', 0, { '6', '&', 0x00AC, WCH_NONE, 0x1E } },
    { 0 }
};

LAYOUT_DATA VK_TO_WCHARS2 TwoColumns[] =
{
    { VK_OEM_2, 0, { 0x00A7, 0x00B0 } },
    { '9', 0, { '9', ')' } },
    { '0', 0, { '0', '=' } },
    { 'Q', CAPLOK, { 'q', 'Q' } },
    { 'W', CAPLOK, { 'w', 'W' } },
    { 'R', CAPLOK, { 'r', 'R' } },
    { 'T', CAPLOK, { 't', 'T' } },
    { 'Z', CAPLOK, { 'z', 'Z' } },
    { 'U', CAPLOK, { 'u', 'U' } },
    { 'I', CAPLOK, { 'i', 'I' } },
    { 'O', CAPLOK, { 'o', 'O' } },
    { 'P', CAPLOK, { 'p', 'P' } },
    { 'A', CAPLOK, { 'a', 'A' } },
    { 'S', CAPLOK, { 's', 'S' } },
    { 'D', CAPLOK, { 'd', 'D' } },
    { 'F', CAPLOK, { 'f', 'F' } },
    { 'G', CAPLOK, { 'g', 'G' } },
    { 'H', CAPLOK, { 'h', 'H' } },
    { 'J', CAPLOK, { 'j', 'J' } },
    { 'K', CAPLOK, { 'k', 'K' } },
    { 'L', CAPLOK, { 'l', 'L' } },
    { VK_OEM_7, 0, { 0x00E9, 0x00F6 } },
    { 'Y', CAPLOK, { 'y', 'Y' } },
    { 'X', CAPLOK, { 'x', 'X' } },
    { 'C', CAPLOK, { 'c', 'C' } },
    { 'V', CAPLOK, { 'v', 'V' } },
    { 'B', CAPLOK, { 'b', 'B' } },
    { 'N', CAPLOK, { 'n', 'N' } },
    { 'M', CAPLOK, { 'm', 'M' } },
    { VK_OEM_COMMA, 0, { ',', ';' } },
    { VK_OEM_PERIOD, 0, { '.', ':' } },
    { VK_DECIMAL, 0, { '.', '.' } },
    { VK_TAB, 0, { '\t', '\t' } },
    { VK_ADD, 0, { '+', '+' } },
    { VK_DIVIDE, 0, { '/', '/' } },
    { VK_MULTIPLY, 0, { '*', '*' } },
    { VK_SUBTRACT, 0, { '-', '-' } },
    { 0 }
};

LAYOUT_DATA VK_TO_WCHARS1 NumberPad[] =
{
    { VK_NUMPAD0, 0, { '0' } },
    { VK_NUMPAD1, 0, { '1' } },
    { VK_NUMPAD2, 0, { '2' } },
    { VK_NUMPAD3, 0, { '3' } },
    { VK_NUMPAD4, 0, { '4' } },
    { VK_NUMPAD5, 0, { '5' } },
    { VK_NUMPAD6, 0, { '6' } },
    { VK_NUMPAD7, 0, { '7' } },
    { VK_NUMPAD8, 0, { '8' } },
    { VK_NUMPAD9, 0, { '9' } },
    { 0 }
};

LAYOUT_DATA VK_TO_WCHAR_TABLE Characters[] =
{
    COLUMNS(3, ThreeColumns),
    COLUMNS(4, FourColumns),
    COLUMNS(5, FiveColumns),
    COLUMNS(2, TwoColumns),
    COLUMNS(1, NumberPad),
    { 0 }
};

LAYOUT_DATA DEADKEY Accents[] =
{
    COMPOSE(0x00B4, 'a', 0x00E1),
    COMPOSE(0x00B4, 'e', 0x00E9),
    COMPOSE(0x00B4, 'i', 0x00ED),
    COMPOSE(0x00B4, 'o', 0x00F3),
    COMPOSE(0x00B4, 'u', 0x00FA),
    COMPOSE(0x00B4, 'y', 0x00FD),
    COMPOSE(0x00B4, 'A', 0x00C1),
    COMPOSE(0x00B4, 'E', 0x00C9),
    COMPOSE(0x00B4, 'I', 0x00CD),
    COMPOSE(0x00B4, 'O', 0x00D3),
    COMPOSE(0x00B4, 'U', 0x00DA),
    COMPOSE(0x00B4, 'Y', 0x00DD),
    COMPOSE(0x00B4, ' ', 0x00B4),
    COMPOSE(0x005E, 'a', 0x00E2),
    COMPOSE(0x005E, 'e', 0x00EA),
    COMPOSE(0x005E, 'i', 0x00EE),
    COMPOSE(0x005E, 'o', 0x00F4),
    COMPOSE(0x005E, 'u', 0x00FB),
    COMPOSE(0x005E, 'A', 0x00C2),
    COMPOSE(0x005E, 'E', 0x00CA),
    COMPOSE(0x005E, 'I', 0x00CE),
    COMPOSE(0x005E, 'O', 0x00D4),
    COMPOSE(0x005E, 'U', 0x00DB),
    COMPOSE(0x005E, ' ', 0x005E),
    COMPOSE(0x0060, 'a', 0x00E0),
    COMPOSE(0x0060, 'e', 0x00E8),
    COMPOSE(0x0060, 'i', 0x00EC),
    COMPOSE(0x0060, 'o', 0x00F2),
    COMPOSE(0x0060, 'u', 0x00F9),
    COMPOSE(0x0060, 'A', 0x00C0),
    COMPOSE(0x0060, 'E', 0x00C8),
    COMPOSE(0x0060, 'I', 0x00CC),
    COMPOSE(0x0060, 'O', 0x00D2),
    COMPOSE(0x0060, 'U', 0x00D9),
    COMPOSE(0x0060, ' ', 0x0060),
    COMPOSE(0x007E, 'a', 0x00E3),
    COMPOSE(0x007E, 'o', 0x00F5),
    COMPOSE(0x007E, 'n', 0x00F1),
    COMPOSE(0x007E, 'A', 0x00C3),
    COMPOSE(0x007E, 'O', 0x00D5),
    COMPOSE(0x007E, 'N', 0x00D1),
    COMPOSE(0x007E, ' ', 0x007E),
    COMPOSE(0x00A8, 'a', 0x00E4),
    COMPOSE(0x00A8, 'e', 0x00EB),
    COMPOSE(0x00A8, 'i', 0x00EF),
    COMPOSE(0x00A8, 'o', 0x00F6),
    COMPOSE(0x00A8, 'u', 0x00FC),
    COMPOSE(0x00A8, 'y', 0x00FF),
    COMPOSE(0x00A8, 'A', 0x00C4),
    COMPOSE(0x00A8, 'E', 0x00CB),
    COMPOSE(0x00A8, 'I', 0x00CF),
    COMPOSE(0x00A8, 'O', 0x00D6),
    COMPOSE(0x00A8, 'U', 0x00DC),
    COMPOSE(0x00A8, ' ', 0x0022),
    { 0 }
};

LAYOUT_DATA VSC_LPWSTR KeyNames[] =
{
    { 0x01, L"ECHAP" },
    { 0x0E, L"RET.ARR" },
    { 0x0F, L"TAB" },
    { 0x1C, L"ENTREE" },
    { 0x1D, L"CTRL" },
    { 0x2A, L"MAJ" },
    { 0x36, L"MAJ DROITE" },
    { 0x37, L"* (PAVE NUM.)" },
    { 0x38, L"ALT" },
    { 0x39, L"ESPACE" },
    { 0x3A, L"VERR.MAJ" },
    { 0x3B, L"F1" },
    { 0x3C, L"F2" },
    { 0x3D, L"F3" },
    { 0x3E, L"F4" },
    { 0x3F, L"F5" },
    { 0x40, L"F6" },
    { 0x41, L"F7" },
    { 0x42, L"F8" },
    { 0x43, L"F9" },
    { 0x44, L"F10" },
    { 0x45, L"Pause" },
    { 0x46, L"DEFIL" },
    { 0x47, L"7 (PAVE NUM.)" },
    { 0x48, L"8 (PAVE NUM.)" },
    { 0x49, L"9 (PAVE NUM.)" },
    { 0x4A, L"- (PAVE NUM.)" },
    { 0x4B, L"4 (PAVE NUM.)" },
    { 0x4C, L"5 (PAVE NUM.)" },
    { 0x4D, L"6 (PAVE NUM.)" },
    { 0x4E, L"+ (PAVE NUM.)" },
    { 0x4F, L"1 (PAVE NUM.)" },
    { 0x50, L"2 (PAVE NUM.)" },
    { 0x51, L"3 (PAVE NUM.)" },
    { 0x52, L"0 (PAVE NUM.)" },
    { 0x53, L". (PAVE NUM.)" },
    { 0x57, L"F11" },
    { 0x58, L"F12" },
    { 0 }
};

LAYOUT_DATA VSC_LPWSTR ExtendedKeyNames[] =
{
    { 0x1C, L"ENTREE (PAVE NUM.)" },
    { 0x1D, L"CTRL DROITE" },
    { 0x35, L"/ (PAVE NUM.)" },
    { 0x37, L"Impr.Ecran" },
    { 0x38, L"ALT DROITE" },
    { 0x45, L"Ver.Num" },
    { 0x46, L"ATTN" },
    { 0x47, L"ORIGINE" },
    { 0x48, L"HAUT" },
    { 0x49, L"PG.PREC" },
    { 0x4B, L"GAUCHE" },
    { 0x4D, L"DROITE" },
    { 0x4F, L"FIN" },
    { 0x50, L"BAS" },
    { 0x51, L"PG.SUIV" },
    { 0x52, L"INS" },
    { 0x53, L"SUPPR" },
    { 0x54, L"<LiberNT>" },
    { 0x56, L"AIDE" },
    { 0x5B, L"WINDOWS GAUCHE" },
    { 0x5C, L"WINDOWS DROITE" },
    { 0x5D, L"APPLICATION" },
    { 0 }
};

LAYOUT_DATA DEADKEY_LPWSTR AccentNames[] =
{
    L"\x00B4" L"ACCENT AIGU",
    L"\x0060" L"ACCENT GRAVE",
    L"\x005E" L"ACCENT CIRCONFLEXE",
    L"\x00A8" L"TREMA",
    L"\x007E" L"TILDE",
    NULL
};

LAYOUT_DATA KBDTABLES Layout =
{
    .pCharModifiers = &Modifiers,
    .pVkToWcharTable = Characters,
    .pDeadKey = Accents,
    .pKeyNames = (VSC_LPWSTR *)KeyNames,
    .pKeyNamesExt = (VSC_LPWSTR *)ExtendedKeyNames,
    .pKeyNamesDead = AccentNames,
    .pusVSCtoVK = ScanCodes,
    .bMaxVSCtoVK = RTL_NUMBER_OF(ScanCodes),
    .pVSCtoVK_E0 = ExtendedScanCodes,
    .pVSCtoVK_E1 = PauseScanCodes,
    .fLocaleFlags = MAKELONG(KLLF_ALTGR, KBD_VERSION)
};

PKBDTABLES WINAPI
KbdLayerDescriptor(VOID)
{
    return &Layout;
}
