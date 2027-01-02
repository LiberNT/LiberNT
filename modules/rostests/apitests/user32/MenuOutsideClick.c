/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The owner of a popup menu has the mouse, and the click that ends the menu reaches the window below it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define WM_TRACK (WM_APP + 1)

enum { OwnerWindow, SiblingWindow, OtherWindow, HiddenWindow, WindowCount };

static HWND Windows[WindowCount];
static HANDLE WindowsReady, MenuIdle, MenuDone, ButtonUp;
static INT TrackResult;
static BOOL Recording;
static LONG DownCount[WindowCount], UpCount[WindowCount];
static UINT DownMessage[WindowCount];
static LPARAM DownPosition[WindowCount];

static const struct
{
    const char *Name;
    INT Tracker;
    INT Clicked;
    BOOL Caption;
    DWORD Button;
    UINT Down;
    UINT Up;
    UINT Flags;
} Clicks[] =
{
    { "left on the owner", OwnerWindow, OwnerWindow, FALSE, MOUSEEVENTF_LEFTDOWN, WM_LBUTTONDOWN, WM_LBUTTONUP, 0 },
    { "right on the owner", OwnerWindow, OwnerWindow, FALSE, MOUSEEVENTF_RIGHTDOWN, WM_RBUTTONDOWN, WM_RBUTTONUP, 0 },
    { "left on the owner's caption", OwnerWindow, OwnerWindow, TRUE, MOUSEEVENTF_LEFTDOWN, WM_NCLBUTTONDOWN, WM_NCLBUTTONUP, 0 },
    { "left on a sibling", OwnerWindow, SiblingWindow, FALSE, MOUSEEVENTF_LEFTDOWN, WM_LBUTTONDOWN, WM_LBUTTONUP, 0 },
    { "left on a sibling's caption", OwnerWindow, SiblingWindow, TRUE, MOUSEEVENTF_LEFTDOWN, WM_NCLBUTTONDOWN, WM_NCLBUTTONUP, 0 },
    { "left on another thread", OwnerWindow, OtherWindow, FALSE, MOUSEEVENTF_LEFTDOWN, WM_LBUTTONDOWN, WM_LBUTTONUP, 0 },
    { "right on another thread", OwnerWindow, OtherWindow, FALSE, MOUSEEVENTF_RIGHTDOWN, WM_RBUTTONDOWN, WM_RBUTTONUP, 0 },
    { "left on another thread's caption", OwnerWindow, OtherWindow, TRUE, MOUSEEVENTF_LEFTDOWN, WM_NCLBUTTONDOWN, WM_NCLBUTTONUP, 0 },
    { "right on another thread, right button menu", OwnerWindow, OtherWindow, FALSE, MOUSEEVENTF_RIGHTDOWN, WM_RBUTTONDOWN, WM_RBUTTONUP, TPM_RIGHTBUTTON },
    { "left on another thread, hidden owner", HiddenWindow, OtherWindow, FALSE, MOUSEEVENTF_LEFTDOWN, WM_LBUTTONDOWN, WM_LBUTTONUP, 0 },
};

static INT
IndexOf(HWND Window)
{
    INT Index;

    for (Index = 0; Index < WindowCount; Index++)
    {
        if (Windows[Index] == Window)
            return Index;
    }
    return -1;
}

static LRESULT CALLBACK
WindowProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    INT Index = IndexOf(Window), Item;
    HMENU Menu;
    POINT Point;

    switch (Message)
    {
        case WM_TRACK:
            Menu = CreatePopupMenu();
            for (Item = 1; Item < 4; Item++)
                AppendMenuW(Menu, MF_STRING, Item, L"Item");
            GetCursorPos(&Point);
            TrackResult = TrackPopupMenu(Menu, (UINT)wParam | TPM_RETURNCMD, Point.x, Point.y, 0, Window, NULL);
            DestroyMenu(Menu);
            SetEvent(MenuDone);
            return 0;

        case WM_ENTERIDLE:
            if (wParam == MSGF_MENU)
                SetEvent(MenuIdle);
            return 0;

        case WM_LBUTTONDOWN:
        case WM_RBUTTONDOWN:
        case WM_LBUTTONDBLCLK:
        case WM_RBUTTONDBLCLK:
        case WM_NCLBUTTONDOWN:
        case WM_NCRBUTTONDOWN:
        case WM_NCLBUTTONDBLCLK:
            if (Recording && Index >= 0)
            {
                DownCount[Index]++;
                DownMessage[Index] = Message;
                DownPosition[Index] = lParam;
            }
            return 0;

        case WM_LBUTTONUP:
        case WM_RBUTTONUP:
        case WM_NCLBUTTONUP:
        case WM_NCRBUTTONUP:
            if (Recording && Index >= 0)
                UpCount[Index]++;
            SetEvent(ButtonUp);
            return 0;

        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static HWND
MakeWindow(INT Left, INT Top, DWORD Style)
{
    return CreateWindowExW(WS_EX_TOPMOST, L"MenuOutsideClick", L"MenuOutsideClick", WS_OVERLAPPEDWINDOW | Style, Left, Top,
                           300, 200, NULL, NULL, GetModuleHandleW(NULL), NULL);
}

static DWORD WINAPI
WindowThread(PVOID Parameter)
{
    MSG Msg;

    if (Parameter)
    {
        Windows[OtherWindow] = MakeWindow(420, 40, WS_VISIBLE);
    }
    else
    {
        Windows[OwnerWindow] = MakeWindow(40, 40, WS_VISIBLE);
        Windows[SiblingWindow] = MakeWindow(40, 260, WS_VISIBLE);
        Windows[HiddenWindow] = MakeWindow(420, 260, 0);
    }
    SetEvent(WindowsReady);
    while (GetMessageW(&Msg, NULL, 0, 0) > 0)
        DispatchMessageW(&Msg);
    return 0;
}

static void
Click(DWORD Button, INT x, INT y)
{
    INPUT Input[2] = { { INPUT_MOUSE }, { INPUT_MOUSE } };

    SetCursorPos(x, y);
    Input[0].mi.dwFlags = Button;
    Input[1].mi.dwFlags = Button << 1;
    ok(SendInput(2, Input, sizeof(INPUT)) == 2, "SendInput failed, error %lu\n", GetLastError());
}

static void
TestClick(INT Case, DWORD OwnerThread)
{
    const char *Name = Clicks[Case].Name;
    HWND Tracker = Windows[Clicks[Case].Tracker], Clicked = Windows[Clicks[Case].Clicked];
    GUITHREADINFO Info = { sizeof(Info) };
    POINT Point, Client;
    RECT Rect;
    INT Index;

    /* The owner is the foreground window by a click of its own, away from the later ones */
    ResetEvent(ButtonUp);
    GetWindowRect(Windows[OwnerWindow], &Rect);
    Click(MOUSEEVENTF_LEFTDOWN, Rect.left + 40, Rect.top + 70);
    WaitForSingleObject(ButtonUp, INFINITE);
    if (Tracker != Windows[OwnerWindow])
    {
        AttachThreadInput(GetCurrentThreadId(), OwnerThread, TRUE);
        SetForegroundWindow(Tracker);
        AttachThreadInput(GetCurrentThreadId(), OwnerThread, FALSE);
    }
    ok(GetForegroundWindow() == Tracker, "%s: the foreground window is %p\n", Name, GetForegroundWindow());

    ZeroMemory((PVOID)DownCount, sizeof(DownCount));
    ZeroMemory((PVOID)UpCount, sizeof(UpCount));
    ZeroMemory(DownMessage, sizeof(DownMessage));
    ResetEvent(MenuIdle);
    PostMessageW(Tracker, WM_TRACK, Clicks[Case].Flags, 0);
    WaitForSingleObject(MenuIdle, INFINITE);

    ok(GetGUIThreadInfo(OwnerThread, &Info), "%s: GetGUIThreadInfo failed\n", Name);
    ok(Info.hwndCapture == Tracker, "%s: the capture is %p, expected the owner %p\n", Name, Info.hwndCapture, Tracker);
    ok(Info.hwndMenuOwner == Tracker, "%s: the menu owner is %p\n", Name, Info.hwndMenuOwner);
    ok(Info.flags == (GUI_INMENUMODE | GUI_POPUPMENUMODE), "%s: flags %lx\n", Name, Info.flags);

    Recording = TRUE;
    GetWindowRect(Clicked, &Rect);
    Point.x = Rect.left + 230;
    Point.y = Clicks[Case].Caption ? Rect.top + GetSystemMetrics(SM_CYFRAME) + 6 : Rect.bottom - 40;
    if (Clicks[Case].Caption)
        Point.x = Rect.left + 120;
    ResetEvent(ButtonUp);
    Click(Clicks[Case].Button, Point.x, Point.y);
    WaitForSingleObject(MenuDone, INFINITE);
    WaitForSingleObject(ButtonUp, INFINITE);
    Recording = FALSE;

    ok(TrackResult == 0, "%s: the menu returned %d\n", Name, TrackResult);
    for (Index = 0; Index < WindowCount; Index++)
    {
        ok(DownCount[Index] == (Index == Clicks[Case].Clicked), "%s: window %d got %ld presses\n", Name, Index, DownCount[Index]);
        ok(UpCount[Index] == (Index == Clicks[Case].Clicked), "%s: window %d got %ld releases\n", Name, Index, UpCount[Index]);
    }
    Index = Clicks[Case].Clicked;
    ok(DownMessage[Index] == Clicks[Case].Down, "%s: message %x, expected %x\n", Name, DownMessage[Index], Clicks[Case].Down);
    Client = Point;
    if (!Clicks[Case].Caption)
        ScreenToClient(Clicked, &Client);
    ok(DownPosition[Index] == MAKELPARAM(Client.x, Client.y), "%s: position %Ix, expected %Ix\n", Name,
       (size_t)DownPosition[Index], (size_t)MAKELPARAM(Client.x, Client.y));
    ok(GetGUIThreadInfo(OwnerThread, &Info) && Info.hwndCapture == NULL, "%s: the capture is still %p\n", Name, Info.hwndCapture);
}

START_TEST(MenuOutsideClick)
{
    WNDCLASSW Class = { 0 };
    HANDLE Threads[2];
    DWORD ThreadIds[2];
    POINT Cursor;
    INT Index;

    Class.style = CS_DBLCLKS;
    Class.lpfnWndProc = WindowProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    Class.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    Class.lpszClassName = L"MenuOutsideClick";
    ok(RegisterClassW(&Class) != 0, "RegisterClass failed, error %lu\n", GetLastError());

    GetCursorPos(&Cursor);
    WindowsReady = CreateEventW(NULL, FALSE, FALSE, NULL);
    MenuIdle = CreateEventW(NULL, FALSE, FALSE, NULL);
    MenuDone = CreateEventW(NULL, FALSE, FALSE, NULL);
    ButtonUp = CreateEventW(NULL, FALSE, FALSE, NULL);
    for (Index = 0; Index < 2; Index++)
    {
        Threads[Index] = CreateThread(NULL, 0, WindowThread, (PVOID)(ULONG_PTR)Index, 0, &ThreadIds[Index]);
        ok(Threads[Index] != NULL, "CreateThread failed, error %lu\n", GetLastError());
        WaitForSingleObject(WindowsReady, INFINITE);
    }

    for (Index = 0; Index < _countof(Clicks); Index++)
        TestClick(Index, ThreadIds[0]);

    PostMessageW(Windows[OwnerWindow], WM_CLOSE, 0, 0);
    PostMessageW(Windows[OtherWindow], WM_CLOSE, 0, 0);
    WaitForMultipleObjects(2, Threads, TRUE, INFINITE);
    SetCursorPos(Cursor.x, Cursor.y);
}
