/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A server that does not answer keeps nobody from the other servers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#define WIN32_NO_STATUS
#include <winsock2.h>
#include <windows.h>
#include <heldserver.h>

#define SERVERS 12

static DWORD WINAPI
AskServer(PVOID Path)
{
    GetFileAttributesW((PCWSTR)Path);
    return 0;
}

START_TEST(SilentServers)
{
    WCHAR Paths[SERVERS][MAX_PATH];
    HANDLE Threads[SERVERS], Events[2];
    HELD_SERVER Server;
    UINT Count, i;
    DWORD Result;
    WSADATA Data;

    ok(!WSAStartup(MAKEWORD(2, 2), &Data), "WSAStartup failed\n");
    if (!StartHeldServer(&Server))
    {
        skip("Port 445 of this computer is taken: error %d\n", WSAGetLastError());
        WSACleanup();
        return;
    }
    for (Count = 0; Count < SERVERS; Count++)
    {
        HeldServerPath((UCHAR)(200 + Count), L"\\lntheld\\file.txt", Paths[Count], ARRAYSIZE(Paths[Count]));
        ResetEvent(Server.Asked);
        Threads[Count] = CreateThread(NULL, 0, AskServer, Paths[Count], 0, NULL);
        ok(Threads[Count] != NULL, "Server %u: no thread, error %lu\n", Count, GetLastError());
        if (!Threads[Count])
            break;
        Events[0] = Server.Asked;
        Events[1] = Threads[Count];
        Result = WaitForMultipleObjects(2, Events, FALSE, WAIT_LIMIT);
        if (!Count && Result == WAIT_OBJECT_0 + 1)
        {
            skip("The client does not ask a server on this computer\n");
            Count++;
            break;
        }
        ok(Result == WAIT_OBJECT_0, "Server %u was not asked: %lu\n", Count, Result);
        Result = WaitForSingleObject(Server.Left, 0);
        ok(Result == WAIT_TIMEOUT, "Server %u was asked after the client gave up on another one\n", Count);
        if (Result != WAIT_TIMEOUT)
        {
            Count++;
            break;
        }
    }
    EndHeldServer(&Server);
    for (i = 0; i < Count; i++)
    {
        AwaitThread(Threads[i]);
        CloseHandle(Threads[i]);
    }
    WSACleanup();
}
