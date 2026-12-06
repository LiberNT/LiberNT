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

#if defined(KBDUS_INUKTITUT_LATIN) || defined(KBDUS_INUKTITUT_NAQITTAUT)
#define KBDUS_INUKTITUT_EXTENDED_SCANS
#endif

#if defined(KBDUS_INUKTITUT_EXTENDED_SCANS) || defined(KBDUS_INUKTITUT_NATTILIK) || defined(KBDUS_HAWAIIAN)
#define KBDUS_INUKTITUT_OR_HAWAIIAN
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
#if defined(KBDUS_INUKTITUT_EXTENDED_SCANS)
  'L',          VK_OEM_1,     VK_OEM_3,     VK_OEM_8,
#elif defined(KBDUS_CHEROKEE_NATION)
  'L',          VK_OEM_1,     VK_OEM_3,     VK_OEM_7,
#else
  'L',          VK_OEM_1,     VK_OEM_7,     VK_OEM_3,
#endif
#ifdef KBDUS_INUKTITUT_EXTENDED_SCANS
  VK_LSHIFT,    VK_OEM_7,
#else
  VK_LSHIFT,    VK_OEM_5,
#endif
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
#ifdef KBDUS_INUKTITUT_EXTENDED_SCANS
  VK_EMPTY,     VK_OEM_5,       VK_F11,       VK_F12,
#else
  VK_EMPTY,     VK_OEM_102,     VK_F11,       VK_F12,
#endif
  /* - 59 - */
#if defined(KBDUS_AOTEAROA) || defined(KBDUS_CHEROKEE_NATION) || defined(KBDUS_CHEROKEE_PHONETIC) || \
    defined(KBDUS_INUKTITUT_OR_HAWAIIAN)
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
#if defined(KBDUS_AOTEAROA) || defined(KBDUS_CHEROKEE_NATION) || defined(KBDUS_CHEROKEE_PHONETIC) || \
    defined(KBDUS_INUKTITUT_OR_HAWAIIAN)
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
#if defined(KBDUS_AOTEAROA) || defined(KBDUS_CHEROKEE_NATION) || defined(KBDUS_CHEROKEE_PHONETIC) || \
    defined(KBDUS_INUKTITUT_OR_HAWAIIAN)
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
#elif defined(KBDUS_CHEROKEE_PHONETIC)
ROSDATA MODIFIERS modifier_bits = {
  modifier_keys,
  3,
  { 0, 1, 2, SHFT_INVALID }
};

ROSDATA VK_TO_WCHARS3 cherokee_phonetic_chars[] = {
  { VK_BACK,       0,       { 0x0008, 0x0008, 0x007f } },
  { VK_TAB,        0,       { 0x0009, 0x0009, WCH_NONE } },
  { VK_RETURN,     0,       { 0x000d, 0x000d, 0x000a } },
  { VK_ESCAPE,     0,       { 0x001b, 0x001b, 0x001b } },
  { VK_SPACE,      0,       { L' ', L' ', WCH_NONE } },
  { '0',           0,       { L'0', L')', WCH_NONE } },
  { '1',           0,       { L'1', L'!', WCH_NONE } },
  { '2',           0,       { L'2', L'@', WCH_NONE } },
  { '3',           0,       { L'3', L'#', WCH_NONE } },
  { '4',           0,       { L'4', L'$', WCH_NONE } },
  { '5',           0,       { L'5', L'%', WCH_NONE } },
  { '6',           0,       { L'6', L'^', WCH_NONE } },
  { '7',           0,       { L'7', L'&', WCH_NONE } },
  { '8',           0,       { L'8', L'*', WCH_NONE } },
  { '9',           0,       { L'9', L'(', WCH_NONE } },
  { 'A',           SGCAPS,  { 0x13a0, 0x13a0, 0x0001 } },
  { 'A',           0,       { L'a', L'A', 0x0001 } },
  { 'B',           SGCAPS,  { WCH_NONE, WCH_NONE, 0x0002 } },
  { 'B',           0,       { L'b', L'B', 0x0002 } },
  { 'C',           SGCAPS,  { WCH_DEAD, WCH_DEAD, 0x0003 } },
  { 0xff,          0,       { L'c', L'C', WCH_NONE } },
  { 'C',           0,       { L'c', L'C', 0x0003 } },
  { 'D',           SGCAPS,  { WCH_DEAD, WCH_DEAD, 0x0004 } },
  { 0xff,          0,       { L'd', L'D', WCH_NONE } },
  { 'D',           0,       { L'd', L'D', 0x0004 } },
  { 'E',           SGCAPS,  { 0x13a1, 0x13a1, 0x0005 } },
  { 'E',           0,       { L'e', L'E', 0x0005 } },
  { 'F',           SGCAPS,  { WCH_NONE, WCH_NONE, 0x0006 } },
  { 'F',           0,       { L'f', L'F', 0x0006 } },
  { 'G',           SGCAPS,  { WCH_DEAD, WCH_DEAD, 0x0007 } },
  { 0xff,          0,       { L'g', L'G', WCH_NONE } },
  { 'G',           0,       { L'g', L'G', 0x0007 } },
  { 'H',           SGCAPS,  { WCH_DEAD, WCH_DEAD, 0x0008 } },
  { 0xff,          0,       { L'h', L'H', WCH_NONE } },
  { 'H',           0,       { L'h', L'H', 0x0008 } },
  { 'I',           SGCAPS,  { 0x13a2, 0x13a2, 0x0009 } },
  { 'I',           0,       { L'i', L'I', 0x0009 } },
  { 'J',           SGCAPS,  { WCH_DEAD, WCH_DEAD, 0x000a } },
  { 0xff,          0,       { L'j', L'J', WCH_NONE } },
  { 'J',           0,       { L'j', L'J', 0x000a } },
  { 'K',           SGCAPS,  { WCH_DEAD, WCH_DEAD, 0x000b } },
  { 0xff,          0,       { L'k', L'K', WCH_NONE } },
  { 'K',           0,       { L'k', L'K', 0x000b } },
  { 'L',           SGCAPS,  { WCH_DEAD, WCH_DEAD, 0x000c } },
  { 0xff,          0,       { L'l', L'L', WCH_NONE } },
  { 'L',           0,       { L'l', L'L', 0x000c } },
  { 'M',           SGCAPS,  { WCH_DEAD, WCH_DEAD, 0x000d } },
  { 0xff,          0,       { L'm', L'M', WCH_NONE } },
  { 'M',           0,       { L'm', L'M', 0x000d } },
  { 'N',           SGCAPS,  { WCH_DEAD, WCH_DEAD, 0x000e } },
  { 0xff,          0,       { L'n', L'N', WCH_NONE } },
  { 'N',           0,       { L'n', L'N', 0x000e } },
  { 'O',           SGCAPS,  { 0x13a3, 0x13a3, 0x000f } },
  { 'O',           0,       { L'o', L'O', 0x000f } },
  { 'P',           SGCAPS,  { WCH_NONE, WCH_NONE, 0x0010 } },
  { 'P',           0,       { L'p', L'P', 0x0010 } },
  { 'Q',           SGCAPS,  { WCH_DEAD, WCH_DEAD, 0x0011 } },
  { 0xff,          0,       { L'q', L'Q', WCH_NONE } },
  { 'Q',           0,       { L'q', L'Q', 0x0011 } },
  { 'R',           SGCAPS,  { WCH_NONE, WCH_NONE, 0x0012 } },
  { 'R',           0,       { L'r', L'R', 0x0012 } },
  { 'S',           SGCAPS,  { WCH_DEAD, WCH_DEAD, 0x0013 } },
  { 0xff,          0,       { L's', L'S', WCH_NONE } },
  { 'S',           0,       { L's', L'S', 0x0013 } },
  { 'T',           SGCAPS,  { WCH_DEAD, WCH_DEAD, 0x0014 } },
  { 0xff,          0,       { L't', L'T', WCH_NONE } },
  { 'T',           0,       { L't', L'T', 0x0014 } },
  { 'U',           SGCAPS,  { 0x13a4, 0x13a4, 0x0015 } },
  { 'U',           0,       { L'u', L'U', 0x0015 } },
  { 'V',           SGCAPS,  { 0x13a5, 0x13a5, 0x0016 } },
  { 'V',           0,       { L'v', L'V', 0x0016 } },
  { 'W',           SGCAPS,  { WCH_DEAD, WCH_DEAD, 0x0017 } },
  { 0xff,          0,       { L'w', L'W', WCH_NONE } },
  { 'W',           0,       { L'w', L'W', 0x0017 } },
  { 'X',           SGCAPS,  { WCH_DEAD, WCH_DEAD, 0x0018 } },
  { 0xff,          0,       { L'x', L'X', WCH_NONE } },
  { 'X',           0,       { L'x', L'X', 0x0018 } },
  { 'Y',           SGCAPS,  { WCH_DEAD, WCH_DEAD, 0x0019 } },
  { 0xff,          0,       { L'y', L'Y', WCH_NONE } },
  { 'Y',           0,       { L'y', L'Y', 0x0019 } },
  { 'Z',           SGCAPS,  { WCH_NONE, WCH_NONE, 0x001a } },
  { 'Z',           0,       { L'z', L'Z', 0x001a } },
  { VK_MULTIPLY,   0,       { L'*', L'*', WCH_NONE } },
  { VK_ADD,        0,       { L'+', L'+', WCH_NONE } },
  { VK_SUBTRACT,   0,       { L'-', L'-', WCH_NONE } },
  { VK_OEM_1,      0,       { L';', L':', WCH_NONE } },
  { VK_OEM_PLUS,   0,       { L'=', L'+', WCH_NONE } },
  { VK_OEM_COMMA,  0,       { L',', L'<', WCH_NONE } },
  { VK_OEM_MINUS,  0,       { L'-', L'_', WCH_NONE } },
  { VK_OEM_PERIOD, 0,       { L'.', L'>', WCH_NONE } },
  { VK_OEM_2,      0,       { L'/', L'?', WCH_NONE } },
  { VK_OEM_3,      0,       { L'`', L'~', WCH_NONE } },
  { VK_OEM_4,      0,       { L'[', L'{', 0x001b } },
  { VK_OEM_5,      0,       { 0x005c, L'|', 0x001c } },
  { VK_OEM_6,      0,       { L']', L'}', 0x001d } },
  { VK_OEM_7,      0,       { 0x0027, 0x0022, WCH_NONE } },
  { VK_OEM_102,    0,       { 0x005c, L'|', 0x001c } },
  { 0, 0 }
};

#define CHEROKEE_PASS_THROUGH(prefix) \
  DEADTRANS(0x001b, prefix, 0x001b, 0), DEADTRANS(0x001c, prefix, 0x001c, 0), \
  DEADTRANS(0x001d, prefix, 0x001d, 0), DEADTRANS(L'!', prefix, L'!', 0), \
  DEADTRANS(0x0022, prefix, 0x0022, 0), DEADTRANS(L'#', prefix, L'#', 0), \
  DEADTRANS(L'$', prefix, L'$', 0), DEADTRANS(L'%', prefix, L'%', 0), \
  DEADTRANS(L'&', prefix, L'&', 0), DEADTRANS(0x0027, prefix, 0x0027, 0), \
  DEADTRANS(L'(', prefix, L'(', 0), DEADTRANS(L')', prefix, L')', 0), \
  DEADTRANS(L'*', prefix, L'*', 0), DEADTRANS(L'+', prefix, L'+', 0), \
  DEADTRANS(L',', prefix, L',', 0), DEADTRANS(L'-', prefix, L'-', 0), \
  DEADTRANS(L'.', prefix, L'.', 0), DEADTRANS(L'/', prefix, L'/', 0), \
  DEADTRANS(L'0', prefix, L'0', 0), DEADTRANS(L'1', prefix, L'1', 0), \
  DEADTRANS(L'2', prefix, L'2', 0), DEADTRANS(L'3', prefix, L'3', 0), \
  DEADTRANS(L'4', prefix, L'4', 0), DEADTRANS(L'5', prefix, L'5', 0), \
  DEADTRANS(L'6', prefix, L'6', 0), DEADTRANS(L'7', prefix, L'7', 0), \
  DEADTRANS(L'8', prefix, L'8', 0), DEADTRANS(L'9', prefix, L'9', 0), \
  DEADTRANS(L':', prefix, L':', 0), DEADTRANS(L';', prefix, L';', 0), \
  DEADTRANS(L'<', prefix, L'<', 0), DEADTRANS(L'=', prefix, L'=', 0), \
  DEADTRANS(L'>', prefix, L'>', 0), DEADTRANS(L'?', prefix, L'?', 0), \
  DEADTRANS(L'@', prefix, L'@', 0), DEADTRANS(L'C', prefix, L'C', 0), \
  DEADTRANS(L'D', prefix, L'D', 0), DEADTRANS(L'G', prefix, L'G', 0), \
  DEADTRANS(L'H', prefix, L'H', 0), DEADTRANS(L'K', prefix, L'K', 0), \
  DEADTRANS(L'L', prefix, L'L', 0), DEADTRANS(L'M', prefix, L'M', 0), \
  DEADTRANS(L'N', prefix, L'N', 0), DEADTRANS(L'Q', prefix, L'Q', 0), \
  DEADTRANS(L'S', prefix, L'S', 0), DEADTRANS(L'T', prefix, L'T', 0), \
  DEADTRANS(L'W', prefix, L'W', 0), DEADTRANS(L'X', prefix, L'X', 0), \
  DEADTRANS(L'Y', prefix, L'Y', 0), DEADTRANS(L'[', prefix, L'[', 0), \
  DEADTRANS(0x005c, prefix, 0x005c, 0), DEADTRANS(L']', prefix, L']', 0), \
  DEADTRANS(L'^', prefix, L'^', 0), DEADTRANS(L'_', prefix, L'_', 0), \
  DEADTRANS(L'`', prefix, L'`', 0), DEADTRANS(L'c', prefix, L'c', 0), \
  DEADTRANS(L'd', prefix, L'd', 0), DEADTRANS(L'g', prefix, L'g', 0), \
  DEADTRANS(L'h', prefix, L'h', 0), DEADTRANS(L'k', prefix, L'k', 0), \
  DEADTRANS(L'l', prefix, L'l', 0), DEADTRANS(L'm', prefix, L'm', 0), \
  DEADTRANS(L'n', prefix, L'n', 0), DEADTRANS(L'q', prefix, L'q', 0), \
  DEADTRANS(L's', prefix, L's', 0), DEADTRANS(L't', prefix, L't', 0), \
  DEADTRANS(L'w', prefix, L'w', 0), DEADTRANS(L'x', prefix, L'x', 0), \
  DEADTRANS(L'y', prefix, L'y', 0), DEADTRANS(L'{', prefix, L'{', 0), \
  DEADTRANS(L'|', prefix, L'|', 0), DEADTRANS(L'}', prefix, L'}', 0), \
  DEADTRANS(L'~', prefix, L'~', 0),
#define CHEROKEE_VOWELS(prefix, a, e, i, o, u, v) \
  DEADTRANS(0x13a0, prefix, a, 0), DEADTRANS(0x13a1, prefix, e, 0), \
  DEADTRANS(0x13a2, prefix, i, 0), DEADTRANS(0x13a3, prefix, o, 0), \
  DEADTRANS(0x13a4, prefix, u, 0), DEADTRANS(0x13a5, prefix, v, 0),

ROSDATA DEADKEY cherokee_phonetic_composition[] = {
  DEADTRANS(L' ', L'C', 0x13a7, 0),
  DEADTRANS(0x13a0, L'C', 0x13a7, 0),
  CHEROKEE_VOWELS(L'D', 0x13d3, 0x13d5, 0x13d7, 0x13d9, 0x13da, 0x13db)
  DEADTRANS(L' ', L'D', 0x13d3, 0),
  DEADTRANS(L'D', L'D', 0x039b, DKF_DEAD),
  DEADTRANS(L'L', L'D', 0x0394, DKF_DEAD),
  DEADTRANS(L'S', L'D', 0x0398, DKF_DEAD),
  DEADTRANS(L'd', L'D', 0x039b, DKF_DEAD),
  DEADTRANS(L'l', L'D', 0x0394, DKF_DEAD),
  DEADTRANS(L's', L'D', 0x0398, DKF_DEAD),
  CHEROKEE_VOWELS(L'G', 0x13a6, 0x13a8, 0x13a9, 0x13aa, 0x13ab, 0x13ac)
  DEADTRANS(L' ', L'G', 0x13a6, 0),
  DEADTRANS(L'H', L'G', 0x039a, DKF_DEAD),
  DEADTRANS(L'W', L'G', 0x0396, DKF_DEAD),
  DEADTRANS(L'h', L'G', 0x039a, DKF_DEAD),
  DEADTRANS(L'w', L'G', 0x0396, DKF_DEAD),
  CHEROKEE_VOWELS(L'H', 0x13ad, 0x13ae, 0x13af, 0x13b0, 0x13b1, 0x13b2)
  DEADTRANS(L' ', L'H', 0x13ad, 0),
  DEADTRANS(L'N', L'H', 0x0395, DKF_DEAD),
  DEADTRANS(L'n', L'H', 0x0395, DKF_DEAD),
  CHEROKEE_VOWELS(L'J', 0x13e3, 0x13e4, 0x13e5, 0x13e6, 0x13e7, 0x13e8)
  DEADTRANS(L' ', L'J', 0x13e3, 0),
  DEADTRANS(L' ', L'K', 0x13a7, 0),
  DEADTRANS(L'H', L'K', 0x0399, DKF_DEAD),
  DEADTRANS(L'W', L'K', 0x0397, DKF_DEAD),
  DEADTRANS(L'h', L'K', 0x0399, DKF_DEAD),
  DEADTRANS(L'w', L'K', 0x0397, DKF_DEAD),
  DEADTRANS(0x13a0, L'K', 0x13a7, 0),
  DEADTRANS(0x13a3, L'K', 0x13aa, 0),
  CHEROKEE_VOWELS(L'L', 0x13b3, 0x13b4, 0x13b5, 0x13b6, 0x13b7, 0x13b8)
  DEADTRANS(L' ', L'L', 0x13b3, 0),
  DEADTRANS(L' ', L'M', 0x13b9, 0),
  DEADTRANS(0x13a0, L'M', 0x13b9, 0),
  DEADTRANS(0x13a1, L'M', 0x13ba, 0),
  DEADTRANS(0x13a2, L'M', 0x13bb, 0),
  DEADTRANS(0x13a3, L'M', 0x13bc, 0),
  DEADTRANS(0x13a4, L'M', 0x13bd, 0),
  CHEROKEE_VOWELS(L'N', 0x13be, 0x13c1, 0x13c2, 0x13c3, 0x13c4, 0x13c5)
  DEADTRANS(L' ', L'N', 0x13be, 0),
  DEADTRANS(L'H', L'N', 0x13c0, 0),
  DEADTRANS(L'h', L'N', 0x13c0, 0),
  DEADTRANS(L' ', L'Q', 0x13ca, 0),
  DEADTRANS(0x13a0, L'Q', 0x13c6, 0),
  DEADTRANS(0x13a1, L'Q', 0x13c7, 0),
  DEADTRANS(0x13a2, L'Q', 0x13c8, 0),
  DEADTRANS(0x13a3, L'Q', 0x13c9, 0),
  DEADTRANS(0x13a4, L'Q', 0x0391, DKF_DEAD),
  DEADTRANS(0x13a5, L'Q', 0x13cb, 0),
  CHEROKEE_VOWELS(L'S', 0x13cc, 0x13ce, 0x13cf, 0x13d0, 0x13d1, 0x13d2)
  DEADTRANS(L' ', L'S', 0x13cd, 0),
  DEADTRANS(L'X', L'S', 0x13cd, 0),
  DEADTRANS(L'`', L'S', 0x13cd, 0),
  DEADTRANS(L'x', L'S', 0x13cd, 0),
  DEADTRANS(L' ', L'T', 0x13d4, 0),
  DEADTRANS(L'L', L'T', 0x0392, DKF_DEAD),
  DEADTRANS(L'S', L'T', 0x0393, DKF_DEAD),
  DEADTRANS(L'l', L'T', 0x0392, DKF_DEAD),
  DEADTRANS(L's', L'T', 0x0393, DKF_DEAD),
  DEADTRANS(0x13a0, L'T', 0x13d4, 0),
  DEADTRANS(0x13a1, L'T', 0x13d6, 0),
  DEADTRANS(0x13a2, L'T', 0x13d8, 0),
  DEADTRANS(0x13a4, L'T', 0x13da, 0),
  DEADTRANS(0x13a5, L'T', 0x13db, 0),
  CHEROKEE_VOWELS(L'W', 0x13e9, 0x13ea, 0x13eb, 0x13ec, 0x13ed, 0x13ee)
  DEADTRANS(L' ', L'W', 0x13e9, 0),
  DEADTRANS(L' ', L'X', L'X', 0),
  CHEROKEE_VOWELS(L'Y', 0x13ef, 0x13f0, 0x13f1, 0x13f2, 0x13f3, 0x13f4)
  DEADTRANS(L' ', L'Y', 0x13ef, 0),
  DEADTRANS(L' ', L'c', 0x13a7, 0),
  DEADTRANS(0x13a0, L'c', 0x13a7, 0),
  CHEROKEE_VOWELS(L'd', 0x13d3, 0x13d5, 0x13d7, 0x13d9, 0x13da, 0x13db)
  DEADTRANS(L' ', L'd', 0x13d3, 0),
  DEADTRANS(L'D', L'd', 0x039b, DKF_DEAD),
  DEADTRANS(L'L', L'd', 0x0394, DKF_DEAD),
  DEADTRANS(L'S', L'd', 0x0398, DKF_DEAD),
  DEADTRANS(L'd', L'd', 0x039b, DKF_DEAD),
  DEADTRANS(L'l', L'd', 0x0394, DKF_DEAD),
  DEADTRANS(L's', L'd', 0x0398, DKF_DEAD),
  CHEROKEE_VOWELS(L'g', 0x13a6, 0x13a8, 0x13a9, 0x13aa, 0x13ab, 0x13ac)
  DEADTRANS(L' ', L'g', 0x13a6, 0),
  DEADTRANS(L'H', L'g', 0x039a, DKF_DEAD),
  DEADTRANS(L'W', L'g', 0x0396, DKF_DEAD),
  DEADTRANS(L'h', L'g', 0x039a, DKF_DEAD),
  DEADTRANS(L'w', L'g', 0x0396, DKF_DEAD),
  CHEROKEE_VOWELS(L'h', 0x13ad, 0x13ae, 0x13af, 0x13b0, 0x13b1, 0x13b2)
  DEADTRANS(L' ', L'h', 0x13ad, 0),
  DEADTRANS(L'N', L'h', 0x0395, DKF_DEAD),
  DEADTRANS(L'n', L'h', 0x0395, DKF_DEAD),
  CHEROKEE_VOWELS(L'j', 0x13e3, 0x13e4, 0x13e5, 0x13e6, 0x13e7, 0x13e8)
  DEADTRANS(L' ', L'j', 0x13e3, 0),
  DEADTRANS(L' ', L'k', 0x13a7, 0),
  DEADTRANS(L'H', L'k', 0x0399, DKF_DEAD),
  DEADTRANS(L'W', L'k', 0x0397, DKF_DEAD),
  DEADTRANS(L'h', L'k', 0x0399, DKF_DEAD),
  DEADTRANS(L'w', L'k', 0x0397, DKF_DEAD),
  DEADTRANS(0x13a0, L'k', 0x13a7, 0),
  DEADTRANS(0x13a3, L'k', 0x13aa, 0),
  CHEROKEE_VOWELS(L'l', 0x13b3, 0x13b4, 0x13b5, 0x13b6, 0x13b7, 0x13b8)
  DEADTRANS(L' ', L'l', 0x13b3, 0),
  DEADTRANS(L' ', L'm', 0x13b9, 0),
  DEADTRANS(0x13a0, L'm', 0x13b9, 0),
  DEADTRANS(0x13a1, L'm', 0x13ba, 0),
  DEADTRANS(0x13a2, L'm', 0x13bb, 0),
  DEADTRANS(0x13a3, L'm', 0x13bc, 0),
  DEADTRANS(0x13a4, L'm', 0x13bd, 0),
  CHEROKEE_VOWELS(L'n', 0x13be, 0x13c1, 0x13c2, 0x13c3, 0x13c4, 0x13c5)
  DEADTRANS(L' ', L'n', 0x13be, 0),
  DEADTRANS(L'H', L'n', 0x13c0, 0),
  DEADTRANS(L'h', L'n', 0x13c0, 0),
  DEADTRANS(L' ', L'q', 0x13ca, 0),
  DEADTRANS(0x13a0, L'q', 0x13c6, 0),
  DEADTRANS(0x13a1, L'q', 0x13c7, 0),
  DEADTRANS(0x13a2, L'q', 0x13c8, 0),
  DEADTRANS(0x13a3, L'q', 0x13c9, 0),
  DEADTRANS(0x13a4, L'q', 0x0391, DKF_DEAD),
  DEADTRANS(0x13a5, L'q', 0x13cb, 0),
  CHEROKEE_VOWELS(L's', 0x13cc, 0x13ce, 0x13cf, 0x13d0, 0x13d1, 0x13d2)
  DEADTRANS(L' ', L's', 0x13cd, 0),
  DEADTRANS(L'X', L's', 0x13cd, 0),
  DEADTRANS(L'`', L's', 0x13cd, 0),
  DEADTRANS(L'x', L's', 0x13cd, 0),
  DEADTRANS(L' ', L't', 0x13d4, 0),
  DEADTRANS(L'I', L't', 0x039b, DKF_DEAD),
  DEADTRANS(L'L', L't', 0x0392, DKF_DEAD),
  DEADTRANS(L'S', L't', 0x0393, DKF_DEAD),
  DEADTRANS(L'i', L't', 0x039b, DKF_DEAD),
  DEADTRANS(L'l', L't', 0x0392, DKF_DEAD),
  DEADTRANS(L's', L't', 0x0393, DKF_DEAD),
  DEADTRANS(0x13a0, L't', 0x13d4, 0),
  DEADTRANS(0x13a1, L't', 0x13d6, 0),
  DEADTRANS(0x13a2, L't', 0x13d8, 0),
  DEADTRANS(0x13a4, L't', 0x13da, 0),
  DEADTRANS(0x13a5, L't', 0x13db, 0),
  CHEROKEE_VOWELS(L'w', 0x13e9, 0x13ea, 0x13eb, 0x13ec, 0x13ed, 0x13ee)
  DEADTRANS(L' ', L'w', 0x13e9, 0),
  DEADTRANS(L' ', L'x', L'x', 0),
  CHEROKEE_VOWELS(L'y', 0x13ef, 0x13f0, 0x13f1, 0x13f2, 0x13f3, 0x13f4)
  DEADTRANS(L' ', L'y', 0x13ef, 0),
  CHEROKEE_PASS_THROUGH(0x0391)
  CHEROKEE_VOWELS(0x0391, 0x13c6, 0x13c7, 0x13c8, 0x13c9, 0x13ca, 0x13cb)
  DEADTRANS(L' ', 0x0391, 0x13c6, 0),
  CHEROKEE_PASS_THROUGH(0x0392)
  CHEROKEE_VOWELS(0x0392, 0x13dd, 0x13de, 0x13df, 0x13e0, 0x13e1, 0x13e2)
  DEADTRANS(L' ', 0x0392, 0x13dd, 0),
  CHEROKEE_PASS_THROUGH(0x0393)
  CHEROKEE_VOWELS(0x0393, 0x13e3, 0x13e4, 0x13e5, 0x13e6, 0x13e7, 0x13e8)
  DEADTRANS(L' ', 0x0393, 0x13e3, 0),
  CHEROKEE_PASS_THROUGH(0x0394)
  CHEROKEE_VOWELS(0x0394, 0x13dc, 0x13a1, 0x13a2, 0x13a3, 0x13a4, 0x13a5)
  DEADTRANS(L' ', 0x0394, 0x13dc, 0),
  CHEROKEE_PASS_THROUGH(0x0395)
  CHEROKEE_VOWELS(0x0395, 0x13bf, 0x13a1, 0x13a2, 0x13a3, 0x13a4, 0x13a5)
  DEADTRANS(L' ', 0x0395, 0x13bf, 0),
  CHEROKEE_PASS_THROUGH(0x0396)
  CHEROKEE_VOWELS(0x0396, 0x13c6, 0x13c7, 0x13c8, 0x13c9, 0x13ca, 0x13cb)
  DEADTRANS(L' ', 0x0396, 0x13c6, 0),
  CHEROKEE_PASS_THROUGH(0x0397)
  CHEROKEE_VOWELS(0x0397, 0x13c6, 0x13c7, 0x13c8, 0x13c9, 0x13ca, 0x13cb)
  DEADTRANS(L' ', 0x0397, 0x13c6, 0),
  CHEROKEE_PASS_THROUGH(0x0398)
  CHEROKEE_VOWELS(0x0398, 0x13e3, 0x13e4, 0x13e5, 0x13e6, 0x13e7, 0x13e8)
  DEADTRANS(L' ', 0x0398, 0x13e3, 0),
  CHEROKEE_PASS_THROUGH(0x0399)
  CHEROKEE_VOWELS(0x0399, 0x13a7, 0x13a1, 0x13a2, 0x13aa, 0x13a4, 0x13a5)
  DEADTRANS(L' ', 0x0399, 0x13a7, 0),
  CHEROKEE_PASS_THROUGH(0x039a)
  CHEROKEE_VOWELS(0x039a, 0x13a7, 0x13a1, 0x13a2, 0x13aa, 0x13a4, 0x13a5)
  DEADTRANS(L' ', 0x039a, 0x13a7, 0),
  CHEROKEE_PASS_THROUGH(0x039b)
  CHEROKEE_VOWELS(0x039b, 0x13d4, 0x13d6, 0x13d8, 0x13a3, 0x13da, 0x13db)
  DEADTRANS(L' ', 0x039b, 0x13d4, 0),
  { 0, 0, 0 }
};

#undef CHEROKEE_VOWELS
#undef CHEROKEE_PASS_THROUGH
#elif defined(KBDUS_INUKTITUT_EXTENDED_SCANS)
ROSDATA MODIFIERS modifier_bits = {
  modifier_keys,
  7,
  { 0, 1, 2, SHFT_INVALID, SHFT_INVALID, SHFT_INVALID, 3, 4 }
};

ROSDATA VK_TO_WCHARS5 regional_chars[] = {
  { VK_BACK,       0,       { 0x0008, 0x0008, 0x007f, WCH_NONE, WCH_NONE } },
  { VK_TAB,        0,       { 0x0009, 0x0009, WCH_NONE, WCH_NONE, WCH_NONE } },
  { VK_RETURN,     0,       { 0x000d, 0x000d, 0x000a, WCH_NONE, WCH_NONE } },
  { VK_ESCAPE,     0,       { 0x001b, 0x001b, 0x001b, WCH_NONE, WCH_NONE } },
  { VK_SPACE,      0,       { L' ', L' ', L' ', WCH_NONE, WCH_NONE } },
#ifdef KBDUS_INUKTITUT_NAQITTAUT
  { '0',           SGCAPS,  { L'0', L')', WCH_NONE, L']', L'+' } },
  { '0',           0,       { 0x153e, 0x0000, WCH_NONE, L']', L'+' } },
  { '1',           SGCAPS,  { L'1', L'!', WCH_NONE, L'!', 0x00a2 } },
  { '1',           0,       { 0x1595, 0x0000, WCH_NONE, L'!', 0x00a2 } },
  { '2',           SGCAPS,  { L'2', L'@', WCH_NONE, L'@', 0x00ae } },
  { '2',           0,       { 0x1449, 0x0000, WCH_NONE, L'@', 0x00ae } },
  { '3',           SGCAPS,  { L'3', L'#', WCH_NONE, L'#', 0x00bc } },
  { '3',           0,       { 0x1550, 0x0000, WCH_NONE, L'#', 0x00bc } },
  { '4',           SGCAPS,  { L'4', L'$', WCH_NONE, L'$', 0x00bd } },
  { '4',           0,       { 0x1483, 0x0000, WCH_NONE, L'$', 0x00bd } },
  { '5',           SGCAPS,  { L'5', L'%', WCH_NONE, L'%', 0x00be } },
  { '5',           0,       { 0x1466, 0x0000, WCH_NONE, L'%', 0x00be } },
  { '6',           SGCAPS,  { L'6', L'^', WCH_NONE, L'*', L'^' } },
  { '6',           0,       { 0x1585, 0x0000, WCH_NONE, L'*', L'^' } },
  { '7',           SGCAPS,  { L'7', L'&', WCH_NONE, L'&', 0x2154 } },
  { '7',           0,       { 0x14bb, 0x0000, WCH_NONE, L'&', 0x2154 } },
  { '8',           SGCAPS,  { L'8', L'*', WCH_NONE, 0x2022, 0x00a9 } },
  { '8',           0,       { 0x14d0, 0x0000, WCH_NONE, 0x2022, 0x00a9 } },
  { '9',           SGCAPS,  { L'9', L'(', WCH_NONE, L'[', 0x00f7 } },
  { '9',           0,       { 0x14ea, 0x0000, WCH_NONE, L'[', 0x00f7 } },
#else
  { '0',           SGCAPS,  { L'0', L'0', WCH_NONE, L']', L'+' } },
  { '0',           0,       { 0x153e, L'0', WCH_NONE, L']', L'+' } },
  { '1',           SGCAPS,  { L'1', L'1', WCH_NONE, L'!', 0x00a2 } },
  { '1',           0,       { 0x1595, L'1', WCH_NONE, L'!', 0x00a2 } },
  { '2',           SGCAPS,  { L'2', L'2', WCH_NONE, L'@', 0x00ae } },
  { '2',           0,       { 0x1449, L'2', WCH_NONE, L'@', 0x00ae } },
  { '3',           SGCAPS,  { L'3', L'3', WCH_NONE, L'#', 0x00bc } },
  { '3',           0,       { 0x1550, L'3', WCH_NONE, L'#', 0x00bc } },
  { '4',           SGCAPS,  { L'4', L'4', WCH_NONE, L'$', 0x00bd } },
  { '4',           0,       { 0x1483, L'4', WCH_NONE, L'$', 0x00bd } },
  { '5',           SGCAPS,  { L'5', L'5', WCH_NONE, L'%', 0x00be } },
  { '5',           0,       { 0x1466, L'5', WCH_NONE, L'%', 0x00be } },
  { '6',           SGCAPS,  { L'6', L'6', WCH_NONE, L'*', L'^' } },
  { '6',           0,       { 0x1585, L'6', WCH_NONE, L'*', L'^' } },
  { '7',           SGCAPS,  { L'7', L'7', WCH_NONE, L'&', 0x2154 } },
  { '7',           0,       { 0x14bb, L'7', WCH_NONE, L'&', 0x2154 } },
  { '8',           SGCAPS,  { L'8', L'8', WCH_NONE, 0x2022, 0x00a9 } },
  { '8',           0,       { 0x14d0, L'8', WCH_NONE, 0x2022, 0x00a9 } },
  { '9',           SGCAPS,  { L'9', L'9', WCH_NONE, L'[', 0x00f7 } },
  { '9',           0,       { 0x14ea, L'9', WCH_NONE, L'[', 0x00f7 } },
#endif
  { 'A',           SGCAPS,  { L'a', L'A', 0x0001, 0x1592, 0x148e } },
  { 'A',           0,       { 0x1591, 0x148d, 0x0001, 0x1592, 0x148e } },
  { 'B',           SGCAPS,  { L'b', L'B', 0x0002, 0x1456, L'}' } },
  { 'B',           0,       { 0x1455, 0x157c, 0x0002, 0x1456, L'}' } },
  { 'C',           SGCAPS,  { L'c', L'C', 0x0003, 0x1584, 0x154c } },
  { 'C',           0,       { 0x1583, 0x154b, 0x0003, 0x1584, 0x154c } },
  { 'D',           SGCAPS,  { L'd', L'D', 0x0004, 0x1582, 0x1549 } },
  { 'D',           0,       { 0x1581, 0x1548, 0x0004, 0x1582, 0x1549 } },
  { 'E',           SGCAPS,  { L'e', L'E', 0x0005, 0x1580, 0x1547 } },
  { 'E',           0,       { 0x157f, 0x1546, 0x0005, 0x1580, 0x1547 } },
  { 'F',           SGCAPS,  { L'f', L'F', 0x0006, 0x1470, 0x1556 } },
  { 'F',           0,       { 0x146f, 0x1555, 0x0006, 0x1470, 0x1556 } },
  { 'G',           SGCAPS,  { L'g', L'G', 0x0007, 0x1451, WCH_NONE } },
  { 'G',           0,       { 0x1450, L'(', 0x0007, 0x1451, WCH_NONE } },
  { 'H',           SGCAPS,  { L'h', L'H', 0x0008, 0x14f2, WCH_NONE } },
  { 'H',           0,       { 0x14f1, L')', 0x0008, 0x14f2, WCH_NONE } },
  { 'I',           SGCAPS,  { L'i', L'I', 0x0009, 0x14c3, 0x15a5 } },
  { 'I',           0,       { 0x14c2, 0x15a4, 0x0009, 0x14c3, 0x15a5 } },
  { 'J',           SGCAPS,  { L'j', L'J', 0x000a, 0x14a8, 0x152b } },
  { 'J',           0,       { 0x14a7, 0x152a, 0x000a, 0x14a8, 0x152b } },
  { 'K',           SGCAPS,  { L'k', L'K', 0x000b, 0x14c5, 0x1558 } },
  { 'K',           0,       { 0x14c4, 0x1557, 0x000b, 0x14c5, 0x1558 } },
  { 'L',           SGCAPS,  { L'l', L'L', 0x000c, 0x14d8, 0x15a3 } },
  { 'L',           0,       { 0x14d7, 0x15a2, 0x000c, 0x14d8, 0x15a3 } },
  { 'M',           SGCAPS,  { L'm', L'M', 0x000d, 0x14ab, 0x14db } },
  { 'M',           0,       { 0x14aa, 0x14da, 0x000d, 0x14ab, 0x14db } },
  { 'N',           SGCAPS,  { L'n', L'N', 0x000e, 0x14f5, 0x14c8 } },
  { 'N',           0,       { 0x14f4, 0x14c7, 0x000e, 0x14f5, 0x14c8 } },
  { 'O',           SGCAPS,  { L'o', L'O', 0x000f, 0x14d6, 0x15a1 } },
  { 'O',           0,       { 0x14d5, 0x15a0, 0x000f, 0x14d6, 0x15a1 } },
  { 'P',           SGCAPS,  { L'p', L'P', 0x0010, 0x1529, WCH_NONE } },
  { 'P',           0,       { 0x1528, 0x15a6, 0x0010, 0x1529, WCH_NONE } },
  { 'Q',           SGCAPS,  { L'q', L'Q', 0x0011, 0x1590, 0x148c } },
  { 'Q',           0,       { 0x158f, 0x148b, 0x0011, 0x1590, 0x148c } },
#ifdef KBDUS_INUKTITUT_NAQITTAUT
  { 'R',           SGCAPS,  { L'r', L'R', 0x0012, 0x146e, WCH_NONE } },
  { 'R',           0,       { 0x146d, 0x1595, 0x0012, 0x146e, WCH_NONE } },
#else
  { 'R',           SGCAPS,  { L'r', L'R', 0x0012, 0x146e, WCH_NONE } },
  { 'R',           0,       { 0x146d, 0x1596, 0x0012, 0x146e, WCH_NONE } },
#endif
  { 'S',           SGCAPS,  { L's', L'S', 0x0013, 0x1406, 0x1434 } },
  { 'S',           0,       { 0x1405, 0x1433, 0x0013, 0x1406, 0x1434 } },
  { 'T',           SGCAPS,  { L't', L'T', 0x0014, 0x144f, 0x1672 } },
  { 'T',           0,       { 0x144e, 0x1671, 0x0014, 0x144f, 0x1672 } },
  { 'U',           SGCAPS,  { L'u', L'U', 0x0015, 0x14a6, 0x1676 } },
  { 'U',           0,       { 0x14a5, 0x1675, 0x0015, 0x14a6, 0x1676 } },
  { 'V',           SGCAPS,  { L'v', L'V', 0x0016, 0x1473, L'{' } },
  { 'V',           0,       { 0x1472, L'?', 0x0016, 0x1473, L'{' } },
  { 'W',           SGCAPS,  { L'w', L'W', 0x0017, 0x1404, 0x1432 } },
  { 'W',           0,       { 0x1403, 0x1431, 0x0017, 0x1404, 0x1432 } },
  { 'X',           SGCAPS,  { L'x', L'X', 0x0018, 0x140b, 0x1439 } },
  { 'X',           0,       { 0x140a, 0x1438, 0x0018, 0x140b, 0x1439 } },
  { 'Y',           SGCAPS,  { L'y', L'Y', 0x0019, 0x14f0, 0x1674 } },
  { 'Y',           0,       { 0x14ef, 0x1673, 0x0019, 0x14f0, 0x1674 } },
  { 'Z',           SGCAPS,  { L'z', L'Z', 0x001a, 0x1594, 0x1491 } },
  { 'Z',           0,       { 0x1593, 0x1490, 0x001a, 0x1594, 0x1491 } },
  { VK_MULTIPLY,   0,       { L'*', L'*', WCH_NONE, WCH_NONE, WCH_NONE } },
  { VK_ADD,        0,       { L'+', L'+', WCH_NONE, WCH_NONE, WCH_NONE } },
  { VK_SUBTRACT,   0,       { L'-', L'-', WCH_NONE, WCH_NONE, WCH_NONE } },
#ifdef KBDUS_INUKTITUT_NAQITTAUT
  { VK_OEM_1,      0,       { L';', L':', WCH_NONE, 0x014b, WCH_NONE } },
  { VK_OEM_PLUS,   SGCAPS,  { L'=', L'+', WCH_NONE, L'=', WCH_NONE } },
  { VK_OEM_PLUS,   0,       { 0x155d, 0x0000, WCH_NONE, L'=', WCH_NONE } },
#else
  { VK_OEM_1,      0,       { L';', L':', WCH_NONE, 0x014b, 0x014a } },
  { VK_OEM_PLUS,   SGCAPS,  { L'=', L'+', WCH_NONE, L'=', WCH_NONE } },
  { VK_OEM_PLUS,   0,       { 0x155d, L'+', WCH_NONE, L'=', WCH_NONE } },
#endif
  { VK_OEM_COMMA,  0,       { L',', L'<', WCH_NONE, WCH_NONE, WCH_NONE } },
#ifdef KBDUS_INUKTITUT_NAQITTAUT
  { VK_OEM_MINUS,  SGCAPS,  { L'-', L'_', WCH_NONE, WCH_NONE, WCH_NONE } },
  { VK_OEM_MINUS,  0,       { 0x2212, 0x0000, WCH_NONE, WCH_NONE, WCH_NONE } },
#else
  { VK_OEM_MINUS,  SGCAPS,  { L'-', L'_', WCH_NONE, WCH_NONE, WCH_NONE } },
  { VK_OEM_MINUS,  0,       { L'-', 0x2212, WCH_NONE, WCH_NONE, WCH_NONE } },
#endif
  { VK_OEM_PERIOD, 0,       { L'.', L'>', WCH_NONE, WCH_NONE, WCH_NONE } },
  { VK_OEM_2,      SGCAPS,  { L'/', L'?', WCH_NONE, 0x152e, 0x155a } },
  { VK_OEM_2,      0,       { 0x152d, 0x1559, WCH_NONE, 0x152e, 0x155a } },
  { VK_OEM_3,      0,       { 0x0027, 0x0022, WCH_NONE, 0x0142, 0x0141 } },
  { VK_OEM_4,      SGCAPS,  { L'[', L'{', WCH_NONE, 0x201c, 0x201d } },
  { VK_OEM_4,      0,       { 0x14a1, 0x1505, WCH_NONE, 0x201c, 0x201d } },
  { VK_OEM_5,      SGCAPS,  { 0x005c, L'|', WCH_NONE, WCH_NONE, L'|' } },
  { VK_OEM_5,      0,       { L'/', 0x0000, WCH_NONE, WCH_NONE, L'|' } },
#ifdef KBDUS_INUKTITUT_NAQITTAUT
  { VK_OEM_6,      0,       { WCH_DEAD, L'[', WCH_NONE, 0x2018, 0x2019 } },
  { 0xff,          0,       { L']', WCH_NONE, WCH_NONE, WCH_NONE, WCH_NONE } },
#else
  { VK_OEM_6,      SGCAPS,  { L']', L'}', WCH_NONE, 0x2018, 0x2019 } },
  { VK_OEM_6,      0,       { 0x141e, 0x0000, WCH_NONE, 0x2018, 0x2019 } },
#endif
  { VK_OEM_7,      SGCAPS,  { 0x005c, L'|', WCH_NONE, WCH_NONE, L'|' } },
  { VK_OEM_7,      0,       { L'/', 0x0000, WCH_NONE, WCH_NONE, L'|' } },
  { VK_OEM_8,      0,       { L'`', L'~', WCH_NONE, WCH_NONE, L'~' } },
  { 0, 0 }
};

#ifdef KBDUS_INUKTITUT_NAQITTAUT

ROSDATA DEADKEY regional_dead_keys[] = {
  DEADTRANS(0x1403, L']', 0x1404, 0),
  DEADTRANS(0x1405, L']', 0x1406, 0),
  DEADTRANS(0x140a, L']', 0x140b, 0),
  DEADTRANS(0x1431, L']', 0x1432, 0),
  DEADTRANS(0x1433, L']', 0x1434, 0),
  DEADTRANS(0x1438, L']', 0x1439, 0),
  DEADTRANS(0x144e, L']', 0x144f, 0),
  DEADTRANS(0x1450, L']', 0x1451, 0),
  DEADTRANS(0x1455, L']', 0x1456, 0),
  DEADTRANS(0x146d, L']', 0x146e, 0),
  DEADTRANS(0x146f, L']', 0x1470, 0),
  DEADTRANS(0x1472, L']', 0x1473, 0),
  DEADTRANS(0x148b, L']', 0x148c, 0),
  DEADTRANS(0x148d, L']', 0x148e, 0),
  DEADTRANS(0x1490, L']', 0x1491, 0),
  DEADTRANS(0x14a5, L']', 0x14a6, 0),
  DEADTRANS(0x14a7, L']', 0x14a8, 0),
  DEADTRANS(0x14aa, L']', 0x14ab, 0),
  DEADTRANS(0x14c2, L']', 0x14c3, 0),
  DEADTRANS(0x14c4, L']', 0x14c5, 0),
  DEADTRANS(0x14c7, L']', 0x14c8, 0),
  DEADTRANS(0x14d5, L']', 0x14d6, 0),
  DEADTRANS(0x14d7, L']', 0x14d8, 0),
  DEADTRANS(0x14da, L']', 0x14db, 0),
  DEADTRANS(0x14ef, L']', 0x14f0, 0),
  DEADTRANS(0x14f1, L']', 0x14f2, 0),
  DEADTRANS(0x14f4, L']', 0x14f5, 0),
  DEADTRANS(0x1528, L']', 0x1529, 0),
  DEADTRANS(0x152a, L']', 0x152b, 0),
  DEADTRANS(0x152d, L']', 0x152e, 0),
  DEADTRANS(0x1546, L']', 0x1547, 0),
  DEADTRANS(0x1548, L']', 0x1549, 0),
  DEADTRANS(0x154b, L']', 0x154c, 0),
  DEADTRANS(0x1555, L']', 0x1556, 0),
  DEADTRANS(0x1557, L']', 0x1558, 0),
  DEADTRANS(0x1559, L']', 0x155a, 0),
  DEADTRANS(0x157f, L']', 0x1580, 0),
  DEADTRANS(0x1581, L']', 0x1582, 0),
  DEADTRANS(0x1583, L']', 0x1584, 0),
  DEADTRANS(0x158f, L']', 0x1590, 0),
  DEADTRANS(0x1591, L']', 0x1592, 0),
  DEADTRANS(0x1593, L']', 0x1594, 0),
  DEADTRANS(0x15a0, L']', 0x15a1, 0),
  DEADTRANS(0x15a2, L']', 0x15a3, 0),
  DEADTRANS(0x15a4, L']', 0x15a5, 0),
  DEADTRANS(0x1671, L']', 0x1672, 0),
  DEADTRANS(0x1673, L']', 0x1674, 0),
  DEADTRANS(0x1675, L']', 0x1676, 0),
  { 0, 0, 0 }
};
#endif

#elif defined(KBDUS_INUKTITUT_NATTILIK)
ROSDATA MODIFIERS modifier_bits = {
  modifier_keys,
  7,
  { 0, 1, 2, 3, SHFT_INVALID, SHFT_INVALID, 4, 5 }
};

ROSDATA VK_TO_WCHARS6 regional_chars[] = {
  { VK_BACK,       0,       { 0x0008, 0x0008, 0x007f, WCH_NONE, WCH_NONE, WCH_NONE } },
  { VK_TAB,        0,       { 0x0009, 0x0009, WCH_NONE, WCH_NONE, WCH_NONE, WCH_NONE } },
  { VK_RETURN,     0,       { 0x000d, 0x000d, 0x000a, WCH_NONE, WCH_NONE, WCH_NONE } },
  { VK_ESCAPE,     0,       { 0x001b, 0x001b, 0x001b, WCH_NONE, WCH_NONE, WCH_NONE } },
  { VK_SPACE,      0,       { L' ', L' ', WCH_NONE, WCH_NONE, WCH_NONE, WCH_NONE } },
  { '0',           SGCAPS,  { 0x153e, 0x15a8, WCH_NONE, WCH_NONE, L']', 0x15a9 } },
  { '0',           0,       { L'0', L')', WCH_NONE, WCH_NONE, L']', 0x15a9 } },
  { '1',           SGCAPS,  { 0x1595, WCH_LGTR, WCH_NONE, WCH_NONE, L'!', WCH_LGTR } },
  { '1',           0,       { L'1', L'!', WCH_NONE, WCH_NONE, L'!', WCH_LGTR } },
  { '2',           SGCAPS,  { 0x1449, WCH_LGTR, WCH_NONE, 0x0000, L'@', WCH_LGTR } },
  { '2',           0,       { L'2', L'@', WCH_NONE, 0x0000, L'@', WCH_LGTR } },
  { '3',           SGCAPS,  { 0x1550, WCH_LGTR, WCH_NONE, WCH_NONE, L'#', WCH_LGTR } },
  { '3',           0,       { L'3', L'#', WCH_NONE, WCH_NONE, L'#', WCH_LGTR } },
  { '4',           SGCAPS,  { 0x1483, 0x1560, WCH_NONE, WCH_NONE, L'$', 0x1562 } },
  { '4',           0,       { L'4', L'$', WCH_NONE, WCH_NONE, L'$', 0x1562 } },
  { '5',           SGCAPS,  { 0x1466, 0x1564, WCH_NONE, WCH_NONE, L'%', 0x1565 } },
  { '5',           0,       { L'5', L'%', WCH_NONE, WCH_NONE, L'%', 0x1565 } },
  { '6',           SGCAPS,  { 0x1585, 0x1566, WCH_NONE, 0x001e, L'*', 0x1567 } },
  { '6',           0,       { L'6', L'^', WCH_NONE, 0x001e, L'*', 0x1567 } },
  { '7',           SGCAPS,  { 0x14bb, WCH_LGTR, WCH_NONE, WCH_NONE, L'&', WCH_LGTR } },
  { '7',           0,       { L'7', L'&', WCH_NONE, WCH_NONE, L'&', WCH_LGTR } },
  { '8',           SGCAPS,  { 0x14d0, WCH_LGTR, WCH_NONE, WCH_NONE, 0x2022, WCH_LGTR } },
  { '8',           0,       { L'8', L'*', WCH_NONE, WCH_NONE, 0x2022, WCH_LGTR } },
  { '9',           SGCAPS,  { 0x14ea, WCH_LGTR, WCH_NONE, WCH_NONE, L'[', WCH_LGTR } },
  { '9',           0,       { L'9', L'(', WCH_NONE, WCH_NONE, L'[', WCH_LGTR } },
  { 'A',           SGCAPS,  { 0x1591, 0x148d, 0x0001, 0x0001, 0x1406, 0x148e } },
  { 'A',           0,       { L'a', L'A', 0x0001, 0x0001, 0x1406, 0x148e } },
  { 'B',           SGCAPS,  { 0x1455, 0x157c, 0x0002, 0x0002, 0x1456, L'}' } },
  { 'B',           0,       { L'b', L'B', 0x0002, 0x0002, 0x1456, L'}' } },
  { 'C',           SGCAPS,  { 0x1583, 0x154b, 0x0003, 0x0003, 0x1584, 0x154c } },
  { 'C',           0,       { L'c', L'C', 0x0003, 0x0003, 0x1584, 0x154c } },
  { 'D',           SGCAPS,  { 0x1581, 0x1548, 0x0004, 0x0004, 0x1470, 0x1549 } },
  { 'D',           0,       { L'd', L'D', 0x0004, 0x0004, 0x1470, 0x1549 } },
  { 'E',           SGCAPS,  { 0x157f, 0x1546, 0x0005, 0x0005, 0x1580, 0x1547 } },
  { 'E',           0,       { L'e', L'E', 0x0005, 0x0005, 0x1580, 0x1547 } },
  { 'F',           SGCAPS,  { 0x146f, 0x1555, 0x0006, 0x0006, 0x1451, 0x1556 } },
  { 'F',           0,       { L'f', L'F', 0x0006, 0x0006, 0x1451, 0x1556 } },
  { 'G',           SGCAPS,  { 0x1450, L'(', 0x0007, 0x0007, 0x14f2, WCH_NONE } },
  { 'G',           0,       { L'g', L'G', 0x0007, 0x0007, 0x14f2, WCH_NONE } },
  { 'H',           SGCAPS,  { 0x14f1, L')', 0x0008, 0x0008, 0x14a8, WCH_NONE } },
  { 'H',           0,       { L'h', L'H', 0x0008, 0x0008, 0x14a8, WCH_NONE } },
  { 'I',           SGCAPS,  { 0x14c2, 0x15a4, 0x0009, 0x0009, 0x14c3, 0x15a5 } },
  { 'I',           0,       { L'i', L'I', 0x0009, 0x0009, 0x14c3, 0x15a5 } },
  { 'J',           SGCAPS,  { 0x14a7, 0x152a, 0x000a, 0x000a, 0x14c5, 0x152b } },
  { 'J',           0,       { L'j', L'J', 0x000a, 0x000a, 0x14c5, 0x152b } },
  { 'K',           SGCAPS,  { 0x14c4, 0x1557, 0x000b, 0x000b, 0x14d8, 0x1558 } },
  { 'K',           0,       { L'k', L'K', 0x000b, 0x000b, 0x14d8, 0x1558 } },
  { 'L',           SGCAPS,  { 0x14d7, 0x15a2, 0x000c, 0x000c, 0x014b, 0x15a3 } },
  { 'L',           0,       { L'l', L'L', 0x000c, 0x000c, 0x014b, 0x15a3 } },
  { 'M',           SGCAPS,  { 0x14aa, 0x14da, 0x000d, 0x000d, 0x14ab, 0x14db } },
  { 'M',           0,       { L'm', L'M', 0x000d, 0x000d, 0x14ab, 0x14db } },
  { 'N',           SGCAPS,  { 0x14f4, 0x14c7, 0x000e, 0x000e, 0x14f5, 0x14c8 } },
  { 'N',           0,       { L'n', L'N', 0x000e, 0x000e, 0x14f5, 0x14c8 } },
  { 'O',           SGCAPS,  { 0x14d5, 0x15a0, 0x000f, 0x000f, 0x14d6, 0x15a1 } },
  { 'O',           0,       { L'o', L'O', 0x000f, 0x000f, 0x14d6, 0x15a1 } },
  { 'P',           SGCAPS,  { 0x1528, 0x15a6, 0x0010, 0x0010, 0x1529, 0x15ae } },
  { 'P',           0,       { L'p', L'P', 0x0010, 0x0010, 0x1529, 0x15ae } },
  { 'Q',           SGCAPS,  { 0x158f, 0x148b, 0x0011, 0x0011, 0x1590, 0x148c } },
  { 'Q',           0,       { L'q', L'Q', 0x0011, 0x0011, 0x1590, 0x148c } },
  { 'R',           SGCAPS,  { 0x146d, 0x1595, 0x0012, 0x0012, 0x146e, WCH_NONE } },
  { 'R',           0,       { L'r', L'R', 0x0012, 0x0012, 0x146e, WCH_NONE } },
  { 'S',           SGCAPS,  { 0x1405, 0x1433, 0x0013, 0x0013, 0x1582, 0x1434 } },
  { 'S',           0,       { L's', L'S', 0x0013, 0x0013, 0x1582, 0x1434 } },
  { 'T',           SGCAPS,  { 0x144e, 0x1671, 0x0014, 0x0014, 0x144f, 0x1672 } },
  { 'T',           0,       { L't', L'T', 0x0014, 0x0014, 0x144f, 0x1672 } },
  { 'U',           SGCAPS,  { 0x14a5, 0x1675, 0x0015, 0x0015, 0x14a6, 0x1676 } },
  { 'U',           0,       { L'u', L'U', 0x0015, 0x0015, 0x14a6, 0x1676 } },
  { 'V',           SGCAPS,  { 0x1472, L'?', 0x0016, 0x0016, 0x1473, L'{' } },
  { 'V',           0,       { L'v', L'V', 0x0016, 0x0016, 0x1473, L'{' } },
  { 'W',           SGCAPS,  { 0x1403, 0x1431, 0x0017, 0x0017, 0x1404, 0x1432 } },
  { 'W',           0,       { L'w', L'W', 0x0017, 0x0017, 0x1404, 0x1432 } },
  { 'X',           SGCAPS,  { 0x140a, 0x1438, 0x0018, 0x0018, 0x140b, 0x1439 } },
  { 'X',           0,       { L'x', L'X', 0x0018, 0x0018, 0x140b, 0x1439 } },
  { 'Y',           SGCAPS,  { 0x14ef, 0x1673, 0x0019, 0x0019, 0x14f0, 0x1674 } },
  { 'Y',           0,       { L'y', L'Y', 0x0019, 0x0019, 0x14f0, 0x1674 } },
  { 'Z',           SGCAPS,  { 0x1593, 0x1490, 0x001a, 0x001a, 0x1594, 0x1491 } },
  { 'Z',           0,       { L'z', L'Z', 0x001a, 0x001a, 0x1594, 0x1491 } },
  { VK_MULTIPLY,   0,       { L'*', L'*', WCH_NONE, WCH_NONE, WCH_NONE, WCH_NONE } },
  { VK_ADD,        0,       { L'+', L'+', WCH_NONE, WCH_NONE, WCH_NONE, WCH_NONE } },
  { VK_SUBTRACT,   0,       { L'-', L'-', WCH_NONE, WCH_NONE, WCH_NONE, WCH_NONE } },
  { VK_OEM_1,      0,       { L';', L':', WCH_NONE, WCH_NONE, 0x0142, 0x014a } },
  { VK_OEM_PLUS,   SGCAPS,  { 0x155d, 0x15ac, WCH_NONE, WCH_NONE, L'=', 0x15ad } },
  { VK_OEM_PLUS,   0,       { L'=', L'+', WCH_NONE, WCH_NONE, L'=', 0x15ad } },
  { VK_OEM_COMMA,  0,       { L',', L'<', WCH_NONE, WCH_NONE, 0x0161, 0x0160 } },
  { VK_OEM_MINUS,  SGCAPS,  { 0x2212, 0x15aa, WCH_NONE, 0x001f, WCH_NONE, 0x15ab } },
  { VK_OEM_MINUS,  0,       { L'-', L'_', WCH_NONE, 0x001f, WCH_NONE, 0x15ab } },
  { VK_OEM_PERIOD, 0,       { L'.', L'>', WCH_NONE, WCH_NONE, 0x0159, 0x0158 } },
  { VK_OEM_2,      SGCAPS,  { 0x152d, 0x1559, WCH_NONE, WCH_NONE, 0x152e, 0x155a } },
  { VK_OEM_2,      0,       { L'/', L'?', WCH_NONE, WCH_NONE, 0x152e, 0x155a } },
  { VK_OEM_3,      0,       { L'`', L'~', WCH_NONE, WCH_NONE, WCH_NONE, L'~' } },
  { VK_OEM_4,      SGCAPS,  { 0x14a1, 0x1505, 0x001b, WCH_NONE, 0x201c, 0x201d } },
  { VK_OEM_4,      0,       { L'[', L'{', 0x001b, WCH_NONE, 0x201c, 0x201d } },
  { VK_OEM_5,      SGCAPS,  { L'/', L'|', 0x001c, WCH_NONE, 0x1592, L'|' } },
  { VK_OEM_5,      0,       { 0x005c, L'|', 0x001c, WCH_NONE, 0x1592, L'|' } },
  { VK_OEM_6,      SGCAPS,  { WCH_DEAD, L'[', 0x001d, WCH_NONE, 0x2018, 0x2019 } },
  { 0xff,          0,       { L']', WCH_NONE, WCH_NONE, WCH_NONE, WCH_NONE, WCH_NONE } },
  { VK_OEM_6,      0,       { L']', WCH_NONE, 0x001d, WCH_NONE, 0x2018, 0x2019 } },
  { VK_OEM_7,      0,       { 0x0027, 0x0022, WCH_NONE, WCH_NONE, WCH_NONE, 0x0141 } },
  { VK_OEM_102,    SGCAPS,  { L'/', L'|', 0x001c, WCH_NONE, 0x1592, L'|' } },
  { VK_OEM_102,    0,       { 0x005c, L'|', 0x001c, WCH_NONE, 0x1592, L'|' } },
  { 0, 0 }
};

ROSDATA DEADKEY regional_dead_keys[] = {
  DEADTRANS(L' ', L']', L']', 0),
  DEADTRANS(L'/', L']', 0x1592, 0),
  DEADTRANS(L']', L']', L']', 0),
  DEADTRANS(0x1403, L']', 0x1404, 0),
  DEADTRANS(0x1405, L']', 0x1582, 0),
  DEADTRANS(0x140a, L']', 0x140b, 0),
  DEADTRANS(0x1431, L']', 0x1432, 0),
  DEADTRANS(0x1433, L']', 0x1434, 0),
  DEADTRANS(0x1438, L']', 0x1439, 0),
  DEADTRANS(0x144e, L']', 0x144f, 0),
  DEADTRANS(0x1450, L']', 0x14f2, 0),
  DEADTRANS(0x1455, L']', 0x1456, 0),
  DEADTRANS(0x146d, L']', 0x146e, 0),
  DEADTRANS(0x146f, L']', 0x1451, 0),
  DEADTRANS(0x1472, L']', 0x1473, 0),
  DEADTRANS(0x148b, L']', 0x148c, 0),
  DEADTRANS(0x148d, L']', 0x148e, 0),
  DEADTRANS(0x1490, L']', 0x1491, 0),
  DEADTRANS(0x14a5, L']', 0x14a6, 0),
  DEADTRANS(0x14a7, L']', 0x14c5, 0),
  DEADTRANS(0x14aa, L']', 0x14ab, 0),
  DEADTRANS(0x14c2, L']', 0x14c3, 0),
  DEADTRANS(0x14c4, L']', 0x14d8, 0),
  DEADTRANS(0x14c7, L']', 0x14c8, 0),
  DEADTRANS(0x14d5, L']', 0x14d6, 0),
  DEADTRANS(0x14d7, L']', 0x014b, 0),
  DEADTRANS(0x14da, L']', 0x14db, 0),
  DEADTRANS(0x14ef, L']', 0x14f0, 0),
  DEADTRANS(0x14f1, L']', 0x14a8, 0),
  DEADTRANS(0x14f4, L']', 0x14f5, 0),
  DEADTRANS(0x1528, L']', 0x1529, 0),
  DEADTRANS(0x152a, L']', 0x152b, 0),
  DEADTRANS(0x152d, L']', 0x152e, 0),
  DEADTRANS(0x1546, L']', 0x1547, 0),
  DEADTRANS(0x1548, L']', 0x1549, 0),
  DEADTRANS(0x154b, L']', 0x154c, 0),
  DEADTRANS(0x1555, L']', 0x1556, 0),
  DEADTRANS(0x1557, L']', 0x1558, 0),
  DEADTRANS(0x1559, L']', 0x155a, 0),
  DEADTRANS(0x1560, L']', 0x1562, 0),
  DEADTRANS(0x1564, L']', 0x1565, 0),
  DEADTRANS(0x1566, L']', 0x1567, 0),
  DEADTRANS(0x157f, L']', 0x1580, 0),
  DEADTRANS(0x1581, L']', 0x1470, 0),
  DEADTRANS(0x1583, L']', 0x1584, 0),
  DEADTRANS(0x158f, L']', 0x1590, 0),
  DEADTRANS(0x1591, L']', 0x1406, 0),
  DEADTRANS(0x1593, L']', 0x1594, 0),
  DEADTRANS(0x15a0, L']', 0x15a1, 0),
  DEADTRANS(0x15a2, L']', 0x15a3, 0),
  DEADTRANS(0x15a4, L']', 0x15a5, 0),
  DEADTRANS(0x15a6, L']', 0x15ae, 0),
  DEADTRANS(0x15a8, L']', 0x15a9, 0),
  DEADTRANS(0x15aa, L']', 0x15ab, 0),
  DEADTRANS(0x15ac, L']', 0x15ad, 0),
  DEADTRANS(0x1671, L']', 0x1672, 0),
  DEADTRANS(0x1673, L']', 0x1674, 0),
  DEADTRANS(0x1675, L']', 0x1676, 0),
  { 0, 0, 0 }
};

ROSDATA LIGATURE2 regional_ligatures[] = {
  { '1', 1, { 0xd806, 0xdeb0 } },
  { '1', 5, { 0xd806, 0xdeb1 } },
  { '2', 1, { 0xd806, 0xdeb2 } },
  { '2', 5, { 0xd806, 0xdeb2 } },
  { '3', 1, { 0xd806, 0xdeb4 } },
  { '3', 5, { 0xd806, 0xdeb5 } },
  { '7', 1, { 0xd806, 0xdeb6 } },
  { '7', 5, { 0xd806, 0xdeb7 } },
  { '8', 1, { 0xd806, 0xdeb8 } },
  { '8', 5, { 0xd806, 0xdeb9 } },
  { '9', 1, { 0xd806, 0xdeba } },
  { '9', 5, { 0xd806, 0xdebb } },
  { 0, 0 }
};

#elif defined(KBDUS_HAWAIIAN)
ROSDATA MODIFIERS modifier_bits = {
  modifier_keys,
  7,
  { 0, 1, 2, SHFT_INVALID, SHFT_INVALID, SHFT_INVALID, 3, 4 }
};

ROSDATA VK_TO_WCHARS5 regional_chars[] = {
  { VK_BACK,       0,       { 0x0008, 0x0008, 0x007f, WCH_NONE, WCH_NONE } },
  { VK_TAB,        0,       { 0x0009, 0x0009, WCH_NONE, WCH_NONE, WCH_NONE } },
  { VK_RETURN,     0,       { 0x000d, 0x000d, 0x000a, WCH_NONE, WCH_NONE } },
  { VK_ESCAPE,     0,       { 0x001b, 0x001b, 0x001b, WCH_NONE, WCH_NONE } },
  { VK_SPACE,      0,       { L' ', L' ', L' ', WCH_NONE, WCH_NONE } },
  { '0',           0,       { L'0', L')', WCH_NONE, WCH_NONE, WCH_NONE } },
  { '1',           0,       { L'1', L'!', WCH_NONE, WCH_NONE, WCH_NONE } },
  { '2',           0,       { L'2', L'@', WCH_NONE, WCH_NONE, WCH_NONE } },
  { '3',           0,       { L'3', L'#', WCH_NONE, WCH_NONE, WCH_NONE } },
  { '4',           0,       { L'4', L'$', WCH_NONE, WCH_NONE, WCH_NONE } },
  { '5',           0,       { L'5', L'%', WCH_NONE, WCH_NONE, WCH_NONE } },
  { '6',           0,       { L'6', L'^', WCH_NONE, WCH_NONE, WCH_NONE } },
  { '7',           0,       { L'7', L'&', WCH_NONE, WCH_NONE, WCH_NONE } },
  { '8',           0,       { L'8', L'*', WCH_NONE, WCH_NONE, WCH_NONE } },
  { '9',           0,       { L'9', L'(', WCH_NONE, WCH_NONE, WCH_NONE } },
  { 'A',           SGCAPS,  { L'a', L'A', 0x0001, 0x0101, 0x0100 } },
  { 'A',           0,       { L'A', L'a', 0x0001, 0x0100, 0x0101 } },
  { 'B',           SGCAPS,  { L'b', L'B', 0x0002, WCH_NONE, WCH_NONE } },
  { 'B',           0,       { L'B', L'b', 0x0002, WCH_NONE, WCH_NONE } },
  { 'C',           SGCAPS,  { L'c', L'C', 0x0003, WCH_NONE, WCH_NONE } },
  { 'C',           0,       { L'C', L'c', 0x0003, WCH_NONE, WCH_NONE } },
  { 'D',           SGCAPS,  { L'd', L'D', 0x0004, WCH_NONE, WCH_NONE } },
  { 'D',           0,       { L'D', L'd', 0x0004, WCH_NONE, WCH_NONE } },
  { 'E',           SGCAPS,  { L'e', L'E', 0x0005, 0x0113, 0x0112 } },
  { 'E',           0,       { L'E', L'e', 0x0005, 0x0112, 0x0113 } },
  { 'F',           SGCAPS,  { L'f', L'F', 0x0006, WCH_NONE, WCH_NONE } },
  { 'F',           0,       { L'F', L'f', 0x0006, WCH_NONE, WCH_NONE } },
  { 'G',           SGCAPS,  { L'g', L'G', 0x0007, WCH_NONE, WCH_NONE } },
  { 'G',           0,       { L'G', L'g', 0x0007, WCH_NONE, WCH_NONE } },
  { 'H',           SGCAPS,  { L'h', L'H', 0x0008, WCH_NONE, WCH_NONE } },
  { 'H',           0,       { L'H', L'h', 0x0008, WCH_NONE, WCH_NONE } },
  { 'I',           SGCAPS,  { L'i', L'I', 0x0009, 0x012b, 0x012a } },
  { 'I',           0,       { L'I', L'i', 0x0009, 0x012a, 0x012b } },
  { 'J',           SGCAPS,  { L'j', L'J', 0x000a, WCH_NONE, WCH_NONE } },
  { 'J',           0,       { L'J', L'j', 0x000a, WCH_NONE, WCH_NONE } },
  { 'K',           SGCAPS,  { L'k', L'K', 0x000b, WCH_NONE, WCH_NONE } },
  { 'K',           0,       { L'K', L'k', 0x000b, WCH_NONE, WCH_NONE } },
  { 'L',           SGCAPS,  { L'l', L'L', 0x000c, WCH_NONE, WCH_NONE } },
  { 'L',           0,       { L'L', L'l', 0x000c, WCH_NONE, WCH_NONE } },
  { 'M',           SGCAPS,  { L'm', L'M', 0x000d, WCH_NONE, WCH_NONE } },
  { 'M',           0,       { L'M', L'm', 0x000d, WCH_NONE, WCH_NONE } },
  { 'N',           SGCAPS,  { L'n', L'N', 0x000e, WCH_NONE, WCH_NONE } },
  { 'N',           0,       { L'N', L'n', 0x000e, WCH_NONE, WCH_NONE } },
  { 'O',           SGCAPS,  { L'o', L'O', 0x000f, 0x014d, 0x014c } },
  { 'O',           0,       { L'O', L'o', 0x000f, 0x014c, 0x014d } },
  { 'P',           SGCAPS,  { L'p', L'P', 0x0010, WCH_NONE, WCH_NONE } },
  { 'P',           0,       { L'P', L'p', 0x0010, WCH_NONE, WCH_NONE } },
  { 'Q',           SGCAPS,  { L'q', L'Q', 0x0011, WCH_NONE, WCH_NONE } },
  { 'Q',           0,       { L'Q', L'q', 0x0011, WCH_NONE, WCH_NONE } },
  { 'R',           SGCAPS,  { L'r', L'R', 0x0012, WCH_NONE, WCH_NONE } },
  { 'R',           0,       { L'R', L'r', 0x0012, WCH_NONE, WCH_NONE } },
  { 'S',           SGCAPS,  { L's', L'S', 0x0013, WCH_NONE, WCH_NONE } },
  { 'S',           0,       { L'S', L's', 0x0013, WCH_NONE, WCH_NONE } },
  { 'T',           SGCAPS,  { L't', L'T', 0x0014, WCH_NONE, WCH_NONE } },
  { 'T',           0,       { L'T', L't', 0x0014, WCH_NONE, WCH_NONE } },
  { 'U',           SGCAPS,  { L'u', L'U', 0x0015, 0x016b, 0x016a } },
  { 'U',           0,       { L'U', L'u', 0x0015, 0x016a, 0x016b } },
  { 'V',           SGCAPS,  { L'v', L'V', 0x0016, WCH_NONE, WCH_NONE } },
  { 'V',           0,       { L'V', L'v', 0x0016, WCH_NONE, WCH_NONE } },
  { 'W',           SGCAPS,  { L'w', L'W', 0x0017, WCH_NONE, WCH_NONE } },
  { 'W',           0,       { L'W', L'w', 0x0017, WCH_NONE, WCH_NONE } },
  { 'X',           SGCAPS,  { L'x', L'X', 0x0018, WCH_NONE, WCH_NONE } },
  { 'X',           0,       { L'X', L'x', 0x0018, WCH_NONE, WCH_NONE } },
  { 'Y',           SGCAPS,  { L'y', L'Y', 0x0019, WCH_NONE, WCH_NONE } },
  { 'Y',           0,       { L'Y', L'y', 0x0019, WCH_NONE, WCH_NONE } },
  { 'Z',           SGCAPS,  { L'z', L'Z', 0x001a, WCH_NONE, WCH_NONE } },
  { 'Z',           0,       { L'Z', L'z', 0x001a, WCH_NONE, WCH_NONE } },
  { VK_MULTIPLY,   0,       { L'*', L'*', WCH_NONE, WCH_NONE, WCH_NONE } },
  { VK_ADD,        0,       { L'+', L'+', WCH_NONE, WCH_NONE, WCH_NONE } },
  { VK_SUBTRACT,   0,       { L'-', L'-', WCH_NONE, WCH_NONE, WCH_NONE } },
  { VK_OEM_1,      0,       { L';', L':', WCH_NONE, WCH_NONE, WCH_NONE } },
  { VK_OEM_PLUS,   0,       { L'=', L'+', WCH_NONE, WCH_NONE, WCH_NONE } },
  { VK_OEM_COMMA,  0,       { L',', L'<', WCH_NONE, WCH_NONE, WCH_NONE } },
  { VK_OEM_MINUS,  0,       { L'-', L'_', WCH_NONE, WCH_NONE, WCH_NONE } },
  { VK_OEM_PERIOD, 0,       { L'.', L'>', WCH_NONE, WCH_NONE, WCH_NONE } },
  { VK_OEM_2,      0,       { L'/', L'?', WCH_NONE, WCH_NONE, WCH_NONE } },
  { VK_OEM_3,      0,       { L'`', L'~', WCH_NONE, WCH_NONE, WCH_NONE } },
  { VK_OEM_4,      0,       { L'[', L'{', 0x001b, WCH_NONE, WCH_NONE } },
  { VK_OEM_5,      0,       { 0x005c, L'|', 0x001c, WCH_NONE, WCH_NONE } },
  { VK_OEM_6,      0,       { L']', L'}', 0x001d, WCH_NONE, WCH_NONE } },
  { VK_OEM_7,      SGCAPS,  { 0x02bb, 0x0022, WCH_NONE, 0x0027, 0x0022 } },
  { VK_OEM_7,      0,       { 0x02bb, 0x0022, WCH_NONE, 0x0022, 0x0027 } },
  { VK_OEM_102,    0,       { 0x005c, L'|', 0x001c, WCH_NONE, WCH_NONE } },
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
#elif defined(KBDUS_CHEROKEE_PHONETIC)
  vk_master(3, cherokee_phonetic_chars),
#elif defined(KBDUS_INUKTITUT_NATTILIK)
  vk_master(6, regional_chars),
#elif defined(KBDUS_INUKTITUT_OR_HAWAIIAN)
  vk_master(5, regional_chars),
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
#elif defined(KBDUS_CHEROKEE_PHONETIC)
  cherokee_phonetic_composition,
#elif defined(KBDUS_INUKTITUT_NAQITTAUT) || defined(KBDUS_INUKTITUT_NATTILIK)
  regional_dead_keys,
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
#elif defined(KBDUS_INUKTITUT_NATTILIK)
  MAKELONG(KLLF_ALTGR, 1),
  2,
  sizeof(regional_ligatures[0]),
  (PLIGATURE1)regional_ligatures
#elif defined(KBDUS_INUKTITUT_OR_HAWAIIAN)
  MAKELONG(KLLF_ALTGR, 1),
  0,
  0,
  NULL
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

