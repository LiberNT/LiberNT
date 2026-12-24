/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a folder window takes the next command when the server of its drive stops to answer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#define WIN32_NO_STATUS
#include <winsock2.h>
#include <windows.h>
#include <shellapi.h>
#include <commctrl.h>
#include <strsafe.h>
#include "folderwindow.h"
#include "../include/heldserver.h"

#define FOLDER_NAME L"lntkeysgone"
#define OTHER_NAME L"lntkeysother"

#define CONTROL 0x100
#define SHIFT 0x200
#define ALT 0x400

static const struct
{
    const char *Name;
    WORD Keys[6];
} Cases[] =
{
    { "select a file", { 'F' } },
    { "select a folder", { 'D' } },
    { "select everything", { 'F', CONTROL | 'A' } },
    { "copy", { 'F', CONTROL | 'C' } },
    { "cut", { 'F', CONTROL | 'X' } },
    { "the menu of a file", { 'F', SHIFT | VK_F10, VK_ESCAPE, VK_ESCAPE } },
    { "the menu of a program", { 'P', SHIFT | VK_F10, VK_ESCAPE, VK_ESCAPE } },
    { "the menu of a shortcut", { 'S', SHIFT | VK_F10, VK_ESCAPE, VK_ESCAPE } },
    { "the menu of a folder", { 'D', SHIFT | VK_F10, VK_ESCAPE, VK_ESCAPE } },
    { "the menu of the background", { SHIFT | VK_F10, VK_ESCAPE, VK_ESCAPE } },
    { "open a folder", { 'D', VK_RETURN } },
    { "up", { ALT | VK_UP } },
    { "another view", { CONTROL | SHIFT | '2' } },
    { "rename", { 'F', VK_F2, 'X', VK_RETURN } },
    { "a new folder", { CONTROL | SHIFT | 'N', VK_ESCAPE } },
    { "the details of a file", { 'F', ALT | SHIFT | 'P' } },
    { "the details of a folder", { 'D' } },
    { "the preview of a file", { 'F', ALT | 'P' } },
    { "no preview", { ALT | 'P' } },
};

static HANDLE FocusEvent;

static void CALLBACK OnFocus(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    SetEvent(FocusEvent);
}

/* the address had the focus before, and the list of the folder gets it after the title has changed. The window reads
 * a folder of this computer itself, between its messages, and the icons when it draws them, so the drive has to stay
 * until every item is there and drawn. */
static BOOL WaitForList(HWND Window, int Items)
{
    GUITHREADINFO Focus = { sizeof(Focus) };
    WCHAR Class[64];
    LRESULT Count;
    ULONGLONG Start;

    for (;;)
    {
        ResetEvent(FocusEvent);
        Class[0] = UNICODE_NULL;
        if (GetGUIThreadInfo(GetWindowThreadProcessId(Window, NULL), &Focus))
            GetClassNameW(Focus.hwndFocus, Class, ARRAYSIZE(Class));
        if (!wcscmp(Class, WC_LISTVIEWW))
            break;
        if (WaitWithEvents(&FocusEvent, 1) != WAIT_OBJECT_0)
        {
            ok(FALSE, "The list does not get the focus\n");
            return FALSE;
        }
    }
    /* only a test that fails goes on this long */
    Start = GetTickCount64();
    while ((Count = SendMessageW(Focus.hwndFocus, LVM_GETITEMCOUNT, 0, 0)) < Items && IsWindow(Focus.hwndFocus) &&
           GetTickCount64() - Start < WINDOW_LIMIT)
        SwitchToThread();
    ok(Count >= Items, "The list has %d items instead of %d\n", (int)Count, Items);
    ok(RedrawWindow(Focus.hwndFocus, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW), "RedrawWindow failed\n");
    return Count >= Items;
}

static WCHAR FreeDrive(void)
{
    DWORD Used = GetLogicalDrives();
    WCHAR Letter;

    for (Letter = L'Z'; Letter > L'D'; Letter--)
    {
        if (!(Used & (1 << (Letter - L'A'))))
            return Letter;
    }
    return UNICODE_NULL;
}

static void PressAll(const WORD *Keys, UINT Count)
{
    static const struct { WORD Bit, Key; } Modifiers[] = { { CONTROL, VK_CONTROL }, { SHIFT, VK_SHIFT }, { ALT, VK_MENU } };
    UINT i, k;

    for (i = 0; i < Count && Keys[i]; i++)
    {
        for (k = 0; k < ARRAYSIZE(Modifiers); k++)
        {
            if (Keys[i] & Modifiers[k].Bit)
                PressKey(Modifiers[k].Key, 0, 0);
        }
        PressKey(LOBYTE(Keys[i]), 0, 0);
        PressKey(LOBYTE(Keys[i]), 0, KEYEVENTF_KEYUP);
        for (k = 0; k < ARRAYSIZE(Modifiers); k++)
        {
            if (Keys[i] & Modifiers[k].Bit)
                PressKey(Modifiers[k].Key, 0, KEYEVENTF_KEYUP);
        }
    }
}

static void MakeFile(PCWSTR Folder, PCWSTR Name)
{
    WCHAR Path[MAX_PATH];
    HANDLE File;

    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\%s", Folder, Name);
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "%S: error %lu\n", Name, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
}

START_TEST(DriveGoneKeys)
{
    static const PCWSTR Files[] = { L"file.txt", L"program.exe", L"shortcut.lnk" };
    WCHAR Temp[MAX_PATH], Local[MAX_PATH], Other[MAX_PATH], LocalTarget[MAX_PATH], Target[MAX_PATH], Share[MAX_PATH], Folder[MAX_PATH], Inner[MAX_PATH], Drive[] = L"X:";
    HWINEVENTHOOK Hook, FocusHook;
    HWND Window;
    WSADATA Data;
    UINT i;

    ok(!WSAStartup(MAKEWORD(2, 2), &Data), "WSAStartup failed\n");
    GetTempPathW(ARRAYSIZE(Temp), Temp);
    GetLongPathNameW(Temp, Temp, ARRAYSIZE(Temp));
    StringCchPrintfW(Local, ARRAYSIZE(Local), L"%s%s", Temp, FOLDER_NAME);
    StringCchPrintfW(Other, ARRAYSIZE(Other), L"%s%s", Temp, OTHER_NAME);
    StringCchPrintfW(Inner, ARRAYSIZE(Inner), L"%s\\directory", Local);
    CreateDirectoryW(Local, NULL);
    CreateDirectoryW(Other, NULL);
    CreateDirectoryW(Inner, NULL);
    for (i = 0; i < ARRAYSIZE(Files); i++)
        MakeFile(Local, Files[i]);
    Drive[0] = FreeDrive();
    if (Drive[0] == UNICODE_NULL)
    {
        skip("No letter is free\n");
        goto Cleanup;
    }
    StringCchPrintfW(LocalTarget, ARRAYSIZE(LocalTarget), L"\\??\\%s", Temp);
    LocalTarget[wcslen(LocalTarget) - 1] = UNICODE_NULL;
    ok(DefineDosDeviceW(DDD_RAW_TARGET_PATH | DDD_NO_BROADCAST_SYSTEM, Drive, LocalTarget), "no drive, error %lu\n", GetLastError());
    StringCchPrintfW(Folder, ARRAYSIZE(Folder), L"%s\\%s", Drive, FOLDER_NAME);

    TitleEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    FrontEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    Hook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_OBJECT_NAMECHANGE, NULL, OnWindowEvent, 0, 0,
                           WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    ok(Hook != NULL, "SetWinEventHook failed with error %lu\n", GetLastError());
    FocusEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    FocusHook = SetWinEventHook(EVENT_OBJECT_FOCUS, EVENT_OBJECT_FOCUS, NULL, OnFocus, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    ok(FocusHook != NULL, "SetWinEventHook failed with error %lu\n", GetLastError());
    Window = Hook && FocusHook ? OpenFolderWindow(Folder, FOLDER_NAME) : NULL;

    for (i = 0; Window && i < ARRAYSIZE(Cases); i++)
    {
        HELD_SERVER Server;
        DWORD Result;

        if (!StartHeldServer(&Server))
        {
            skip("Port 445 of this computer is taken: error %d\n", WSAGetLastError());
            break;
        }
        if (!WaitForList(Window, ARRAYSIZE(Files) + 1))
        {
            EndHeldServer(&Server);
            break;
        }
        /* the drive that showed a folder of this computer belongs to a server from now on */
        HeldServerPath((UCHAR)(130 + i), L"\\lntheld", Share, ARRAYSIZE(Share));
        StringCchPrintfW(Target, ARRAYSIZE(Target), L"\\Device\\LanmanRedirector\\;%s0%s", Drive, Share + 1);
        ok(DefineDosDeviceW(DDD_RAW_TARGET_PATH | DDD_NO_BROADCAST_SYSTEM, Drive, Target), "%s: the drive stays, error %lu\n", Cases[i].Name, GetLastError());
        PressAll(Cases[i].Keys, ARRAYSIZE(Cases[i].Keys));
        AwaitWindow(OTHER_NAME);
        TypeAddress(Other);
        Result = WaitWithEvents(&TitleEvent, 1);
        ok(Result == WAIT_OBJECT_0, "%s: another folder does not open, %lu\n", Cases[i].Name, Result);
        trace("%s: the server was %sasked\n", Cases[i].Name, WaitForSingleObject(Server.Asked, 0) == WAIT_OBJECT_0 ? "" : "not ");
        ok(!EndHeldServer(&Server), "%s: another folder did not open before the client gave up on the server\n", Cases[i].Name);
        ok(Awaited.Window == Window, "%s: the other folder opened in window %p instead of %p\n", Cases[i].Name, Awaited.Window, Window);
        ok(DefineDosDeviceW(DDD_RAW_TARGET_PATH | DDD_REMOVE_DEFINITION | DDD_EXACT_MATCH_ON_REMOVE | DDD_NO_BROADCAST_SYSTEM, Drive, Target),
           "%s: the drive stays with the server, error %lu\n", Cases[i].Name, GetLastError());
        if (Awaited.Window != Window)
            break;
        AwaitWindow(FOLDER_NAME);
        TypeAddress(Folder);
        Result = WaitWithEvents(&TitleEvent, 1);
        ok(Result == WAIT_OBJECT_0, "%s: the folder does not come back, %lu\n", Cases[i].Name, Result);
        if (Result != WAIT_OBJECT_0)
            break;
    }

    if (Window)
        PostMessageW(Window, WM_CLOSE, 0, 0);
    if (Hook)
        UnhookWinEvent(Hook);
    if (FocusHook)
        UnhookWinEvent(FocusHook);
    ok(DefineDosDeviceW(DDD_RAW_TARGET_PATH | DDD_REMOVE_DEFINITION | DDD_EXACT_MATCH_ON_REMOVE | DDD_NO_BROADCAST_SYSTEM, Drive, LocalTarget),
       "the drive stays, error %lu\n", GetLastError());
    CloseHandle(TitleEvent);
    CloseHandle(FrontEvent);
    CloseHandle(FocusEvent);

Cleanup:
    for (i = 0; i < ARRAYSIZE(Files); i++)
    {
        StringCchPrintfW(Target, ARRAYSIZE(Target), L"%s\\%s", Local, Files[i]);
        DeleteFileW(Target);
    }
    RemoveDirectoryW(Inner);
    RemoveDirectoryW(Local);
    RemoveDirectoryW(Other);
    WSACleanup();
}
