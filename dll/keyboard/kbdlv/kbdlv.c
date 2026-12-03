/*
 * ReactOS latvian Keyboard layout
 * Copyright (C) 2008 ReactOS
 * Author: Dmitry Chapyshev, Arthurs B.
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

#ifdef KBDLV_STANDARD

static USHORT scan_to_vk[] = {
    0x00ff,
    0x001b,
    0x0031,
    0x0032,
    0x0033,
    0x0034,
    0x0035,
    0x0036,
    0x0037,
    0x0038,
    0x0039,
    0x0030,
    0x00bd,
    0x00bb,
    0x0008,
    0x0009,
    0x0051,
    0x0057,
    0x0045,
    0x0052,
    0x0054,
    0x0059,
    0x0055,
    0x0049,
    0x004f,
    0x0050,
    0x00db,
    0x00dd,
    0x000d,
    0x00a2,
    0x0041,
    0x0053,
    0x0044,
    0x0046,
    0x0047,
    0x0048,
    0x004a,
    0x004b,
    0x004c,
    0x00ba,
    0x00de,
    0x00c0,
    0x00a0,
    0x00dc,
    0x005a,
    0x0058,
    0x0043,
    0x0056,
    0x0042,
    0x004e,
    0x004d,
    0x00bc,
    0x00be,
    0x00bf,
    0x00a1,
    0x006a,
    0x00a4,
    0x0020,
    0x0014,
    0x0070,
    0x0071,
    0x0072,
    0x0073,
    0x0074,
    0x0075,
    0x0076,
    0x0077,
    0x0078,
    0x0079,
    0x0090,
    0x0091,
    0x0024 | KBDNUMPAD | KBDSPECIAL,
    0x0026 | KBDNUMPAD | KBDSPECIAL,
    0x0021 | KBDNUMPAD | KBDSPECIAL,
    0x006d,
    0x0025 | KBDNUMPAD | KBDSPECIAL,
    0x000c | KBDNUMPAD | KBDSPECIAL,
    0x0027 | KBDNUMPAD | KBDSPECIAL,
    0x006b,
    0x0023 | KBDNUMPAD | KBDSPECIAL,
    0x0028 | KBDNUMPAD | KBDSPECIAL,
    0x0022 | KBDNUMPAD | KBDSPECIAL,
    0x002d | KBDNUMPAD | KBDSPECIAL,
    0x002e | KBDNUMPAD | KBDSPECIAL,
    0x002c,
    0x00ff,
    0x00e2,
    0x007a,
    0x007b,
    0x000c,
    0x00ee,
    0x00f1,
    0x00ea,
    0x00f9,
    0x00f5,
    0x00f3,
    0x00ff,
    0x00ff,
    0x00fb,
    0x002f,
    0x007c,
    0x007d,
    0x007e,
    0x007f,
    0x0080,
    0x0081,
    0x0082,
    0x0083,
    0x0084,
    0x0085,
    0x0086,
    0x00ed,
    0x00ff,
    0x00e9,
    0x00ff,
    0x00c1,
    0x00ff,
    0x00ff,
    0x0087,
    0x00ff,
    0x00ff,
    0x00ff,
    0x00ff,
    0x00eb,
    0x0009,
    0x00ff,
    0x00c2,
    0x00ff,
};

static VSC_VK extended0[] = {
    { 0x10, 0x00b1 | KBDEXT },
    { 0x19, 0x00b0 | KBDEXT },
    { 0x1c, 0x000d | KBDEXT },
    { 0x1d, 0x00a3 | KBDEXT },
    { 0x20, 0x00ad | KBDEXT },
    { 0x21, 0x00b7 | KBDEXT },
    { 0x22, 0x00b3 | KBDEXT },
    { 0x24, 0x00b2 | KBDEXT },
    { 0x2e, 0x00ae | KBDEXT },
    { 0x30, 0x00af | KBDEXT },
    { 0x32, 0x00ac | KBDEXT },
    { 0x35, 0x006f | KBDEXT },
    { 0x37, 0x002c | KBDEXT },
    { 0x38, 0x00a5 | KBDEXT },
    { 0x46, 0x0003 | KBDEXT },
    { 0x47, 0x0024 | KBDEXT },
    { 0x48, 0x0026 | KBDEXT },
    { 0x49, 0x0021 | KBDEXT },
    { 0x4b, 0x0025 | KBDEXT },
    { 0x4d, 0x0027 | KBDEXT },
    { 0x4f, 0x0023 | KBDEXT },
    { 0x50, 0x0028 | KBDEXT },
    { 0x51, 0x0022 | KBDEXT },
    { 0x52, 0x002d | KBDEXT },
    { 0x53, 0x002e | KBDEXT },
    { 0x5b, 0x005b | KBDEXT },
    { 0x5c, 0x005c | KBDEXT },
    { 0x5d, 0x005d | KBDEXT },
    { 0x5f, 0x005f | KBDEXT },
    { 0x65, 0x00aa | KBDEXT },
    { 0x66, 0x00ab | KBDEXT },
    { 0x67, 0x00a8 | KBDEXT },
    { 0x68, 0x00a9 | KBDEXT },
    { 0x69, 0x00a7 | KBDEXT },
    { 0x6a, 0x00a6 | KBDEXT },
    { 0x6b, 0x00b6 | KBDEXT },
    { 0x6c, 0x00b4 | KBDEXT },
    { 0x6d, 0x00b5 | KBDEXT },
    { 0, 0 }
};
static VSC_VK extended1[] = {
    { 0x1d, 0x0013 },
    { 0, 0 }
};

static VSC_LPWSTR key_names[] = {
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
    { 0x1a, L"[" },
    { 0x1b, L"]" },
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
    { 0x28, L"APOSTROPHE" },
    { 0x29, L"`" },
    { 0x2a, L"Shift" },
    { 0x2b, L"\\" },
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

static VSC_LPWSTR extended_key_names[] = {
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
    { 0x5b, L"Left Windows" },
    { 0x5c, L"Right Windows" },
    { 0x5d, L"Application" },
    { 0, NULL }
};

static VK_TO_BIT modifier_keys[] = {
    { VK_SHIFT, KBDSHIFT },
    { VK_CONTROL, KBDCTRL },
    { VK_MENU, KBDALT },
    { 0, 0 }
};

static MODIFIERS modifiers = {
    modifier_keys, 7, { 0, 1, 2, SHFT_INVALID, SHFT_INVALID, SHFT_INVALID, 3, 4 }
};

static VK_TO_WCHARS5 characters[] = {
    { 0x1b, 0, { 0x001b, 0x001b, 0x001b, WCH_NONE, WCH_NONE } },
    { 0x31, 0, { 0x0031, 0x0021, WCH_NONE, 0x00a0, WCH_NONE } },
    { 0x32, 0, { 0x0032, 0x0040, WCH_NONE, 0x00ab, WCH_NONE } },
    { 0x33, 0, { 0x0033, 0x0023, WCH_NONE, 0x00bb, WCH_NONE } },
    { 0x34, 0, { 0x0034, 0x0024, WCH_NONE, 0x20ac, 0x00a7 } },
    { 0x35, 0, { 0x0035, 0x0025, WCH_NONE, WCH_NONE, 0x00b0 } },
    { 0x36, 0, { 0x0036, 0x005e, WCH_NONE, 0x2019, WCH_NONE } },
    { 0x37, 0, { 0x0037, 0x0026, WCH_NONE, WCH_NONE, 0x00b1 } },
    { 0x38, 0, { 0x0038, 0x002a, WCH_NONE, WCH_NONE, 0x00d7 } },
    { 0x39, 0, { 0x0039, 0x0028, WCH_NONE, WCH_NONE, WCH_NONE } },
    { 0x30, 0, { 0x0030, 0x0029, WCH_NONE, WCH_NONE, WCH_NONE } },
    { 0xbd, 0, { 0x002d, 0x005f, WCH_NONE, 0x2013, 0x2014 } },
    { 0xbb, 0, { 0x003d, 0x002b, WCH_NONE, WCH_NONE, WCH_NONE } },
    { 0x08, 0, { 0x0008, 0x0008, 0x007f, WCH_NONE, WCH_NONE } },
    { 0x09, 0, { 0x0009, 0x0009, WCH_NONE, WCH_NONE, WCH_NONE } },
    { 0x51, CAPLOK, { 0x0071, 0x0051, 0x0011, WCH_NONE, WCH_NONE } },
    { 0x57, CAPLOK, { 0x0077, 0x0057, 0x0017, WCH_NONE, WCH_NONE } },
    { 0x45, CAPLOK | CAPLOKALTGR, { 0x0065, 0x0045, 0x0005, 0x0113, 0x0112 } },
    { 0x52, CAPLOK | CAPLOKALTGR, { 0x0072, 0x0052, 0x0012, 0x0157, 0x0156 } },
    { 0x54, CAPLOK, { 0x0074, 0x0054, 0x0014, WCH_NONE, WCH_NONE } },
    { 0x59, CAPLOK, { 0x0079, 0x0059, 0x0019, WCH_NONE, WCH_NONE } },
    { 0x55, CAPLOK | CAPLOKALTGR, { 0x0075, 0x0055, 0x0015, 0x016b, 0x016a } },
    { 0x49, CAPLOK | CAPLOKALTGR, { 0x0069, 0x0049, 0x0009, 0x012b, 0x012a } },
    { 0x4f, CAPLOK | CAPLOKALTGR, { 0x006f, 0x004f, 0x000f, 0x014d, 0x014c } },
    { 0x50, CAPLOK, { 0x0070, 0x0050, 0x0010, WCH_NONE, WCH_NONE } },
    { 0xdb, 0, { 0x005b, 0x007b, 0x001b, WCH_NONE, WCH_NONE } },
    { 0xdd, 0, { 0x005d, 0x007d, 0x001d, WCH_NONE, WCH_NONE } },
    { 0x0d, 0, { 0x000d, 0x000d, 0x000a, WCH_NONE, WCH_NONE } },
    { 0x41, CAPLOK | CAPLOKALTGR, { 0x0061, 0x0041, 0x0001, 0x0101, 0x0100 } },
    { 0x53, CAPLOK | CAPLOKALTGR, { 0x0073, 0x0053, 0x0013, 0x0161, 0x0160 } },
    { 0x44, CAPLOK, { 0x0064, 0x0044, 0x0004, WCH_NONE, WCH_NONE } },
    { 0x46, CAPLOK, { 0x0066, 0x0046, 0x0006, WCH_NONE, WCH_NONE } },
    { 0x47, CAPLOK | CAPLOKALTGR, { 0x0067, 0x0047, 0x0007, 0x0123, 0x0122 } },
    { 0x48, CAPLOK, { 0x0068, 0x0048, 0x0008, WCH_NONE, WCH_NONE } },
    { 0x4a, CAPLOK, { 0x006a, 0x004a, 0x000a, WCH_NONE, WCH_NONE } },
    { 0x4b, CAPLOK | CAPLOKALTGR, { 0x006b, 0x004b, 0x000b, 0x0137, 0x0136 } },
    { 0x4c, CAPLOK | CAPLOKALTGR, { 0x006c, 0x004c, 0x000c, 0x013c, 0x013b } },
    { 0xba, 0, { 0x003b, 0x003a, WCH_NONE, WCH_NONE, WCH_NONE } },
    { 0xde, 0, { WCH_DEAD, WCH_DEAD, WCH_NONE, WCH_DEAD, WCH_DEAD } },
    { 0xff, 0, { 0x0027, 0x0022, WCH_NONE, 0x00b4, 0x00a8 } },
    { 0xc0, 0, { 0x0060, 0x007e, WCH_NONE, 0x00ad, WCH_NONE } },
    { 0xdc, 0, { 0x005c, 0x007c, 0x001c, WCH_NONE, WCH_NONE } },
    { 0x5a, CAPLOK | CAPLOKALTGR, { 0x007a, 0x005a, 0x001a, 0x017e, 0x017d } },
    { 0x58, CAPLOK, { 0x0078, 0x0058, 0x0018, WCH_NONE, WCH_NONE } },
    { 0x43, CAPLOK | CAPLOKALTGR, { 0x0063, 0x0043, 0x0003, 0x010d, 0x010c } },
    { 0x56, CAPLOK, { 0x0076, 0x0056, 0x0016, WCH_NONE, WCH_NONE } },
    { 0x42, CAPLOK, { 0x0062, 0x0042, 0x0002, WCH_NONE, WCH_NONE } },
    { 0x4e, CAPLOK | CAPLOKALTGR, { 0x006e, 0x004e, 0x000e, 0x0146, 0x0145 } },
    { 0x4d, CAPLOK, { 0x006d, 0x004d, 0x000d, WCH_NONE, WCH_NONE } },
    { 0xbc, 0, { 0x002c, 0x003c, WCH_NONE, WCH_NONE, WCH_NONE } },
    { 0xbe, 0, { 0x002e, 0x003e, WCH_NONE, WCH_NONE, WCH_NONE } },
    { 0xbf, 0, { 0x002f, 0x003f, WCH_NONE, WCH_NONE, WCH_NONE } },
    { 0x20, 0, { 0x0020, 0x0020, 0x0020, WCH_NONE, WCH_NONE } },
    { VK_OEM_102, 0, { 0x005c, 0x007c, 0x001c, WCH_NONE, WCH_NONE } },
    { 0x60, 0, { 0x0030, WCH_NONE, WCH_NONE, WCH_NONE, WCH_NONE } },
    { 0x61, 0, { 0x0031, WCH_NONE, WCH_NONE, WCH_NONE, WCH_NONE } },
    { 0x62, 0, { 0x0032, WCH_NONE, WCH_NONE, WCH_NONE, WCH_NONE } },
    { 0x63, 0, { 0x0033, WCH_NONE, WCH_NONE, WCH_NONE, WCH_NONE } },
    { 0x64, 0, { 0x0034, WCH_NONE, WCH_NONE, WCH_NONE, WCH_NONE } },
    { 0x65, 0, { 0x0035, WCH_NONE, WCH_NONE, WCH_NONE, WCH_NONE } },
    { 0x66, 0, { 0x0036, WCH_NONE, WCH_NONE, WCH_NONE, WCH_NONE } },
    { 0x67, 0, { 0x0037, WCH_NONE, WCH_NONE, WCH_NONE, WCH_NONE } },
    { 0x68, 0, { 0x0038, WCH_NONE, WCH_NONE, WCH_NONE, WCH_NONE } },
    { 0x69, 0, { 0x0039, WCH_NONE, WCH_NONE, WCH_NONE, WCH_NONE } },
    { VK_DECIMAL, 0, { 0x002c, 0x002c, WCH_NONE, 0x002e, 0x002e } },
    { 0x6a, 0, { 0x002a, 0x002a, WCH_NONE, WCH_NONE, WCH_NONE } },
    { 0x6b, 0, { 0x002b, 0x002b, WCH_NONE, WCH_NONE, WCH_NONE } },
    { 0x6d, 0, { 0x002d, 0x002d, WCH_NONE, WCH_NONE, WCH_NONE } },
    { 0x6f, 0, { 0x002f, 0x002f, WCH_NONE, WCH_NONE, WCH_NONE } },
    { 0, 0, { 0 } }
};

static VK_TO_WCHAR_TABLE character_tables[] = {
    { (PVK_TO_WCHARS1)characters, 5, sizeof(characters[0]) },
    { NULL, 0, 0 }
};

static DEADKEY dead_keys[] = {
    { MAKELONG(0x0065, 0x0027), 0x0113, 0 },
    { MAKELONG(0x0045, 0x0027), 0x0112, 0 },
    { MAKELONG(0x0072, 0x0027), 0x0157, 0 },
    { MAKELONG(0x0052, 0x0027), 0x0156, 0 },
    { MAKELONG(0x0075, 0x0027), 0x016b, 0 },
    { MAKELONG(0x0055, 0x0027), 0x016a, 0 },
    { MAKELONG(0x0069, 0x0027), 0x012b, 0 },
    { MAKELONG(0x0049, 0x0027), 0x012a, 0 },
    { MAKELONG(0x006f, 0x0027), 0x014d, 0 },
    { MAKELONG(0x004f, 0x0027), 0x014c, 0 },
    { MAKELONG(0x0061, 0x0027), 0x0101, 0 },
    { MAKELONG(0x0041, 0x0027), 0x0100, 0 },
    { MAKELONG(0x0073, 0x0027), 0x0161, 0 },
    { MAKELONG(0x0053, 0x0027), 0x0160, 0 },
    { MAKELONG(0x0067, 0x0027), 0x0123, 0 },
    { MAKELONG(0x0047, 0x0027), 0x0122, 0 },
    { MAKELONG(0x006b, 0x0027), 0x0137, 0 },
    { MAKELONG(0x004b, 0x0027), 0x0136, 0 },
    { MAKELONG(0x006c, 0x0027), 0x013c, 0 },
    { MAKELONG(0x004c, 0x0027), 0x013b, 0 },
    { MAKELONG(0x007a, 0x0027), 0x017e, 0 },
    { MAKELONG(0x005a, 0x0027), 0x017d, 0 },
    { MAKELONG(0x0063, 0x0027), 0x010d, 0 },
    { MAKELONG(0x0043, 0x0027), 0x010c, 0 },
    { MAKELONG(0x006e, 0x0027), 0x0146, 0 },
    { MAKELONG(0x004e, 0x0027), 0x0145, 0 },
    { MAKELONG(0x0020, 0x0027), 0x0027, 0 },
    { MAKELONG(0x002d, 0x0027), 0x2013, 0 },
    { MAKELONG(0x0065, 0x0022), 0x0112, 0 },
    { MAKELONG(0x0045, 0x0022), 0x0112, 0 },
    { MAKELONG(0x0072, 0x0022), 0x0156, 0 },
    { MAKELONG(0x0052, 0x0022), 0x0156, 0 },
    { MAKELONG(0x0075, 0x0022), 0x016a, 0 },
    { MAKELONG(0x0055, 0x0022), 0x016a, 0 },
    { MAKELONG(0x0069, 0x0022), 0x012a, 0 },
    { MAKELONG(0x0049, 0x0022), 0x012a, 0 },
    { MAKELONG(0x006f, 0x0022), 0x014c, 0 },
    { MAKELONG(0x004f, 0x0022), 0x014c, 0 },
    { MAKELONG(0x0061, 0x0022), 0x0100, 0 },
    { MAKELONG(0x0041, 0x0022), 0x0100, 0 },
    { MAKELONG(0x0073, 0x0022), 0x0160, 0 },
    { MAKELONG(0x0053, 0x0022), 0x0160, 0 },
    { MAKELONG(0x0067, 0x0022), 0x0122, 0 },
    { MAKELONG(0x0047, 0x0022), 0x0122, 0 },
    { MAKELONG(0x006b, 0x0022), 0x0136, 0 },
    { MAKELONG(0x004b, 0x0022), 0x0136, 0 },
    { MAKELONG(0x006c, 0x0022), 0x013b, 0 },
    { MAKELONG(0x004c, 0x0022), 0x013b, 0 },
    { MAKELONG(0x007a, 0x0022), 0x017d, 0 },
    { MAKELONG(0x005a, 0x0022), 0x017d, 0 },
    { MAKELONG(0x0063, 0x0022), 0x010c, 0 },
    { MAKELONG(0x0043, 0x0022), 0x010c, 0 },
    { MAKELONG(0x006e, 0x0022), 0x0145, 0 },
    { MAKELONG(0x004e, 0x0022), 0x0145, 0 },
    { MAKELONG(0x0020, 0x0022), 0x0022, 0 },
    { MAKELONG(0x002d, 0x0022), 0x2014, 0 },
    { MAKELONG(0x0065, 0x00b4), 0x0113, 0 },
    { MAKELONG(0x0045, 0x00b4), 0x0112, 0 },
    { MAKELONG(0x0072, 0x00b4), 0x0157, 0 },
    { MAKELONG(0x0052, 0x00b4), 0x0156, 0 },
    { MAKELONG(0x0075, 0x00b4), 0x016b, 0 },
    { MAKELONG(0x0055, 0x00b4), 0x016a, 0 },
    { MAKELONG(0x0069, 0x00b4), 0x012b, 0 },
    { MAKELONG(0x0049, 0x00b4), 0x012a, 0 },
    { MAKELONG(0x006f, 0x00b4), 0x014d, 0 },
    { MAKELONG(0x004f, 0x00b4), 0x014c, 0 },
    { MAKELONG(0x0061, 0x00b4), 0x0101, 0 },
    { MAKELONG(0x0041, 0x00b4), 0x0100, 0 },
    { MAKELONG(0x0073, 0x00b4), 0x0161, 0 },
    { MAKELONG(0x0053, 0x00b4), 0x0160, 0 },
    { MAKELONG(0x0067, 0x00b4), 0x0123, 0 },
    { MAKELONG(0x0047, 0x00b4), 0x0122, 0 },
    { MAKELONG(0x006b, 0x00b4), 0x0137, 0 },
    { MAKELONG(0x004b, 0x00b4), 0x0136, 0 },
    { MAKELONG(0x006c, 0x00b4), 0x013c, 0 },
    { MAKELONG(0x004c, 0x00b4), 0x013b, 0 },
    { MAKELONG(0x007a, 0x00b4), 0x017e, 0 },
    { MAKELONG(0x005a, 0x00b4), 0x017d, 0 },
    { MAKELONG(0x0063, 0x00b4), 0x010d, 0 },
    { MAKELONG(0x0043, 0x00b4), 0x010c, 0 },
    { MAKELONG(0x006e, 0x00b4), 0x0146, 0 },
    { MAKELONG(0x004e, 0x00b4), 0x0145, 0 },
    { MAKELONG(0x0020, 0x00b4), 0x00b4, 0 },
    { MAKELONG(0x002d, 0x00b4), 0x2013, 0 },
    { MAKELONG(0x0065, 0x00a8), 0x0112, 0 },
    { MAKELONG(0x0045, 0x00a8), 0x0112, 0 },
    { MAKELONG(0x0072, 0x00a8), 0x0156, 0 },
    { MAKELONG(0x0052, 0x00a8), 0x0156, 0 },
    { MAKELONG(0x0075, 0x00a8), 0x016a, 0 },
    { MAKELONG(0x0055, 0x00a8), 0x016a, 0 },
    { MAKELONG(0x0069, 0x00a8), 0x012a, 0 },
    { MAKELONG(0x0049, 0x00a8), 0x012a, 0 },
    { MAKELONG(0x006f, 0x00a8), 0x014c, 0 },
    { MAKELONG(0x004f, 0x00a8), 0x014c, 0 },
    { MAKELONG(0x0061, 0x00a8), 0x0100, 0 },
    { MAKELONG(0x0041, 0x00a8), 0x0100, 0 },
    { MAKELONG(0x0073, 0x00a8), 0x0160, 0 },
    { MAKELONG(0x0053, 0x00a8), 0x0160, 0 },
    { MAKELONG(0x0067, 0x00a8), 0x0122, 0 },
    { MAKELONG(0x0047, 0x00a8), 0x0122, 0 },
    { MAKELONG(0x006b, 0x00a8), 0x0136, 0 },
    { MAKELONG(0x004b, 0x00a8), 0x0136, 0 },
    { MAKELONG(0x006c, 0x00a8), 0x013b, 0 },
    { MAKELONG(0x004c, 0x00a8), 0x013b, 0 },
    { MAKELONG(0x007a, 0x00a8), 0x017d, 0 },
    { MAKELONG(0x005a, 0x00a8), 0x017d, 0 },
    { MAKELONG(0x0063, 0x00a8), 0x010c, 0 },
    { MAKELONG(0x0043, 0x00a8), 0x010c, 0 },
    { MAKELONG(0x006e, 0x00a8), 0x0145, 0 },
    { MAKELONG(0x004e, 0x00a8), 0x0145, 0 },
    { MAKELONG(0x0020, 0x00a8), 0x00a8, 0 },
    { MAKELONG(0x002d, 0x00a8), 0x2014, 0 },
    { 0, 0, 0 }
};

static KBDTABLES layout = {
    &modifiers, character_tables, dead_keys,
    key_names, extended_key_names, NULL, scan_to_vk, RTL_NUMBER_OF(scan_to_vk),
    extended0, extended1, MAKELONG(KLLF_ALTGR, 1),
    0, 0, NULL, 0, 0
};

PKBDTABLES WINAPI KbdLayerDescriptor(VOID)
{
    return &layout;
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
  VK_CLEAR,     VK_EMPTY,     VK_EMPTY,     VK_EMPTY,     VK_EMPTY, /* EREOF */
  VK_EMPTY,     VK_EMPTY,     VK_EMPTY,     VK_EMPTY,     VK_EMPTY, /* ZOOM */
  VK_HELP,
  /* - 64 - */
  /* Even more F-Keys (for example, NCR keyboards from the early 90's) */
  VK_F13, VK_F14, VK_F15, VK_F16, VK_F17, VK_F18, VK_F19, VK_F20,
  VK_F21, VK_F22, VK_F23,
  /* - 6f - */
  /* Not sure who uses these codes */
  VK_EMPTY, VK_EMPTY, VK_EMPTY,
  /* - 72 - */
  VK_EMPTY, VK_EMPTY, VK_EMPTY, VK_EMPTY,
  /* - 76 - */
  /* One more f-key */
  VK_F24,
  /* - 77 - */
  VK_EMPTY, VK_EMPTY, VK_EMPTY, VK_EMPTY,
  VK_EMPTY, VK_EMPTY, VK_EMPTY, VK_EMPTY, /* PA1 */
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

ROSDATA MODIFIERS modifier_bits = {
  modifier_keys,
  3,
  { 0, 1, 2, 3 } /* Modifier bit order, NONE, SHIFT, CTRL, ALT */
};

ROSDATA VK_TO_WCHARS2 key_to_chars_2mod[] = {
  /* Normal vs Shifted */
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
  { VK_OEM_PLUS    ,0, {'=', '+'} },
  { VK_OEM_1       ,0, {';', ':'} },
  { VK_OEM_7       ,0, {'\'','\"'} },
  { VK_OEM_3       ,0, {'`', '~'} },
  { VK_OEM_COMMA   ,0, {',', '<'} },
  { VK_OEM_PERIOD  ,0, {'.', '>'} },
  { VK_OEM_2       ,0, {'/', '?'} },
  /* Keys that do not have shift states */
  { VK_TAB     ,0, {'\t','\t'} },
  { VK_ADD     ,0, {'+', '+'} },
  { VK_SUBTRACT,0, {'-', '-'} },
  { VK_MULTIPLY,0, {'*', '*'} },
  { VK_DIVIDE  ,0, {'/', '/'} },
  { VK_ESCAPE  ,0, {0x1b,0x1b} },
  { VK_SPACE   ,0, {' ', ' '} },
  { 0, 0 }
};

ROSDATA VK_TO_WCHARS3 key_to_chars_3mod[] = {
  /* Normal, Shifted, Ctrl */
  /* Legacy (telnet-style) ascii escapes */
  { VK_OEM_4, 0, {'[', '{', 0x1b /* ESC */} },
  { VK_OEM_6, 0, {']', '}', 0x1d /* GS */} },
  { VK_OEM_5, 0, {'\\','|', 0x1c /* FS */} },
  { VK_OEM_102,0,{'\\','|', 0x1c /* FS */} },
  { VK_RETURN,0, {'\r', '\r', '\n'} },
  { 0,0 }
};

ROSDATA VK_TO_WCHARS4 key_to_chars_4mod[] = {
  /* Normal, Shifted, Ctrl, C-S-x */

  /* The alphabet */
  { 'A',         CAPLOK,   {'a', 'A', 0x101, 0x100} },
  { 'B',         CAPLOK,   {'b', 'B', 0x02,   0x02} },
  { 'C',         CAPLOK,   {'c', 'C', 0x10d, 0x10c} },
  { 'D',         CAPLOK,   {'d', 'D', 0x04,   0x04} },
  { 'E',         CAPLOK,   {'e', 'E', 0x113, 0x112} },
  { 'F',         CAPLOK,   {'f', 'F', 0x06,   0x06} },
  { 'G',         CAPLOK,   {'g', 'G', 0x123, 0x122} },
  { 'H',         CAPLOK,   {'h', 'H', 0x08,   0x08} },
  { 'I',         CAPLOK,   {'i', 'I', 0x12b, 0x12a} },
  { 'J',         CAPLOK,   {'j', 'J', 0x0a,   0x0a} },
  { 'K',         CAPLOK,   {'k', 'K', 0x137, 0x136} },
  { 'L',         CAPLOK,   {'l', 'L', 0x13c, 0x13b} },
  { 'M',         CAPLOK,   {'m', 'M', 0x0d,   0x0d} },
  { 'N',         CAPLOK,   {'n', 'N', 0x146, 0x145} },
  { 'O',         CAPLOK,   {'o', 'O', 0x0f,   0x0f} },
  { 'P',         CAPLOK,   {'p', 'P', 0x10,   0x10} },
  { 'Q',         CAPLOK,   {'q', 'Q', 0x11,   0x11} },
  { 'R',         CAPLOK,   {'r', 'R', 0x12,   0x12} },
  { 'S',         CAPLOK,   {'s', 'S', 0x161, 0x160} },
  { 'T',         CAPLOK,   {'t', 'T', 0x14,   0x14} },
  { 'U',         CAPLOK,   {'u', 'U', 0x16b, 0x16a} },
  { 'V',         CAPLOK,   {'v', 'V', 0x16,   0x16} },
  { 'W',         CAPLOK,   {'w', 'W', 0x17,   0x17} },
  { 'X',         CAPLOK,   {'x', 'X', 0x18,   0x18} },
  { 'Y',         CAPLOK,   {'y', 'Y', 0x19,   0x19} },
  { 'Z',         CAPLOK,   {'z', 'Z', 0x17e, 0x17d} },

  /* Legacy Ascii generators */
  { '2', 0, {'2', '@', WCH_NONE, 0} },
  { '6', 0, {'6', '^', WCH_NONE, 0x1e /* RS */} },
  { VK_OEM_MINUS, 0, {'-', '_', WCH_NONE, 0x1f /* US */} },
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
  { VK_DECIMAL, 0, {'.'} },
  { VK_BACK,    0, {'\010'} },
  { 0,0 }
};

#define vk_master(n,x) { (PVK_TO_WCHARS1)x, n, sizeof(x[0]) }

ROSDATA VK_TO_WCHAR_TABLE vk_to_wchar_master_table[] = {
  vk_master(1,keypad_numbers),
  vk_master(2,key_to_chars_2mod),
  vk_master(3,key_to_chars_3mod),
  vk_master(4,key_to_chars_4mod),
  { 0,0,0 }
};

ROSDATA VSC_LPWSTR key_names[] = {
  { 0x00, L"" },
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
  { 0x4b, L"Left" },
  { 0x4c, L"Center" },
  { 0x4d, L"Right" },
  { 0x4f, L"End" },
  { 0x50, L"Down" },
  { 0x51, L"Page Down" },
  { 0x52, L"Insert" },
  { 0x53, L"Delete" },
  { 0x54, L"<LiberNT>" },
  { 0x55, L"Help" },
  { 0x56, L"Left Windows" },
  { 0x5b, L"Right Windows" },
  { 0, NULL },
};

/* Finally, the master table */
ROSDATA KBDTABLES keyboard_layout_table = {
  /* modifier assignments */
  &modifier_bits,

  /* character from vk tables */
  vk_to_wchar_master_table,

  /* diacritical marks -- currently implemented by wine code */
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

  /* Ligatures -- Latvian doesn't have any */
  0,
  0,
  NULL
};

PKBDTABLES WINAPI KbdLayerDescriptor(VOID) {
  return &keyboard_layout_table;
}

#endif
