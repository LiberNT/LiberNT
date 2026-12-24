/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the taskbar and Start show a program of a server that does not answer without waiting for it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#define WIN32_NO_STATUS
#include <winsock2.h>
#include <windows.h>
#include <commctrl.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <strsafe.h>
#include <libernt/taskbarpinnotify.h>
#include <libernt/startpins.h>
#include "../include/heldserver.h"

#define RECENT_KEY L"Software\\ReactOS\\StartMenu2\\RecentApps\\Executables"
#define OPEN_START (WM_USER + 260)

static HWND TaskWindow, Toolbar, Tray;

static BOOL CALLBACK FindTaskWindow(HWND Window, LPARAM Param)
{
    WCHAR Name[32];

    if (!GetClassNameW(Window, Name, ARRAYSIZE(Name)) || lstrcmpW(Name, L"MSTaskSwWClass"))
        return TRUE;
    TaskWindow = Window;
    return FALSE;
}

static BOOL MakeShortcut(PCWSTR Path, PCWSTR Target)
{
    PIDLIST_ABSOLUTE Item = SHSimpleIDListFromPath(Target);
    IPersistFile *File;
    IShellLinkW *Link;
    HRESULT Result;

    Result = CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IShellLinkW, (void **)&Link);
    ok(Result == S_OK, "No shortcut object: 0x%08lx\n", Result);
    if (FAILED(Result))
        return FALSE;
    Result = IShellLinkW_SetIDList(Link, Item);
    ok(Result == S_OK, "SetIDList returned 0x%08lx\n", Result);
    Result = IShellLinkW_QueryInterface(Link, &IID_IPersistFile, (void **)&File);
    ok(Result == S_OK, "The shortcut has no file: 0x%08lx\n", Result);
    if (SUCCEEDED(Result))
    {
        Result = IPersistFile_Save(File, Path, TRUE);
        ok(Result == S_OK, "%S was not saved: 0x%08lx\n", Path, Result);
        IPersistFile_Release(File);
    }
    IShellLinkW_Release(Link);
    ILFree(Item);
    return SUCCEEDED(Result);
}

static void SyncPins(void)
{
    SendMessageW(TaskWindow, RegisterWindowMessageW(TASKBAR_PIN_CHANGED_MESSAGE), 0, 0);
}

static BOOL StartCase(HELD_SERVER *Server, UCHAR Number, PWSTR Target, UINT Chars)
{
    if (!StartHeldServer(Server))
    {
        skip("Port 445 of this computer is taken: error %d\n", WSAGetLastError());
        return FALSE;
    }
    HeldServerPath(Number, L"\\lntheld\\lntprogram.exe", Target, Chars);
    return TRUE;
}

static void TestTaskbar(void)
{
    WCHAR Target[MAX_PATH], Shortcut[MAX_PATH];
    LRESULT Before, After;
    HELD_SERVER Server;
    PWSTR Folder;
    HRESULT Result;

    Result = SHGetKnownFolderPath(&FOLDERID_UserPinned, KF_FLAG_CREATE, NULL, &Folder);
    ok(Result == S_OK, "No folder for pins: 0x%08lx\n", Result);
    if (FAILED(Result))
        return;
    StringCchPrintfW(Shortcut, ARRAYSIZE(Shortcut), L"%s\\TaskBar", Folder);
    CoTaskMemFree(Folder);
    SHCreateDirectoryExW(NULL, Shortcut, NULL);
    PathAppendW(Shortcut, L"lntslowpin.lnk");
    if (!StartCase(&Server, 161, Target, ARRAYSIZE(Target)))
        return;
    SyncPins();
    Before = SendMessageW(Toolbar, TB_BUTTONCOUNT, 0, 0);
    if (MakeShortcut(Shortcut, Target))
    {
        SyncPins();
        SendMessageW(TaskWindow, WM_NULL, 0, 0);
        After = SendMessageW(Toolbar, TB_BUTTONCOUNT, 0, 0);
        ok(!EndHeldServer(&Server), "The taskbar waited until the client gave up on the server\n");
        ok(After == Before + 1, "The taskbar has %d buttons and had %d before the pin\n", (int)After, (int)Before);
    }
    else
    {
        EndHeldServer(&Server);
    }
    ok(DeleteFileW(Shortcut), "%S stays, error %lu\n", Shortcut, GetLastError());
    SyncPins();
    After = SendMessageW(Toolbar, TB_BUTTONCOUNT, 0, 0);
    ok(After == Before, "The taskbar has %d buttons after the pin has gone and had %d before\n", (int)After, (int)Before);
}

static void CheckStart(HELD_SERVER *Server, const char *Name)
{
    HWND Menu;

    SendMessageW(Tray, OPEN_START, 0, 0);
    Menu = FindWindowW(L"StartMenu2", NULL);
    ok(Menu && IsWindowVisible(Menu), "%s: Start did not open\n", Name);
    if (Menu)
        RedrawWindow(Menu, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
    SendMessageW(Tray, OPEN_START, 0, 0);
    ok(!EndHeldServer(Server), "%s: Start waited until the client gave up on the server\n", Name);
}

static void TestStart(void)
{
    WCHAR Target[MAX_PATH], Shortcut[MAX_PATH], List[MAX_PATH + 1];
    PWSTR Pins = StartPinsRead();
    ULONGLONG Now;
    HELD_SERVER Server;
    LONG Error;

    if (!Pins && RegGetValueW(HKEY_CURRENT_USER, START_PINS_KEY, START_PINS_VALUE, RRF_RT_ANY, NULL, NULL, NULL) == ERROR_SUCCESS)
    {
        ok(FALSE, "The pins of this user cannot be read\n");
        return;
    }
    if (StartCase(&Server, 162, List, MAX_PATH))
    {
        List[wcslen(List) + 1] = UNICODE_NULL;
        ok(StartPinsWrite(List), "The pins were not written\n");
        CheckStart(&Server, "a program");
    }
    if (StartCase(&Server, 163, Target, ARRAYSIZE(Target)))
    {
        GetTempPathW(ARRAYSIZE(Shortcut), Shortcut);
        PathAppendW(Shortcut, L"lntslowpin.lnk");
        if (MakeShortcut(Shortcut, Target))
        {
            StringCchCopyW(List, MAX_PATH, Shortcut);
            List[wcslen(List) + 1] = UNICODE_NULL;
            ok(StartPinsWrite(List), "The pins were not written\n");
            CheckStart(&Server, "a shortcut");
        }
        else
        {
            EndHeldServer(&Server);
        }
        DeleteFileW(Shortcut);
    }
    if (Pins)
        StartPinsWrite(Pins);
    else
        RegDeleteKeyValueW(HKEY_CURRENT_USER, START_PINS_KEY, START_PINS_VALUE);
    LocalFree(Pins);

    if (StartCase(&Server, 164, Target, ARRAYSIZE(Target)))
    {
        GetSystemTimeAsFileTime((FILETIME *)&Now);
        Error = RegSetKeyValueW(HKEY_CURRENT_USER, RECENT_KEY, Target, REG_QWORD, &Now, sizeof(Now));
        ok(Error == ERROR_SUCCESS, "The program was not made a recent one: %ld\n", Error);
        CheckStart(&Server, "a recent program");
        RegDeleteKeyValueW(HKEY_CURRENT_USER, RECENT_KEY, Target);
    }
}

START_TEST(SlowPins)
{
    WSADATA Data;

    Tray = FindWindowW(L"Shell_TrayWnd", NULL);
    if (Tray)
        EnumChildWindows(Tray, FindTaskWindow, 0);
    Toolbar = TaskWindow ? FindWindowExW(TaskWindow, NULL, TOOLBARCLASSNAMEW, NULL) : NULL;
    if (!Toolbar || !FindWindowW(L"StartMenu2", NULL))
    {
        skip("Requires the taskbar and the Start menu of LiberNT\n");
        return;
    }
    ok(!WSAStartup(MAKEWORD(2, 2), &Data), "WSAStartup failed\n");
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    TestTaskbar();
    TestStart();
    CoUninitialize();
    WSACleanup();
}
