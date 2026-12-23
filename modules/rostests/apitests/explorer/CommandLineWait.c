/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A folder window started for a server that does not answer shows up at once
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#define WIN32_NO_STATUS
#include <winsock2.h>
#include <windows.h>
#include <strsafe.h>
#include <heldserver.h>

static HANDLE Shown, Gone;
static HWND Window;

static void CALLBACK OnWindowEvent(HWINEVENTHOOK Hook, DWORD Event, HWND Changed, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    WCHAR Class[32];

    if (Object != OBJID_WINDOW || Child != CHILDID_SELF)
        return;
    if (Event == EVENT_OBJECT_DESTROY && Changed == Window)
        SetEvent(Gone);
    if (Event == EVENT_OBJECT_SHOW && !Window && GetClassNameW(Changed, Class, ARRAYSIZE(Class)) && !wcscmp(Class, L"CabinetWClass"))
    {
        Window = Changed;
        SetEvent(Shown);
    }
}

static DWORD WaitWithEvents(const HANDLE *Handles, DWORD Count)
{
    DWORD Result;
    MSG Message;

    while ((Result = MsgWaitForMultipleObjects(Count, Handles, FALSE, INFINITE, QS_ALLINPUT)) == WAIT_OBJECT_0 + Count)
    {
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
    return Result;
}

static DWORD WINAPI AskDesktopThread(PVOID Parameter)
{
    SendMessageW(GetShellWindow(), WM_NULL, 0, 0);
    return 0;
}

static void TestCommand(PCSTR What, PCWSTR Switch, UCHAR Number, PCWSTR Rest)
{
    WCHAR Path[MAX_PATH], Explorer[MAX_PATH], Command[2 * MAX_PATH];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    HELD_SERVER Server;
    HANDLE Waits[2], Desktop;
    DWORD Result;

    if (!StartHeldServer(&Server))
    {
        skip("%s: Port 445 of this computer is taken: error %d\n", What, WSAGetLastError());
        return;
    }
    Window = NULL;
    ResetEvent(Shown);
    ResetEvent(Gone);
    HeldServerPath(Number, Rest, Path, ARRAYSIZE(Path));
    GetWindowsDirectoryW(Explorer, ARRAYSIZE(Explorer));
    StringCchPrintfW(Command, ARRAYSIZE(Command), L"\"%s\\explorer.exe\" %s%s", Explorer, Switch, Path);
    if (!CreateProcessW(NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
    {
        ok(FALSE, "%s: CreateProcessW failed with error %lu\n", What, GetLastError());
        EndHeldServer(&Server);
        return;
    }

    Waits[0] = Server.Asked;
    WaitWithEvents(Waits, 1);
    Waits[1] = Server.Left;
    Desktop = CreateThread(NULL, 0, AskDesktopThread, NULL, 0, NULL);
    Waits[0] = Desktop;
    Result = WaitWithEvents(Waits, ARRAYSIZE(Waits));
    ok(Result == WAIT_OBJECT_0, "%s: The desktop did not answer before the client gave up on the server\n", What);
    Waits[0] = Shown;
    Result = WaitWithEvents(Waits, ARRAYSIZE(Waits));
    ok(Result == WAIT_OBJECT_0, "%s: No window showed up before the client gave up on the server\n", What);
    Waits[0] = Process.hProcess;
    Result = WaitWithEvents(Waits, ARRAYSIZE(Waits));
    ok(Result == WAIT_OBJECT_0, "%s: The started program waited for the server\n", What);

    Waits[1] = Shown;
    WaitWithEvents(Waits, ARRAYSIZE(Waits));
    if (Window)
    {
        PostMessageW(Window, WM_CLOSE, 0, 0);
        Waits[0] = Gone;
        Waits[1] = Server.Left;
        Result = WaitWithEvents(Waits, ARRAYSIZE(Waits));
        ok(Result == WAIT_OBJECT_0, "%s: The window did not close before the client gave up on the server\n", What);
        WaitWithEvents(&Gone, 1);
    }
    EndHeldServer(&Server);
    WaitWithEvents(&Desktop, 1);
    WaitWithEvents(&Process.hProcess, 1);
    CloseHandle(Desktop);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
}

START_TEST(CommandLineWait)
{
    HWINEVENTHOOK Hook;
    WSADATA Data;

    ok(!WSAStartup(MAKEWORD(2, 2), &Data), "WSAStartup failed\n");
    Shown = CreateEventW(NULL, TRUE, FALSE, NULL);
    Gone = CreateEventW(NULL, TRUE, FALSE, NULL);
    Hook = SetWinEventHook(EVENT_OBJECT_DESTROY, EVENT_OBJECT_SHOW, NULL, OnWindowEvent, 0, 0,
                           WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    ok(Hook != NULL, "SetWinEventHook failed with error %lu\n", GetLastError());
    TestCommand("folder", L"", 31, L"\\lntheld");
    TestCommand("select", L"/select,", 32, L"\\lntheld\\folder\\file.txt");
    UnhookWinEvent(Hook);
    CloseHandle(Gone);
    CloseHandle(Shown);
    WSACleanup();
}
