/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a child window being positioned stays relative to a parent that moves meanwhile
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define CLASSNAME L"ChildPosParentMove"

typedef enum _MOVE_ACTION
{
    MoveParent,
    ChangeParent,
    ChangeParentFrame,
    MoveChild,
    ActionCount
} MOVE_ACTION;

static const PCSTR s_ActionNames[ActionCount] = { "parent moves", "parent changes", "parent frame", "child moves" };

static HWND s_Parent, s_Other, s_Child, s_Second, s_Inner, s_Trigger;
static UINT s_Message;
static MOVE_ACTION s_Action;
static LONG s_Hits;

static void
RunAction(void)
{
    const UINT Flags = SWP_NOZORDER | SWP_NOACTIVATE;

    switch (s_Action)
    {
        case MoveParent:
            SetWindowPos(s_Parent, NULL, 200, 150, 0, 0, Flags | SWP_NOSIZE);
            break;

        case ChangeParent:
            SetParent(s_Child, s_Other);
            break;

        case ChangeParentFrame:
            SetWindowLongPtrW(s_Parent, GWL_STYLE, WS_POPUP | WS_VISIBLE | WS_THICKFRAME);
            SetWindowPos(s_Parent, NULL, 0, 0, 0, 0, Flags | SWP_NOSIZE | SWP_NOMOVE | SWP_FRAMECHANGED);
            break;

        case MoveChild:
            SetWindowPos(s_Child, NULL, 33, 44, 0, 0, Flags | SWP_NOSIZE);
            break;

        default:
            break;
    }
}

static LRESULT CALLBACK
WindowProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Window == s_Trigger && Message == s_Message)
    {
        s_Trigger = NULL;
        s_Hits++;
        RunAction();
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static HWND
Create(DWORD Style, INT x, INT y, INT cx, INT cy, HWND Parent)
{
    return CreateWindowW(CLASSNAME, NULL, Style | WS_VISIBLE, x, y, cx, cy, Parent, NULL, NULL, NULL);
}

static BOOL
Setup(DWORD Style)
{
    s_Hits = 0;
    s_Parent = Create(WS_POPUP, 100, 100, 300, 300, NULL);
    s_Other = Create(WS_POPUP, 500, 300, 200, 200, NULL);
    s_Child = Create(WS_CHILD | Style, 10, 20, 50, 60, s_Parent);
    s_Second = Create(WS_CHILD, 90, 100, 30, 40, s_Parent);
    s_Inner = Create(WS_CHILD, 3, 4, 10, 10, s_Child);
    ok(s_Parent && s_Other && s_Child && s_Second && s_Inner, "windows %p %p %p %p %p\n",
       s_Parent, s_Other, s_Child, s_Second, s_Inner);
    return s_Parent && s_Other && s_Child && s_Second && s_Inner;
}

static void
Cleanup(void)
{
    s_Trigger = NULL;
    DestroyWindow(s_Child);
    DestroyWindow(s_Parent);
    DestroyWindow(s_Other);
}

static void
CheckWindow(HWND Window, INT x, INT y, INT cx, INT cy, INT Border, PCSTR Name, PCSTR Step)
{
    RECT Rect, Client;
    POINT Origin = { 0, 0 };
    HWND Parent = GetAncestor(Window, GA_PARENT);

    GetWindowRect(Window, &Rect);
    GetClientRect(Window, &Client);
    ClientToScreen(Window, &Origin);
    ok(Origin.x - Rect.left == Border && Origin.y - Rect.top == Border, "%s, %s: client area at %ld,%ld\n",
       Name, Step, Origin.x - Rect.left, Origin.y - Rect.top);
    ok(Client.right == cx - 2 * Border && Client.bottom == cy - 2 * Border, "%s, %s: client area %ldx%ld\n",
       Name, Step, Client.right, Client.bottom);
    MapWindowPoints(NULL, Parent, (POINT *)&Rect, 2);
    ok(Rect.left == x && Rect.top == y, "%s, %s: at %ld,%ld, expected %d,%d\n", Name, Step, Rect.left, Rect.top, x, y);
    ok(Rect.right - Rect.left == cx && Rect.bottom - Rect.top == cy, "%s, %s: size %ldx%ld, expected %dx%d\n",
       Name, Step, Rect.right - Rect.left, Rect.bottom - Rect.top, cx, cy);
}

static void
TestSetWindowPos(MOVE_ACTION Action, UINT Flags, DWORD Style, PCSTR Name)
{
    BOOL Moves = !(Flags & SWP_NOMOVE), Sizes = !(Flags & SWP_NOSIZE), Ret;
    INT x = Moves ? 15 : 10, y = Moves ? 25 : 20;
    CHAR Step[64];

    if (Setup(Style))
    {
        if (Action == MoveChild)
        {
            x = 33;
            y = 44;
        }
        sprintf(Step, "%s, %s", s_ActionNames[Action], Name);
        s_Message = WM_NCCALCSIZE;
        s_Action = Action;
        s_Trigger = s_Child;
        Ret = SetWindowPos(s_Child, NULL, 15, 25, 70, 80, Flags | SWP_NOZORDER | SWP_NOACTIVATE);
        ok(Ret, "%s: SetWindowPos failed, error %lu\n", Step, GetLastError());
        ok(s_Hits == 1, "%s: %ld actions\n", Step, s_Hits);
        ok(GetAncestor(s_Child, GA_PARENT) == (Action == ChangeParent ? s_Other : s_Parent), "%s: wrong parent\n", Step);
        CheckWindow(s_Child, x, y, Sizes ? 70 : 50, Sizes ? 80 : 60, (Style & WS_BORDER) ? 1 : 0, "child", Step);
        CheckWindow(s_Inner, 3, 4, 10, 10, 0, "inner", Step);
        CheckWindow(s_Second, 90, 100, 30, 40, 0, "second", Step);
    }
    Cleanup();
}

static void
TestDeferWindowPos(UINT Message, PCSTR Step)
{
    const UINT Flags = SWP_NOZORDER | SWP_NOACTIVATE;
    HDWP Defer;

    if (Setup(0))
    {
        s_Message = Message;
        s_Action = MoveParent;
        s_Trigger = s_Second;
        Defer = BeginDeferWindowPos(2);
        Defer = DeferWindowPos(Defer, s_Child, NULL, 15, 25, 70, 80, Flags);
        Defer = DeferWindowPos(Defer, s_Second, NULL, 95, 105, 35, 45, Flags);
        ok(EndDeferWindowPos(Defer), "%s: EndDeferWindowPos failed, error %lu\n", Step, GetLastError());
        ok(s_Hits == 1, "%s: %ld actions\n", Step, s_Hits);
        CheckWindow(s_Child, 15, 25, 70, 80, 0, "child", Step);
        CheckWindow(s_Inner, 3, 4, 10, 10, 0, "inner", Step);
        CheckWindow(s_Second, 95, 105, 35, 45, 0, "second", Step);
    }
    Cleanup();
}

START_TEST(ChildPosParentMove)
{
    WNDCLASSW Class = { 0 };
    MOVE_ACTION Action;

    Class.lpfnWndProc = WindowProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = CLASSNAME;
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed, error %lu\n", GetLastError());

    for (Action = MoveParent; Action <= ChangeParentFrame; Action++)
    {
        TestSetWindowPos(Action, 0, 0, "move and size");
        TestSetWindowPos(Action, SWP_NOMOVE, 0, "size");
        TestSetWindowPos(Action, SWP_NOMOVE | SWP_NOSIZE | SWP_FRAMECHANGED, 0, "frame");
        TestSetWindowPos(Action, 0, WS_BORDER, "border");
    }
    TestSetWindowPos(MoveChild, SWP_NOMOVE | SWP_NOSIZE | SWP_FRAMECHANGED, 0, "frame");

    TestDeferWindowPos(WM_WINDOWPOSCHANGING, "deferred, parent moves before the change");
    TestDeferWindowPos(WM_NCCALCSIZE, "deferred, parent moves in the size calculation");

    UnregisterClassW(CLASSNAME, GetModuleHandleW(NULL));
}
