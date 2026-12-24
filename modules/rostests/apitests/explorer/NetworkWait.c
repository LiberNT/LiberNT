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
#include "../include/waitlimit.h"

#define FOLDER_NAME L"lntnetwait"
#define OTHER_NAME L"lntnetother"
#define SHARE_PATH L"\\\\127.0.0.1\\lntheld"

typedef struct _HELD_SERVER
{
    SOCKET Listener;
    HANDLE Asked;
    HANDLE Left;
} HELD_SERVER;

/* takes the connection, says so, and answers nothing until the client gives up */
static DWORD WINAPI HeldServerThread(PVOID Parameter)
{
    HELD_SERVER *Server = Parameter;
    char Buffer[512];
    SOCKET Client = accept(Server->Listener, NULL, NULL);

    if (Client == INVALID_SOCKET)
        return 0;
    if (recv(Client, Buffer, sizeof(Buffer), 0) > 0)
        SetEvent(Server->Asked);
    while (recv(Client, Buffer, sizeof(Buffer), 0) > 0)
        ;
    SetEvent(Server->Left);
    closesocket(Client);
    return 0;
}

static BOOL StartServer(HELD_SERVER *Server)
{
    struct sockaddr_in Address = { 0 };

    Address.sin_family = AF_INET;
    Address.sin_port = htons(445);
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    Server->Listener = socket(AF_INET, SOCK_STREAM, 0);
    return Server->Listener != INVALID_SOCKET &&
           !bind(Server->Listener, (struct sockaddr *)&Address, sizeof(Address)) && !listen(Server->Listener, 1);
}

START_TEST(NetworkWait)
{
    WCHAR Temp[MAX_PATH], Folder[MAX_PATH] = L"", Other[MAX_PATH] = L"";
    HELD_SERVER Server = { INVALID_SOCKET };
    WINDOW_CALL Call = { NULL, NULL };
    HANDLE Waits[2], ServerThread = NULL, CallThread;
    HWINEVENTHOOK Hook = NULL;
    HWND Window = NULL;
    WSADATA Data;
    DWORD Result;

    ok(!WSAStartup(MAKEWORD(2, 2), &Data), "WSAStartup failed\n");
    if (!StartServer(&Server))
    {
        skip("Port 445 of this computer is taken: error %d\n", WSAGetLastError());
        goto Cleanup;
    }
    GetTempPathW(ARRAYSIZE(Temp), Temp);
    GetLongPathNameW(Temp, Temp, ARRAYSIZE(Temp));
    StringCchPrintfW(Folder, ARRAYSIZE(Folder), L"%s%s", Temp, FOLDER_NAME);
    StringCchPrintfW(Other, ARRAYSIZE(Other), L"%s%s", Temp, OTHER_NAME);
    CreateDirectoryW(Folder, NULL);
    CreateDirectoryW(Other, NULL);
    TitleEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    FrontEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    Server.Asked = CreateEventW(NULL, TRUE, FALSE, NULL);
    Server.Left = CreateEventW(NULL, TRUE, FALSE, NULL);
    Call.Answered = CreateEventW(NULL, TRUE, FALSE, NULL);
    Hook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_OBJECT_NAMECHANGE, NULL, OnWindowEvent, 0, 0,
                           WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    ok(Hook != NULL, "SetWinEventHook failed with error %lu\n", GetLastError());

    Window = Hook && Server.Asked && Server.Left && Call.Answered ? OpenFolderWindow(Folder, FOLDER_NAME) : NULL;
    if (!Window)
        goto Cleanup;

    ServerThread = CreateThread(NULL, 0, HeldServerThread, &Server, 0, NULL);
    ok(ServerThread != NULL, "The server of the test does not start, error %lu\n", GetLastError());
    if (!ServerThread)
        goto Cleanup;
    TypeAddress(SHARE_PATH);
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
    if (Server.Listener != INVALID_SOCKET)
        closesocket(Server.Listener);
    if (ServerThread)
    {
        AwaitThread(ServerThread);
        CloseHandle(ServerThread);
    }
    if (Folder[0])
    {
        CloseHandle(TitleEvent);
        CloseHandle(FrontEvent);
        CloseHandle(Server.Asked);
        CloseHandle(Server.Left);
        CloseHandle(Call.Answered);
        RemoveDirectoryW(Other);
        RemoveDirectoryW(Folder);
    }
    WSACleanup();
}
