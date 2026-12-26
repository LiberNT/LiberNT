/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a folder window takes the next command while its details or preview pane waits for a file
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#define WIN32_NO_STATUS
#include <winsock2.h>
#include <windows.h>
#include <shellapi.h>
#include <strsafe.h>
#include "folderkeys.h"
#include "../include/heldserver.h"

#define FOLDER_NAME L"lntpanewait"
#define OTHER_NAME L"lntpaneother"

/* the files are links in a folder of this computer to files of a server that does not answer */
static const struct
{
    const char *Name;
    PCWSTR File;
    WORD Keys[2];
} Cases[] =
{
    { "the details pane", L"details.bmp", { 'D', ALT | SHIFT | 'P' } },
    { "the preview pane", L"preview.txt", { 'P', ALT | 'P' } },
};

START_TEST(PaneWait)
{
    WCHAR Temp[MAX_PATH], Folder[MAX_PATH], Other[MAX_PATH], Path[MAX_PATH], Rest[MAX_PATH], Target[MAX_PATH];
    HWINEVENTHOOK Hook, FocusHook;
    HWND Window = NULL;
    BOOL Ready = TRUE;
    WSADATA Data;
    UINT i;

    ok(!WSAStartup(MAKEWORD(2, 2), &Data), "WSAStartup failed\n");
    GetTempPathW(ARRAYSIZE(Temp), Temp);
    GetLongPathNameW(Temp, Temp, ARRAYSIZE(Temp));
    StringCchPrintfW(Folder, ARRAYSIZE(Folder), L"%s%s", Temp, FOLDER_NAME);
    StringCchPrintfW(Other, ARRAYSIZE(Other), L"%s%s", Temp, OTHER_NAME);
    CreateDirectoryW(Folder, NULL);
    CreateDirectoryW(Other, NULL);
    for (i = 0; i < ARRAYSIZE(Cases) && Ready; i++)
    {
        StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\%s", Folder, Cases[i].File);
        StringCchPrintfW(Rest, ARRAYSIZE(Rest), L"\\lntheld\\%s", Cases[i].File);
        HeldServerPath((UCHAR)(160 + i), Rest, Target, ARRAYSIZE(Target));
        Ready = CreateSymbolicLinkW(Path, Target, 0);
        if (!Ready)
            skip("%S: no link, error %lu\n", Path, GetLastError());
    }

    TitleEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    FrontEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    FocusEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    Hook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_OBJECT_NAMECHANGE, NULL, OnWindowEvent, 0, 0,
                           WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    ok(Hook != NULL, "SetWinEventHook failed with error %lu\n", GetLastError());
    FocusHook = SetWinEventHook(EVENT_OBJECT_FOCUS, EVENT_OBJECT_FOCUS, NULL, OnFocus, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    ok(FocusHook != NULL, "SetWinEventHook failed with error %lu\n", GetLastError());

    for (i = 0; Ready && Hook && FocusHook && i < ARRAYSIZE(Cases); i++)
    {
        HELD_SERVER Server;
        DWORD Result;

        if (!StartHeldServer(&Server))
        {
            skip("Port 445 of this computer is taken: error %d\n", WSAGetLastError());
            break;
        }
        if (!Window)
            Window = OpenFolderWindow(Folder, FOLDER_NAME);
        if (!Window || !WaitForList(Window, ARRAYSIZE(Cases)))
        {
            EndHeldServer(&Server);
            break;
        }
        ok(WaitForSingleObject(Server.Asked, 0) == WAIT_TIMEOUT, "%s: the file was read before\n", Cases[i].Name);
        PressAll(Cases[i].Keys, ARRAYSIZE(Cases[i].Keys));
        Result = WaitWithEvents(&Server.Asked, 1);
        ok(Result == WAIT_OBJECT_0, "%s does not read the file, %lu\n", Cases[i].Name, Result);
        AwaitWindow(OTHER_NAME);
        TypeAddress(Other);
        Result = WaitWithEvents(&TitleEvent, 1);
        ok(Result == WAIT_OBJECT_0, "%s: another folder does not open, %lu\n", Cases[i].Name, Result);
        ok(!EndHeldServer(&Server), "%s: another folder did not open before the client gave up on the server\n", Cases[i].Name);
        ok(Awaited.Window == Window, "%s: the other folder opened in window %p instead of %p\n", Cases[i].Name, Awaited.Window, Window);
        if (Awaited.Window != Window)
            break;
        AwaitWindow(FOLDER_NAME);
        TypeAddress(Folder);
        Result = WaitWithEvents(&TitleEvent, 1);
        ok(Result == WAIT_OBJECT_0, "%s: the folder does not come back, %lu\n", Cases[i].Name, Result);
        if (Result != WAIT_OBJECT_0 || !WaitForList(Window, ARRAYSIZE(Cases)))
            break;
        PressAll(&Cases[i].Keys[1], 1);
    }

    if (Window)
        PostMessageW(Window, WM_CLOSE, 0, 0);
    if (Hook)
        UnhookWinEvent(Hook);
    if (FocusHook)
        UnhookWinEvent(FocusHook);
    CloseHandle(TitleEvent);
    CloseHandle(FrontEvent);
    CloseHandle(FocusEvent);
    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\%s", Folder, Cases[i].File);
        DeleteFileW(Path);
    }
    RemoveDirectoryW(Folder);
    RemoveDirectoryW(Other);
    WSACleanup();
}
