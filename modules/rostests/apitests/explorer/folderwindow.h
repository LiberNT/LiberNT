/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Find a folder window, wait for it and type into it
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

#include "../include/waitlimit.h"

typedef struct _WINDOW_SEARCH
{
    PCWSTR Name;
    HWND Window;
} WINDOW_SEARCH;

typedef struct _WINDOW_CALL
{
    HWND Window;
    HANDLE Answered;
} WINDOW_CALL;

#define WINDOW_LIMIT 300000  /* longer than a client waits for a server, so only a test that fails gets there */

static HANDLE TitleEvent, FrontEvent;
static WINDOW_SEARCH Awaited;

static BOOL CALLBACK FindFolderWindow(HWND Window, LPARAM Parameter)
{
    WINDOW_SEARCH *Search = (WINDOW_SEARCH *)Parameter;
    WCHAR Class[32], Title[MAX_PATH];

    if (IsWindowVisible(Window) && GetClassNameW(Window, Class, ARRAYSIZE(Class)) && !wcscmp(Class, L"CabinetWClass") &&
        InternalGetWindowText(Window, Title, ARRAYSIZE(Title)) && wcsstr(Title, Search->Name))
    {
        Search->Window = Window;
        return FALSE;
    }
    return TRUE;
}

static void CALLBACK OnWindowEvent(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    if (Event == EVENT_SYSTEM_FOREGROUND && Window == Awaited.Window)
        SetEvent(FrontEvent);
    if (Object != OBJID_WINDOW || Awaited.Window)
        return;
    EnumWindows(FindFolderWindow, (LPARAM)&Awaited);
    if (Awaited.Window)
        SetEvent(TitleEvent);
}

/* runs the message loop that delivers the window events until one of the handles is signaled, or nothing happens any more */
static DWORD WaitWithEvents(const HANDLE *Handles, DWORD Count)
{
    ULONGLONG End = GetTickCount64() + WINDOW_LIMIT;
    DWORD Result;
    MSG Message;

    while ((Result = WaitWithMessages(Count, Handles, QS_ALLINPUT, End)) == WAIT_OBJECT_0 + Count)
    {
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
    return Result;
}

static void AwaitWindow(PCWSTR Name)
{
    ResetEvent(TitleEvent);
    Awaited.Name = Name;
    Awaited.Window = NULL;
    EnumWindows(FindFolderWindow, (LPARAM)&Awaited);
    if (Awaited.Window)
        SetEvent(TitleEvent);
}

/* opens a window of its own, in front of all others */
static HWND OpenNamedWindow(PCWSTR File, PCWSTR Parameters, PCWSTR Name)
{
    HANDLE Waits[2] = { TitleEvent, FrontEvent };

    AwaitWindow(Name);
    if (Awaited.Window)
    {
        ok(FALSE, "A window of an earlier run shows %S\n", Name);
        return NULL;
    }
    if ((INT_PTR)ShellExecuteW(NULL, L"open", File, Parameters, NULL, SW_SHOWNORMAL) <= 32 ||
        WaitWithEvents(&Waits[0], 1) != WAIT_OBJECT_0)
    {
        ok(FALSE, "%S does not open, error %lu\n", Name, GetLastError());
        return NULL;
    }
    ResetEvent(FrontEvent);
    if (GetForegroundWindow() != Awaited.Window &&
        (!SetForegroundWindow(Awaited.Window) ||
         (GetForegroundWindow() != Awaited.Window && WaitWithEvents(&Waits[1], 1) != WAIT_OBJECT_0)))
    {
        ok(FALSE, "The window of %S does not come to the front\n", Name);
        PostMessageW(Awaited.Window, WM_CLOSE, 0, 0);
        return NULL;
    }
    return Awaited.Window;
}

static inline HWND OpenFolderWindow(PCWSTR Folder, PCWSTR Name)
{
    return OpenNamedWindow(Folder, NULL, Name);
}

static inline DWORD WINAPI CallWindowThread(PVOID Parameter)
{
    WINDOW_CALL *Call = Parameter;

    SendMessageW(Call->Window, WM_NULL, 0, 0);
    SetEvent(Call->Answered);
    return 0;
}

static void PressKey(WORD Key, WORD Scan, DWORD Flags)
{
    INPUT Input = { INPUT_KEYBOARD };

    Input.ki.wVk = Key;
    Input.ki.wScan = Scan;
    Input.ki.dwFlags = Flags;
    ok(SendInput(1, &Input, sizeof(Input)) == 1, "SendInput failed with error %lu\n", GetLastError());
}

/* everything goes through the input queue, so the window sees it in this order */
static inline void TypeAddress(PCWSTR Text)
{
    PressKey(VK_MENU, 0, 0);
    PressKey('D', 0, 0);
    PressKey('D', 0, KEYEVENTF_KEYUP);
    PressKey(VK_MENU, 0, KEYEVENTF_KEYUP);
    for (; *Text; Text++)
    {
        PressKey(0, *Text, KEYEVENTF_UNICODE);
        PressKey(0, *Text, KEYEVENTF_UNICODE | KEYEVENTF_KEYUP);
    }
    PressKey(VK_RETURN, 0, 0);
    PressKey(VK_RETURN, 0, KEYEVENTF_KEYUP);
}
