/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test keyboard input sent with SendInput: the key messages, their parameters and the key state
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static const char ClassName[] = "KeyboardInputClass";

static UINT SendKeyTime(WORD Vk, WORD Scan, DWORD Flags, ULONG_PTR Extra, DWORD Time)
{
    INPUT Input = { 0 };

    Input.type = INPUT_KEYBOARD;
    Input.ki.wVk = Vk;
    Input.ki.wScan = Scan;
    Input.ki.dwFlags = Flags;
    Input.ki.dwExtraInfo = Extra;
    Input.ki.time = Time;
    return SendInput(1, &Input, sizeof(Input));
}

static UINT SendKey(WORD Vk, WORD Scan, DWORD Flags)
{
    return SendKeyTime(Vk, Scan, Flags, 0, 0);
}

static void FlushKeys(void)
{
    MSG Message;

    while (PeekMessageA(&Message, NULL, WM_KEYFIRST, WM_KEYLAST, PM_REMOVE))
        ;
}

static BOOL NextKey(MSG *Message)
{
    return PeekMessageA(Message, NULL, WM_KEYFIRST, WM_KEYLAST, PM_REMOVE);
}

#define CheckKey(Expected, Window, WParam, LParam) CheckKeyLine(__LINE__, Expected, Window, WParam, LParam, NULL)

static void CheckKeyLine(int Line, UINT Expected, HWND Window, WPARAM WParam, LPARAM LParam, MSG *Out)
{
    MSG Message = { 0 };
    BOOL Got = NextKey(&Message);

    ok_(__FILE__, Line)(Got, "no key message, expected %#x\n", Expected);
    if (!Got)
        return;
    ok_(__FILE__, Line)(Message.message == Expected, "message %#x, expected %#x\n", Message.message, Expected);
    ok_(__FILE__, Line)(Message.hwnd == Window, "window %p, expected %p\n", Message.hwnd, Window);
    ok_(__FILE__, Line)(Message.wParam == WParam, "wparam %#Ix, expected %#Ix\n", Message.wParam, WParam);
    ok_(__FILE__, Line)(Message.lParam == LParam, "lparam %#Ix, expected %#Ix\n", (size_t)Message.lParam,
                        (size_t)LParam);
    if (Out)
        *Out = Message;
}

#define CheckNoKey() CheckNoKeyLine(__LINE__)

static void CheckNoKeyLine(int Line)
{
    MSG Message = { 0 };
    BOOL Got = NextKey(&Message);

    ok_(__FILE__, Line)(!Got, "unexpected key message %#x wparam %#Ix\n", Message.message, Message.wParam);
}

#define CheckState(Vk, Expected) CheckStateLine(__LINE__, Vk, Expected, FALSE)
#define CheckAsync(Vk, Expected) CheckStateLine(__LINE__, Vk, Expected, TRUE)

static void CheckStateLine(int Line, int Vk, USHORT Expected, BOOL Async)
{
    USHORT State = (USHORT)(Async ? GetAsyncKeyState(Vk) : GetKeyState(Vk));

    ok_(__FILE__, Line)(State == Expected, "%s(%#x) %#x, expected %#x\n", Async ? "GetAsyncKeyState" : "GetKeyState",
                        Vk, State, Expected);
}

static void Test_Validation(void)
{
    INPUT Input = { 0 };
    UINT Result;

    Input.type = INPUT_KEYBOARD;
    Input.ki.wVk = 'Q';
    SetLastError(0xdeadbeef);
    Result = SendInput(1, &Input, sizeof(Input) - 1);
    ok(Result == 0 && GetLastError() == ERROR_INVALID_PARAMETER, "cbSize-1: %u error %lu\n", Result, GetLastError());
    SetLastError(0xdeadbeef);
    Result = SendInput(0, &Input, sizeof(Input));
    ok(Result == 0 && GetLastError() == ERROR_INVALID_PARAMETER, "count 0: %u error %lu\n", Result, GetLastError());
    SetLastError(0xdeadbeef);
    Result = SendInput(1, NULL, sizeof(Input));
    ok(Result == 0 && GetLastError() == ERROR_NOACCESS, "NULL: %u error %lu\n", Result, GetLastError());
    Input.type = 7;
    SetLastError(0xdeadbeef);
    Result = SendInput(1, &Input, sizeof(Input));
    ok(Result == 1 && GetLastError() == 0xdeadbeef, "type 7: %u error %lu\n", Result, GetLastError());
    CheckNoKey();
}

static void Test_Keys(HWND Window)
{
    static BYTE Keys[256];
    MSG Message;
    USHORT Scroll;

    FlushKeys();
    ok(SetKeyboardState(Keys), "SetKeyboardState failed\n");
    ok(SendKeyTime('A', 0x1e, 0, 0x1234, 0) == 1, "SendInput failed\n");
    CheckAsync('A', 0x8001);
    CheckAsync('A', 0x8000);
    CheckState('A', 0);
    CheckKeyLine(__LINE__, WM_KEYDOWN, Window, 'A', 0x1e0001, &Message);
    ok(GetMessageExtraInfo() == 0x1234, "extra info %#Ix\n", (size_t)GetMessageExtraInfo());
    CheckState('A', 0xff81);
    SendKey('A', 0x1e, 0);
    CheckKey(WM_KEYDOWN, Window, 'A', 0x401e0001);
    ok(GetMessageExtraInfo() == 0, "extra info %#Ix\n", (size_t)GetMessageExtraInfo());
    SendKey('A', 0x1e, KEYEVENTF_KEYUP);
    CheckKey(WM_KEYUP, Window, 'A', 0xc01e0001);
    CheckAsync('A', 0x0001);
    CheckAsync('A', 0);
    CheckState('A', 0x0001);

    SendKey('B', 0, 0);
    CheckKey(WM_KEYDOWN, Window, 'B', 0x1);
    SendKey('B', 0, KEYEVENTF_KEYUP);
    CheckKey(WM_KEYUP, Window, 'B', 0xc0000001);

    SendKey(VK_MENU, 0x38, 0);
    CheckKey(WM_SYSKEYDOWN, Window, VK_MENU, 0x20380001);
    SendKey('C', 0x2e, 0);
    CheckKey(WM_SYSKEYDOWN, Window, 'C', 0x202e0001);
    SendKey('C', 0x2e, KEYEVENTF_KEYUP);
    CheckKey(WM_SYSKEYUP, Window, 'C', 0xe02e0001);
    SendKey(VK_MENU, 0x38, KEYEVENTF_KEYUP);
    CheckKey(WM_KEYUP, Window, VK_MENU, 0xc0380001);

    SendKey(VK_MENU, 0x38, 0);
    CheckKey(WM_SYSKEYDOWN, Window, VK_MENU, 0x20380001);
    SendKey(VK_MENU, 0x38, KEYEVENTF_KEYUP);
    CheckKey(WM_SYSKEYUP, Window, VK_MENU, 0xc0380001);

    SendKey(VK_F10, 0x44, 0);
    CheckKey(WM_SYSKEYDOWN, Window, VK_F10, 0x440001);
    SendKey(VK_F10, 0x44, KEYEVENTF_KEYUP);
    CheckKey(WM_SYSKEYUP, Window, VK_F10, 0xc0440001);

    SendKey(VK_CONTROL, 0x1d, 0);
    SendKey(VK_MENU, 0x38, 0);
    SendKey('K', 0x25, 0);
    SendKey('K', 0x25, KEYEVENTF_KEYUP);
    SendKey(VK_MENU, 0x38, KEYEVENTF_KEYUP);
    SendKey(VK_CONTROL, 0x1d, KEYEVENTF_KEYUP);
    CheckKey(WM_KEYDOWN, Window, VK_CONTROL, 0x1d0001);
    CheckKey(WM_KEYDOWN, Window, VK_MENU, 0x20380001);
    CheckKey(WM_KEYDOWN, Window, 'K', 0x20250001);
    CheckKey(WM_KEYUP, Window, 'K', 0xe0250001);
    CheckKey(WM_SYSKEYUP, Window, VK_MENU, 0xc0380001);
    CheckKey(WM_KEYUP, Window, VK_CONTROL, 0xc01d0001);

    SendKey(VK_SHIFT, 0x2a, 0);
    CheckKey(WM_KEYDOWN, Window, VK_SHIFT, 0x2a0001);
    CheckState(VK_SHIFT, 0xff81);
    CheckState(VK_LSHIFT, 0xff81);
    CheckState(VK_RSHIFT, 0);
    SendKey(VK_SHIFT, 0x2a, KEYEVENTF_KEYUP);
    CheckKey(WM_KEYUP, Window, VK_SHIFT, 0xc02a0001);
    SendKey(VK_LSHIFT, 0x2a, 0);
    CheckKey(WM_KEYDOWN, Window, VK_SHIFT, 0x2a0001);
    CheckState(VK_SHIFT, 0xff80);
    CheckState(VK_LSHIFT, 0xff80);
    CheckAsync(VK_SHIFT, 0x8001);
    CheckAsync(VK_LSHIFT, 0x8001);
    SendKey(VK_LSHIFT, 0x2a, KEYEVENTF_KEYUP);
    CheckKey(WM_KEYUP, Window, VK_SHIFT, 0xc02a0001);
    SendKey(VK_RSHIFT, 0x36, 0);
    CheckKey(WM_KEYDOWN, Window, VK_SHIFT, 0x360001);
    CheckState(VK_SHIFT, 0xff81);
    CheckState(VK_LSHIFT, 0);
    CheckState(VK_RSHIFT, 0xff81);
    SendKey(VK_RSHIFT, 0x36, KEYEVENTF_KEYUP);
    CheckKey(WM_KEYUP, Window, VK_SHIFT, 0xc0360001);

    SendKey(VK_RCONTROL, 0x1d, 0);
    CheckKey(WM_KEYDOWN, Window, VK_CONTROL, 0x1d0001);
    CheckState(VK_CONTROL, 0xff80);
    CheckState(VK_LCONTROL, 0xff80);
    CheckState(VK_RCONTROL, 0);
    SendKey(VK_RCONTROL, 0x1d, KEYEVENTF_KEYUP);
    CheckKey(WM_KEYUP, Window, VK_CONTROL, 0xc01d0001);
    SendKey(VK_CONTROL, 0x1d, KEYEVENTF_EXTENDEDKEY);
    CheckKey(WM_KEYDOWN, Window, VK_CONTROL, 0x11d0001);
    CheckState(VK_CONTROL, 0xff81);
    CheckState(VK_LCONTROL, 0);
    CheckState(VK_RCONTROL, 0xff81);
    SendKey(VK_CONTROL, 0x1d, KEYEVENTF_EXTENDEDKEY | KEYEVENTF_KEYUP);
    CheckKey(WM_KEYUP, Window, VK_CONTROL, 0xc11d0001);
    SendKey(VK_RMENU, 0x38, KEYEVENTF_EXTENDEDKEY);
    CheckKey(WM_SYSKEYDOWN, Window, VK_MENU, 0x21380001);
    CheckState(VK_MENU, 0xff80);
    CheckState(VK_LMENU, 0x0001);
    CheckState(VK_RMENU, 0xff81);
    SendKey(VK_RMENU, 0x38, KEYEVENTF_EXTENDEDKEY | KEYEVENTF_KEYUP);
    CheckKey(WM_SYSKEYUP, Window, VK_MENU, 0xc1380001);

    SendKey(VK_RIGHT, 0x4d, KEYEVENTF_EXTENDEDKEY);
    CheckKey(WM_KEYDOWN, Window, VK_RIGHT, 0x14d0001);
    SendKey(VK_RIGHT, 0x4d, KEYEVENTF_EXTENDEDKEY | KEYEVENTF_KEYUP);
    CheckKey(WM_KEYUP, Window, VK_RIGHT, 0xc14d0001);

    SendKey(0, 0x1f, KEYEVENTF_SCANCODE);
    CheckKey(WM_KEYDOWN, Window, 'S', 0x1f0001);
    SendKey(0, 0x1f, KEYEVENTF_SCANCODE | KEYEVENTF_KEYUP);
    CheckKey(WM_KEYUP, Window, 'S', 0xc01f0001);

    Scroll = (USHORT)GetKeyState(VK_SCROLL);
    SendKey(VK_SCROLL, 0x46, 0);
    SendKey(VK_SCROLL, 0x46, KEYEVENTF_KEYUP);
    CheckKey(WM_KEYDOWN, Window, VK_SCROLL, 0x460001);
    CheckKey(WM_KEYUP, Window, VK_SCROLL, 0xc0460001);
    CheckState(VK_SCROLL, Scroll ^ 1);
    SendKey(VK_SCROLL, 0x46, 0);
    SendKey(VK_SCROLL, 0x46, KEYEVENTF_KEYUP);
    FlushKeys();
    CheckState(VK_SCROLL, Scroll);

    SendKey(0, 0x263a, KEYEVENTF_UNICODE);
    CheckKeyLine(__LINE__, WM_KEYDOWN, Window, VK_PACKET, 0x1, &Message);
    ok(TranslateMessage(&Message), "TranslateMessage failed\n");
    ok(PeekMessageW(&Message, NULL, WM_CHAR, WM_CHAR, PM_REMOVE), "no WM_CHAR\n");
    ok(Message.wParam == 0x263a, "WM_CHAR wparam %#Ix\n", Message.wParam);
    ok(Message.lParam == 0x1, "WM_CHAR lparam %#Ix\n", (size_t)Message.lParam);
    SendKey(0, 0x263a, KEYEVENTF_UNICODE | KEYEVENTF_KEYUP);
    CheckKey(WM_KEYUP, Window, VK_PACKET, 0xc0000001);

    SendKey('D', 0x20, 0);
    CheckKey(WM_KEYDOWN, Window, 'D', 0x200001);
    SendKeyTime('D', 0x20, KEYEVENTF_KEYUP, 0, 12345);
    CheckKeyLine(__LINE__, WM_KEYUP, Window, 'D', 0xc0200001, &Message);
    ok(Message.time == 12345, "time %lu\n", Message.time);

    SendKey('H', 0x23, 0);
    ok(PeekMessageA(&Message, NULL, WM_KEYFIRST, WM_KEYLAST, PM_NOREMOVE), "no key message\n");
    CheckState('H', 0);
    CheckKey(WM_KEYDOWN, Window, 'H', 0x230001);
    CheckState('H', 0xff81);
    SendKey('H', 0x23, KEYEVENTF_KEYUP);
    CheckKey(WM_KEYUP, Window, 'H', 0xc0230001);

    SetFocus(NULL);
    SendKey('E', 0x12, 0);
    CheckKey(WM_SYSKEYDOWN, Window, 'E', 0x120001);
    SendKey('E', 0x12, KEYEVENTF_KEYUP);
    CheckKey(WM_SYSKEYUP, Window, 'E', 0xc0120001);
    SetFocus(Window);
    CheckNoKey();
}

static void Test_Queue(HWND Window)
{
    MSG Message;
    BOOL KeyFirst = FALSE, PostedFirst = FALSE;
    DWORD Status;

    FlushKeys();
    SendKey('J', 0x24, 0);
    PostMessageA(Window, WM_APP, 1, 2);
    while (PeekMessageA(&Message, NULL, 0, 0, PM_REMOVE))
    {
        if (Message.message == WM_APP && !KeyFirst)
            PostedFirst = TRUE;
        if (Message.message == WM_KEYDOWN && !PostedFirst)
            KeyFirst = TRUE;
        DispatchMessageA(&Message);
    }
    ok(PostedFirst && !KeyFirst, "the posted message did not come before the key\n");
    SendKey('J', 0x24, KEYEVENTF_KEYUP);
    /* Other programs can send or post a message to the thread at any time */
    Status = GetQueueStatus(QS_ALLINPUT & ~(QS_SENDMESSAGE | QS_POSTMESSAGE));
    ok(Status == MAKELONG(QS_KEY, QS_KEY), "queue status %#lx\n", Status);
    CheckKey(WM_KEYUP, Window, 'J', 0xc0240001);
    Status = GetQueueStatus(QS_ALLINPUT & ~(QS_SENDMESSAGE | QS_POSTMESSAGE));
    ok(Status == 0, "queue status %#lx\n", Status);
}

static void Test_KeyboardState(void)
{
    BYTE Keys[256];
    BYTE Saved[256];
    USHORT NumLock;

    ok(GetKeyboardState(Saved), "GetKeyboardState failed\n");
    NumLock = (USHORT)GetKeyState(VK_NUMLOCK);
    memcpy(Keys, Saved, sizeof(Keys));
    Keys['G'] = 0x80;
    Keys[VK_NUMLOCK] ^= 0x01;
    ok(SetKeyboardState(Keys), "SetKeyboardState failed\n");
    CheckState('G', 0xff80);
    CheckAsync('G', 0);
    CheckState(VK_NUMLOCK, NumLock ^ 1);
    ok(GetKeyboardState(Keys), "GetKeyboardState failed\n");
    ok(Keys['G'] == 0x80, "G %#x\n", Keys['G']);
    ok(SetKeyboardState(Saved), "SetKeyboardState failed\n");
    CheckState('G', 0);
    SetLastError(0xdeadbeef);
    ok(!GetKeyboardState(NULL) && GetLastError() == ERROR_NOACCESS, "GetKeyboardState(NULL) error %lu\n", GetLastError());
}

START_TEST(KeyboardInput)
{
    WNDCLASSA Class = { 0 };
    HWND Window;

    Class.lpfnWndProc = DefWindowProcA;
    Class.hInstance = GetModuleHandleA(NULL);
    Class.lpszClassName = ClassName;
    RegisterClassA(&Class);
    Window = CreateWindowExA(0, ClassName, "KeyboardInput", WS_OVERLAPPEDWINDOW, 100, 100, 200, 150,
                             NULL, NULL, Class.hInstance, NULL);
    ok(Window != NULL, "CreateWindowEx failed, error %lu\n", GetLastError());
    if (!Window)
        return;
    ShowWindow(Window, SW_SHOW);
    ok(GetForegroundWindow() == Window, "the test window is not foreground: %p\n", GetForegroundWindow());
    ok(GetFocus() == Window, "focus %p\n", GetFocus());
    if (GetForegroundWindow() != Window)
    {
        DestroyWindow(Window);
        return;
    }
    FlushKeys();

    Test_Validation();
    Test_Keys(Window);
    Test_Queue(Window);
    Test_KeyboardState();
    DestroyWindow(Window);
}
