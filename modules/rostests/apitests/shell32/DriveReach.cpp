/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A drive whose server does not answer is not taken for a folder that is there
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "shelltest.h"
#include <winsock2.h>
#include <libernt/netfolder.h>
#include <heldserver.h>
#include "../include/waitlimit.h"

typedef struct _REACH
{
    PLNT_REACH_NETWORK_FOLDER Reach;
    PCWSTR Path;
    DWORD Error;
} REACH;

static HWND WINAPI NoOwner(PVOID Context)
{
    return NULL;
}

static DWORD WINAPI ReachThread(PVOID Parameter)
{
    REACH *Call = (REACH *)Parameter;

    Call->Error = Call->Reach(Call->Path, NoOwner, NULL);
    return 0;
}

static void TestHeld(PLNT_REACH_NETWORK_FOLDER Reach, PCWSTR Path)
{
    REACH Call = { Reach, Path, NO_ERROR };
    HELD_SERVER Server;
    HANDLE Thread, Events[2];

    if (!StartHeldServer(&Server))
    {
        skip("Port 445 of this computer is taken: error %d\n", WSAGetLastError());
        return;
    }
    Thread = CreateThread(NULL, 0, ReachThread, &Call, 0, NULL);
    Events[0] = Server.Asked;
    Events[1] = Thread;
    ok(WaitForMultipleObjects(2, Events, FALSE, WAIT_LIMIT) == WAIT_OBJECT_0, "%ls: the server was not asked\n", Path);
    EndHeldServer(&Server);
    AwaitThread(Thread);
    CloseHandle(Thread);
    ok(Call.Error != NO_ERROR, "%ls: a server that hung up counts as reached\n", Path);
}

START_TEST(DriveReach)
{
    PLNT_REACH_NETWORK_FOLDER Reach =
        (PLNT_REACH_NETWORK_FOLDER)GetProcAddress(GetModuleHandleW(L"shell32.dll"), LNT_REACH_NETWORK_FOLDER_ENTRY);
    WCHAR Path[MAX_PATH], Target[MAX_PATH], Share[MAX_PATH];
    WSADATA Data;

    if (!Reach)
    {
        skip("shell32 has no " LNT_REACH_NETWORK_FOLDER_ENTRY "\n");
        return;
    }
    ok(!WSAStartup(MAKEWORD(2, 2), &Data), "WSAStartup failed\n");

    HeldServerPath(93, L"\\lntheld\\folder", Path, _countof(Path));
    TestHeld(Reach, Path);

    HeldServerPath(94, L"\\lntheld", Share, _countof(Share));
    wsprintfW(Target, L"\\Device\\LanmanRedirector\\;Q:0%s", Share + 1);
    ok(DefineDosDeviceW(DDD_RAW_TARGET_PATH, L"Q:", Target), "error %lu\n", GetLastError());
    TestHeld(Reach, L"Q:\\folder");
    ok(DefineDosDeviceW(DDD_REMOVE_DEFINITION | DDD_RAW_TARGET_PATH | DDD_EXACT_MATCH_ON_REMOVE, L"Q:", Target), "error %lu\n", GetLastError());

    GetWindowsDirectoryW(Path, _countof(Path));
    ok(Reach(Path, NoOwner, NULL) == NO_ERROR, "a folder of this computer is not reached\n");
    ok(Reach(L"Q:\\folder", NoOwner, NULL) == NO_ERROR, "a drive that is not there is an error of the network\n");
    WSACleanup();
}
