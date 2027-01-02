/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the messages DefWindowProc passes on or answers for the window
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define RECEIVER_CLASS L"DefWindowProcForwardReceiver"

static UINT ReceivedMessage;
static HWND ReceivedWindow;
static WPARAM ReceivedWParam;
static LPARAM ReceivedLParam;
static HELPINFO ReceivedHelp;
static UINT ReceivedCount;

static
LRESULT
CALLBACK
ReceiverProc(
    HWND Window,
    UINT Message,
    WPARAM WParam,
    LPARAM LParam)
{
    if (Message == WM_MOUSEWHEEL || Message == WM_MOUSEHWHEEL || Message == WM_HELP)
    {
        ReceivedCount++;
        ReceivedMessage = Message;
        ReceivedWindow = Window;
        ReceivedWParam = WParam;
        ReceivedLParam = LParam;
        if (Message == WM_HELP && LParam != 0)
            ReceivedHelp = *(const HELPINFO *)LParam;
        return 0;
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static
VOID
ResetReceived(VOID)
{
    ReceivedCount = 0;
    ReceivedMessage = 0;
    ReceivedWindow = NULL;
    ReceivedWParam = 0;
    ReceivedLParam = 0;
    ZeroMemory(&ReceivedHelp, sizeof(ReceivedHelp));
}

static
VOID
TestWheel(
    HWND Parent,
    HWND Child,
    UINT Message)
{
    WPARAM WParam = MAKEWPARAM(MK_CONTROL, WHEEL_DELTA);
    LPARAM LParam = MAKELPARAM(12, 34);

    ResetReceived();
    DefWindowProcW(Child, Message, WParam, LParam);
    ok(ReceivedCount == 1, "message %04x: the parent got %u messages\n", Message, ReceivedCount);
    ok(ReceivedMessage == Message, "message %04x: the parent got %04x\n", Message, ReceivedMessage);
    ok(ReceivedWindow == Parent, "message %04x: sent to %p, not the parent %p\n", Message, ReceivedWindow, Parent);
    ok(ReceivedWParam == WParam, "message %04x: wParam %Ix\n", Message, ReceivedWParam);
    ok(ReceivedLParam == LParam, "message %04x: lParam %Ix\n", Message, (size_t)ReceivedLParam);
}

static
VOID
TestHelp(
    HWND Source,
    HWND Expected)
{
    HELPINFO Help;

    ZeroMemory(&Help, sizeof(Help));
    Help.cbSize = sizeof(Help);
    Help.iContextType = HELPINFO_WINDOW;
    Help.iCtrlId = 0x1234;
    Help.hItemHandle = Source;
    Help.dwContextId = 0x5678;
    Help.MousePos.x = 56;
    Help.MousePos.y = 78;

    ResetReceived();
    DefWindowProcW(Source, WM_HELP, 0, (LPARAM)&Help);
    ok(ReceivedCount == 1, "WM_HELP of %p: %u messages arrived\n", Source, ReceivedCount);
    ok(ReceivedMessage == WM_HELP, "WM_HELP of %p: %04x arrived\n", Source, ReceivedMessage);
    ok(ReceivedWindow == Expected, "WM_HELP of %p: sent to %p, expected %p\n", Source, ReceivedWindow, Expected);
    ok(ReceivedHelp.cbSize == sizeof(Help), "WM_HELP of %p: cbSize %u\n", Source, ReceivedHelp.cbSize);
    ok(ReceivedHelp.iCtrlId == 0x1234, "WM_HELP of %p: iCtrlId %d\n", Source, ReceivedHelp.iCtrlId);
    ok(ReceivedHelp.hItemHandle == Source, "WM_HELP of %p: hItemHandle %p\n", Source, ReceivedHelp.hItemHandle);
    ok(ReceivedHelp.dwContextId == 0x5678, "WM_HELP of %p: dwContextId %Iu\n", Source,
       (size_t)ReceivedHelp.dwContextId);
    ok(ReceivedHelp.MousePos.x == 56 && ReceivedHelp.MousePos.y == 78, "WM_HELP of %p: MousePos %ld,%ld\n",
       Source, ReceivedHelp.MousePos.x, ReceivedHelp.MousePos.y);
}

START_TEST(DefWindowProcForward)
{
    WNDCLASSW Class;
    HWND Parent;
    HWND Child;
    HWND Owned;
    LRESULT Result;

    ZeroMemory(&Class, sizeof(Class));
    Class.lpfnWndProc = ReceiverProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = RECEIVER_CLASS;
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed %lu\n", GetLastError());

    Parent = CreateWindowExW(0, RECEIVER_CLASS, L"Parent", WS_OVERLAPPEDWINDOW, 0, 0, 200, 200,
                             NULL, NULL, Class.hInstance, NULL);
    ok(Parent != NULL, "parent window not created %lu\n", GetLastError());
    Child = CreateWindowExW(0, RECEIVER_CLASS, L"Child", WS_CHILD | WS_VISIBLE, 0, 0, 50, 50,
                            Parent, NULL, Class.hInstance, NULL);
    ok(Child != NULL, "child window not created %lu\n", GetLastError());
    Owned = CreateWindowExW(0, RECEIVER_CLASS, L"Owned", WS_POPUP, 0, 0, 50, 50,
                            Parent, NULL, Class.hInstance, NULL);
    ok(Owned != NULL, "owned window not created %lu\n", GetLastError());
    if (Parent == NULL || Child == NULL || Owned == NULL)
    {
        skip("no windows\n");
        return;
    }

    TestWheel(Parent, Child, WM_MOUSEWHEEL);
    TestWheel(Parent, Child, WM_MOUSEHWHEEL);

    TestHelp(Child, Parent);
    TestHelp(Owned, Parent);

    Result = DefWindowProcW(Parent, WM_VKEYTOITEM, MAKEWPARAM(VK_DOWN, 0), (LPARAM)Child);
    ok(Result == -1, "WM_VKEYTOITEM returned %Id\n", (INT_PTR)Result);
    Result = DefWindowProcW(Parent, WM_CHARTOITEM, MAKEWPARAM('a', 0), (LPARAM)Child);
    ok(Result == -1, "WM_CHARTOITEM returned %Id\n", (INT_PTR)Result);
    Result = DefWindowProcA(Parent, WM_VKEYTOITEM, MAKEWPARAM(VK_DOWN, 0), (LPARAM)Child);
    ok(Result == -1, "WM_VKEYTOITEM (ANSI) returned %Id\n", (INT_PTR)Result);
    Result = DefWindowProcA(Parent, WM_CHARTOITEM, MAKEWPARAM('a', 0), (LPARAM)Child);
    ok(Result == -1, "WM_CHARTOITEM (ANSI) returned %Id\n", (INT_PTR)Result);

    DestroyWindow(Owned);
    DestroyWindow(Child);
    DestroyWindow(Parent);
    UnregisterClassW(RECEIVER_CLASS, Class.hInstance);
}
