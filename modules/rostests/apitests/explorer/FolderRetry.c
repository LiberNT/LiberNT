/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the list of a folder has the keyboard again when a second try opens the folder
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <shellapi.h>
#include "folderkeys.h"
#include "../include/uncshare.h"

#define FOLDER_NAME L"lntretry"

static HANDLE ButtonEvent;

static BOOL CALLBACK FindButton(HWND Window, LPARAM Parameter)
{
    WCHAR Class[32];

    if (!GetClassNameW(Window, Class, ARRAYSIZE(Class)) || wcscmp(Class, WC_BUTTONW) || !IsWindowVisible(Window) ||
        !GetClassNameW(GetParent(Window), Class, ARRAYSIZE(Class)) || wcscmp(Class, L"CabinetFolderPage"))
        return TRUE;
    *(HWND *)Parameter = Window;
    return FALSE;
}

static void CALLBACK OnShown(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    SetEvent(ButtonEvent);
}

static HWND WaitForButton(HWND Window)
{
    HWND Button = NULL;

    for (;;)
    {
        ResetEvent(ButtonEvent);
        EnumChildWindows(Window, FindButton, (LPARAM)&Button);
        if (Button || WaitWithEvents(&ButtonEvent, 1) != WAIT_OBJECT_0)
            return Button;
    }
}

/* the server keeps a deleted folder until everybody has closed it, so its parent tells when it is gone */
static BOOL WatchParent(HANDLE Parent, PVOID Changes, DWORD Size, OVERLAPPED *Watch)
{
    BOOL Watching = ReadDirectoryChangesW(Parent, Changes, Size, FALSE, FILE_NOTIFY_CHANGE_DIR_NAME, NULL, Watch, NULL);

    ok(Watching, "ReadDirectoryChangesW failed with error %lu\n", GetLastError());
    return Watching;
}

static BOOL WaitUntilGone(HANDLE Parent, PVOID Changes, DWORD Size, OVERLAPPED *Watch)
{
    const FILE_NOTIFY_INFORMATION *Change;
    DWORD Returned;

    do
    {
        if (WaitWithEvents(&Watch->hEvent, 1) != WAIT_OBJECT_0 || !GetOverlappedResult(Parent, Watch, &Returned, FALSE))
            return FALSE;
        for (Change = Changes; Returned; Change = (const FILE_NOTIFY_INFORMATION *)((const BYTE *)Change + Change->NextEntryOffset))
        {
            if (Change->Action == FILE_ACTION_REMOVED && Change->FileNameLength == sizeof(FOLDER_NAME) - sizeof(WCHAR) &&
                !memcmp(Change->FileName, FOLDER_NAME, Change->FileNameLength))
                return TRUE;
            if (!Change->NextEntryOffset)
                break;
        }
    } while (WatchParent(Parent, Changes, Size, Watch));
    return FALSE;
}

START_TEST(FolderRetry)
{
    WCHAR Root[MAX_PATH], Folder[MAX_PATH], File[MAX_PATH];
    DWORD Changes[256];
    OVERLAPPED Watch = { 0 };
    HANDLE Parent;
    HWINEVENTHOOK Hook, FocusHook, ShowHook;
    HANDLE Handle;
    HWND Window, Button;
    WORD Again[] = { VK_F5 };

    if (!is_reactos())
    {
        skip("Only LiberNT offers another try in the window\n");
        return;
    }
    if (!UncHaveShare(Root, ARRAYSIZE(Root)))
        return;
    if (!UncShareIsWritable(Root))
    {
        skip("The share takes no files\n");
        return;
    }
    StringCchPrintfW(Folder, ARRAYSIZE(Folder), L"%s\\%s", Root, FOLDER_NAME);
    StringCchPrintfW(File, ARRAYSIZE(File), L"%s\\file.txt", Folder);
    TitleEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    FrontEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    FocusEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    ButtonEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    Hook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_OBJECT_NAMECHANGE, NULL, OnWindowEvent, 0, 0,
                           WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    FocusHook = SetWinEventHook(EVENT_OBJECT_FOCUS, EVENT_OBJECT_FOCUS, NULL, OnFocus, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    ShowHook = SetWinEventHook(EVENT_SYSTEM_ALERT, EVENT_SYSTEM_ALERT, NULL, OnShown, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    ok(Hook && FocusHook && ShowHook, "SetWinEventHook failed with error %lu\n", GetLastError());
    Watch.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    /* a run that was stopped leaves them */
    DeleteFileW(File);
    RemoveDirectoryW(Folder);
    ok(CreateDirectoryW(Folder, NULL), "no folder: error %lu\n", GetLastError());
    Handle = CreateFileW(File, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "no file: error %lu\n", GetLastError());
    CloseHandle(Handle);
    Parent = CreateFileW(Root, FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                         FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, NULL);
    ok(Parent != INVALID_HANDLE_VALUE, "the share is not opened: error %lu\n", GetLastError());

    Window = OpenFolderWindow(Folder, FOLDER_NAME);
    if (Window && WaitForList(Window, 1) && WatchParent(Parent, Changes, sizeof(Changes), &Watch))
    {
        ok(DeleteFileW(File) && RemoveDirectoryW(Folder), "the folder stays: error %lu\n", GetLastError());
        PressAll(Again, ARRAYSIZE(Again));
        Button = WaitForButton(Window);
        ok(Button != NULL, "the window does not offer another try\n");
        ok(WaitUntilGone(Parent, Changes, sizeof(Changes), &Watch), "the window keeps the deleted folder\n");
        ok(CreateDirectoryW(Folder, NULL), "no folder: error %lu\n", GetLastError());
        Handle = CreateFileW(File, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);
        ok(Handle != INVALID_HANDLE_VALUE, "no file: error %lu\n", GetLastError());
        CloseHandle(Handle);
        if (Button)
        {
            SendMessageW(Button, BM_CLICK, 0, 0);
            WaitForList(Window, 1);
        }
    }

    if (Window)
        PostMessageW(Window, WM_CLOSE, 0, 0);
    UnhookWinEvent(ShowHook);
    UnhookWinEvent(FocusHook);
    UnhookWinEvent(Hook);
    CloseHandle(Parent);
    CloseHandle(Watch.hEvent);
    CloseHandle(ButtonEvent);
    CloseHandle(FocusEvent);
    CloseHandle(FrontEvent);
    CloseHandle(TitleEvent);
    DeleteFileW(File);
    RemoveDirectoryW(Folder);
}
