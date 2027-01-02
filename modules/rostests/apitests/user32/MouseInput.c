/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test mouse input: the pointer position, ClipCursor, SendInput mouse events and the mouse messages
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static UINT HitTests;
static UINT MouseActivates;
static UINT SetCursors;

static LRESULT CALLBACK MouseProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    switch (Message)
    {
    case WM_NCHITTEST:
        HitTests++;
        break;
    case WM_MOUSEACTIVATE:
        MouseActivates++;
        break;
    case WM_SETCURSOR:
        SetCursors++;
        break;
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static void SendMouse(DWORD Flags, LONG Dx, LONG Dy, DWORD Data, DWORD Time)
{
    INPUT Input = { 0 };
    UINT Sent;

    Input.type = INPUT_MOUSE;
    Input.mi.dx = Dx;
    Input.mi.dy = Dy;
    Input.mi.mouseData = Data;
    Input.mi.dwFlags = Flags;
    Input.mi.time = Time;
    Sent = SendInput(1, &Input, sizeof(Input));
    ok(Sent == 1, "SendInput returned %u, error %lu\n", Sent, GetLastError());
}

static void FlushMessages(void)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        ;
}

static BOOL PeekMouse(MSG *Message)
{
    return PeekMessageW(Message, NULL, WM_LBUTTONDOWN, WM_MOUSELAST, PM_REMOVE);
}

static BOOL PeekLastMove(MSG *Message)
{
    BOOL Found = FALSE;

    while (PeekMessageW(Message, NULL, WM_MOUSEMOVE, WM_MOUSEMOVE, PM_REMOVE))
        Found = TRUE;
    return Found;
}

static void MoveTo(LONG X, LONG Y)
{
    LONG Width = GetSystemMetrics(SM_CXSCREEN);
    LONG Height = GetSystemMetrics(SM_CYSCREEN);

    SendMouse(MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE, (X * 65536 + Width - 1) / Width,
              (Y * 65536 + Height - 1) / Height, 0, 0);
}

static void CheckPos(int Line, LONG X, LONG Y)
{
    POINT Point = { -1, -1 };

    ok_(__FILE__, Line)(GetCursorPos(&Point), "GetCursorPos failed\n");
    ok_(__FILE__, Line)(Point.x == X && Point.y == Y, "position %ld,%ld, expected %ld,%ld\n", Point.x, Point.y, X, Y);
}

static void Test_Position(void)
{
    RECT Clip = { 50, 60, 200, 220 };
    RECT Got;
    LONG Width = GetSystemMetrics(SM_CXSCREEN);
    LONG Height = GetSystemMetrics(SM_CYSCREEN);

    ok(SetCursorPos(100, 110), "SetCursorPos failed, error %lu\n", GetLastError());
    CheckPos(__LINE__, 100, 110);
    ok(SetCursorPos(-5, -7), "SetCursorPos off screen failed\n");
    CheckPos(__LINE__, 0, 0);
    ok(SetCursorPos(Width + 10, Height + 10), "SetCursorPos off screen failed\n");
    CheckPos(__LINE__, Width - 1, Height - 1);

    ok(ClipCursor(&Clip), "ClipCursor failed, error %lu\n", GetLastError());
    ok(GetClipCursor(&Got), "GetClipCursor failed\n");
    ok(EqualRect(&Got, &Clip), "clip %ld,%ld-%ld,%ld\n", Got.left, Got.top, Got.right, Got.bottom);
    CheckPos(__LINE__, 199, 219);
    SetCursorPos(10, 10);
    CheckPos(__LINE__, 50, 60);
    SetCursorPos(300, 300);
    CheckPos(__LINE__, 199, 219);
    SetCursorPos(120, 130);
    CheckPos(__LINE__, 120, 130);
    ok(ClipCursor(NULL), "ClipCursor(NULL) failed\n");
    ok(GetClipCursor(&Got), "GetClipCursor failed\n");
    ok(Got.left == GetSystemMetrics(SM_XVIRTUALSCREEN) && Got.top == GetSystemMetrics(SM_YVIRTUALSCREEN) &&
       Got.right == Got.left + GetSystemMetrics(SM_CXVIRTUALSCREEN) &&
       Got.bottom == Got.top + GetSystemMetrics(SM_CYVIRTUALSCREEN),
       "unclipped %ld,%ld-%ld,%ld\n", Got.left, Got.top, Got.right, Got.bottom);
    SetLastError(0xdeadbeef);
    ok(!GetClipCursor(NULL), "GetClipCursor(NULL) succeeded\n");

    SendMouse(MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE, 0, 0, 0, 0);
    CheckPos(__LINE__, 0, 0);
    SendMouse(MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE, 65535, 65535, 0, 0);
    CheckPos(__LINE__, Width - 1, Height - 1);
    SendMouse(MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE, 32768, 16384, 0, 0);
    CheckPos(__LINE__, Width / 2, Height / 4);
    ok(GetDoubleClickTime() == 500, "double-click time %u\n", GetDoubleClickTime());
}

static void Test_Messages(void)
{
    WNDCLASSW Class = { 0 };
    HWND Window, Other;
    MSG Message;
    DWORD Time = GetTickCount();
    DWORD Pos;
    BOOL Found;

    Class.style = CS_DBLCLKS;
    Class.lpfnWndProc = MouseProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hCursor = LoadCursorW(NULL, (PCWSTR)IDC_ARROW);
    Class.lpszClassName = L"MouseInput";
    RegisterClassW(&Class);
    Window = CreateWindowExW(0, Class.lpszClassName, L"Mouse", WS_POPUP | WS_VISIBLE, 100, 100, 200, 200, NULL, NULL,
                             Class.hInstance, NULL);
    Other = CreateWindowExW(0, Class.lpszClassName, L"Other", WS_POPUP | WS_VISIBLE, 400, 100, 100, 100, NULL, NULL,
                            Class.hInstance, NULL);
    ok(Window && Other, "CreateWindowEx failed, error %lu\n", GetLastError());
    if (!Window || !Other)
        return;
    SetForegroundWindow(Window);
    UpdateWindow(Window);
    UpdateWindow(Other);
    FlushMessages();

    HitTests = 0;
    MoveTo(150, 160);
    CheckPos(__LINE__, 150, 160);
    Found = PeekLastMove(&Message);
    ok(Found, "no WM_MOUSEMOVE after a SendInput move\n");
    ok(Found && Message.hwnd == Window, "mouse move window %p, expected %p\n", Message.hwnd, Window);
    ok(Found && Message.lParam == MAKELPARAM(50, 60), "mouse move lParam %#Ix\n", (size_t)Message.lParam);
    ok(Found && Message.wParam == 0, "mouse move wParam %#Ix\n", Message.wParam);
    ok(Found && Message.pt.x == 150 && Message.pt.y == 160, "mouse move pt %ld,%ld\n", Message.pt.x, Message.pt.y);
    ok(HitTests >= 1, "no WM_NCHITTEST for the mouse move\n");
    Pos = GetMessagePos();
    ok(Pos == MAKELONG(150, 160), "GetMessagePos %#lx\n", Pos);

    MoveTo(151, 160);
    MoveTo(152, 161);
    Found = PeekLastMove(&Message);
    ok(Found && Message.lParam == MAKELPARAM(52, 61), "last move: found %d lParam %#Ix\n", Found,
       (size_t)Message.lParam);

    SendMouse(MOUSEEVENTF_LEFTDOWN, 0, 0, 0, Time);
    ok(GetAsyncKeyState(VK_LBUTTON) & 0x8000, "VK_LBUTTON async %#x\n", (USHORT)GetAsyncKeyState(VK_LBUTTON));
    Found = PeekMouse(&Message);
    ok(Found && Message.message == WM_LBUTTONDOWN, "found %d message %#x, expected WM_LBUTTONDOWN\n", Found, Message.message);
    ok(Found && Message.wParam == MK_LBUTTON, "button down wParam %#Ix\n", Message.wParam);
    ok(Found && Message.lParam == MAKELPARAM(52, 61), "button down lParam %#Ix\n", (size_t)Message.lParam);
    ok(Found && Message.time == Time, "button down time %lu, expected %lu\n", Message.time, Time);
    ok(GetKeyState(VK_LBUTTON) & 0x8000, "VK_LBUTTON state %#x after removing the button down\n", (USHORT)GetKeyState(VK_LBUTTON));
    SendMouse(MOUSEEVENTF_LEFTUP, 0, 0, 0, Time + 10);
    Found = PeekMouse(&Message);
    ok(Found && Message.message == WM_LBUTTONUP && Message.wParam == 0, "found %d message %#x wParam %#Ix\n", Found,
       Message.message, Message.wParam);
    SendMouse(MOUSEEVENTF_LEFTDOWN, 0, 0, 0, Time + 20);
    Found = PeekMouse(&Message);
    ok(Found && Message.message == WM_LBUTTONDBLCLK, "found %d message %#x, expected WM_LBUTTONDBLCLK\n", Found,
       Message.message);
    SendMouse(MOUSEEVENTF_LEFTUP, 0, 0, 0, Time + 30);
    SendMouse(MOUSEEVENTF_LEFTDOWN, 0, 0, 0, Time + 40);
    SendMouse(MOUSEEVENTF_LEFTUP, 0, 0, 0, Time + 50);
    Found = PeekMouse(&Message);
    ok(Found && Message.message == WM_LBUTTONUP, "found %d message %#x, expected WM_LBUTTONUP\n", Found, Message.message);
    Found = PeekMouse(&Message);
    ok(Found && Message.message == WM_LBUTTONDOWN, "third click: found %d message %#x, expected WM_LBUTTONDOWN\n", Found,
       Message.message);
    FlushMessages();
    ok(!(GetAsyncKeyState(VK_LBUTTON) & 0x8000), "VK_LBUTTON still down %#x\n", (USHORT)GetAsyncKeyState(VK_LBUTTON));

    SendMouse(MOUSEEVENTF_RIGHTDOWN, 0, 0, 0, Time + 2000);
    Found = PeekMouse(&Message);
    ok(Found && Message.message == WM_RBUTTONDOWN && Message.wParam == MK_RBUTTON, "found %d message %#x wParam %#Ix\n",
       Found, Message.message, Message.wParam);
    SendMouse(MOUSEEVENTF_RIGHTUP, 0, 0, 0, Time + 2010);
    FlushMessages();

    SendMouse(MOUSEEVENTF_WHEEL, 0, 0, (DWORD)-WHEEL_DELTA, Time + 3000);
    Found = PeekMouse(&Message);
    ok(Found && Message.message == WM_MOUSEWHEEL, "found %d message %#x, expected WM_MOUSEWHEEL\n", Found, Message.message);
    ok(Found && Message.hwnd == Window, "wheel window %p, expected %p\n", Message.hwnd, Window);
    ok(Found && Message.wParam == MAKEWPARAM(0, -WHEEL_DELTA), "wheel wParam %#Ix\n", Message.wParam);
    ok(Found && Message.lParam == MAKELPARAM(152, 161), "wheel lParam %#Ix\n", (size_t)Message.lParam);

    MoveTo(450, 150);
    FlushMessages();
    SendMouse(MOUSEEVENTF_WHEEL, 0, 0, WHEEL_DELTA, Time + 3100);
    Found = PeekMouse(&Message);
    ok(Found && Message.message == WM_MOUSEWHEEL, "found %d message %#x, expected WM_MOUSEWHEEL\n", Found, Message.message);
    ok(Found && Message.hwnd == Other, "wheel over the inactive window went to %p, expected %p\n", Message.hwnd, Other);
    ok(GetActiveWindow() == Window, "the wheel activated %p\n", GetActiveWindow());
    MoveTo(152, 161);
    FlushMessages();

    SetCapture(Window);
    MoveTo(450, 150);
    Found = PeekLastMove(&Message);
    ok(Found && Message.hwnd == Window, "captured move: found %d window %p\n", Found, Message.hwnd);
    ok(Found && Message.lParam == MAKELPARAM(350, 50), "captured move lParam %#Ix\n", (size_t)Message.lParam);
    ReleaseCapture();
    FlushMessages();

    MouseActivates = 0;
    SetCursors = 0;
    SendMouse(MOUSEEVENTF_LEFTDOWN, 0, 0, 0, Time + 5000);
    Found = PeekMouse(&Message);
    ok(Found && Message.message == WM_LBUTTONDOWN && Message.hwnd == Other, "click on the other window: found %d message %#x window %p\n",
       Found, Message.message, Message.hwnd);
    ok(MouseActivates == 1, "WM_MOUSEACTIVATE count %u\n", MouseActivates);
    ok(SetCursors >= 1, "WM_SETCURSOR count %u\n", SetCursors);
    ok(GetActiveWindow() == Other, "active %p after the click, expected %p\n", GetActiveWindow(), Other);
    SendMouse(MOUSEEVENTF_LEFTUP, 0, 0, 0, Time + 5010);
    FlushMessages();

    DestroyWindow(Other);
    DestroyWindow(Window);
}

START_TEST(MouseInput)
{
    INPUT Input = { 0 };

    SetLastError(0xdeadbeef);
    Input.type = INPUT_MOUSE;
    ok(SendInput(1, &Input, sizeof(Input) - 1) == 0, "SendInput with a bad size succeeded\n");
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "error %lu\n", GetLastError());

    Test_Position();
    Test_Messages();
    ClipCursor(NULL);
}
