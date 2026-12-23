/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A file server on this computer that takes a connection and never answers
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

/* Asked: a client is there. Left: the client gave up before EndHeldServer. */
typedef struct _HELD_SERVER
{
    SOCKET Listener;
    HANDLE Asked;
    HANDLE Left;
    HANDLE Done;
    HANDLE Thread;
} HELD_SERVER;

static DWORD WINAPI HeldServerThread(PVOID Parameter)
{
    HELD_SERVER *Server = (HELD_SERVER *)Parameter;
    HANDLE Events[2] = { Server->Done, WSACreateEvent() };
    SOCKET Client = INVALID_SOCKET;

    WSAEventSelect(Server->Listener, Events[1], FD_ACCEPT);
    if (WaitForMultipleObjects(2, Events, FALSE, INFINITE) != WAIT_OBJECT_0)
        Client = accept(Server->Listener, NULL, NULL);
    if (Client != INVALID_SOCKET)
    {
        WSAEventSelect(Client, NULL, 0);
        WSAResetEvent(Events[1]);
        WSAEventSelect(Client, Events[1], FD_CLOSE);
        SetEvent(Server->Asked);
        if (WaitForMultipleObjects(2, Events, FALSE, INFINITE) != WAIT_OBJECT_0)
            SetEvent(Server->Left);
        closesocket(Client);
    }
    closesocket(Server->Listener);
    WSACloseEvent(Events[1]);
    return 0;
}

static BOOL StartHeldServer(HELD_SERVER *Server)
{
    struct sockaddr_in Address;

    ZeroMemory(&Address, sizeof(Address));
    Address.sin_family = AF_INET;
    Address.sin_port = htons(445);
    Server->Listener = socket(AF_INET, SOCK_STREAM, 0);
    if (Server->Listener == INVALID_SOCKET)
        return FALSE;
    if (bind(Server->Listener, (struct sockaddr *)&Address, sizeof(Address)) || listen(Server->Listener, 1))
    {
        closesocket(Server->Listener);
        return FALSE;
    }
    Server->Asked = CreateEventW(NULL, TRUE, FALSE, NULL);
    Server->Left = CreateEventW(NULL, TRUE, FALSE, NULL);
    Server->Done = CreateEventW(NULL, TRUE, FALSE, NULL);
    Server->Thread = CreateThread(NULL, 0, HeldServerThread, Server, 0, NULL);
    return TRUE;
}

static void EndHeldServer(HELD_SERVER *Server)
{
    SetEvent(Server->Done);
    WaitForSingleObject(Server->Thread, INFINITE);
    CloseHandle(Server->Thread);
    CloseHandle(Server->Asked);
    CloseHandle(Server->Left);
    CloseHandle(Server->Done);
}

/* A client remembers for a while that a server is gone, so every case of every test takes a number of its own */
static void HeldServerPath(UCHAR Number, PCWSTR Rest, PWSTR Path, UINT Chars)
{
    WCHAR Server[24];

    wsprintfW(Server, L"\\\\127.0.0.%u", Number);
    lstrcpynW(Path, Server, Chars);
    lstrcpynW(Path + lstrlenW(Path), Rest, Chars - lstrlenW(Path));
}
