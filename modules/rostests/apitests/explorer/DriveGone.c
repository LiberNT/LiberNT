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
#include "folderkeys.h"
#include "../include/heldserver.h"
#include "../include/waitlimit.h"

#define FOLDER_NAME L"lntdrivegone"
#define OTHER_NAME L"lntdriveother"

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

/* The drive that showed a folder of this computer belongs to a server from now on */
static BOOL GiveDriveAway(PCWSTR Drive, UCHAR Number, PWSTR Target, UINT Chars)
{
    WCHAR Share[MAX_PATH];

    HeldServerPath(Number, L"\\lntheld", Share, ARRAYSIZE(Share));
    StringCchPrintfW(Target, Chars, L"\\Device\\LanmanRedirector\\;%s0%s", Drive, Share + 1);
    return DefineDosDeviceW(DDD_RAW_TARGET_PATH | DDD_NO_BROADCAST_SYSTEM, Drive, Target);
}

static void CheckGoneDrive(HWND Window, PCWSTR Drive, UCHAR Number, WORD Key, PCWSTR Other, const char *Name)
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
    PressAll(&Key, 1);
    Result = WaitWithEvents(&Server.Asked, 1);
    ok(Result == WAIT_OBJECT_0, "%s: the server was not asked, %lu\n", Name, Result);

    CallThread = CreateThread(NULL, 0, CallWindowThread, &Call, 0, NULL);
    Waits[0] = Call.Answered;
    Waits[1] = Server.Left;
    Result = CallThread ? WaitWithEvents(Waits, ARRAYSIZE(Waits)) : WAIT_FAILED;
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
    if (CallThread)
    {
        AwaitThread(CallThread);
        CloseHandle(CallThread);
    }
    CloseHandle(Call.Answered);
    ok(DefineDosDeviceW(DDD_RAW_TARGET_PATH | DDD_REMOVE_DEFINITION | DDD_EXACT_MATCH_ON_REMOVE | DDD_NO_BROADCAST_SYSTEM, Drive, Target),
       "%s: the drive stays with the server, error %lu\n", Name, GetLastError());
}

START_TEST(DriveGone)
{
    WCHAR Temp[MAX_PATH], Local[MAX_PATH], Other[MAX_PATH], Target[MAX_PATH], Folder[MAX_PATH], Drive[] = L"X:";
    WCHAR File[MAX_PATH];
    HWINEVENTHOOK Hook, FocusHook;
    WSADATA Data;
    HANDLE Handle;
    HWND Window;

    ok(!WSAStartup(MAKEWORD(2, 2), &Data), "WSAStartup failed\n");
    GetTempPathW(ARRAYSIZE(Temp), Temp);
    GetLongPathNameW(Temp, Temp, ARRAYSIZE(Temp));
    StringCchPrintfW(Local, ARRAYSIZE(Local), L"%s%s", Temp, FOLDER_NAME);
    StringCchPrintfW(Other, ARRAYSIZE(Other), L"%s%s", Temp, OTHER_NAME);
    CreateDirectoryW(Local, NULL);
    CreateDirectoryW(Other, NULL);
    StringCchPrintfW(File, ARRAYSIZE(File), L"%s\\file.txt", Local);
    Handle = CreateFileW(File, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "no file, error %lu\n", GetLastError());
    CloseHandle(Handle);
    Drive[0] = FreeDrive();
    if (Drive[0] == UNICODE_NULL)
    {
        skip("No letter is free\n");
        goto Cleanup;
    }
    StringCchPrintfW(Target, ARRAYSIZE(Target), L"\\??\\%s", Temp);
    Target[wcslen(Target) - 1] = UNICODE_NULL;
    ok(DefineDosDeviceW(DDD_RAW_TARGET_PATH | DDD_NO_BROADCAST_SYSTEM, Drive, Target), "no drive, error %lu\n", GetLastError());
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
    if (Window && WaitForList(Window, 1))
    {
        CheckGoneDrive(Window, Drive, 91, VK_F5, Other, "refresh");
        CheckGoneDrive(Window, Drive, 92, ALT | VK_LEFT, Other, "back");
    }
    if (Window)
        PostMessageW(Window, WM_CLOSE, 0, 0);
    if (Hook)
        UnhookWinEvent(Hook);
    if (FocusHook)
        UnhookWinEvent(FocusHook);
    ok(DefineDosDeviceW(DDD_RAW_TARGET_PATH | DDD_REMOVE_DEFINITION | DDD_EXACT_MATCH_ON_REMOVE | DDD_NO_BROADCAST_SYSTEM, Drive, Target),
       "the drive stays, error %lu\n", GetLastError());
    CloseHandle(TitleEvent);
    CloseHandle(FrontEvent);
    CloseHandle(FocusEvent);

Cleanup:
    DeleteFileW(File);
    RemoveDirectoryW(Local);
    RemoveDirectoryW(Other);
    WSACleanup();
}
