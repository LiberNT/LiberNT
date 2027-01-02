/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Windows of the classes of the window manager, and the constant answers of the default procedure
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "precomp.h"
#include <winnls.h>
#include <dbt.h>

#define SUPER_CLASS L"LiberNTSystemClassSuper"
#define ANSWER_CLASS L"LiberNTDefaultAnswer"

static const struct
{
    PCWSTR Name;
    BOOL CloseDestroys;
    LRESULT Erase;
} Classes[] =
{
    { L"#32769", FALSE, TRUE },
    { L"Message", TRUE, FALSE },
    { L"#32772", TRUE, FALSE },
};

static const struct
{
    UINT Message;
    WPARAM wParam;
    LPARAM lParam;
    LRESULT Result;
} Answers[] =
{
    { WM_DEVICECHANGE, 0, 0, TRUE },
    { WM_DEVICECHANGE, DBT_DEVNODES_CHANGED, 0, TRUE },
    { WM_DEVICECHANGE, DBT_DEVICEQUERYREMOVE, 0, TRUE },
    { WM_POWERBROADCAST, PBT_APMSUSPEND, 0, TRUE },
    { WM_POWERBROADCAST, PBT_APMRESUMEAUTOMATIC, 0, TRUE },
    { WM_NOTIFYFORMAT, 0, 0, 0 },
    { WM_NOTIFYFORMAT, 0, NF_REQUERY, 0 },
    { WM_QUERYENDSESSION, 0, 0, TRUE },
    { WM_TIMECHANGE, 0, 0, 0 },
    { WM_USER, 0, 0, 0 },
};

static HWND
NewWindow(BOOL Ansi, PCWSTR Class, DWORD Style, HWND Parent)
{
    CHAR Name[64];

    if (!Ansi)
        return CreateWindowExW(0, Class, L"name", Style, 5, 6, 70, 80, Parent, NULL, GetModuleHandleW(NULL), NULL);
    WideCharToMultiByte(CP_ACP, 0, Class, -1, Name, _countof(Name), NULL, NULL);
    return CreateWindowExA(0, Name, "name", Style, 5, 6, 70, 80, Parent, NULL, GetModuleHandleW(NULL), NULL);
}

static void
TestWindow(UINT Index, BOOL Ansi, DWORD Style, HWND Parent)
{
    PCWSTR Class = Classes[Index].Name;
    WCHAR Text[32];
    LRESULT Result;
    HWND Window;
    HDC Dc;

    winetest_push_context("%ls style %lx %s", Class, Style, Ansi ? "ANSI" : "Unicode");
    Window = NewWindow(Ansi, Class, Style, Parent);
    ok(Window != NULL, "no window, error %lu\n", GetLastError());
    if (Window == NULL)
    {
        winetest_pop_context();
        return;
    }
    ok(IsWindowUnicode(Window), "the window is not a Unicode window\n");
    ok(GetParent(Window) == Parent, "got parent %p\n", GetParent(Window));
    ok(GetClassNameW(Window, Text, _countof(Text)) != 0 && !wcscmp(Text, Class), "got class %ls\n", Text);
    ok(GetWindowTextW(Window, Text, _countof(Text)) == 4 && !wcscmp(Text, L"name"), "got text %ls\n", Text);
    ok(SetWindowTextW(Window, L"changed"), "the text was not set\n");
    ok(GetWindowTextW(Window, Text, _countof(Text)) == 7 && !wcscmp(Text, L"changed"), "got text %ls\n", Text);

    Dc = GetDC(Window);
    Result = SendMessageW(Window, WM_ERASEBKGND, (WPARAM)Dc, 0);
    ok(Result == Classes[Index].Erase, "WM_ERASEBKGND returned %Id\n", Result);
    ReleaseDC(Window, Dc);
    ok(SendMessageW(Window, WM_NCHITTEST, 0, MAKELPARAM(-100, -100)) == HTNOWHERE, "a point outside was hit\n");
    ok(SendMessageW(Window, WM_USER, 1, 2) == 0, "WM_USER was answered\n");
    ok(SendMessageW(Window, WM_QUERYENDSESSION, 0, 0) == TRUE, "WM_QUERYENDSESSION was refused\n");

    Result = Ansi ? SendMessageA(Window, WM_CLOSE, 0, 0) : SendMessageW(Window, WM_CLOSE, 0, 0);
    ok(Result == 0, "WM_CLOSE returned %Id\n", Result);
    ok(IsWindow(Window) == !Classes[Index].CloseDestroys, "after WM_CLOSE the window %s\n",
       IsWindow(Window) ? "is still there" : "is gone");
    if (IsWindow(Window))
    {
        ok(DestroyWindow(Window), "DestroyWindow failed with %lu\n", GetLastError());
        ok(!IsWindow(Window), "the window is still there\n");
    }
    winetest_pop_context();
}

static WNDPROC SystemProc;

static LRESULT CALLBACK
SuperProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    return CallWindowProcW(SystemProc, Window, Message, wParam, lParam);
}

static void
TestSuperclass(UINT Index)
{
    WNDCLASSEXW Class = { sizeof(Class) };
    RECT Rect;
    HWND Window;

    winetest_push_context("class made from %ls", Classes[Index].Name);
    ok(GetClassInfoExW(NULL, Classes[Index].Name, &Class), "GetClassInfoEx failed with %lu\n", GetLastError());
    SystemProc = Class.lpfnWndProc;
    Class.lpfnWndProc = SuperProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = SUPER_CLASS;
    ok(RegisterClassExW(&Class) != 0, "RegisterClassEx failed with %lu\n", GetLastError());
    Window = NewWindow(FALSE, SUPER_CLASS, WS_POPUP, NULL);
    ok(Window != NULL, "no window, error %lu\n", GetLastError());
    if (Window != NULL)
    {
        GetWindowRect(Window, &Rect);
        ok(Rect.left == 5 && Rect.top == 6 && Rect.right == 75 && Rect.bottom == 86, "created at %s\n",
           wine_dbgstr_rect(&Rect));
        ok(SetWindowPos(Window, NULL, 30, 40, 50, 60, SWP_NOZORDER | SWP_NOACTIVATE), "SetWindowPos failed\n");
        GetWindowRect(Window, &Rect);
        ok(Rect.left == 30 && Rect.top == 40 && Rect.right == 80 && Rect.bottom == 100, "moved to %s\n",
           wine_dbgstr_rect(&Rect));
        ok(GetWindowTextLengthW(Window) == 4, "got text length %d\n", GetWindowTextLengthW(Window));
        ok(DestroyWindow(Window), "DestroyWindow failed with %lu\n", GetLastError());
    }
    ok(UnregisterClassW(SUPER_CLASS, Class.hInstance), "UnregisterClass failed with %lu\n", GetLastError());
    winetest_pop_context();
}

static void
TestMenuWindow(void)
{
    HWND Window = NewWindow(TRUE, L"#32768", WS_POPUP, NULL);

    ok(Window != NULL, "no menu window, error %lu\n", GetLastError());
    ok(IsWindowUnicode(Window), "the menu window is not a Unicode window\n");
    DestroyWindow(Window);
}

static void
TestAnswers(BOOL Ansi)
{
    WNDCLASSW Class = { 0 };
    LRESULT Result;
    HWND Window;
    UINT i;

    Class.lpfnWndProc = Ansi ? DefWindowProcA : DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = ANSWER_CLASS;
    ok(RegisterClassW(&Class) != 0, "RegisterClass failed with %lu\n", GetLastError());
    Window = NewWindow(Ansi, ANSWER_CLASS, WS_POPUP, NULL);
    ok(Window != NULL, "no window, error %lu\n", GetLastError());
    for (i = 0; i < _countof(Answers); i++)
    {
        Result = Ansi ? DefWindowProcA(Window, Answers[i].Message, Answers[i].wParam, Answers[i].lParam) :
                        DefWindowProcW(Window, Answers[i].Message, Answers[i].wParam, Answers[i].lParam);
        ok(Result == Answers[i].Result, "%s message %04x(%Ix, %Ix) returned %Ix, expected %Ix\n",
           Ansi ? "ANSI" : "Unicode", Answers[i].Message, Answers[i].wParam, Answers[i].lParam, Result,
           Answers[i].Result);
    }
    DestroyWindow(Window);
    UnregisterClassW(ANSWER_CLASS, Class.hInstance);
}

START_TEST(SystemClassWindow)
{
    HWND Parent = CreateWindowExW(0, L"Static", L"parent", WS_POPUP, 10, 20, 300, 200, NULL, NULL, NULL, NULL);
    UINT i, Ansi;

    ok(Parent != NULL, "no parent, error %lu\n", GetLastError());
    for (i = 0; i < _countof(Classes); i++)
    {
        for (Ansi = FALSE; Ansi <= TRUE; Ansi++)
        {
            TestWindow(i, Ansi, WS_POPUP, NULL);
            TestWindow(i, Ansi, WS_OVERLAPPEDWINDOW, NULL);
            TestWindow(i, Ansi, WS_CHILD, Parent);
        }
        TestSuperclass(i);
    }
    TestMenuWindow();
    TestAnswers(FALSE);
    TestAnswers(TRUE);
    DestroyWindow(Parent);
}
