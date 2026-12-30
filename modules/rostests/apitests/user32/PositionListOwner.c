/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test a window position list that loses its owner while it is carried out
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef enum
{
    KeepOwner,
    EndOwner,
    EndListAgain
} CHANGING_ACTION;

static CHANGING_ACTION Action;
static HDWP List, Second;
static HANDLE Created, Leave, Owner;
static HWND Window;
static UINT Changing;
static BOOL Nested;
static HDWP Deferred;
static DWORD DeferError;

static DWORD
CountObjects(void)
{
    return GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS);
}

static DWORD WINAPI
OwnerThread(PVOID Parameter)
{
    List = BeginDeferWindowPos(1);
    SetEvent(Created);
    WaitForSingleObject(Leave, INFINITE);
    return 0;
}

static LRESULT CALLBACK
WindowProc(HWND hwnd, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_WINDOWPOSCHANGING && Action != KeepOwner && Changing++ == 0)
    {
        SetLastError(0xdeadbeef);
        Deferred = DeferWindowPos(List, hwnd, NULL, 1, 2, 3, 4, SWP_NOZORDER | SWP_NOACTIVATE);
        DeferError = GetLastError();
        if (Action == EndListAgain)
            Nested = EndDeferWindowPos(List);
        SetEvent(Leave);
        WaitForSingleObject(Owner, INFINITE);
        Second = BeginDeferWindowPos(1);
    }
    return DefWindowProcW(hwnd, Message, wParam, lParam);
}

static void
TestList(CHANGING_ACTION Test, const char *Name)
{
    DWORD Count = CountObjects();
    RECT Rect;
    BOOL Ret;

    winetest_push_context("%s", Name);
    Action = KeepOwner;
    SetWindowPos(Window, NULL, 0, 0, 10, 10, SWP_NOZORDER | SWP_NOACTIVATE);
    List = Second = NULL;
    Nested = -1;
    Changing = 0;
    Owner = CreateThread(NULL, 0, OwnerThread, NULL, 0, NULL);
    ok(Owner != NULL, "CreateThread failed with %lu\n", GetLastError());
    if (!Owner)
    {
        winetest_pop_context();
        return;
    }
    WaitForSingleObject(Created, INFINITE);
    ok(List != NULL, "no list was created\n");

    Action = Test;
    List = DeferWindowPos(List, Window, NULL, 30, 40, 50, 60, SWP_NOZORDER | SWP_NOACTIVATE);
    ok(List != NULL, "DeferWindowPos failed with %lu\n", GetLastError());
    SetLastError(0xdeadbeef);
    Ret = EndDeferWindowPos(List);
    ok(Ret == TRUE, "EndDeferWindowPos gave %d, error %lu\n", Ret, GetLastError());
    Action = KeepOwner;
    if (Test == KeepOwner)
    {
        SetEvent(Leave);
        WaitForSingleObject(Owner, INFINITE);
    }
    else
    {
        ok(Changing != 0, "the window got no WM_WINDOWPOSCHANGING\n");
        ok(Deferred == NULL, "a window was added to the list while it ran\n");
        ok(DeferError == ERROR_INVALID_DWP_HANDLE, "adding a window gave error %lu\n", DeferError);
    }
    if (Test == EndListAgain)
        ok(Nested == FALSE, "the list was carried out again while it ran: %d\n", Nested);
    CloseHandle(Owner);

    GetWindowRect(Window, &Rect);
    ok(Rect.left == 30 && Rect.top == 40 && Rect.right == 80 && Rect.bottom == 100, "the window is at %s\n",
       wine_dbgstr_rect(&Rect));

    if (Test != KeepOwner)
    {
        ok(Second != NULL, "no second list was created\n");
        Second = DeferWindowPos(Second, Window, NULL, 5, 6, 7, 8, SWP_NOZORDER | SWP_NOACTIVATE);
        ok(Second != NULL, "the second list is gone, error %lu\n", GetLastError());
        ok(EndDeferWindowPos(Second), "the second list was not carried out, error %lu\n", GetLastError());
        GetWindowRect(Window, &Rect);
        ok(Rect.left == 5 && Rect.top == 6 && Rect.right == 12 && Rect.bottom == 14, "the second list left the window at %s\n",
           wine_dbgstr_rect(&Rect));
    }
    ok(CountObjects() == Count, "%lu objects instead of %lu\n", CountObjects(), Count);
    winetest_pop_context();
}

START_TEST(PositionListOwner)
{
    WNDCLASSW Class = { 0 };

    Class.lpfnWndProc = WindowProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"PositionListOwner";
    ok(RegisterClassW(&Class) != 0, "RegisterClass failed with %lu\n", GetLastError());
    Window = CreateWindowExW(WS_EX_TOOLWINDOW, Class.lpszClassName, NULL, WS_POPUP, 0, 0, 10, 10, NULL, NULL, Class.hInstance, NULL);
    ok(Window != NULL, "CreateWindowEx failed with %lu\n", GetLastError());
    Created = CreateEventW(NULL, FALSE, FALSE, NULL);
    Leave = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(Created && Leave, "CreateEvent failed with %lu\n", GetLastError());
    if (Window && Created && Leave)
    {
        TestList(KeepOwner, "the owner stays");
        TestList(EndOwner, "the owner ends");
        TestList(EndListAgain, "ended a second time");
    }
    CloseHandle(Created);
    CloseHandle(Leave);
    DestroyWindow(Window);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
