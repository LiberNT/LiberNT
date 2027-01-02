/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test keyboard layouts: loading, ToUnicodeEx, MapVirtualKeyEx, VkKeyScanEx, key names and character messages
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static const char ClassName[] = "KeyboardLayoutClass";

#define US_LAYOUT ((HKL)(ULONG_PTR)0x04090409)
#define DE_LAYOUT ((HKL)(ULONG_PTR)0x04070407)

#define CheckUnicode(Layout, Vk, Scan, State, Flags, Result, Text) \
    CheckUnicodeLine(__LINE__, Layout, Vk, Scan, State, Flags, Result, Text)

static void CheckUnicodeLine(int Line, HKL Layout, UINT Vk, UINT Scan, const BYTE *State, UINT Flags, int Result, const WCHAR *Text)
{
    WCHAR Buffer[8] = { 0xcccc, 0xcccc, 0xcccc, 0xcccc, 0xcccc, 0xcccc, 0xcccc, 0xcccc };
    int Got = ToUnicodeEx(Vk, Scan, State, Buffer, RTL_NUMBER_OF(Buffer), Flags, Layout);
    int Length = Result < 0 ? 1 : Result;

    ok_(__FILE__, Line)(Got == Result, "vk %#x: result %d, expected %d (first char %#x)\n", Vk, Got, Result, Buffer[0]);
    if (Got == Result && Length > 0)
        ok_(__FILE__, Line)(!memcmp(Buffer, Text, Length * sizeof(WCHAR)), "vk %#x: char %#x, expected %#x\n", Vk, Buffer[0], Text[0]);
}

static void Test_ToUnicode(void)
{
    BYTE State[256] = { 0 };

    CheckUnicode(US_LAYOUT, 'A', 0x1e, State, 0, 1, L"a");
    CheckUnicode(US_LAYOUT, '1', 0x02, State, 0, 1, L"1");
    CheckUnicode(US_LAYOUT, VK_OEM_1, 0x27, State, 0, 1, L";");
    CheckUnicode(US_LAYOUT, VK_SPACE, 0x39, State, 0, 1, L" ");
    CheckUnicode(US_LAYOUT, VK_RETURN, 0x1c, State, 0, 1, L"\r");
    CheckUnicode(US_LAYOUT, VK_BACK, 0x0e, State, 0, 1, L"\b");
    CheckUnicode(US_LAYOUT, VK_ESCAPE, 0x01, State, 0, 1, L"\x1b");
    CheckUnicode(US_LAYOUT, VK_TAB, 0x0f, State, 0, 1, L"\t");
    CheckUnicode(US_LAYOUT, VK_NUMPAD5, 0x4c, State, 0, 1, L"5");
    CheckUnicode(US_LAYOUT, VK_DECIMAL, 0x53, State, 0, 1, L".");
    CheckUnicode(US_LAYOUT, VK_F1, 0x3b, State, 0, 0, L"");
    CheckUnicode(US_LAYOUT, VK_SHIFT, 0x2a, State, 0, 0, L"");
    CheckUnicode(US_LAYOUT, 'A', 0x1e | 0x8000, State, 0, 0, L"");

    State[VK_SHIFT] = 0x80;
    CheckUnicode(US_LAYOUT, 'A', 0x1e, State, 0, 1, L"A");
    CheckUnicode(US_LAYOUT, '1', 0x02, State, 0, 1, L"!");
    CheckUnicode(US_LAYOUT, VK_OEM_1, 0x27, State, 0, 1, L":");
    State[VK_SHIFT] = 0;

    State[VK_CAPITAL] = 0x01;
    CheckUnicode(US_LAYOUT, 'A', 0x1e, State, 0, 1, L"A");
    CheckUnicode(US_LAYOUT, '1', 0x02, State, 0, 1, L"1");
    State[VK_SHIFT] = 0x80;
    CheckUnicode(US_LAYOUT, 'A', 0x1e, State, 0, 1, L"a");
    State[VK_SHIFT] = 0;
    State[VK_CAPITAL] = 0;

    State[VK_CONTROL] = 0x80;
    CheckUnicode(US_LAYOUT, 'A', 0x1e, State, 0, 1, L"\x01");
    CheckUnicode(US_LAYOUT, VK_RETURN, 0x1c, State, 0, 1, L"\n");
    CheckUnicode(US_LAYOUT, VK_BACK, 0x0e, State, 0, 1, L"\x7f");
    CheckUnicode(US_LAYOUT, VK_OEM_4, 0x1a, State, 0, 1, L"\x1b");
    CheckUnicode(US_LAYOUT, '1', 0x02, State, 0, 0, L"");
    State[VK_SHIFT] = 0x80;
    CheckUnicode(US_LAYOUT, '2', 0x03, State, 0, 1, L"\0");
    State[VK_SHIFT] = 0;
    State[VK_MENU] = 0x80;
    CheckUnicode(US_LAYOUT, 'A', 0x1e, State, 0, 0, L"");
    State[VK_CONTROL] = 0;
    CheckUnicode(US_LAYOUT, 'A', 0x1e, State, 0, 1, L"a");
    State[VK_MENU] = 0;
}

static void Test_MapVirtualKey(void)
{
    ok(MapVirtualKeyExW('A', MAPVK_VK_TO_VSC, US_LAYOUT) == 0x1e, "A vsc %#x\n", MapVirtualKeyExW('A', MAPVK_VK_TO_VSC, US_LAYOUT));
    ok(MapVirtualKeyExW(0x1e, MAPVK_VSC_TO_VK, US_LAYOUT) == 'A', "0x1e vk %#x\n", MapVirtualKeyExW(0x1e, MAPVK_VSC_TO_VK, US_LAYOUT));
    ok(MapVirtualKeyExW('A', MAPVK_VK_TO_CHAR, US_LAYOUT) == 'A', "A char %#x\n", MapVirtualKeyExW('A', MAPVK_VK_TO_CHAR, US_LAYOUT));
    ok(MapVirtualKeyExW(VK_OEM_1, MAPVK_VK_TO_CHAR, US_LAYOUT) == ';', "oem1 char %#x\n", MapVirtualKeyExW(VK_OEM_1, MAPVK_VK_TO_CHAR, US_LAYOUT));
    ok(MapVirtualKeyExW(VK_F1, MAPVK_VK_TO_CHAR, US_LAYOUT) == 0, "F1 char %#x\n", MapVirtualKeyExW(VK_F1, MAPVK_VK_TO_CHAR, US_LAYOUT));
    ok(MapVirtualKeyExW(0x2a, MAPVK_VSC_TO_VK, US_LAYOUT) == VK_SHIFT, "0x2a vk %#x\n", MapVirtualKeyExW(0x2a, MAPVK_VSC_TO_VK, US_LAYOUT));
    ok(MapVirtualKeyExW(0x2a, MAPVK_VSC_TO_VK_EX, US_LAYOUT) == VK_LSHIFT, "0x2a vk ex %#x\n", MapVirtualKeyExW(0x2a, MAPVK_VSC_TO_VK_EX, US_LAYOUT));
    ok(MapVirtualKeyExW(0x36, MAPVK_VSC_TO_VK_EX, US_LAYOUT) == VK_RSHIFT, "0x36 vk ex %#x\n", MapVirtualKeyExW(0x36, MAPVK_VSC_TO_VK_EX, US_LAYOUT));
    ok(MapVirtualKeyExW(0x1d, MAPVK_VSC_TO_VK_EX, US_LAYOUT) == VK_LCONTROL, "0x1d vk ex %#x\n", MapVirtualKeyExW(0x1d, MAPVK_VSC_TO_VK_EX, US_LAYOUT));
    ok(MapVirtualKeyExW(0xe01d, MAPVK_VSC_TO_VK_EX, US_LAYOUT) == VK_RCONTROL, "0xe01d vk ex %#x\n", MapVirtualKeyExW(0xe01d, MAPVK_VSC_TO_VK_EX, US_LAYOUT));
    ok(MapVirtualKeyExW(VK_LSHIFT, MAPVK_VK_TO_VSC, US_LAYOUT) == 0x2a, "lshift vsc %#x\n", MapVirtualKeyExW(VK_LSHIFT, MAPVK_VK_TO_VSC, US_LAYOUT));
    ok(MapVirtualKeyExW(VK_RSHIFT, MAPVK_VK_TO_VSC, US_LAYOUT) == 0x36, "rshift vsc %#x\n", MapVirtualKeyExW(VK_RSHIFT, MAPVK_VK_TO_VSC, US_LAYOUT));
    ok(MapVirtualKeyExW(VK_SHIFT, MAPVK_VK_TO_VSC, US_LAYOUT) == 0x2a, "shift vsc %#x\n", MapVirtualKeyExW(VK_SHIFT, MAPVK_VK_TO_VSC, US_LAYOUT));
    ok(MapVirtualKeyExW(VK_RCONTROL, MAPVK_VK_TO_VSC, US_LAYOUT) == 0x1d, "rcontrol vsc %#x\n", MapVirtualKeyExW(VK_RCONTROL, MAPVK_VK_TO_VSC, US_LAYOUT));
    ok(MapVirtualKeyExW(VK_RCONTROL, MAPVK_VK_TO_VSC_EX, US_LAYOUT) == 0xe01d, "rcontrol vsc ex %#x\n", MapVirtualKeyExW(VK_RCONTROL, MAPVK_VK_TO_VSC_EX, US_LAYOUT));
    ok(MapVirtualKeyExW(VK_RIGHT, MAPVK_VK_TO_VSC, US_LAYOUT) == 0x4d, "right vsc %#x\n", MapVirtualKeyExW(VK_RIGHT, MAPVK_VK_TO_VSC, US_LAYOUT));
    ok(MapVirtualKeyExW(VK_RIGHT, MAPVK_VK_TO_VSC_EX, US_LAYOUT) == 0x4d, "right vsc ex %#x\n", MapVirtualKeyExW(VK_RIGHT, MAPVK_VK_TO_VSC_EX, US_LAYOUT));
    ok(MapVirtualKeyExW(0x4d, MAPVK_VSC_TO_VK, US_LAYOUT) == VK_RIGHT, "0x4d vk %#x\n", MapVirtualKeyExW(0x4d, MAPVK_VSC_TO_VK, US_LAYOUT));
    ok(MapVirtualKeyExW(0xe04d, MAPVK_VSC_TO_VK_EX, US_LAYOUT) == VK_RIGHT, "0xe04d vk ex %#x\n", MapVirtualKeyExW(0xe04d, MAPVK_VSC_TO_VK_EX, US_LAYOUT));
    ok(MapVirtualKeyExW('A', 5, US_LAYOUT) == 0, "type 5 %#x\n", MapVirtualKeyExW('A', 5, US_LAYOUT));
}

static void Test_VkKeyScan(void)
{
    ok((USHORT)VkKeyScanExW(L'a', US_LAYOUT) == 0x41, "a %#x\n", (USHORT)VkKeyScanExW(L'a', US_LAYOUT));
    ok((USHORT)VkKeyScanExW(L'A', US_LAYOUT) == 0x141, "A %#x\n", (USHORT)VkKeyScanExW(L'A', US_LAYOUT));
    ok((USHORT)VkKeyScanExW(L'!', US_LAYOUT) == 0x131, "! %#x\n", (USHORT)VkKeyScanExW(L'!', US_LAYOUT));
    ok((USHORT)VkKeyScanExW(L':', US_LAYOUT) == 0x1ba, ": %#x\n", (USHORT)VkKeyScanExW(L':', US_LAYOUT));
    ok((USHORT)VkKeyScanExW(L' ', US_LAYOUT) == 0x20, "space %#x\n", (USHORT)VkKeyScanExW(L' ', US_LAYOUT));
    ok((USHORT)VkKeyScanExW(L'\r', US_LAYOUT) == 0x0d, "cr %#x\n", (USHORT)VkKeyScanExW(L'\r', US_LAYOUT));
    ok((USHORT)VkKeyScanExW(0x01, US_LAYOUT) == 0x241, "ctrl-a %#x\n", (USHORT)VkKeyScanExW(0x01, US_LAYOUT));
    ok((USHORT)VkKeyScanExW(0x263a, US_LAYOUT) == 0xffff, "smiley %#x\n", (USHORT)VkKeyScanExW(0x263a, US_LAYOUT));
    ok((USHORT)VkKeyScanExW(L'1', US_LAYOUT) == 0x31, "1 %#x\n", (USHORT)VkKeyScanExW(L'1', US_LAYOUT));
    ok((USHORT)VkKeyScanExW(L'5', US_LAYOUT) == 0x35, "5 %#x\n", (USHORT)VkKeyScanExW(L'5', US_LAYOUT));
}

static void Test_UnloadedLayout(void)
{
    BYTE State[256] = { 0 };
    HKL Unloaded = (HKL)(ULONG_PTR)0x12345678;

    CheckUnicode(Unloaded, 'A', 0x1e, State, 0, 0, L"");
    ok(MapVirtualKeyExW('A', MAPVK_VK_TO_VSC, Unloaded) == 0, "unloaded A vsc %#x\n", MapVirtualKeyExW('A', MAPVK_VK_TO_VSC, Unloaded));
    ok((USHORT)VkKeyScanExW(L'a', Unloaded) == 0xffff, "unloaded a %#x\n", (USHORT)VkKeyScanExW(L'a', Unloaded));
    ok(!ActivateKeyboardLayout(Unloaded, 0), "ActivateKeyboardLayout of an unloaded layout succeeded\n");
    ok(GetKeyboardLayout(0) == US_LAYOUT, "layout %p\n", GetKeyboardLayout(0));
}

#define CheckKeyName(LParam, Expected) CheckKeyNameLine(__LINE__, LParam, Expected)

static void CheckKeyNameLine(int Line, LONG LParam, const WCHAR *Expected)
{
    WCHAR Name[64] = { 0 };
    int Length = GetKeyNameTextW(LParam, Name, RTL_NUMBER_OF(Name));

    ok_(__FILE__, Line)(Length == (int)wcslen(Expected) && !wcscmp(Name, Expected), "%#lx: %d '%ls', expected '%ls'\n",
                        LParam, Length, Name, Expected);
}

static void Test_KeyNames(void)
{
    WCHAR Name[4];
    int Length;

    CheckKeyName(0x1e0000, L"A");
    CheckKeyName(0x020000, L"1");
    CheckKeyName(0x1c0000, L"Enter");
    CheckKeyName(0x011c0000, L"Num Enter");
    CheckKeyName(0x2a0000, L"Shift");
    CheckKeyName(0x360000, L"Right Shift");
    CheckKeyName(0x02360000, L"Shift");
    CheckKeyName(0x380000, L"Alt");
    CheckKeyName(0x01380000, L"Right Alt");
    CheckKeyName(0x390000, L"Space");
    CheckKeyName(0x3b0000, L"F1");
    CheckKeyName(0x014d0000, L"Right");
    CheckKeyName(0x4d0000, L"Num 6");
    CheckKeyName(0x270000, L";");
    memset(Name, 0xcc, sizeof(Name));
    Length = GetKeyNameTextW(0x1c0000, Name, RTL_NUMBER_OF(Name));
    ok(Length == 3 && !wcscmp(Name, L"Ent"), "truncated: %d '%.4ls'\n", Length, Name);
}

static void Test_Layouts(void)
{
    WCHAR Name[KL_NAMELENGTH];
    HKL Layouts[8];
    UINT Count;

    ok(GetKeyboardLayout(0) == US_LAYOUT, "layout %p\n", GetKeyboardLayout(0));
    ok(GetKeyboardLayout(GetCurrentThreadId()) == US_LAYOUT, "thread layout %p\n", GetKeyboardLayout(GetCurrentThreadId()));
    ok(GetKeyboardLayoutNameW(Name) && !wcscmp(Name, L"00000409"), "name '%ls'\n", Name);
    Count = GetKeyboardLayoutList(0, NULL);
    ok(Count >= 1, "count %u\n", Count);
    Count = GetKeyboardLayoutList(RTL_NUMBER_OF(Layouts), Layouts);
    ok(Count >= 1 && Layouts[0] == US_LAYOUT, "list %u %p\n", Count, Count ? Layouts[0] : NULL);
    ok(LoadKeyboardLayoutW(L"00000409", 0) == US_LAYOUT, "load us %p\n", LoadKeyboardLayoutW(L"00000409", 0));
}

static void Test_German(void)
{
    BYTE State[256] = { 0 };
    HKL Layout;

    Layout = LoadKeyboardLayoutW(L"00000407", 0);
    ok(Layout == DE_LAYOUT, "load de %p\n", Layout);
    if (Layout != DE_LAYOUT)
        return;
    ok(GetKeyboardLayout(0) == US_LAYOUT, "active layout %p\n", GetKeyboardLayout(0));
    ok(MapVirtualKeyExW(0x15, MAPVK_VSC_TO_VK, DE_LAYOUT) == 'Z', "de 0x15 vk %#x\n", MapVirtualKeyExW(0x15, MAPVK_VSC_TO_VK, DE_LAYOUT));
    ok(MapVirtualKeyExW(0x15, MAPVK_VSC_TO_VK, US_LAYOUT) == 'Y', "us 0x15 vk %#x\n", MapVirtualKeyExW(0x15, MAPVK_VSC_TO_VK, US_LAYOUT));
    CheckUnicode(DE_LAYOUT, 'Z', 0x15, State, 0, 1, L"z");
    CheckUnicode(DE_LAYOUT, VK_OEM_6, 0x0d, State, 0, -1, L"\x00b4");
    CheckUnicode(DE_LAYOUT, 'E', 0x12, State, 0, 1, L"\x00e9");
    CheckUnicode(DE_LAYOUT, 'E', 0x12, State, 0, 1, L"e");
    CheckUnicode(DE_LAYOUT, VK_OEM_6, 0x0d, State, 0, -1, L"\x00b4");
    CheckUnicode(DE_LAYOUT, 'X', 0x2d, State, 0, 2, L"\x00b4x");
    CheckUnicode(DE_LAYOUT, VK_OEM_6, 0x0d, State, 0, -1, L"\x00b4");
    CheckUnicode(DE_LAYOUT, VK_SPACE, 0x39, State, 0, 1, L"\x00b4");
    CheckUnicode(DE_LAYOUT, VK_OEM_6, 0x0d, State, 4, -1, L"\x00b4");
    CheckUnicode(DE_LAYOUT, 'E', 0x12, State, 0, 1, L"e");
    State[VK_CONTROL] = 0x80;
    State[VK_MENU] = 0x80;
    CheckUnicode(DE_LAYOUT, 'Q', 0x10, State, 0, 1, L"@");
    State[VK_CONTROL] = 0;
    State[VK_MENU] = 0;
    ok((USHORT)VkKeyScanExW(L'@', DE_LAYOUT) == 0x651, "de @ %#x\n", (USHORT)VkKeyScanExW(L'@', DE_LAYOUT));
    ok((USHORT)VkKeyScanExW(L'@', US_LAYOUT) == 0x132, "us @ %#x\n", (USHORT)VkKeyScanExW(L'@', US_LAYOUT));
    ok(UnloadKeyboardLayout(DE_LAYOUT), "unload de failed, error %lu\n", GetLastError());
}

static void SendKey(WORD Vk, WORD Scan, DWORD Flags)
{
    INPUT Input = { 0 };

    Input.type = INPUT_KEYBOARD;
    Input.ki.wVk = Vk;
    Input.ki.wScan = Scan;
    Input.ki.dwFlags = Flags;
    SendInput(1, &Input, sizeof(Input));
}

#define CheckChar(Expected, WParam, LParam) CheckCharLine(__LINE__, Expected, WParam, LParam)

static void CheckCharLine(int Line, UINT Expected, WPARAM WParam, LPARAM LParam)
{
    MSG Message = { 0 };
    BOOL Got = FALSE;

    while (PeekMessageW(&Message, NULL, WM_KEYFIRST, WM_KEYLAST, PM_REMOVE))
    {
        if (Message.message == WM_CHAR || Message.message == WM_SYSCHAR ||
            Message.message == WM_DEADCHAR || Message.message == WM_SYSDEADCHAR)
        {
            Got = TRUE;
            break;
        }
        TranslateMessage(&Message);
    }
    ok_(__FILE__, Line)(Got == (Expected != 0), "char message %d, expected %#x\n", Got, Expected);
    if (!Got || !Expected)
        return;
    ok_(__FILE__, Line)(Message.message == Expected, "message %#x, expected %#x\n", Message.message, Expected);
    ok_(__FILE__, Line)(Message.wParam == WParam, "wparam %#Ix, expected %#Ix\n", Message.wParam, WParam);
    ok_(__FILE__, Line)(Message.lParam == LParam, "lparam %#Ix, expected %#Ix\n", (size_t)Message.lParam,
                        (size_t)LParam);
}

static void Test_TranslateMessage(HWND Window)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, WM_KEYFIRST, WM_KEYLAST, PM_REMOVE))
        ;
    SendKey('A', 0x1e, 0);
    SendKey('A', 0x1e, KEYEVENTF_KEYUP);
    CheckChar(WM_CHAR, 'a', 0x1e0001);
    CheckChar(0, 0, 0);

    SendKey(VK_SHIFT, 0x2a, 0);
    SendKey('A', 0x1e, 0);
    SendKey('A', 0x1e, KEYEVENTF_KEYUP);
    SendKey(VK_SHIFT, 0x2a, KEYEVENTF_KEYUP);
    CheckChar(WM_CHAR, 'A', 0x1e0001);
    CheckChar(0, 0, 0);

    SendKey(VK_CONTROL, 0x1d, 0);
    SendKey('A', 0x1e, 0);
    SendKey('A', 0x1e, KEYEVENTF_KEYUP);
    SendKey(VK_CONTROL, 0x1d, KEYEVENTF_KEYUP);
    CheckChar(WM_CHAR, 0x01, 0x1e0001);
    CheckChar(0, 0, 0);

    SendKey(VK_MENU, 0x38, 0);
    SendKey('A', 0x1e, 0);
    SendKey('A', 0x1e, KEYEVENTF_KEYUP);
    SendKey(VK_MENU, 0x38, KEYEVENTF_KEYUP);
    CheckChar(WM_SYSCHAR, 'a', 0x201e0001);
    CheckChar(0, 0, 0);

    SendKey(VK_RETURN, 0x1c, 0);
    SendKey(VK_RETURN, 0x1c, KEYEVENTF_KEYUP);
    CheckChar(WM_CHAR, '\r', 0x1c0001);
    SendKey(VK_F1, 0x3b, 0);
    SendKey(VK_F1, 0x3b, KEYEVENTF_KEYUP);
    CheckChar(0, 0, 0);

    SendKey(0, 0x10, KEYEVENTF_SCANCODE);
    SendKey(0, 0x10, KEYEVENTF_SCANCODE | KEYEVENTF_KEYUP);
    CheckChar(WM_CHAR, 'q', 0x100001);

    memset(&Message, 0, sizeof(Message));
    Message.message = WM_KEYUP;
    Message.wParam = 'B';
    Message.lParam = 0xc0300001;
    ok(!TranslateMessage(&Message), "TranslateMessage of a key up without a window succeeded\n");
    Message.message = WM_CHAR;
    ok(!TranslateMessage(&Message), "TranslateMessage of WM_CHAR succeeded\n");
    Message.message = WM_KEYDOWN;
    Message.lParam = 0x300001;
    ok(!TranslateMessage(&Message), "TranslateMessage of a key down without a window succeeded\n");
    CheckChar(0, 0, 0);

    Message.hwnd = Window;
    Message.message = WM_KEYUP;
    Message.lParam = 0xc0300001;
    ok(TranslateMessage(&Message), "TranslateMessage of a key up failed\n");
    Message.message = WM_CHAR;
    ok(!TranslateMessage(&Message), "TranslateMessage of WM_CHAR succeeded\n");
    Message.message = WM_KEYDOWN;
    Message.lParam = 0x300001;
    ok(TranslateMessage(&Message), "TranslateMessage of a fabricated key down failed\n");
    CheckChar(WM_CHAR, 'b', 0x300001);
    Message.wParam = VK_F1;
    Message.lParam = 0x3b0001;
    ok(TranslateMessage(&Message), "TranslateMessage of F1 failed\n");
    CheckChar(0, 0, 0);
}

START_TEST(KeyboardLayout)
{
    WNDCLASSA Class = { 0 };
    HWND Window;

    Test_Layouts();
    Test_ToUnicode();
    Test_MapVirtualKey();
    Test_VkKeyScan();
    Test_KeyNames();
    Test_German();
    Test_UnloadedLayout();

    Class.lpfnWndProc = DefWindowProcA;
    Class.hInstance = GetModuleHandleA(NULL);
    Class.lpszClassName = ClassName;
    RegisterClassA(&Class);
    Window = CreateWindowExA(0, ClassName, "KeyboardLayout", WS_OVERLAPPEDWINDOW, 100, 100, 200, 150,
                             NULL, NULL, Class.hInstance, NULL);
    ok(Window != NULL, "CreateWindowEx failed, error %lu\n", GetLastError());
    if (!Window)
        return;
    ShowWindow(Window, SW_SHOW);
    ok(GetForegroundWindow() == Window, "the test window is not foreground: %p\n", GetForegroundWindow());
    if (GetForegroundWindow() == Window)
        Test_TranslateMessage(Window);
    DestroyWindow(Window);
}
