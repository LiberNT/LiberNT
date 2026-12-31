/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the window procedure that is left when a window subclass is removed
 * COPYRIGHT:   Copyright 2027 Takayoshi Kawamorita
 */

#include <apitest.h>
#include <wingdi.h>
#include <winuser.h>
#include <commctrl.h>

#define WM_REMOVE (WM_USER + 1)
#define WM_COUNT (WM_USER + 2)

static UINT Counted[3];
static WNDPROC AfterRestore;

static LRESULT CALLBACK WindowProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_COUNT)
        Counted[0]++;
    return DefWindowProcW(Window, Message, wParam, lParam);
}

/* Set on the window before the subclass */
static LRESULT CALLBACK LowerProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_COUNT)
        Counted[1]++;
    return CallWindowProcW(WindowProc, Window, Message, wParam, lParam);
}

static WNDPROC BelowUpper;

/* Set on the window after the subclass */
static LRESULT CALLBACK UpperProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    static UINT Depth;
    LRESULT Result;

    if (Message == WM_COUNT)
        Counted[2]++;
    /* The subclass must not call back up */
    if (Depth > 0)
        return 0;
    Depth++;
    Result = CallWindowProcW(BelowUpper, Window, Message, wParam, lParam);
    Depth--;
    return Result;
}

static LRESULT CALLBACK SubclassProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam, UINT_PTR Id, DWORD_PTR Data)
{
    if (Message == WM_REMOVE)
    {
        if (AfterRestore)
            SetWindowLongPtrW(Window, GWLP_WNDPROC, (LONG_PTR)AfterRestore);
        ok(RemoveWindowSubclass(Window, SubclassProc, Id), "RemoveWindowSubclass failed\n");
        return 0;
    }
    return DefSubclassProc(Window, Message, wParam, lParam);
}

static void TestRemoval(BOOL Inside, BOOL Restore, BOOL Upper)
{
    WNDPROC Expected = Upper ? UpperProc : Restore ? WindowProc : LowerProc, Left;
    HWND Window;

    Window = CreateWindowExW(0, L"WindowSubclassTest", NULL, 0, 0, 0, 10, 10, HWND_MESSAGE, NULL, GetModuleHandleW(NULL), NULL);
    ok(Window != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (!Window)
        return;

    SetWindowLongPtrW(Window, GWLP_WNDPROC, (LONG_PTR)LowerProc);
    ok(SetWindowSubclass(Window, SubclassProc, 1, 0), "SetWindowSubclass failed\n");
    if (Upper)
        BelowUpper = (WNDPROC)SetWindowLongPtrW(Window, GWLP_WNDPROC, (LONG_PTR)UpperProc);

    AfterRestore = Restore && Inside ? WindowProc : NULL;
    if (Inside)
    {
        SendMessageW(Window, WM_REMOVE, 0, 0);
    }
    else
    {
        if (Restore)
            SetWindowLongPtrW(Window, GWLP_WNDPROC, (LONG_PTR)WindowProc);
        ok(RemoveWindowSubclass(Window, SubclassProc, 1), "RemoveWindowSubclass failed\n");
    }

    Left = (WNDPROC)GetWindowLongPtrW(Window, GWLP_WNDPROC);
    ok(Left == Expected, "inside %d, restore %d, upper %d: the window procedure is %s\n", Inside, Restore, Upper,
       Left == WindowProc ? "the first" : Left == LowerProc ? "the lower" : Left == UpperProc ? "the upper" : "another");

    ZeroMemory(Counted, sizeof(Counted));
    SendMessageW(Window, WM_COUNT, 0, 0);
    ok(Counted[0] == 1, "inside %d, restore %d, upper %d: the window got the message %u times\n", Inside, Restore, Upper, Counted[0]);
    ok(Counted[1] == (Restore ? 0 : 1), "inside %d, restore %d, upper %d: the lower procedure got the message %u times\n", Inside, Restore, Upper, Counted[1]);
    ok(Counted[2] == (Upper ? 1 : 0), "inside %d, restore %d, upper %d: the upper procedure got the message %u times\n", Inside, Restore, Upper, Counted[2]);

    DestroyWindow(Window);
}

static LRESULT CALLBACK CountingSubclassProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam, UINT_PTR Id, DWORD_PTR Data)
{
    if (Message == WM_COUNT)
        ++*(UINT *)Data;
    return DefSubclassProc(Window, Message, wParam, lParam);
}

static void TestSecondSubclass(BOOL Upper)
{
    UINT Seen = 0;
    HWND Window;

    Window = CreateWindowExW(0, L"WindowSubclassTest", NULL, 0, 0, 0, 10, 10, HWND_MESSAGE, NULL, GetModuleHandleW(NULL), NULL);
    ok(Window != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (!Window)
        return;

    SetWindowLongPtrW(Window, GWLP_WNDPROC, (LONG_PTR)LowerProc);
    ok(SetWindowSubclass(Window, CountingSubclassProc, 1, (DWORD_PTR)&Seen), "SetWindowSubclass failed\n");
    BelowUpper = (WNDPROC)SetWindowLongPtrW(Window, GWLP_WNDPROC, (LONG_PTR)(Upper ? UpperProc : WindowProc));
    ok(RemoveWindowSubclass(Window, CountingSubclassProc, 1), "RemoveWindowSubclass failed\n");
    ok(SetWindowSubclass(Window, CountingSubclassProc, 1, (DWORD_PTR)&Seen), "SetWindowSubclass failed the second time\n");

    ZeroMemory(Counted, sizeof(Counted));
    SendMessageW(Window, WM_COUNT, 0, 0);
    /* Without the upper procedure, the window procedure was replaced and nothing calls the subclass */
    ok(Seen == (Upper ? 1 : 0), "upper %d: the second subclass got the message %u times\n", Upper, Seen);
    ok(Counted[0] == 1, "upper %d: the window got the message %u times\n", Upper, Counted[0]);
    ok(Counted[2] == (Upper ? 1 : 0), "upper %d: the upper procedure got the message %u times\n", Upper, Counted[2]);
    ok(RemoveWindowSubclass(Window, CountingSubclassProc, 1), "RemoveWindowSubclass failed the second time\n");

    if (Upper)
    {
        SetWindowLongPtrW(Window, GWLP_WNDPROC, (LONG_PTR)BelowUpper);
        SendMessageW(Window, WM_COUNT, 0, 0);
        ok((WNDPROC)GetWindowLongPtrW(Window, GWLP_WNDPROC) == LowerProc, "the lower procedure is not back after the upper one is gone\n");
    }
    DestroyWindow(Window);
}

START_TEST(WindowSubclass)
{
    WNDCLASSW Class = { 0 };

    Class.lpfnWndProc = WindowProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"WindowSubclassTest";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed: %lu\n", GetLastError());

    TestRemoval(FALSE, FALSE, FALSE);
    TestRemoval(TRUE, FALSE, FALSE);
    TestRemoval(FALSE, TRUE, FALSE);
    TestRemoval(TRUE, TRUE, FALSE);
    TestRemoval(FALSE, FALSE, TRUE);
    TestRemoval(TRUE, FALSE, TRUE);
    TestSecondSubclass(FALSE);
    TestSecondSubclass(TRUE);

    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
