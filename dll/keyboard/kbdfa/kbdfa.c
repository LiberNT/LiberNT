/*
 * PROJECT:     LiberNT Keyboard Layouts
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Persian keyboard layout
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define WIN32_NO_STATUS
#include <stdarg.h>
#include <windef.h>
#include <winuser.h>
#include <ndk/kbd.h>

#if defined(_MSC_VER) && defined(_M_IA64)
#define LAYOUT static __declspec(allocate(".data"))
#elif defined(_MSC_VER)
#pragma data_seg(".data")
#define LAYOUT static
#else
#define LAYOUT static __attribute__((section(".data")))
#endif

/* win32k reads the tables straight from .data, and a virtual key of 0xff means that the scan code has none. */
#define NONE    0xff
#define PAD(vk) ((vk) | KBDNUMPAD | KBDSPECIAL)

/* Persian letters, by their Unicode names */
enum
{
    COMMA = 0x060c, SEMICOLON = 0x061b, QUESTION = 0x061f, HAMZA = 0x0621, ALEF_MADDA = 0x0622, ALEF_HAMZA = 0x0623,
    WAW_HAMZA = 0x0624, ALEF_HAMZA_BELOW = 0x0625, YEH_HAMZA = 0x0626, ALEF = 0x0627, BEH = 0x0628, TEH_MARBUTA = 0x0629,
    TEH = 0x062a, THEH = 0x062b, JEEM = 0x062c, HAH = 0x062d, KHAH = 0x062e, DAL = 0x062f, THAL = 0x0630, REH = 0x0631,
    ZAIN = 0x0632, SEEN = 0x0633, SHEEN = 0x0634, SAD = 0x0635, DAD = 0x0636, TAH = 0x0637, ZAH = 0x0638, AIN = 0x0639,
    GHAIN = 0x063a, TATWEEL = 0x0640, FEH = 0x0641, QAF = 0x0642, LAM = 0x0644, MEEM = 0x0645, NOON = 0x0646, HEH = 0x0647,
    WAW = 0x0648, YEH = 0x064a, FATHATAN = 0x064b, DAMMATAN = 0x064c, KASRATAN = 0x064d, FATHA = 0x064e, DAMMA = 0x064f,
    KASRA = 0x0650, SHADDA = 0x0651, PEH = 0x067e, TCHEH = 0x0686, JEH = 0x0698, KEHEH = 0x06a9, GAF = 0x06af,
    HEH_YEH = 0x06c0, HEH_GOAL = 0x06c1, FARSI_YEH = 0x06cc,
    ZWNJ = 0x200c, ZWJ = 0x200d, LRM = 0x200e, RLM = 0x200f, DIVISION = 0x00f7, TIMES = 0x00d7, LAQUO = 0x00ab, RAQUO = 0x00bb
};

LAYOUT USHORT FaVirtualKey[] =
{
    [0x00] = NONE, VK_ESCAPE, '1', '2', '3', '4', '5', '6',
    [0x08] = '7', '8', '9', '0', VK_OEM_MINUS, VK_OEM_PLUS, VK_BACK, VK_TAB,
    [0x10] = 'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I',
    [0x18] = 'O', 'P', VK_OEM_4, VK_OEM_6, VK_RETURN, VK_LCONTROL, 'A', 'S',
    [0x20] = 'D', 'F', 'G', 'H', 'J', 'K', 'L', VK_OEM_1,
    [0x28] = VK_OEM_7, VK_OEM_3, VK_LSHIFT, VK_OEM_5, 'Z', 'X', 'C', 'V',
    [0x30] = 'B', 'N', 'M', VK_OEM_COMMA, VK_OEM_PERIOD, VK_OEM_2, VK_RSHIFT | KBDEXT, VK_MULTIPLY | KBDMULTIVK,
    [0x38] = VK_LMENU, VK_SPACE, VK_CAPITAL, VK_F1, VK_F2, VK_F3, VK_F4, VK_F5,
    [0x40] = VK_F6, VK_F7, VK_F8, VK_F9, VK_F10, VK_NUMLOCK | KBDEXT | KBDMULTIVK, VK_SCROLL | KBDMULTIVK, PAD(VK_HOME),
    [0x48] = PAD(VK_UP), PAD(VK_PRIOR), VK_SUBTRACT, PAD(VK_LEFT), PAD(VK_CLEAR), PAD(VK_RIGHT), VK_ADD, PAD(VK_END),
    [0x50] = PAD(VK_DOWN), PAD(VK_NEXT), PAD(VK_INSERT), PAD(VK_DELETE), VK_SNAPSHOT, NONE, VK_OEM_102, VK_F11,
    [0x58] = VK_F12, VK_CLEAR, VK_OEM_WSCTRL, VK_OEM_FINISH, VK_OEM_JUMP, VK_EREOF, VK_OEM_BACKTAB, VK_OEM_AUTO,
    [0x60] = NONE, VK_ZOOM, VK_HELP, VK_F13, VK_F14, VK_F15, VK_F16, VK_F17,
    [0x68] = VK_F18, VK_F19, VK_F20, VK_F21, VK_F22, VK_F23, VK_OEM_PA3, NONE,
    [0x70] = VK_OEM_RESET, NONE, 0xc1, NONE, NONE, VK_F24, NONE, NONE,
    [0x78] = NONE, NONE, VK_OEM_PA1, VK_TAB, 0xc2, NONE, NONE,
};

/* Scan codes behind an E0 prefix */
#define E0(code, vk) { code, (vk) | KBDEXT }
LAYOUT VSC_VK FaPrefixE0[] =
{
    /* Media and browser keys */
    E0(0x10, VK_MEDIA_PREV_TRACK), E0(0x19, VK_MEDIA_NEXT_TRACK), E0(0x1d, VK_RCONTROL), E0(0x20, VK_VOLUME_MUTE),
    E0(0x21, VK_LAUNCH_APP2), E0(0x22, VK_MEDIA_PLAY_PAUSE), E0(0x24, VK_MEDIA_STOP), E0(0x2e, VK_VOLUME_DOWN),
    E0(0x30, VK_VOLUME_UP), E0(0x32, VK_BROWSER_HOME), E0(0x35, VK_DIVIDE), E0(0x37, VK_SNAPSHOT), E0(0x38, VK_RMENU),
    /* Navigation block */
    E0(0x47, VK_HOME), E0(0x48, VK_UP), E0(0x49, VK_PRIOR), E0(0x4b, VK_LEFT), E0(0x4d, VK_RIGHT), E0(0x4f, VK_END),
    E0(0x50, VK_DOWN), E0(0x51, VK_NEXT), E0(0x52, VK_INSERT), E0(0x53, VK_DELETE),
    /* System keys, and the rest of the media keys */
    E0(0x5b, VK_LWIN), E0(0x5c, VK_RWIN), E0(0x5d, VK_APPS), E0(0x5f, VK_SLEEP), E0(0x65, VK_BROWSER_SEARCH),
    E0(0x66, VK_BROWSER_FAVORITES), E0(0x67, VK_BROWSER_REFRESH), E0(0x68, VK_BROWSER_STOP), E0(0x69, VK_BROWSER_FORWARD),
    E0(0x6a, VK_BROWSER_BACK), E0(0x6b, VK_LAUNCH_APP1), E0(0x6c, VK_LAUNCH_MAIL), E0(0x6d, VK_LAUNCH_MEDIA_SELECT),
    E0(0x1c, VK_RETURN), E0(0x46, VK_CANCEL),
    { 0 }
};

LAYOUT VSC_VK FaPrefixE1[] = { { 0x1d, VK_PAUSE }, { 0 } };

/* Columns of the character tables: plain, Shift, Ctrl, Shift+Ctrl */
LAYOUT VK_TO_BIT FaShiftKeys[] = { { VK_SHIFT, KBDSHIFT }, { VK_CONTROL, KBDCTRL }, { VK_MENU, KBDALT }, { 0 } };
LAYOUT MODIFIERS FaColumns = { FaShiftKeys, 3, { 0, 1, 2, 3 } };

LAYOUT VK_TO_WCHARS2 FaPlainShift[] =
{
    { VK_OEM_3, 0, { DIVISION, TIMES } },
    { '5', 0, { '5', '%' } }, { '7', 0, { '7', '&' } }, { '8', 0, { '8', '*' } }, { '9', 0, { '9', ')' } },
    { VK_OEM_PLUS, 0, { '=', '+' } },

    { 'Q', 0, { DAD, FATHATAN } }, { 'W', 0, { SAD, DAMMATAN } }, { 'E', 0, { THEH, KASRATAN } }, { 'R', 0, { QAF, WCH_LGTR } },
    { 'T', 0, { FEH, COMMA } }, { 'Y', 0, { GHAIN, SEMICOLON } }, { 'U', 0, { AIN, ',' } }, { 'I', 0, { HEH, ']' } },
    { 'O', 0, { KHAH, '[' } }, { 'P', 0, { HAH, '\\' } },

    { 'A', 0, { SHEEN, FATHA } }, { 'S', 0, { SEEN, DAMMA } }, { 'D', 0, { FARSI_YEH, KASRA } }, { 'F', 0, { BEH, SHADDA } },
    { 'G', 0, { LAM, HEH_YEH } }, { 'H', 0, { ALEF, ALEF_MADDA } }, { 'J', 0, { TEH, TATWEEL } }, { 'K', 0, { NOON, LAQUO } },
    { 'L', 0, { MEEM, RAQUO } }, { VK_OEM_1, 0, { KEHEH, ':' } }, { VK_OEM_7, 0, { GAF, '"' } },

    { 'Z', 0, { ZAH, TEH_MARBUTA } }, { 'X', 0, { TAH, YEH } }, { 'C', 0, { ZAIN, JEH } }, { 'V', 0, { REH, WAW_HAMZA } },
    { 'B', 0, { THAL, ALEF_HAMZA_BELOW } }, { 'N', 0, { DAL, ALEF_HAMZA } }, { 'M', 0, { YEH_HAMZA, HAMZA } },
    { VK_OEM_COMMA, 0, { WAW, '<' } }, { VK_OEM_PERIOD, 0, { '.', '>' } }, { VK_OEM_2, 0, { '/', QUESTION } },
    { VK_OEM_102, 0, { PEH, '|' } },

    { VK_DECIMAL, 0, { '.', '.' } }, { VK_TAB, 0, { '\t', '\t' } }, { VK_ADD, 0, { '+', '+' } },
    { VK_DIVIDE, 0, { '/', '/' } }, { VK_MULTIPLY, 0, { '*', '*' } }, { VK_SUBTRACT, 0, { '-', '-' } },
    { 0 }
};

LAYOUT VK_TO_WCHARS3 FaPlainShiftCtrl[] =
{
    { '0', 0, { '0', '(', HEH_GOAL } },
    { VK_OEM_4, 0, { JEEM, '}', 0x1b } }, { VK_OEM_6, 0, { TCHEH, '{', 0x1d } }, { VK_OEM_5, 0, { PEH, '|', 0x1c } },
    { VK_BACK, 0, { 0x08, 0x08, 0x7f } }, { VK_ESCAPE, 0, { 0x1b, 0x1b, 0x1b } }, { VK_RETURN, 0, { '\r', '\r', '\n' } },
    { VK_SPACE, 0, { ' ', ' ', ' ' } }, { VK_CANCEL, 0, { 0x03, 0x03, 0x03 } },
    { 0 }
};

LAYOUT VK_TO_WCHARS4 FaAllColumns[] =
{
    { '1', 0, { '1', '!', WCH_NONE, ZWJ } }, { '2', 0, { '2', '@', WCH_NONE, ZWNJ } },
    { '3', 0, { '3', '#', WCH_NONE, LRM } }, { '4', 0, { '4', '$', WCH_NONE, RLM } },
    { '6', 0, { '6', '^', WCH_NONE, 0x1e } }, { VK_OEM_MINUS, 0, { '-', '_', WCH_NONE, 0x1f } },
    { 0 }
};

LAYOUT VK_TO_WCHARS1 FaNumericPad[] =
{
    { VK_NUMPAD0, 0, { '0' } }, { VK_NUMPAD1, 0, { '1' } }, { VK_NUMPAD2, 0, { '2' } }, { VK_NUMPAD3, 0, { '3' } },
    { VK_NUMPAD4, 0, { '4' } }, { VK_NUMPAD5, 0, { '5' } }, { VK_NUMPAD6, 0, { '6' } }, { VK_NUMPAD7, 0, { '7' } },
    { VK_NUMPAD8, 0, { '8' } }, { VK_NUMPAD9, 0, { '9' } },
    { 0 }
};

/* The pad comes last, so that a character finds its key in the main block first. */
LAYOUT VK_TO_WCHAR_TABLE FaCharacters[] =
{
    { (PVK_TO_WCHARS1)FaPlainShiftCtrl, 3, sizeof(FaPlainShiftCtrl[0]) },
    { (PVK_TO_WCHARS1)FaAllColumns, 4, sizeof(FaAllColumns[0]) },
    { (PVK_TO_WCHARS1)FaPlainShift, 2, sizeof(FaPlainShift[0]) },
    { FaNumericPad, 1, sizeof(FaNumericPad[0]) },
    { NULL }
};

LAYOUT VSC_LPWSTR FaKeyNames[] =
{
    { 0x01, L"Esc" }, { 0x0e, L"Backspace" }, { 0x0f, L"Tab" }, { 0x1c, L"Enter" }, { 0x1d, L"Ctrl" }, { 0x2a, L"Shift" },
    { 0x36, L"Right Shift" }, { 0x37, L"Num *" }, { 0x38, L"Alt" }, { 0x39, L"Space" }, { 0x3a, L"CAPLOK Lock" },
    { 0x3b, L"F1" }, { 0x3c, L"F2" }, { 0x3d, L"F3" }, { 0x3e, L"F4" }, { 0x3f, L"F5" },
    { 0x40, L"F6" }, { 0x41, L"F7" }, { 0x42, L"F8" }, { 0x43, L"F9" }, { 0x44, L"F10" },
    { 0x45, L"Pause" }, { 0x46, L"Scroll Lock" },
    { 0x47, L"Num 7" }, { 0x48, L"Num 8" }, { 0x49, L"Num 9" }, { 0x4a, L"Num -" },
    { 0x4b, L"Num 4" }, { 0x4c, L"Num 5" }, { 0x4d, L"Num 6" }, { 0x4e, L"Num +" },
    { 0x4f, L"Num 1" }, { 0x50, L"Num 2" }, { 0x51, L"Num 3" }, { 0x52, L"Num 0" }, { 0x53, L"Num Del" },
    { 0x54, L"Sys Req" }, { 0x57, L"F11" }, { 0x58, L"F12" },
    { 0x7c, L"F13" }, { 0x7d, L"F14" }, { 0x7e, L"F15" }, { 0x7f, L"F16" }, { 0x80, L"F17" }, { 0x81, L"F18" },
    { 0x82, L"F19" }, { 0x83, L"F20" }, { 0x84, L"F21" }, { 0x85, L"F22" }, { 0x86, L"F23" }, { 0x87, L"F24" },
    { 0 }
};

LAYOUT VSC_LPWSTR FaPrefixedKeyNames[] =
{
    { 0x1c, L"Num Enter" }, { 0x1d, L"Right Control" }, { 0x35, L"Num /" }, { 0x37, L"Prnt Scrn" }, { 0x38, L"Right Alt" },
    { 0x45, L"Num Lock" }, { 0x46, L"Break" }, { 0x47, L"Home" }, { 0x48, L"Up" }, { 0x49, L"Page Up" }, { 0x4b, L"Left" },
    { 0x4d, L"Right" }, { 0x4f, L"End" }, { 0x50, L"Down" }, { 0x51, L"Page Down" }, { 0x52, L"Insert" }, { 0x53, L"Delete" },
    { 0x54, L"<LiberNT>" }, { 0x56, L"Help" }, { 0x5b, L"Left <LiberNT>" }, { 0x5c, L"Right <LiberNT>" },
    { 0x5d, L"Application" },
    { 0 }
};

/* Shift+R types the word "rial". */
LAYOUT LIGATURE4 FaLigatures[] = { { 'R', 1, { REH, YEH, ALEF, LAM } }, { 0 } };

LAYOUT KBDTABLES FaLayout =
{
    .pCharModifiers = &FaColumns,
    .pVkToWcharTable = FaCharacters,
    .pKeyNames = FaKeyNames,
    .pKeyNamesExt = FaPrefixedKeyNames,
    .pusVSCtoVK = FaVirtualKey,
    .bMaxVSCtoVK = RTL_NUMBER_OF(FaVirtualKey),
    .pVSCtoVK_E0 = FaPrefixE0,
    .pVSCtoVK_E1 = FaPrefixE1,
    .fLocaleFlags = MAKELONG(0, KBD_VERSION),
    .nLgMax = 4,
    .cbLgEntry = sizeof(FaLigatures[0]),
    .pLigature = (PLIGATURE1)FaLigatures,
};

PKBDTABLES
WINAPI
KbdLayerDescriptor(VOID)
{
    return &FaLayout;
}
