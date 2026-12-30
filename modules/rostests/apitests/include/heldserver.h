/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A file server on this computer that takes a connection and never answers
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

#include "waitlimit.h"

#define HELD_CLIENTS 32
#define HELD_LIMIT 300000    /* longer than a client waits for a server, so only a test that fails gets there */

/* Asked: a client is there. Left: a client gave up before EndHeldServer. */
typedef struct _HELD_SERVER
{
    SOCKET Listener;
    HANDLE Asked;
    HANDLE Left;
    HANDLE Done;
    HANDLE Wake;
    HANDLE Thread;
} HELD_SERVER;

static BOOL HeldClientIsThere(SOCKET Client)
{
    char Buffer[512];
    int Received;

    do
        Received = recv(Client, Buffer, sizeof(Buffer), 0);
    while (Received > 0);
    return Received < 0 && WSAGetLastError() == WSAEWOULDBLOCK;
}

static DWORD WINAPI HeldServerThread(PVOID Parameter)
{
    HELD_SERVER *Server = (HELD_SERVER *)Parameter;
    HANDLE Events[2] = { Server->Done, Server->Wake };
    SOCKET Clients[HELD_CLIENTS], Client;
    UINT Count = 0, i;
    DWORD Result;
    BOOL Done;

    ok(!WSAEventSelect(Server->Listener, Events[1], FD_ACCEPT), "The server of the test hears nothing, error %d\n", WSAGetLastError());
    do
    {
        Result = WaitForMultipleObjects(2, Events, FALSE, INFINITE);
        ok(Result == WAIT_OBJECT_0 || Result == WAIT_OBJECT_0 + 1, "The server of the test ends: %lu, error %lu\n", Result, GetLastError());
        Done = Result != WAIT_OBJECT_0 + 1;
        WSAResetEvent(Events[1]);
        while (Count < HELD_CLIENTS && (Client = accept(Server->Listener, NULL, NULL)) != INVALID_SOCKET)
        {
            WSAEventSelect(Client, Events[1], FD_READ | FD_CLOSE);
            Clients[Count++] = Client;
            if (!Done)
                SetEvent(Server->Asked);
        }
        for (i = 0; i < Count;)
        {
            if (HeldClientIsThere(Clients[i]))
            {
                i++;
                continue;
            }
            SetEvent(Server->Left);
            closesocket(Clients[i]);
            Clients[i] = Clients[--Count];
        }
    } while (!Done);
    while (Count)
        closesocket(Clients[--Count]);
    closesocket(Server->Listener);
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
    if (bind(Server->Listener, (struct sockaddr *)&Address, sizeof(Address)) || listen(Server->Listener, HELD_CLIENTS))
    {
        closesocket(Server->Listener);
        return FALSE;
    }
    Server->Asked = CreateEventW(NULL, TRUE, FALSE, NULL);
    Server->Left = CreateEventW(NULL, TRUE, FALSE, NULL);
    Server->Done = CreateEventW(NULL, TRUE, FALSE, NULL);
    Server->Wake = WSACreateEvent();
    Server->Thread = NULL;
    if (Server->Asked && Server->Left && Server->Done && Server->Wake != WSA_INVALID_EVENT)
        Server->Thread = CreateThread(NULL, 0, HeldServerThread, Server, 0, NULL);
    if (Server->Thread)
        return TRUE;
    ok(FALSE, "The server of the test does not start, error %lu\n", GetLastError());
    closesocket(Server->Listener);
    if (Server->Asked)
        CloseHandle(Server->Asked);
    if (Server->Left)
        CloseHandle(Server->Left);
    if (Server->Done)
        CloseHandle(Server->Done);
    if (Server->Wake != WSA_INVALID_EVENT)
        WSACloseEvent(Server->Wake);
    return FALSE;
}

/* TRUE when a client gave up before this call: its close is on the way before the connection made here */
static BOOL EndHeldServer(HELD_SERVER *Server)
{
    struct sockaddr_in Address;
    SOCKET Last = socket(AF_INET, SOCK_STREAM, 0);
    BOOL Left;

    ZeroMemory(&Address, sizeof(Address));
    Address.sin_family = AF_INET;
    Address.sin_port = htons(445);
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    connect(Last, (struct sockaddr *)&Address, sizeof(Address));
    SetEvent(Server->Done);
    AwaitThread(Server->Thread);
    closesocket(Last);
    Left = WaitForSingleObject(Server->Left, 0) == WAIT_OBJECT_0;
    CloseHandle(Server->Thread);
    CloseHandle(Server->Asked);
    CloseHandle(Server->Left);
    CloseHandle(Server->Done);
    WSACloseEvent(Server->Wake);
    return Left;
}

/* A client remembers for a while that a server is gone, so every case of every test takes a number of its own, and every
 * run of a test a network of its own */
static void HeldServerPath(UCHAR Number, PCWSTR Rest, PWSTR Path, UINT Chars)
{
    static USHORT Network;
    WCHAR Server[24];

    if (!Network)
        Network = (USHORT)(GetTickCount64() / 64) | 1;
    wsprintfW(Server, L"\\\\127.%u.%u.%u", HIBYTE(Network), LOBYTE(Network), Number);
    lstrcpynW(Path, Server, Chars);
    lstrcpynW(Path + lstrlenW(Path), Rest, Chars - lstrlenW(Path));
}
