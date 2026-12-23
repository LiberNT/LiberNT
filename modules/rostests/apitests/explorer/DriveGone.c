/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a folder window answers when the server of its drive stops to answer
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

#define FOLDER_NAME L"lntdrivegone"
#define OTHER_NAME L"lntdriveother"

static WCHAR FreeDrive(void)
{
    DWORD Used = GetLogicalDrives();
    WCHAR Letter;

    for (Letter = L'Z'; Letter > L'D' && (Used & (1 << (Letter - L'A'))); Letter--)
        ;
    return Letter;
}

/* The drive that showed a folder of this computer belongs to a server from now on */
static BOOL GiveDriveAway(PCWSTR Drive, UCHAR Number, PWSTR Target, UINT Chars)
{
    WCHAR Share[MAX_PATH];

    HeldServerPath(Number, L"\\lntheld", Share, ARRAYSIZE(Share));
    StringCchPrintfW(Target, Chars, L"\\Device\\LanmanRedirector\\;%s0%s", Drive, Share + 1);
    return DefineDosDeviceW(DDD_RAW_TARGET_PATH | DDD_NO_BROADCAST_SYSTEM, Drive, Target);
}

static void PressShortcut(WORD Modifier, WORD Key)
{
    if (Modifier)
        PressKey(Modifier, 0, 0);
    PressKey(Key, 0, 0);
    PressKey(Key, 0, KEYEVENTF_KEYUP);
    if (Modifier)
        PressKey(Modifier, 0, KEYEVENTF_KEYUP);
}

static void CheckGoneDrive(HWND Window, PCWSTR Drive, UCHAR Number, WORD Modifier, WORD Key, PCWSTR Other, const char *Name)
{
    HELD_SERVER Server;
    WCHAR Target[MAX_PATH];
    HANDLE Waits[2], CallThread;
    WINDOW_CALL Call = { Window, CreateEventW(NULL, TRUE, FALSE, NULL) };
    DWORD Result;

    if (!StartHeldServer(&Server))
    {
        skip("Port 445 of this computer is taken: error %d\n", WSAGetLastError());
        CloseHandle(Call.Answered);
        return;
    }
    ok(GiveDriveAway(Drive, Number, Target, ARRAYSIZE(Target)), "%s: the drive stays, error %lu\n", Name, GetLastError());
    PressShortcut(Modifier, Key);
    WaitWithEvents(&Server.Asked, 1);

    CallThread = CreateThread(NULL, 0, CallWindowThread, &Call, 0, NULL);
    Waits[0] = Call.Answered;
    Waits[1] = Server.Left;
    Result = WaitWithEvents(Waits, ARRAYSIZE(Waits));
    ok(Result == WAIT_OBJECT_0, "%s: the window did not answer before the client gave up on the server\n", Name);
    if (Result == WAIT_OBJECT_0)
    {
        AwaitWindow(OTHER_NAME);
        TypeAddress(Other);
        Waits[0] = TitleEvent;
        Result = WaitWithEvents(Waits, ARRAYSIZE(Waits));
        ok(Result == WAIT_OBJECT_0, "%s: another folder did not open before the client gave up on the server\n", Name);
        ok(Awaited.Window == Window, "%s: the other folder opened in window %p instead of %p\n", Name, Awaited.Window, Window);
    }
    EndHeldServer(&Server);
    WaitForSingleObject(CallThread, INFINITE);
    CloseHandle(CallThread);
    CloseHandle(Call.Answered);
    ok(DefineDosDeviceW(DDD_RAW_TARGET_PATH | DDD_REMOVE_DEFINITION | DDD_EXACT_MATCH_ON_REMOVE | DDD_NO_BROADCAST_SYSTEM, Drive, Target),
       "%s: the drive stays with the server, error %lu\n", Name, GetLastError());
}

START_TEST(DriveGone)
{
    WCHAR Temp[MAX_PATH], Local[MAX_PATH], Other[MAX_PATH], Target[MAX_PATH], Folder[MAX_PATH], Drive[] = L"X:";
    HWINEVENTHOOK Hook;
    WSADATA Data;
    HWND Window;

    ok(!WSAStartup(MAKEWORD(2, 2), &Data), "WSAStartup failed\n");
    GetTempPathW(ARRAYSIZE(Temp), Temp);
    GetLongPathNameW(Temp, Temp, ARRAYSIZE(Temp));
    StringCchPrintfW(Local, ARRAYSIZE(Local), L"%s%s", Temp, FOLDER_NAME);
    StringCchPrintfW(Other, ARRAYSIZE(Other), L"%s%s", Temp, OTHER_NAME);
    CreateDirectoryW(Local, NULL);
    CreateDirectoryW(Other, NULL);
    Drive[0] = FreeDrive();
    StringCchPrintfW(Target, ARRAYSIZE(Target), L"\\??\\%s", Temp);
    Target[wcslen(Target) - 1] = UNICODE_NULL;
    ok(DefineDosDeviceW(DDD_RAW_TARGET_PATH | DDD_NO_BROADCAST_SYSTEM, Drive, Target), "no drive, error %lu\n", GetLastError());
    StringCchPrintfW(Folder, ARRAYSIZE(Folder), L"%s\\%s", Drive, FOLDER_NAME);

    TitleEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    FrontEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    Hook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_OBJECT_NAMECHANGE, NULL, OnWindowEvent, 0, 0,
                           WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    ok(Hook != NULL, "SetWinEventHook failed with error %lu\n", GetLastError());
    AwaitWindow(FOLDER_NAME);
    ok((INT_PTR)ShellExecuteW(NULL, L"open", Folder, NULL, NULL, SW_SHOWNORMAL) > 32, "ShellExecuteW failed\n");
    WaitWithEvents(&TitleEvent, 1);
    Window = Awaited.Window;
    SetForegroundWindow(Window);
    if (GetForegroundWindow() != Window)
        WaitWithEvents(&FrontEvent, 1);

    CheckGoneDrive(Window, Drive, 91, 0, VK_F5, Other, "refresh");
    CheckGoneDrive(Window, Drive, 92, VK_MENU, VK_LEFT, Other, "back");

    PostMessageW(Window, WM_CLOSE, 0, 0);
    UnhookWinEvent(Hook);
    ok(DefineDosDeviceW(DDD_RAW_TARGET_PATH | DDD_REMOVE_DEFINITION | DDD_EXACT_MATCH_ON_REMOVE | DDD_NO_BROADCAST_SYSTEM, Drive, Target),
       "the drive stays, error %lu\n", GetLastError());
    CloseHandle(TitleEvent);
    CloseHandle(FrontEvent);
    RemoveDirectoryW(Local);
    RemoveDirectoryW(Other);
    WSACleanup();
}
