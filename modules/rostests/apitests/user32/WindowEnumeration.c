/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the window lists of EnumChildWindows, EnumThreadWindows, EnumWindows, EnumDesktopWindows and GetDlgItem
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define MAX_LISTED 256

typedef struct _WINDOW_LIST
{
    UINT Count;
    UINT StopAfter;
    HWND Windows[MAX_LISTED];
} WINDOW_LIST, *PWINDOW_LIST;

static BOOL CALLBACK ListWindow(HWND Window, LPARAM Param)
{
    PWINDOW_LIST List = (PWINDOW_LIST)Param;

    if (List->Count < MAX_LISTED)
        List->Windows[List->Count] = Window;
    List->Count++;
    return List->StopAfter == 0 || List->Count < List->StopAfter;
}

static int FindInList(const WINDOW_LIST *List, HWND Window)
{
    UINT Index;

    for (Index = 0; Index < List->Count && Index < MAX_LISTED; Index++)
    {
        if (List->Windows[Index] == Window)
            return (int)Index;
    }
    return -1;
}

static HWND CreateChild(HWND Parent, UINT_PTR Id)
{
    return CreateWindowExW(0, L"Static", L"", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, Parent, (HMENU)Id,
                           GetModuleHandleW(NULL), NULL);
}

START_TEST(WindowEnumeration)
{
    HWND Parent, Popup, Message, A, A1, A2, B, C;
    WINDOW_LIST List;
    BOOL Result;

    Parent = CreateWindowExW(0, L"Static", L"Parent", WS_OVERLAPPEDWINDOW, 0, 0, 200, 200, NULL, NULL,
                             GetModuleHandleW(NULL), NULL);
    ok(Parent != NULL, "CreateWindowEx failed, error %lu\n", GetLastError());
    if (!Parent)
        return;
    A = CreateChild(Parent, 10);
    B = CreateChild(Parent, 20);
    A1 = CreateChild(A, 11);
    A2 = CreateChild(A, 12);
    Popup = CreateWindowExW(0, L"Static", L"Popup", WS_POPUP, 0, 0, 10, 10, Parent, NULL, GetModuleHandleW(NULL), NULL);
    Message = CreateWindowExW(0, L"Static", L"Message", 0, 0, 0, 10, 10, HWND_MESSAGE, NULL, GetModuleHandleW(NULL), NULL);
    ok(A && B && A1 && A2 && Popup && Message, "window creation failed, error %lu\n", GetLastError());

    ok(GetWindow(Parent, GW_CHILD) == A, "first child %p, expected %p\n", GetWindow(Parent, GW_CHILD), A);
    ok(GetWindow(A, GW_HWNDNEXT) == B, "next of A %p, expected %p\n", GetWindow(A, GW_HWNDNEXT), B);

    ZeroMemory(&List, sizeof(List));
    Result = EnumChildWindows(Parent, ListWindow, (LPARAM)&List);
    ok(Result, "EnumChildWindows returned FALSE\n");
    ok(List.Count == 4, "child count %u\n", List.Count);
    ok(List.Windows[0] == A, "child 0 %p, expected A %p\n", List.Windows[0], A);
    ok(List.Windows[1] == A1, "child 1 %p, expected A1 %p\n", List.Windows[1], A1);
    ok(List.Windows[2] == A2, "child 2 %p, expected A2 %p\n", List.Windows[2], A2);
    ok(List.Windows[3] == B, "child 3 %p, expected B %p\n", List.Windows[3], B);

    ZeroMemory(&List, sizeof(List));
    List.StopAfter = 2;
    Result = EnumChildWindows(Parent, ListWindow, (LPARAM)&List);
    ok(!Result, "EnumChildWindows stopped by the callback returned TRUE\n");
    ok(List.Count == 2, "stopped child count %u\n", List.Count);

    ZeroMemory(&List, sizeof(List));
    SetLastError(0xdeadbeef);
    Result = EnumChildWindows(B, ListWindow, (LPARAM)&List);
    ok(!Result, "EnumChildWindows of a window without children returned TRUE\n");
    ok(List.Count == 0, "empty child count %u\n", List.Count);

    ZeroMemory(&List, sizeof(List));
    SetLastError(0xdeadbeef);
    Result = EnumChildWindows((HWND)(ULONG_PTR)0xdead0, ListWindow, (LPARAM)&List);
    ok(!Result, "EnumChildWindows of an invalid window returned TRUE\n");
    ok(GetLastError() == ERROR_INVALID_WINDOW_HANDLE, "EnumChildWindows of an invalid window error %lu\n", GetLastError());
    ok(List.Count == 0, "invalid window count %u\n", List.Count);

    ok(GetDlgItem(Parent, 20) == B, "GetDlgItem 20 %p, expected B %p\n", GetDlgItem(Parent, 20), B);
    ok(GetDlgItem(Parent, 11) == NULL, "GetDlgItem of a grandchild %p\n", GetDlgItem(Parent, 11));
    ok(GetDlgItem(A, 12) == A2, "GetDlgItem 12 %p, expected A2 %p\n", GetDlgItem(A, 12), A2);
    C = CreateChild(Parent, 20);
    ok(C != NULL, "CreateWindowEx failed, error %lu\n", GetLastError());
    ok(GetDlgItem(Parent, 20) == B, "GetDlgItem of a duplicate id %p, expected B %p\n", GetDlgItem(Parent, 20), B);
    SetLastError(0xdeadbeef);
    ok(GetDlgItem(Parent, 99) == NULL, "GetDlgItem of a missing id %p\n", GetDlgItem(Parent, 99));

    ZeroMemory(&List, sizeof(List));
    Result = EnumThreadWindows(GetCurrentThreadId(), ListWindow, (LPARAM)&List);
    ok(Result, "EnumThreadWindows returned FALSE\n");
    ok(FindInList(&List, Parent) >= 0, "EnumThreadWindows misses the parent\n");
    ok(FindInList(&List, Popup) >= 0, "EnumThreadWindows misses the owned popup\n");
    ok(FindInList(&List, A) < 0, "EnumThreadWindows lists a child\n");
    ok(FindInList(&List, Message) < 0, "EnumThreadWindows lists a message-only window\n");
    ok(FindInList(&List, Popup) < FindInList(&List, Parent), "popup at %d, parent at %d\n",
       FindInList(&List, Popup), FindInList(&List, Parent));

    ZeroMemory(&List, sizeof(List));
    SetLastError(0xdeadbeef);
    Result = EnumThreadWindows(0xfffffff0, ListWindow, (LPARAM)&List);
    ok(Result, "EnumThreadWindows of a missing thread returned FALSE\n");
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "EnumThreadWindows error %lu\n", GetLastError());
    ok(List.Count == 0, "missing thread count %u\n", List.Count);

    ZeroMemory(&List, sizeof(List));
    Result = EnumWindows(ListWindow, (LPARAM)&List);
    ok(Result, "EnumWindows returned FALSE\n");
    ok(FindInList(&List, Parent) >= 0, "EnumWindows misses the parent\n");
    ok(FindInList(&List, Popup) >= 0, "EnumWindows misses the owned popup\n");
    ok(FindInList(&List, A) < 0, "EnumWindows lists a child\n");
    ok(FindInList(&List, Message) < 0, "EnumWindows lists a message-only window\n");
    ok(FindInList(&List, GetDesktopWindow()) < 0, "EnumWindows lists the desktop window\n");

    ZeroMemory(&List, sizeof(List));
    Result = EnumDesktopWindows(NULL, ListWindow, (LPARAM)&List);
    ok(Result, "EnumDesktopWindows(NULL) returned FALSE\n");
    ok(FindInList(&List, Parent) >= 0, "EnumDesktopWindows(NULL) misses the parent\n");
    ok(FindInList(&List, A) < 0, "EnumDesktopWindows(NULL) lists a child\n");

    ZeroMemory(&List, sizeof(List));
    Result = EnumDesktopWindows(GetThreadDesktop(GetCurrentThreadId()), ListWindow, (LPARAM)&List);
    ok(Result, "EnumDesktopWindows returned FALSE, error %lu\n", GetLastError());
    ok(FindInList(&List, Parent) >= 0, "EnumDesktopWindows misses the parent\n");
    ok(FindInList(&List, Popup) >= 0, "EnumDesktopWindows misses the owned popup\n");
    ok(FindInList(&List, A) < 0, "EnumDesktopWindows lists a child\n");

    ZeroMemory(&List, sizeof(List));
    Result = EnumChildWindows(GetDesktopWindow(), ListWindow, (LPARAM)&List);
    ok(Result, "EnumChildWindows of the desktop returned FALSE\n");
    ok(FindInList(&List, Parent) >= 0, "EnumChildWindows of the desktop misses the parent\n");
    ok(FindInList(&List, A1) > FindInList(&List, Parent), "A1 at %d, parent at %d\n",
       FindInList(&List, A1), FindInList(&List, Parent));
    ok(FindInList(&List, Message) < 0, "EnumChildWindows of the desktop lists a message-only window\n");

    DestroyWindow(A);
    ZeroMemory(&List, sizeof(List));
    Result = EnumChildWindows(Parent, ListWindow, (LPARAM)&List);
    ok(Result, "EnumChildWindows returned FALSE\n");
    ok(List.Count == 2, "child count after destroy %u\n", List.Count);
    ok(List.Windows[0] == B, "child 0 after destroy %p, expected B %p\n", List.Windows[0], B);
    ok(List.Windows[1] == C, "child 1 after destroy %p, expected C %p\n", List.Windows[1], C);

    DestroyWindow(Message);
    DestroyWindow(Parent);
    ok(!IsWindow(Popup), "the owned popup survives its owner\n");
}
