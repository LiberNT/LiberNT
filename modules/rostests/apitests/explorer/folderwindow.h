/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Find a folder window, wait for it and type into it
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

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

/* runs the message loop that delivers the window events until one of the handles is signaled */
static DWORD WaitWithEvents(const HANDLE *Handles, DWORD Count)
{
    DWORD Result;
    MSG Message;

    while ((Result = MsgWaitForMultipleObjects(Count, Handles, FALSE, INFINITE, QS_ALLINPUT)) == WAIT_OBJECT_0 + Count)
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
static void TypeAddress(PCWSTR Text)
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
