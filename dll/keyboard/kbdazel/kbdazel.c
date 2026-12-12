/*
 * ReactOS Azeri Latin Keyboard layout
 * Copyright (C) 2008 ReactOS
 * Author: Dmitry Chapyshev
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

#ifdef KBDAZEL_TURKMEN

static USHORT variant_scancodes[] = {
    0xff, 0x1b, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36,
    0x37, 0x38, 0x39, 0x30, 0xbd, 0xbb, 0x08, 0x09,
    0x51, 0x57, 0x45, 0x52, 0x54, 0x59, 0x55, 0x49,
    0x4f, 0x50, 0xdb, 0xdd, 0x0d, 0xa2, 0x41, 0x53,
    0x44, 0x46, 0x47, 0x48, 0x4a, 0x4b, 0x4c, 0xba,
    0xde, 0xc0, 0xa0, 0xdc, 0x5a, 0x58, 0x43, 0x56,
    0x42, 0x4e, 0x4d, 0xbc, 0xbe, 0xbf, 0xa1 | KBDEXT, 0x6a | KBDMULTIVK,
    0xa4, 0x20, 0x14, 0x70, 0x71, 0x72, 0x73, 0x74,
    0x75, 0x76, 0x77, 0x78, 0x79, 0x90 | KBDEXT | KBDMULTIVK, 0x91 | KBDMULTIVK, 0x24 | KBDNUMPAD | KBDSPECIAL,
    0x26 | KBDNUMPAD | KBDSPECIAL, 0x21 | KBDNUMPAD | KBDSPECIAL, 0x6d, 0x25 | KBDNUMPAD | KBDSPECIAL, 0x0c | KBDNUMPAD | KBDSPECIAL, 0x27 | KBDNUMPAD | KBDSPECIAL, 0x6b, 0x23 | KBDNUMPAD | KBDSPECIAL,
    0x28 | KBDNUMPAD | KBDSPECIAL, 0x22 | KBDNUMPAD | KBDSPECIAL, 0x2d | KBDNUMPAD | KBDSPECIAL, 0x2e | KBDNUMPAD | KBDSPECIAL, 0x2c, 0xff, 0xe2, 0x7a,
    0x7b, 0x0c, 0xee, 0xf1, 0xea, 0xf9, 0xf5, 0xf3,
    0xff, 0xff, 0xfb, 0x2f, 0x7c, 0x7d, 0x7e, 0x7f,
    0x80, 0x81, 0x82, 0x83, 0x84, 0x85, 0x86, 0xed,
    0xff, 0xe9, 0xff, 0xc1, 0xff, 0xff, 0x87, 0xff,
    0xff, 0xff, 0xff, 0xeb, 0x09, 0xff, 0xc2,
};

static VSC_VK variant_e0[] = {
    { 0x10, 0xb1 | KBDEXT },
    { 0x19, 0xb0 | KBDEXT },
    { 0x1c, 0x0d | KBDEXT },
    { 0x1d, 0xa3 | KBDEXT },
    { 0x20, 0xad | KBDEXT },
    { 0x21, 0xb7 | KBDEXT },
    { 0x22, 0xb3 | KBDEXT },
    { 0x24, 0xb2 | KBDEXT },
    { 0x2e, 0xae | KBDEXT },
    { 0x30, 0xaf | KBDEXT },
    { 0x32, 0xac | KBDEXT },
    { 0x35, 0x6f | KBDEXT },
    { 0x37, 0x2c | KBDEXT },
    { 0x38, 0xa5 | KBDEXT },
    { 0x46, 0x03 | KBDEXT },
    { 0x47, 0x24 | KBDEXT },
    { 0x48, 0x26 | KBDEXT },
    { 0x49, 0x21 | KBDEXT },
    { 0x4b, 0x25 | KBDEXT },
    { 0x4d, 0x27 | KBDEXT },
    { 0x4f, 0x23 | KBDEXT },
    { 0x50, 0x28 | KBDEXT },
    { 0x51, 0x22 | KBDEXT },
    { 0x52, 0x2d | KBDEXT },
    { 0x53, 0x2e | KBDEXT },
    { 0x5b, 0x5b | KBDEXT },
    { 0x5c, 0x5c | KBDEXT },
    { 0x5d, 0x5d | KBDEXT },
    { 0x5f, 0x5f | KBDEXT },
    { 0x65, 0xaa | KBDEXT },
    { 0x66, 0xab | KBDEXT },
    { 0x67, 0xa8 | KBDEXT },
    { 0x68, 0xa9 | KBDEXT },
    { 0x69, 0xa7 | KBDEXT },
    { 0x6a, 0xa6 | KBDEXT },
    { 0x6b, 0xb6 | KBDEXT },
    { 0x6c, 0xb4 | KBDEXT },
    { 0x6d, 0xb5 | KBDEXT },
    { 0, 0 }
};

static VSC_VK variant_e1[] = {
    { 0x1d, 0x13 },
    { 0, 0 }
};

static VK_TO_BIT variant_modifier_keys[] = {
    { VK_SHIFT, KBDSHIFT },
    { VK_CONTROL, KBDCTRL },
    { VK_MENU, KBDALT },
    { 0, 0 }
};

static MODIFIERS variant_modifiers = {
    variant_modifier_keys, 7, { 0, 1, 2, SHFT_INVALID, SHFT_INVALID, SHFT_INVALID, 3, 4 }
};

static VK_TO_WCHARS5 variant_characters[] = {
    { VK_ESCAPE, 0, { 0x001b, 0x001b, 0x001b, WCH_NONE, WCH_NONE } },
    { '1', 0, { 0x0031, 0x0021, WCH_NONE, WCH_NONE, WCH_NONE } },
    { '2', 0, { 0x0032, 0x0040, WCH_NONE, WCH_NONE, WCH_NONE } },
    { '3', 0, { 0x0033, 0x0023, WCH_NONE, WCH_NONE, WCH_NONE } },
    { '4', 0, { 0x0034, 0x0024, WCH_NONE, WCH_NONE, WCH_NONE } },
    { '5', 0, { 0x0035, 0x0025, WCH_NONE, WCH_NONE, WCH_NONE } },
    { '6', 0, { 0x0036, 0x2116, WCH_NONE, WCH_NONE, WCH_NONE } },
    { '7', 0, { 0x0037, 0x0026, WCH_NONE, WCH_NONE, WCH_NONE } },
    { '8', 0, { 0x0038, 0x002a, WCH_NONE, WCH_NONE, WCH_NONE } },
    { '9', 0, { 0x0039, 0x0028, WCH_NONE, WCH_NONE, WCH_NONE } },
    { '0', 0, { 0x0030, 0x0029, WCH_NONE, WCH_NONE, WCH_NONE } },
    { VK_OEM_MINUS, 0, { 0x002d, 0x005f, WCH_NONE, WCH_NONE, WCH_NONE } },
    { VK_OEM_PLUS, 0, { 0x003d, 0x002b, WCH_NONE, WCH_NONE, WCH_NONE } },
    { VK_BACK, 0, { 0x0008, 0x0008, 0x007f, WCH_NONE, WCH_NONE } },
    { VK_TAB, 0, { 0x0009, 0x0009, WCH_NONE, WCH_NONE, WCH_NONE } },
    { 'Q', CAPLOK, { 0x00e4, 0x00c4, 0x0011, WCH_NONE, WCH_NONE } },
    { 'W', CAPLOK, { 0x0077, 0x0057, 0x0017, WCH_NONE, WCH_NONE } },
    { 'E', CAPLOK, { 0x0065, 0x0045, 0x0005, WCH_NONE, WCH_NONE } },
    { 'R', CAPLOK, { 0x0072, 0x0052, 0x0012, WCH_NONE, WCH_NONE } },
    { 'T', CAPLOK, { 0x0074, 0x0054, 0x0014, WCH_NONE, WCH_NONE } },
    { 'Y', CAPLOK, { 0x0079, 0x0059, 0x0019, WCH_NONE, WCH_NONE } },
    { 'U', CAPLOK, { 0x0075, 0x0055, 0x0015, WCH_NONE, WCH_NONE } },
    { 'I', CAPLOK, { 0x0069, 0x0049, 0x0009, WCH_NONE, WCH_NONE } },
    { 'O', CAPLOK, { 0x006f, 0x004f, 0x000f, WCH_NONE, WCH_NONE } },
    { 'P', CAPLOK, { 0x0070, 0x0050, 0x0010, WCH_NONE, WCH_NONE } },
    { VK_OEM_4, CAPLOK, { 0x0148, 0x0147, WCH_NONE, WCH_NONE, WCH_NONE } },
    { VK_OEM_6, CAPLOK, { 0x00f6, 0x00d6, WCH_NONE, WCH_NONE, WCH_NONE } },
    { VK_RETURN, 0, { 0x000d, 0x000d, 0x000a, WCH_NONE, WCH_NONE } },
    { 'A', CAPLOK, { 0x0061, 0x0041, 0x0001, WCH_NONE, WCH_NONE } },
    { 'S', CAPLOK, { 0x0073, 0x0053, 0x0013, WCH_NONE, WCH_NONE } },
    { 'D', CAPLOK, { 0x0064, 0x0044, 0x0004, WCH_NONE, WCH_NONE } },
    { 'F', CAPLOK, { 0x0066, 0x0046, 0x0006, WCH_NONE, WCH_NONE } },
    { 'G', CAPLOK, { 0x0067, 0x0047, 0x0007, WCH_NONE, WCH_NONE } },
    { 'H', CAPLOK, { 0x0068, 0x0048, 0x0008, WCH_NONE, WCH_NONE } },
    { 'J', CAPLOK, { 0x006a, 0x004a, 0x000a, WCH_NONE, WCH_NONE } },
    { 'K', CAPLOK, { 0x006b, 0x004b, 0x000b, WCH_NONE, WCH_NONE } },
    { 'L', CAPLOK, { 0x006c, 0x004c, 0x000c, WCH_NONE, WCH_NONE } },
    { VK_OEM_1, 0, { 0x003b, 0x003a, WCH_NONE, WCH_NONE, WCH_NONE } },
    { VK_OEM_7, 0, { 0x0027, 0x0022, WCH_NONE, WCH_NONE, WCH_NONE } },
    { VK_OEM_3, CAPLOK, { 0x017e, 0x017d, WCH_NONE, WCH_NONE, WCH_NONE } },
    { VK_OEM_5, CAPLOK, { 0x015f, 0x015e, WCH_NONE, 0x007c, WCH_NONE } },
    { 'Z', CAPLOK, { 0x007a, 0x005a, 0x001a, WCH_NONE, WCH_NONE } },
    { 'X', CAPLOK, { 0x00fc, 0x00dc, 0x0018, WCH_NONE, WCH_NONE } },
    { 'C', CAPLOK, { 0x00e7, 0x00c7, 0x0003, WCH_NONE, WCH_NONE } },
    { 'V', CAPLOK, { 0x00fd, 0x00dd, 0x0016, WCH_NONE, WCH_NONE } },
    { 'B', CAPLOK, { 0x0062, 0x0042, 0x0002, WCH_NONE, WCH_NONE } },
    { 'N', CAPLOK, { 0x006e, 0x004e, 0x000e, WCH_NONE, WCH_NONE } },
    { 'M', CAPLOK, { 0x006d, 0x004d, 0x000d, WCH_NONE, WCH_NONE } },
    { VK_OEM_COMMA, 0, { 0x002c, 0x003c, WCH_NONE, WCH_NONE, WCH_NONE } },
    { VK_OEM_PERIOD, 0, { 0x002e, 0x003e, WCH_NONE, WCH_NONE, WCH_NONE } },
    { VK_OEM_2, 0, { 0x002f, 0x003f, WCH_NONE, 0x005c, WCH_NONE } },
    { VK_SPACE, 0, { 0x0020, 0x0020, 0x0020, WCH_NONE, WCH_NONE } },
    { VK_OEM_102, 0, { 0x005c, 0x007c, WCH_NONE, WCH_NONE, WCH_NONE } },
    { VK_DECIMAL, 0, { 0x002e, 0x002e, WCH_NONE, WCH_NONE, WCH_NONE } },
    { VK_MULTIPLY, 0, { 0x002a, 0x002a, WCH_NONE, WCH_NONE, WCH_NONE } },
    { VK_ADD, 0, { 0x002b, 0x002b, WCH_NONE, WCH_NONE, WCH_NONE } },
    { VK_SUBTRACT, 0, { 0x002d, 0x002d, WCH_NONE, WCH_NONE, WCH_NONE } },
    { VK_DIVIDE, 0, { 0x002f, 0x002f, WCH_NONE, WCH_NONE, WCH_NONE } },
    { 0, 0, { 0 } }
};

static VK_TO_WCHARS1 variant_keypad[] = {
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
    { 0, 0, { 0 } }
};

static VK_TO_WCHAR_TABLE variant_character_tables[] = {
    { (PVK_TO_WCHARS1)variant_characters, 5, sizeof(variant_characters[0]) },
    { (PVK_TO_WCHARS1)variant_keypad, 1, sizeof(variant_keypad[0]) },
    { NULL, 0, 0 }
};

static VSC_LPWSTR variant_key_names[] = {
    { 0x01, L"Esc" },
    { 0x02, L"1" },
    { 0x03, L"2" },
    { 0x04, L"3" },
    { 0x05, L"4" },
    { 0x06, L"5" },
    { 0x07, L"6" },
    { 0x08, L"7" },
    { 0x09, L"8" },
    { 0x0a, L"9" },
    { 0x0b, L"0" },
    { 0x0c, L"-" },
    { 0x0d, L"=" },
    { 0x0e, L"Backspace" },
    { 0x0f, L"Tab" },
    { 0x10, L"Q" },
    { 0x11, L"W" },
    { 0x12, L"E" },
    { 0x13, L"R" },
    { 0x14, L"T" },
    { 0x15, L"Y" },
    { 0x16, L"U" },
    { 0x17, L"I" },
    { 0x18, L"O" },
    { 0x19, L"P" },
    { 0x1a, L"\u0148" },
    { 0x1b, L"\u00f6" },
    { 0x1c, L"Enter" },
    { 0x1d, L"Ctrl" },
    { 0x1e, L"A" },
    { 0x1f, L"S" },
    { 0x20, L"D" },
    { 0x21, L"F" },
    { 0x22, L"G" },
    { 0x23, L"H" },
    { 0x24, L"J" },
    { 0x25, L"K" },
    { 0x26, L"L" },
    { 0x27, L";" },
    { 0x28, L"'" },
    { 0x29, L"\u017e" },
    { 0x2a, L"Shift" },
    { 0x2b, L"\u015f" },
    { 0x2c, L"Z" },
    { 0x2d, L"X" },
    { 0x2e, L"C" },
    { 0x2f, L"V" },
    { 0x30, L"B" },
    { 0x31, L"N" },
    { 0x32, L"M" },
    { 0x33, L"," },
    { 0x34, L"." },
    { 0x35, L"/" },
    { 0x36, L"Right Shift" },
    { 0x37, L"Num *" },
    { 0x38, L"Alt" },
    { 0x39, L"Space" },
    { 0x3a, L"Caps Lock" },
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
    { 0x7e, L"F15" },
    { 0, NULL }
};

static VSC_LPWSTR variant_key_names_extended[] = {
    { 0x10, L"Q" },
    { 0x19, L"P" },
    { 0x1c, L"Num Enter" },
    { 0x1d, L"Right Ctrl" },
    { 0x20, L"D" },
    { 0x21, L"F" },
    { 0x22, L"G" },
    { 0x24, L"J" },
    { 0x2e, L"C" },
    { 0x30, L"B" },
    { 0x32, L"M" },
    { 0x35, L"Num /" },
    { 0x37, L"Prnt Scrn" },
    { 0x38, L"Right Alt" },
    { 0x46, L"Break" },
    { 0x47, L"Home" },
    { 0x48, L"Up" },
    { 0x49, L"Page Up" },
    { 0x4b, L"Left" },
    { 0x4d, L"Right" },
    { 0x4f, L"End" },
    { 0x50, L"Down" },
    { 0x51, L"Page Down" },
    { 0x52, L"Insert" },
    { 0x53, L"Delete" },
    { 0x5b, L"Left <LiberNT>" },
    { 0x5c, L"Right <LiberNT>" },
    { 0x5d, L"Application" },
    { 0, NULL }
};

static KBDTABLES variant_layout = {
    &variant_modifiers, variant_character_tables, NULL,
    variant_key_names, variant_key_names_extended, NULL,
    variant_scancodes, RTL_NUMBER_OF(variant_scancodes), variant_e0, variant_e1,
    MAKELONG(KLLF_ALTGR, KBD_VERSION), 0, 0, NULL, 0, 0
};

PKBDTABLES WINAPI KbdLayerDescriptor(VOID)
{
    return &variant_layout;
}

#else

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
  'L',          VK_OEM_1,     VK_OEM_7,     VK_OEM_3,
  VK_LSHIFT,    VK_OEM_5,
  /* - 2c - */
  /* Third letters row */
  'Z',          'X',          'C',          'V',
  'B',          'N',          'M',          VK_OEM_COMMA,
  VK_OEM_PERIOD,VK_OEM_2,     VK_RSHIFT | KBDEXT,
  /* - 37 - */
  /* Bottom Row */
  0x26a,  VK_LMENU,     VK_SPACE,     VK_CAPITAL,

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
  VK_CLEAR,     VK_OEM_WSCTRL,VK_OEM_FINISH,VK_OEM_JUMP,  VK_EREOF, /* EREOF */
  VK_OEM_BACKTAB,    VK_OEM_AUTO,  VK_EMPTY,    VK_ZOOM,            /* ZOOM */
  VK_HELP,
  /* - 64 - */
  /* Even more F-Keys (for example, NCR keyboards from the early 90's) */
  VK_F13, VK_F14, VK_F15, VK_F16, VK_F17, VK_F18, VK_F19, VK_F20,
  VK_F21, VK_F22, VK_F23,
  /* - 6f - */
  /* Not sure who uses these codes */
  VK_OEM_PA3, VK_EMPTY, VK_OEM_RESET,
  /* - 72 - */
  VK_EMPTY, 0xc1, VK_EMPTY, VK_EMPTY,
  /* - 76 - */
  /* One more f-key */
  VK_F24,
  /* - 77 - */
  VK_EMPTY, VK_EMPTY, VK_EMPTY, VK_EMPTY,
  VK_OEM_PA1, VK_TAB, 0xc2, VK_EMPTY, /* PA1 */
  VK_EMPTY,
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
  { 0x1d, VK_PAUSE},
  { 0, 0 },
};

ROSDATA VK_TO_BIT modifier_keys[] = {
  { VK_SHIFT,   KBDSHIFT },
  { VK_CONTROL, KBDCTRL },
  { VK_MENU,    KBDALT },
  { 0,          0 }
};

ROSDATA MODIFIERS modifier_bits = {
  modifier_keys,
  3,
  { 0, 1, 3, 2 }
};

ROSDATA VK_TO_WCHARS2 key_to_chars_2mod[] = {
  { VK_OEM_8,     0, {'`',    '~'   } },
  { '1',          0, {'1',    '!'   } },
  { '2',          0, {'2',    '\"'  } },
  { '3',          0, {'3',    0x2166} },
  { '4',          0, {'4',    ';'   } },
  { '5',          0, {'5',    '%'   } },
  { '6',          0, {'6',    ':'   } },
  { '7',          0, {'7',    '?'   } },
  { '8',          0, {'8',    '*'   } },
  { '9',          0, {'9',    '('   } },
  { '0',          0, {'0',    ')'   } },
  { VK_OEM_MINUS, 0, {'-',    '_'   } },
  { VK_OEM_PLUS,  0, {'=',    '+'   } },
  { 'Q',          CAPLOK,   {'q',    'Q'   } },
  { 'W',          CAPLOK,   {0x00fc, 0x00dc} },
  { 'E',          CAPLOK,   {'e',    'E'   } },
  { 'R',          CAPLOK,   {'r',    'R'   } },
  { 'T',          CAPLOK,   {'t',    'T'   } },
  { 'Y',          CAPLOK,   {'y',    'Y'   } },
  { 'U',          CAPLOK,   {'u',    'U'   } },
  { 'I',          CAPLOK,   {'i',    0x0130} },
  { 'O',          CAPLOK,   {'o',    'O'   } },
  { 'P',          CAPLOK,   {'p',    'P'   } },
  { VK_OEM_4,     CAPLOK,   {0x00f6, 0x00d6} },
  { VK_OEM_6,     CAPLOK,   {0x011f, 0x011e} },
  { VK_OEM_7,     0, {'\\',   '/'   } },
  { 'A',          CAPLOK,   {'a',    'A'   } },
  { 'S',          CAPLOK,   {'s',    'S'   } },
  { 'D',          CAPLOK,   {'d',    'D'   } },
  { 'F',          CAPLOK,   {'f',    'F'   } },
  { 'G',          CAPLOK,   {'g',    'G'   } },
  { 'H',          CAPLOK,   {'h',    'H'   } },
  { 'J',          CAPLOK,   {'j',    'J'   } },
  { 'K',          CAPLOK,   {'k',    'K'   } },
  { 'L',          CAPLOK,   {'l',    'L'   } },
  { VK_OEM_1,     CAPLOK,   {0x0131, 'I'   } },
  { VK_OEM_3,     CAPLOK,   {0x0259, 0x018f} },
  { 'Z',          CAPLOK,   {'z',    'Z'   } },
  { 'X',          CAPLOK,   {'x',    'X'   } },
  { 'C',          CAPLOK,   {'c',    'C'   } },
  { 'V',          CAPLOK,   {'v',    'V'   } },
  { 'B',          CAPLOK,   {'b',    'B'   } },
  { 'N',          CAPLOK,   {'n',    'N'   } },
  { 'M',          CAPLOK,   {'m',    'M'   } },
  { VK_OEM_COMMA, CAPLOK,   {0x00e7, 0x00c7} },
  { VK_OEM_PERIOD,CAPLOK,   {0x015f, 0x015e} },
  { VK_OEM_2,     0, {'.',    ','   } },
  { VK_OEM_5,     0, {'\\',   '/'   } },
  { VK_DECIMAL,   0, {'.',    '.'   } },
  { VK_TAB,       0, {'\t',   '\t'  } },
  { VK_ADD,       0, {'+',    '+'   } },
  { VK_DIVIDE,    0, {'/',    '/'   } },
  { VK_MULTIPLY,  0, {'*',    '*'   } },
  { VK_SUBTRACT,  0, {'-',    '-'   } },
  { 0, 0 }
};

ROSDATA VK_TO_WCHARS4 key_to_chars_4mod[] = {
  { VK_BACK,   0, {'\b',   '\b',   WCH_NONE, 0x007f} },
  { VK_ESCAPE, 0, {0x001b, 0x001b, WCH_NONE, 0x001b} },
  { VK_RETURN, 0, {'\r',   '\r',   WCH_NONE, '\n'  } },
  { VK_SPACE,  0, {' ',    ' ',    WCH_NONE, ' '   } },
  { VK_CANCEL, 0, {0x0003, 0x0003, WCH_NONE, 0x0003} },
  { 0, 0 }
};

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
  { 0,0 }
};

#define vk_master(n,x) { (PVK_TO_WCHARS1)x, n, sizeof(x[0]) }

ROSDATA VK_TO_WCHAR_TABLE vk_to_wchar_master_table[] = {
  vk_master(4,key_to_chars_4mod),
  vk_master(2,key_to_chars_2mod),
  vk_master(1,keypad_numbers),
  { 0,0,0 }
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
  { 0, NULL }
};

ROSDATA VSC_LPWSTR extended_key_names[] = {
  { 0x1c, L"Num Enter" },
  { 0x1d, L"Right Control" },
  { 0x35, L"Num /" },
  { 0x37, L"Prnt Scrn" },
  { 0x38, L"Right Alt" },
  { 0x45, L"Num Lock" },
  { 0x46, L"Break" },
  { 0x47, L"Home" },
  { 0x48, L"Up" },
  { 0x49, L"Page Up" },
  { 0x4b, L"Left" },
  { 0x4d, L"Right" },
  { 0x4f, L"End" },
  { 0x50, L"Down" },
  { 0x51, L"Page Down" },
  { 0x52, L"Insert" },
  { 0x53, L"Delete" },
  { 0x54, L"<LiberNT>" },
  { 0x56, L"Help" },
  { 0x5b, L"Left <LiberNT>" },
  { 0x5c, L"Right <LiberNT>" },
  { 0x5d, L"Application" },
  { 0, NULL }
};

/* Finally, the master table */
ROSDATA KBDTABLES keyboard_layout_table = {
  /* modifier assignments */
  &modifier_bits,

  /* character from vk tables */
  vk_to_wchar_master_table,

  /* diacritical marks */
  NULL,

  /* Key names */
  (VSC_LPWSTR *)key_names,
  (VSC_LPWSTR *)extended_key_names,
  NULL, /* Dead key names */

  /* scan code to virtual key maps */
  scancode_to_vk,
  RTL_NUMBER_OF(scancode_to_vk),
  extcode0_to_vk,
  extcode1_to_vk,

  MAKELONG(0, 1), /* Version 1.0 */

  /* Ligatures */
  0,
  0,
  NULL
};

PKBDTABLES WINAPI KbdLayerDescriptor(VOID) {
  return &keyboard_layout_table;
}

INT WINAPI
DllMain(
  PVOID hinstDll,
  ULONG dwReason,
  PVOID reserved)
{
  return 1;
}


#endif
