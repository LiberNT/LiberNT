/*
 * ReactOS USASCII Keyboard layout
 * Copyright (C) 2003 ReactOS
 * License: LGPL, see: LGPL.txt
 *
 * Thanks to: http://www.barcodeman.com/altek/mule/scandoc.php
 * and http://win.tue.nl/~aeb/linux/kbd/scancodes-1.html
 */

#define WIN32_NO_STATUS
#include <stdarg.h>
#include <windef.h>
#include <winuser.h>
#include <ndk/kbd.h>

#ifdef _M_IA64
#define ROSDATA static __declspec(allocate(".data"))
#else
#ifdef _MSC_VER
#pragma data_seg(".data")
#define ROSDATA static
#else
#define ROSDATA static __attribute__((section(".data")))
#endif
#endif

#define VK_EMPTY  0xff   /* The non-existent VK */

#define KNUMS     KBDNUMPAD|KBDSPECIAL /* Special + number pad */
#define KMEXT     KBDEXT|KBDMULTIVK    /* Multi + ext */

ROSDATA USHORT scancode_to_vk[] = {
  /* Numbers Row */
  /* - 00 - */
  /* 1 ...         2 ...         3 ...         4 ... */
  VK_EMPTY,     VK_ESCAPE,    '1',          '2',
  '3',          '4',          '5',          '6',
  '7',          '8',          '9',          '0',
  VK_OEM_MINUS, VK_OEM_PLUS,  VK_BACK,
  /* - 0f - */
  /* First Letters Row */
  VK_TAB,       'Q',          'W',          'E',
  'R',          'T',          'Y',          'U',
  'I',          'O',          'P',
  VK_OEM_4,     VK_OEM_6,     VK_RETURN,
  /* - 1d - */
  /* Second Letters Row */
  VK_LCONTROL,
  'A',          'S',          'D',          'F',
  'G',          'H',          'J',          'K',
#ifdef KBDUS_CHEROKEE_NATION
  'L',          VK_OEM_1,     VK_OEM_3,     VK_OEM_7,
#else
  'L',          VK_OEM_1,     VK_OEM_7,     VK_OEM_3,
#endif
  VK_LSHIFT,    VK_OEM_5,
  /* - 2c - */
  /* Third letters row */
  'Z',          'X',          'C',          'V',
  'B',          'N',          'M',          VK_OEM_COMMA,
  VK_OEM_PERIOD,VK_OEM_2,     VK_RSHIFT,
  /* - 37 - */
  /* Bottom Row */
  VK_MULTIPLY,  VK_LMENU,     VK_SPACE,     VK_CAPITAL,

  /* - 3b - */
  /* F-Keys */
  VK_F1, VK_F2, VK_F3, VK_F4, VK_F5, VK_F6,
  VK_F7, VK_F8, VK_F9, VK_F10,
  /* - 45 - */
  /* Locks */
  VK_NUMLOCK | KMEXT,
  VK_SCROLL | KBDMULTIVK,
  /* - 47 - */
  /* Number-Pad */
  VK_HOME | KNUMS,      VK_UP | KNUMS,         VK_PRIOR | KNUMS, VK_SUBTRACT,
  VK_LEFT | KNUMS,      VK_CLEAR | KNUMS,      VK_RIGHT | KNUMS, VK_ADD,
  VK_END | KNUMS,       VK_DOWN | KNUMS,       VK_NEXT | KNUMS,
  VK_INSERT | KNUMS,    VK_DELETE | KNUMS,
  /* - 54 - */
  /* Presumably PrtSc */
  VK_SNAPSHOT,
  /* - 55 - */
  /* Oddities, and the remaining standard F-Keys */
  VK_EMPTY,     VK_OEM_102,     VK_F11,       VK_F12,
  /* - 59 - */
#if defined(KBDUS_AOTEAROA) || defined(KBDUS_CHEROKEE_NATION)
  VK_CLEAR,      VK_OEM_WSCTRL, VK_OEM_FINISH, VK_OEM_JUMP, VK_EREOF,
  VK_OEM_BACKTAB,VK_OEM_AUTO,   VK_EMPTY,      VK_EMPTY,    VK_ZOOM,
#else
  VK_CLEAR,     VK_EMPTY,     VK_EMPTY,     VK_EMPTY,     VK_EMPTY, /* EREOF */
  VK_EMPTY,     VK_EMPTY,     VK_EMPTY,     VK_EMPTY,     VK_EMPTY, /* ZOOM */
#endif
  VK_HELP,
  /* - 64 - */
  /* Even more F-Keys (for example, NCR keyboards from the early 90's) */
  VK_F13, VK_F14, VK_F15, VK_F16, VK_F17, VK_F18, VK_F19, VK_F20,
  VK_F21, VK_F22, VK_F23,
  /* - 6f - */
  /* Not sure who uses these codes */
#if defined(KBDUS_AOTEAROA) || defined(KBDUS_CHEROKEE_NATION)
  VK_OEM_PA3, VK_EMPTY, VK_OEM_RESET,
  VK_EMPTY, 0xc1, VK_EMPTY, VK_EMPTY,
#else
  VK_EMPTY, VK_EMPTY, VK_EMPTY,
  /* - 72 - */
  VK_EMPTY, VK_EMPTY, VK_EMPTY, VK_EMPTY,
#endif
  /* - 76 - */
  /* One more f-key */
  VK_F24,
  /* - 77 - */
  VK_EMPTY, VK_EMPTY, VK_EMPTY, VK_EMPTY,
#if defined(KBDUS_AOTEAROA) || defined(KBDUS_CHEROKEE_NATION)
  VK_OEM_PA1, VK_TAB, VK_EMPTY, 0xc2,
#else
  VK_EMPTY, VK_EMPTY, VK_EMPTY, VK_EMPTY, /* PA1 */
#endif
};

ROSDATA VSC_VK extcode0_to_vk[] = {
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
  { 0, 0 },
};

ROSDATA VSC_VK extcode1_to_vk[] = {
  { 0x1d, VK_PAUSE },
  { 0, 0 },
};

ROSDATA VK_TO_BIT modifier_keys[] = {
  { VK_SHIFT,   KBDSHIFT },
  { VK_CONTROL, KBDCTRL },
  { VK_MENU,    KBDALT },
  { 0,          0 }
};

#ifdef KBDUS_CHEROKEE_NATION
ROSDATA MODIFIERS modifier_bits = {
  modifier_keys,
  7,
  { 0, 1, 2, SHFT_INVALID, SHFT_INVALID, SHFT_INVALID, 3, 4 }
};

ROSDATA VK_TO_WCHARS5 cherokee_nation_chars[] = {
  { VK_BACK,       0,            { 0x0008, 0x0008, 0x007f, WCH_NONE, WCH_NONE } },
  { VK_TAB,        0,            { 0x0009, 0x0009, WCH_NONE, WCH_NONE, WCH_NONE } },
  { VK_RETURN,     0,            { 0x000d, 0x000d, 0x000a, WCH_NONE, WCH_NONE } },
  { VK_ESCAPE,     0,            { 0x001b, 0x001b, 0x001b, WCH_NONE, WCH_NONE } },
  { VK_SPACE,      0,            { L' ', L' ', WCH_NONE, WCH_NONE, WCH_NONE } },
  { '0',           0,            { 0x13c4, L')', WCH_NONE, L'0', L')' } },
  { '1',           0,            { WCH_LGTR, 0x13b1, WCH_NONE, L'1', L'!' } },
  { '2',           0,            { WCH_LGTR, 0x13c7, WCH_NONE, L'2', L'@' } },
  { '3',           0,            { WCH_LGTR, 0x13e7, WCH_NONE, L'3', L'#' } },
  { '4',           0,            { 0x13d9, 0x13b0, WCH_NONE, L'4', L'$' } },
  { '5',           0,            { 0x13e6, 0x13b9, WCH_NONE, L'5', L'%' } },
  { '6',           0,            { 0x13dc, 0x13dd, WCH_NONE, L'6', L'^' } },
  { '7',           0,            { 0x13cb, 0x13e1, WCH_NONE, L'7', L'&' } },
  { '8',           0,            { 0x13d6, 0x13ba, WCH_NONE, L'8', L'*' } },
  { '9',           0,            { 0x13d2, L'(', WCH_NONE, L'9', L'(' } },
  { 'A',           CAPLOKALTGR,  { 0x13a0, 0x13cc, 0x0001, L'a', L'A' } },
  { 'B',           CAPLOKALTGR,  { 0x13a8, 0x13f0, 0x0002, L'b', L'B' } },
  { 'C',           CAPLOKALTGR,  { 0x13d3, 0x13df, 0x0003, L'c', L'C' } },
  { 'D',           CAPLOKALTGR,  { 0x13d7, 0x13d0, 0x0004, L'd', L'D' } },
  { 'E',           CAPLOKALTGR,  { 0x13a1, 0x13e3, 0x0005, L'e', L'E' } },
  { 'F',           CAPLOKALTGR,  { 0x13a9, 0x13c8, 0x0006, L'f', L'F' } },
  { 'G',           CAPLOKALTGR,  { 0x13a6, 0x13e5, 0x0007, L'g', L'G' } },
  { 'H',           CAPLOKALTGR,  { 0x13af, 0x13b2, 0x0008, L'h', L'H' } },
  { 'I',           CAPLOKALTGR,  { 0x13a2, 0x13f1, 0x0009, L'i', L'I' } },
  { 'J',           CAPLOKALTGR,  { 0x13da, 0x13ab, 0x000a, L'j', L'J' } },
  { 'K',           CAPLOKALTGR,  { 0x13b8, 0x13a7, 0x000b, L'k', L'K' } },
  { 'L',           CAPLOKALTGR,  { 0x13b5, 0x13ae, 0x000c, L'l', L'L' } },
  { 'M',           CAPLOKALTGR,  { 0x13c5, 0x13b7, 0x000d, L'm', L'M' } },
  { 'N',           CAPLOKALTGR,  { 0x13be, 0x13bb, 0x000e, L'n', L'N' } },
  { 'O',           CAPLOKALTGR,  { 0x13a3, 0x13ec, 0x000f, L'o', L'O' } },
  { 'P',           CAPLOKALTGR,  { 0x13c1, 0x13ea, 0x0010, L'p', L'P' } },
  { 'Q',           CAPLOKALTGR,  { 0x13aa, 0x13c6, 0x0011, L'q', L'Q' } },
  { 'R',           CAPLOKALTGR,  { 0x13db, 0x13cf, 0x0012, L'r', L'R' } },
  { 'S',           CAPLOKALTGR,  { 0x13cd, 0x13ce, 0x0013, L's', L'S' } },
  { 'T',           CAPLOKALTGR,  { 0x13d4, 0x13d8, 0x0014, L't', L'T' } },
  { 'U',           CAPLOKALTGR,  { 0x13a4, 0x13ad, 0x0015, L'u', L'U' } },
  { 'V',           CAPLOKALTGR,  { 0x13a5, 0x13de, 0x0016, L'v', L'V' } },
  { 'W',           CAPLOKALTGR,  { 0x13b3, 0x13eb, 0x0017, L'w', L'W' } },
  { 'X',           CAPLOKALTGR,  { 0x13f4, 0x13ed, 0x0018, L'x', L'X' } },
  { 'Y',           CAPLOKALTGR,  { 0x13ef, 0x13f2, 0x0019, L'y', L'Y' } },
  { 'Z',           CAPLOKALTGR,  { 0x13ac, 0x13c3, 0x001a, L'z', L'Z' } },
  { 'j',           0,            { L'*', L'*', WCH_NONE, WCH_NONE, WCH_NONE } },
  { 'k',           0,            { L'+', L'+', WCH_NONE, WCH_NONE, WCH_NONE } },
  { 'm',           0,            { L'-', L'-', WCH_NONE, WCH_NONE, WCH_NONE } },
  { VK_OEM_1,      0,            { 0x13e8, 0x13e0, WCH_NONE, L';', L':' } },
  { VK_OEM_PLUS,   0,            { 0x13f3, 0x13bd, WCH_NONE, L'=', L'+' } },
  { VK_OEM_COMMA,  0,            { L',', 0x13e2, WCH_NONE, L'<', WCH_NONE } },
  { VK_OEM_MINUS,  0,            { 0x13bf, 0x13bc, WCH_NONE, L'-', L'_' } },
  { VK_OEM_PERIOD, 0,            { L'.', 0x13b4, WCH_NONE, L'>', WCH_NONE } },
  { VK_OEM_2,      0,            { 0x13c2, 0x13c9, WCH_NONE, L'/', L'?' } },
  { VK_OEM_3,      0,            { 0x0027, L'"', WCH_NONE, WCH_NONE, WCH_NONE } },
  { VK_OEM_4,      0,            { 0x13d5, 0x13d1, WCH_NONE, L'[', L'{' } },
  { VK_OEM_5,      0,            { 0x13e9, 0x13ee, WCH_NONE, 0x005c, L'|' } },
  { VK_OEM_6,      0,            { 0x13b6, 0x13e4, WCH_NONE, L']', L'}' } },
  { VK_OEM_7,      0,            { L'`', 0x13ca, WCH_NONE, 0x13c0, L'~' } },
  { 0, 0 }
};

ROSDATA LIGATURE3 cherokee_nation_ligatures[] = {
  { '1', 0, { 0x13e3, 0x13b3, 0x13a9 } },
  { '2', 0, { 0x13a3, 0x13cf, 0x13f2 } },
  { '3', 0, { 0x13e9, 0x13d9, WCH_NONE } },
  { 0, 0 }
};
#else
ROSDATA MODIFIERS modifier_bits = {
  modifier_keys,
  3,
  {
      0,            // NONE
      1,            // SHIFT
      2,            // CTRL
      3,            // SHIFT+CTRL
  }
};

ROSDATA VK_TO_WCHARS2 key_to_chars_2mod[] = {
  /* Normal vs Shifted */
  /* The alphabet */
  { 'A',         CAPLOK,   {'a', 'A'} },
  { 'B',         CAPLOK,   {'b', 'B'} },
  { 'C',         CAPLOK,   {'c', 'C'} },
  { 'D',         CAPLOK,   {'d', 'D'} },
  { 'E',         CAPLOK,   {'e', 'E'} },
  { 'F',         CAPLOK,   {'f', 'F'} },
  { 'G',         CAPLOK,   {'g', 'G'} },
  { 'H',         CAPLOK,   {'h', 'H'} },
  { 'I',         CAPLOK,   {'i', 'I'} },
  { 'J',         CAPLOK,   {'j', 'J'} },
  { 'K',         CAPLOK,   {'k', 'K'} },
  { 'L',         CAPLOK,   {'l', 'L'} },
  { 'M',         CAPLOK,   {'m', 'M'} },
  { 'N',         CAPLOK,   {'n', 'N'} },
  { 'O',         CAPLOK,   {'o', 'O'} },
  { 'P',         CAPLOK,   {'p', 'P'} },
  { 'Q',         CAPLOK,   {'q', 'Q'} },
  { 'R',         CAPLOK,   {'r', 'R'} },
  { 'S',         CAPLOK,   {'s', 'S'} },
  { 'T',         CAPLOK,   {'t', 'T'} },
  { 'U',         CAPLOK,   {'u', 'U'} },
  { 'V',         CAPLOK,   {'v', 'V'} },
  { 'W',         CAPLOK,   {'w', 'W'} },
  { 'X',         CAPLOK,   {'x', 'X'} },
  { 'Y',         CAPLOK,   {'y', 'Y'} },
  { 'Z',         CAPLOK,   {'z', 'Z'} },
  /* The numbers */
  { '1',         0, {'1', '!'} },
  /* Ctrl-2 generates NUL */
  { '3',         0, {'3', '#'} },
  { '4',         0, {'4', '$'} },
  { '5',         0, {'5', '%'} },
  /* Ctrl-6 generates RS */
  { '7',         0, {'7', '&'} },
  { '8',         0, {'8', '*'} },
  { '9',         0, {'9', '('} },
  { '0',         0, {'0', ')'} },

  /* Specials */
  /* Ctrl-_ generates US */
  { VK_OEM_PLUS,   0, {'=', '+'} },
  { VK_OEM_1,      0, {';', ':'} },
  { VK_OEM_7,      0, {'\'','\"'} },
#ifdef KBDUS_AOTEAROA
  { VK_OEM_3,      0, {WCH_DEAD, '~'} },
  { 0xff,          0, {'`', WCH_NONE} },
#else
  { VK_OEM_3,      0, {'`', '~'} },
#endif
  { VK_OEM_COMMA,  0, {',', '<'} },
  { VK_OEM_PERIOD, 0, {'.', '>'} },
  { VK_OEM_2,      0, {'/', '?'} },
  /* Keys that do not have shift states */
  { VK_TAB,      0, {'\t','\t'} },
  { VK_ADD,      0, {'+', '+'} },
  { VK_SUBTRACT, 0, {'-', '-'} },
  { VK_DECIMAL,  0, {'.', '.'} },
  { VK_MULTIPLY, 0, {'*', '*'} },
  { VK_DIVIDE,   0, {'/', '/'} },
  { 0, 0 }
};

ROSDATA VK_TO_WCHARS3 key_to_chars_3mod[] = {
  /* Normal, Shifted, Ctrl */
  /* Legacy (telnet-style) ascii escapes */
  { VK_OEM_4,   0, {'[', '{', 0x1b /* ESC */} },
  { VK_OEM_6,   0, {']', '}', 0x1d /* GS */} },
  { VK_OEM_5,   0, {'\\','|', 0x1c /* FS */} },
  { VK_OEM_102, 0, {'\\','|', 0x1c /* FS */} },
  { VK_BACK,    0, {0x8, 0x8, 0x7F } },
  { VK_ESCAPE,  0, {0x1b,0x1b,0x1b } },
  { VK_RETURN,  0, {'\r','\r','\n'} },
  { VK_SPACE,   0, {' ', ' ', ' '} },
  { VK_CANCEL,  0, {0x3, 0x3, 0x3} },
  { 0, 0 }
};

ROSDATA VK_TO_WCHARS4 key_to_chars_4mod[] = {
  /* Normal, Shifted, Ctrl, C-S-x */
  /* Legacy Ascii generators */
  { '2',          0, {'2', '@', WCH_NONE, 0} },
  { '6',          0, {'6', '^', WCH_NONE, 0x1e /* RS */} },
  { VK_OEM_MINUS, 0, {'-', '_', WCH_NONE, 0x1f /* US */} },
  { 0, 0 }
};

#endif

ROSDATA VK_TO_WCHARS1 keypad_numbers[] = {
  { VK_NUMPAD0, 0, {'0'} },
  { VK_NUMPAD1, 0, {'1'} },
  { VK_NUMPAD2, 0, {'2'} },
  { VK_NUMPAD3, 0, {'3'} },
  { VK_NUMPAD4, 0, {'4'} },
  { VK_NUMPAD5, 0, {'5'} },
  { VK_NUMPAD6, 0, {'6'} },
  { VK_NUMPAD7, 0, {'7'} },
  { VK_NUMPAD8, 0, {'8'} },
  { VK_NUMPAD9, 0, {'9'} },
  { 0, 0 }
};

#define vk_master(n, x) { (PVK_TO_WCHARS1)x, n, sizeof(x[0]) }

ROSDATA VK_TO_WCHAR_TABLE vk_to_wchar_master_table[] = {
  vk_master(1, keypad_numbers),
#ifdef KBDUS_CHEROKEE_NATION
  vk_master(5, cherokee_nation_chars),
#else
  vk_master(2, key_to_chars_2mod),
  vk_master(3, key_to_chars_3mod),
  vk_master(4, key_to_chars_4mod),
#endif
  { 0, 0, 0 }
};

ROSDATA VSC_LPWSTR key_names[] = {
  { 0x01, L"Esc" },
  { 0x0e, L"Backspace" },
  { 0x0f, L"Tab" },
  { 0x1c, L"Enter" },
  { 0x1d, L"Ctrl" },
  { 0x2a, L"Shift" },
  { 0x36, L"Right Shift" },
  { 0x37, L"Num *" },
  { 0x38, L"Alt" },
  { 0x39, L"Space" },
  { 0x3a, L"CAPLOK Lock" },
  { 0x3b, L"F1" },
  { 0x3c, L"F2" },
  { 0x3d, L"F3" },
  { 0x3e, L"F4" },
  { 0x3f, L"F5" },
  { 0x40, L"F6" },
  { 0x41, L"F7" },
  { 0x42, L"F8" },
  { 0x43, L"F9" },
  { 0x44, L"F10" },
  { 0x45, L"Pause" },
  { 0x46, L"Scroll Lock" },
  { 0x47, L"Num 7" },
  { 0x48, L"Num 8" },
  { 0x49, L"Num 9" },
  { 0x4a, L"Num -" },
  { 0x4b, L"Num 4" },
  { 0x4c, L"Num 5" },
  { 0x4d, L"Num 6" },
  { 0x4e, L"Num +" },
  { 0x4f, L"Num 1" },
  { 0x50, L"Num 2" },
  { 0x51, L"Num 3" },
  { 0x52, L"Num 0" },
  { 0x53, L"Num Del" },
  { 0x54, L"Sys Req" },
  { 0x56, L"\\" },
  { 0x57, L"F11" },
  { 0x58, L"F12" },
  { 0x7c, L"F13" },
  { 0x7d, L"F14" },
  { 0x7e, L"F15" },
  { 0x7f, L"F16" },
  { 0x80, L"F17" },
  { 0x81, L"F18" },
  { 0x82, L"F19" },
  { 0x83, L"F20" },
  { 0x84, L"F21" },
  { 0x85, L"F22" },
  { 0x86, L"F23" },
  { 0x87, L"F24" },
  { 0, NULL },
};

ROSDATA VSC_LPWSTR extended_key_names[] = {
  { 0x1c, L"Num Enter" },
  { 0x1d, L"Right Ctrl" },
  { 0x35, L"Num /" },
  { 0x37, L"Prnt Scrn" },
  { 0x38, L"Right Alt" },
  { 0x45, L"Num Lock" },
  { 0x46, L"Break" },
  { 0x47, L"Home" },
  { 0x48, L"Up" },
  { 0x49, L"Page Up" },
  { 0x4a, L"-" },
  { 0x4b, L"Left" },
  { 0x4d, L"Right" },
  { 0x4f, L"End" },
  { 0x50, L"Down" },
  { 0x51, L"Page Down" },
  { 0x52, L"Insert" },
  { 0x53, L"Delete" },
  { 0x54, L"<00>" },
  { 0x56, L"Help" },
  { 0x5b, L"Left Windows" },
  { 0x5c, L"Right Windows" },
  { 0x5d, L"Application" },
  { 0, NULL },
};

#ifdef KBDUS_AOTEAROA
ROSDATA DEADKEY aotearoa_dead_keys[] = {
  DEADTRANS(L'a', L'`', 0x0101, 0),
  DEADTRANS(L'A', L'`', 0x0100, 0),
  DEADTRANS(L'e', L'`', 0x0113, 0),
  DEADTRANS(L'E', L'`', 0x0112, 0),
  DEADTRANS(L'i', L'`', 0x012b, 0),
  DEADTRANS(L'I', L'`', 0x012a, 0),
  DEADTRANS(L'o', L'`', 0x014d, 0),
  DEADTRANS(L'O', L'`', 0x014c, 0),
  DEADTRANS(L'u', L'`', 0x016b, 0),
  DEADTRANS(L'U', L'`', 0x016a, 0),
  DEADTRANS(L' ', L'`', L'~', 0),
  { 0, 0, 0 },
};
#endif

/* Finally, the master table */
ROSDATA KBDTABLES keyboard_layout_table = {
  /* modifier assignments */
  &modifier_bits,

  /* character from vk tables */
  vk_to_wchar_master_table,

#ifdef KBDUS_AOTEAROA
  aotearoa_dead_keys,
#else
  NULL,
#endif

  /* Key names */
  (VSC_LPWSTR *)key_names,
  (VSC_LPWSTR *)extended_key_names,
  NULL, /* Dead key names */

  /* scan code to virtual key maps */
  scancode_to_vk,
  RTL_NUMBER_OF(scancode_to_vk),
  extcode0_to_vk,
  extcode1_to_vk,

#ifdef KBDUS_CHEROKEE_NATION
  MAKELONG(KLLF_ALTGR, 1),
  3,
  sizeof(cherokee_nation_ligatures[0]),
  (PLIGATURE1)cherokee_nation_ligatures
#else
  MAKELONG(0, 1), /* Version 1.0 */

  /* Ligatures -- English doesn't have any */
  0,
  0,
  NULL
#endif
};

PKBDTABLES WINAPI KbdLayerDescriptor(VOID) {
  return &keyboard_layout_table;
}

