/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The folder window lists the menu of a breadcrumb on a thread of its own
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <strsafe.h>
#include "heldfolder.h"
#include "../include/waitlimit.h"

#define IDC_CRUMB_CHEVRON 0x300
#define IDC_CRUMB_ROOT 0x400

static HANDLE Listed, Menu, Closed;
static HWND Window, MenuWindow;
static DWORD WindowThread;
static LONG Menus;

static BOOL CALLBACK FindBand(HWND Child, LPARAM Parameter)
{
    WCHAR Class[40];

    if (GetClassNameW(Child, Class, ARRAYSIZE(Class)) && !wcscmp(Class, L"LiberNTExplorerAddressBand"))
    {
        *(HWND *)Parameter = FindWindowExW(Child, NULL, TOOLBARCLASSNAMEW, NULL);
        return FALSE;
    }
    return TRUE;
}

static HWND Toolbar(void)
{
    HWND Bar = NULL;

    EnumChildWindows(Window, FindBand, (LPARAM)&Bar);
    return Bar;
}

static int LastChevron(void)
{
    HWND Bar = Toolbar();
    int Index = 0;

    while (Bar && SendMessageW(Bar, TB_COMMANDTOINDEX, IDC_CRUMB_CHEVRON + Index, 0) >= 0)
        Index++;
    return IDC_CRUMB_CHEVRON + Index - 1;
}

static void CALLBACK OnWindowEvent(HWINEVENTHOOK Hook, DWORD Event, HWND Changed, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    WCHAR Class[32], Title[MAX_PATH];

    if (Event == EVENT_SYSTEM_MENUPOPUPSTART && Window && Thread == WindowThread)
    {
        MenuWindow = Changed;
        Menus++;
        SetEvent(Menu);
    }
    if (Object != OBJID_WINDOW || Child != CHILDID_SELF)
        return;
    if (Event == EVENT_OBJECT_DESTROY && Changed == Window)
        SetEvent(Closed);
    if ((Event == EVENT_OBJECT_NAMECHANGE || Event == EVENT_OBJECT_SHOW) && !Window && IsWindowVisible(Changed) &&
        GetClassNameW(Changed, Class, ARRAYSIZE(Class)) && !wcscmp(Class, L"CabinetWClass") &&
        InternalGetWindowText(Changed, Title, ARRAYSIZE(Title)) && wcsstr(Title, L"Held folder"))
    {
        Window = Changed;
        WindowThread = GetWindowThreadProcessId(Window, NULL);
        SetEvent(Listed);
    }
}

static BOOL Await(HANDLE Handle, PCSTR What)
{
    ULONGLONG End = GetTickCount64() + WAIT_LIMIT;
    DWORD Result;
    MSG Message;

    while ((Result = WaitWithMessages(1, &Handle, QS_ALLINPUT, End)) == WAIT_OBJECT_0 + 1)
    {
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
    ok(Result == WAIT_OBJECT_0, "%s, %lu\n", What, Result);
    return Result == WAIT_OBJECT_0;
}

static void Click(int Command)
{
    HWND Bar = Toolbar();

    ok(PostMessageW(GetParent(Bar), WM_COMMAND, Command, (LPARAM)Bar), "PostMessageW failed with error %lu\n", GetLastError());
}

static LSTATUS SetText(PCWSTR Key, PCWSTR Name, PCWSTR Text)
{
    return RegSetKeyValueW(HKEY_LOCAL_MACHINE, Key, Name, REG_SZ, Text, (DWORD)(wcslen(Text) + 1) * sizeof(WCHAR));
}

START_TEST(BreadcrumbWait)
{
    WCHAR Module[MAX_PATH], Temp[MAX_PATH], Folder[MAX_PATH], First[MAX_PATH], Second[MAX_PATH];
    DWORD Attributes = 0xA0000000 | 0x08000000;
    HELD_FOLDER_DATA *Data = NULL;
    HANDLE Go = NULL, Asked = NULL, Section = NULL;
    HWINEVENTHOOK Hook;
    int Chevron;
    HMENU Items;

    GetModuleFileNameW(NULL, Module, ARRAYSIZE(Module));
    *wcsrchr(Module, L'\\') = UNICODE_NULL;
    StringCchCatW(Module, ARRAYSIZE(Module), L"\\heldfolder.dll");
    if (GetFileAttributesW(Module) == INVALID_FILE_ATTRIBUTES ||
        SetText(HELD_FOLDER_KEY, NULL, L"Held folder") != ERROR_SUCCESS)
    {
        skip("heldfolder.dll cannot be registered\n");
        return;
    }
    SetText(HELD_FOLDER_KEY L"\\InprocServer32", NULL, Module);
    SetText(HELD_FOLDER_KEY L"\\InprocServer32", L"ThreadingModel", L"Apartment");
    RegSetKeyValueW(HKEY_LOCAL_MACHINE, HELD_FOLDER_KEY L"\\ShellFolder", L"Attributes", REG_DWORD, &Attributes, sizeof(Attributes));
    GetTempPathW(ARRAYSIZE(Temp), Temp);
    StringCchPrintfW(Folder, ARRAYSIZE(Folder), L"%slntheldfolder", Temp);
    StringCchPrintfW(First, ARRAYSIZE(First), L"%s\\first", Folder);
    StringCchPrintfW(Second, ARRAYSIZE(Second), L"%s\\second", Folder);
    SetText(HELD_FOLDER_KEY, HELD_FOLDER_PATH, Folder);
    CreateDirectoryW(Folder, NULL);
    CreateDirectoryW(First, NULL);
    CreateDirectoryW(Second, NULL);

    Listed = CreateEventW(NULL, TRUE, FALSE, NULL);
    Menu = CreateEventW(NULL, FALSE, FALSE, NULL);
    Closed = CreateEventW(NULL, TRUE, FALSE, NULL);
    Hook = SetWinEventHook(EVENT_MIN, EVENT_OBJECT_NAMECHANGE, NULL, OnWindowEvent, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    ok(Hook != NULL, "SetWinEventHook failed with error %lu\n", GetLastError());
    if (!Hook)
        goto Cleanup;
    if ((INT_PTR)ShellExecuteW(NULL, L"open", L"explorer.exe", L"shell:::" HELD_FOLDER_CLSID, NULL, SW_SHOWNORMAL) <= 32)
    {
        ok(FALSE, "ShellExecuteW failed\n");
        goto Cleanup;
    }
    if (!Await(Listed, "The folder does not open"))
        goto Cleanup;
    Chevron = LastChevron();
    trace("window %p, toolbar %p, chevron 0x%x\n", Window, Toolbar(), Chevron);

    Section = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(*Data), HELD_FOLDER_SECTION);
    if (Section)
        Data = MapViewOfFile(Section, FILE_MAP_WRITE, 0, 0, sizeof(*Data));
    Asked = CreateEventW(NULL, FALSE, FALSE, HELD_FOLDER_ASKED);
    Go = CreateEventW(NULL, TRUE, FALSE, HELD_FOLDER_GO);
    ok(Toolbar() && Chevron >= IDC_CRUMB_CHEVRON && Data && Asked && Go, "No toolbar, data or events, error %lu\n", GetLastError());
    if (!Toolbar() || Chevron < IDC_CRUMB_CHEVRON || !Data || !Asked || !Go)
        goto Cleanup;

    Click(Chevron);
    if (!Await(Asked, "The folder was not asked"))
        goto Cleanup;
    ok(Data->Thread != WindowThread, "The thread of the window waits for the folder\n");
    ok(Menus == 0, "%ld menus before the folder answered\n", Menus);
    SetEvent(Go);
    if (!Await(Menu, "No menu came up"))
        goto Cleanup;
    Items = (HMENU)SendMessageW(MenuWindow, MN_GETHMENU, 0, 0);
    ok(GetMenuItemCount(Items) == 2, "%d items\n", GetMenuItemCount(Items));
    SendMessageW(GetParent(Toolbar()), WM_CANCELMODE, 0, 0);
    ok(Menus == 1, "%ld menus\n", Menus);

    if (Data->Thread != WindowThread)
    {
        /* the address is edited before the folder answers: no menu */
        ResetEvent(Go);
        Click(Chevron);
        if (!Await(Asked, "The folder was not asked again"))
            goto Cleanup;
        SendMessageW(GetParent(Toolbar()), WM_COMMAND, IDC_CRUMB_ROOT, (LPARAM)Toolbar());
        SetEvent(Go);
        PostMessageW(FindWindowExW(GetParent(Toolbar()), NULL, L"Edit", NULL), WM_KEYDOWN, VK_ESCAPE, 0);
        Click(Chevron);
        if (!Await(Menu, "No second menu came up"))
            goto Cleanup;
        SendMessageW(GetParent(Toolbar()), WM_CANCELMODE, 0, 0);
        ok(Menus == 2, "%ld menus\n", Menus);
    }

Cleanup:
    if (Go)
        SetEvent(Go);
    if (Window)
    {
        PostMessageW(Window, WM_CLOSE, 0, 0);
        Await(Closed, "The window does not close");
    }
    if (Hook)
        UnhookWinEvent(Hook);
    if (Data)
        UnmapViewOfFile(Data);
    if (Section)
        CloseHandle(Section);
    if (Asked)
        CloseHandle(Asked);
    if (Go)
        CloseHandle(Go);
    CloseHandle(Listed);
    CloseHandle(Menu);
    CloseHandle(Closed);
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, HELD_FOLDER_KEY);
    RemoveDirectoryW(First);
    RemoveDirectoryW(Second);
    RemoveDirectoryW(Folder);
}
