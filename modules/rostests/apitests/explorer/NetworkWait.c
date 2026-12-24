/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a folder window answers while a server does not
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#define WIN32_NO_STATUS
#include <winsock2.h>
#include <windows.h>
#include <shellapi.h>
#include <strsafe.h>
#include "folderwindow.h"
#include "../include/heldserver.h"

#define FOLDER_NAME L"lntnetwait"
#define OTHER_NAME L"lntnetother"

START_TEST(NetworkWait)
{
    WCHAR Temp[MAX_PATH], Folder[MAX_PATH], Other[MAX_PATH], Share[MAX_PATH];
    HELD_SERVER Server;
    WINDOW_CALL Call = { NULL, NULL };
    HANDLE Waits[2], CallThread;
    HWINEVENTHOOK Hook = NULL;
    HWND Window = NULL;
    WSADATA Data;
    DWORD Result;

    ok(!WSAStartup(MAKEWORD(2, 2), &Data), "WSAStartup failed\n");
    if (!StartHeldServer(&Server))
    {
        skip("Port 445 of this computer is taken: error %d\n", WSAGetLastError());
        WSACleanup();
        return;
    }
    GetTempPathW(ARRAYSIZE(Temp), Temp);
    GetLongPathNameW(Temp, Temp, ARRAYSIZE(Temp));
    StringCchPrintfW(Folder, ARRAYSIZE(Folder), L"%s%s", Temp, FOLDER_NAME);
    StringCchPrintfW(Other, ARRAYSIZE(Other), L"%s%s", Temp, OTHER_NAME);
    CreateDirectoryW(Folder, NULL);
    CreateDirectoryW(Other, NULL);
    TitleEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    FrontEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    Call.Answered = CreateEventW(NULL, TRUE, FALSE, NULL);
    Hook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_OBJECT_NAMECHANGE, NULL, OnWindowEvent, 0, 0,
                           WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    ok(Hook != NULL, "SetWinEventHook failed with error %lu\n", GetLastError());

    Window = Hook && Call.Answered ? OpenFolderWindow(Folder, FOLDER_NAME) : NULL;
    if (!Window)
        goto Cleanup;

    HeldServerPath(1, L"\\lntheld", Share, ARRAYSIZE(Share));
    TypeAddress(Share);
    Result = WaitWithEvents(&Server.Asked, 1);
    ok(Result == WAIT_OBJECT_0, "The server was not asked, %lu\n", Result);

    Call.Window = Window;
    CallThread = CreateThread(NULL, 0, CallWindowThread, &Call, 0, NULL);
    Waits[0] = Call.Answered;
    Waits[1] = Server.Left;
    Result = CallThread ? WaitWithEvents(Waits, ARRAYSIZE(Waits)) : WAIT_FAILED;
    ok(Result == WAIT_OBJECT_0, "The folder window did not answer before the client gave up on the server\n");

    if (Result == WAIT_OBJECT_0)
    {
        AwaitWindow(OTHER_NAME);
        TypeAddress(Other);
        Waits[0] = TitleEvent;
        Result = WaitWithEvents(Waits, ARRAYSIZE(Waits));
        ok(Result == WAIT_OBJECT_0, "Another folder did not open before the client gave up on the server\n");
        ok(Awaited.Window == Window, "The other folder opened in window %p instead of %p\n", Awaited.Window, Window);
    }
    if (CallThread)
    {
        AwaitThread(CallThread);
        CloseHandle(CallThread);
    }

Cleanup:
    if (Window)
        PostMessageW(Window, WM_CLOSE, 0, 0);
    if (Hook)
        UnhookWinEvent(Hook);
    EndHeldServer(&Server);
    CloseHandle(TitleEvent);
    CloseHandle(FrontEvent);
    CloseHandle(Call.Answered);
    RemoveDirectoryW(Other);
    RemoveDirectoryW(Folder);
    WSACleanup();
}
