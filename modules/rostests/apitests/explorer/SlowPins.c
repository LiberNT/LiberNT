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
#include "../include/waitlimit.h"

#define RECENT_KEY L"Software\\ReactOS\\StartMenu2\\RecentApps\\Executables"
#define OPEN_START (WM_USER + 260)
#define TASKBAND_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Taskband"
#define PIN_ORDER_VALUE L"ReactOSPinOrder"

static HWND TaskWindow, Tray;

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

static PWSTR ReadPinOrder(DWORD *Size)
{
    PWSTR Order;

    *Size = 0;
    if (RegGetValueW(HKEY_CURRENT_USER, TASKBAND_KEY, PIN_ORDER_VALUE, RRF_RT_REG_MULTI_SZ, NULL, NULL, Size) != ERROR_SUCCESS)
        return NULL;
    Order = LocalAlloc(LPTR, *Size);
    if (Order && RegGetValueW(HKEY_CURRENT_USER, TASKBAND_KEY, PIN_ORDER_VALUE, RRF_RT_REG_MULTI_SZ, NULL, Order, Size) != ERROR_SUCCESS)
        Order = LocalFree(Order);
    return Order;
}

/* The taskbar notes the pins among its buttons each time that it reads the pins. The number of its buttons says less:
 * another program may open or close a window meanwhile. */
static BOOL HasPinButton(PCWSTR Target)
{
    DWORD Size;
    PWSTR Order = ReadPinOrder(&Size), Entry;
    BOOL Found = FALSE;

    for (Entry = Order; Entry && *Entry && !Found; Entry += wcslen(Entry) + 1)
        Found = !lstrcmpiW(Entry, Target);
    LocalFree(Order);
    return Found;
}

/* The taskbar puts the pins off while it asks a window for its icon, and writes the note when it has read them */
static BOOL AwaitPinButton(PCWSTR Target, BOOL Wanted)
{
    HANDLE Written = CreateEventW(NULL, FALSE, FALSE, NULL);
    BOOL Has = !Wanted;
    HKEY Key;

    if (RegCreateKeyExW(HKEY_CURRENT_USER, TASKBAND_KEY, 0, NULL, 0, KEY_NOTIFY, NULL, &Key, NULL) == ERROR_SUCCESS)
    {
        SyncPins();
        while (RegNotifyChangeKeyValue(Key, FALSE, REG_NOTIFY_CHANGE_LAST_SET, Written, TRUE) == ERROR_SUCCESS)
        {
            Has = HasPinButton(Target);
            /* only a test that fails waits this long */
            if (Has == Wanted || WaitForSingleObject(Written, WAIT_LIMIT) != WAIT_OBJECT_0)
                break;
        }
        RegCloseKey(Key);
    }
    CloseHandle(Written);
    return Has == Wanted;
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
    WCHAR Target[MAX_PATH], Shortcut[MAX_PATH], Local[MAX_PATH], LocalShortcut[MAX_PATH];
    HELD_SERVER Server;
    PWSTR Folder, Order;
    HRESULT Result;
    DWORD Size;

    Result = SHGetKnownFolderPath(&FOLDERID_UserPinned, KF_FLAG_CREATE, NULL, &Folder);
    ok(Result == S_OK, "No folder for pins: 0x%08lx\n", Result);
    if (FAILED(Result))
        return;
    StringCchPrintfW(Shortcut, ARRAYSIZE(Shortcut), L"%s\\TaskBar", Folder);
    CoTaskMemFree(Folder);
    SHCreateDirectoryExW(NULL, Shortcut, NULL);
    StringCchCopyW(LocalShortcut, ARRAYSIZE(LocalShortcut), Shortcut);
    PathAppendW(LocalShortcut, L"lntlocalpin.lnk");
    PathAppendW(Shortcut, L"lntslowpin.lnk");
    GetSystemDirectoryW(Local, ARRAYSIZE(Local));
    PathAppendW(Local, L"notepad.exe");
    if (!StartCase(&Server, 161, Target, ARRAYSIZE(Target)))
        return;
    Order = ReadPinOrder(&Size);
    MakeShortcut(LocalShortcut, Local);
    ok(AwaitPinButton(Local, TRUE), "The taskbar has no button for %S\n", Local);
    ok(!HasPinButton(Target), "The taskbar has a button for %S before the pin\n", Target);
    if (MakeShortcut(Shortcut, Target))
    {
        ok(AwaitPinButton(Target, TRUE), "The taskbar has no button for %S\n", Target);
        ok(!EndHeldServer(&Server), "The taskbar waited until the client gave up on the server\n");
    }
    else
    {
        EndHeldServer(&Server);
    }
    ok(DeleteFileW(Shortcut), "%S stays, error %lu\n", Shortcut, GetLastError());
    ok(AwaitPinButton(Target, FALSE), "The taskbar has a button for %S after the pin has gone\n", Target);
    ok(HasPinButton(Local), "The taskbar has no button for %S any more\n", Local);
    ok(DeleteFileW(LocalShortcut), "%S stays, error %lu\n", LocalShortcut, GetLastError());
    SyncPins();
    if (Order)
        RegSetKeyValueW(HKEY_CURRENT_USER, TASKBAND_KEY, PIN_ORDER_VALUE, REG_MULTI_SZ, Order, Size);
    else
        RegDeleteKeyValueW(HKEY_CURRENT_USER, TASKBAND_KEY, PIN_ORDER_VALUE);
    LocalFree(Order);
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

static HWND Popup;

static void CALLBACK OnPopup(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    WCHAR Name[16];

    if (Window && GetClassNameW(Window, Name, ARRAYSIZE(Name)) && !lstrcmpW(Name, L"#32768"))
        Popup = Window;
}

static BOOL AwaitPopup(void)
{
    ULONGLONG End = GetTickCount64() + WAIT_LIMIT, Now;
    MSG Message;

    /* only a test that fails waits this long */
    while (!Popup && (Now = GetTickCount64()) < End)
    {
        MsgWaitForMultipleObjectsEx(0, NULL, (DWORD)(End - Now), QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
    return Popup != NULL;
}

static void CheckMenu(HELD_SERVER *Server, PCWSTR Query, const char *Name)
{
    HWINEVENTHOOK Hook;
    HWND Start, Edit;

    Popup = NULL;
    SendMessageW(Tray, OPEN_START, 0, 0);
    Start = FindWindowW(L"StartMenu2", NULL);
    ok(Start && IsWindowVisible(Start), "%s: Start did not open\n", Name);
    Edit = FindWindowExW(Start, NULL, L"EDIT", NULL);
    ok(Edit != NULL, "%s: Start has no search box\n", Name);
    Hook = SetWinEventHook(EVENT_SYSTEM_MENUPOPUPSTART, EVENT_SYSTEM_MENUPOPUPSTART, NULL, OnPopup, 0, 0, WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "%s: the menus cannot be followed\n", Name);
    SendMessageW(Edit, WM_SETTEXT, 0, (LPARAM)Query);
    PostMessageW(Edit, WM_KEYDOWN, VK_APPS, 1);
    ok(AwaitPopup(), "%s: the menu did not open\n", Name);
    ok(!EndHeldServer(Server), "%s: the menu waited until the client gave up on the server\n", Name);
    if (Popup)
        PostMessageW(Popup, WM_KEYDOWN, VK_ESCAPE, 1);
    UnhookWinEvent(Hook);
    SendMessageW(Start, WM_NULL, 0, 0);
    if (IsWindowVisible(Start))
        SendMessageW(Tray, OPEN_START, 0, 0);
}

static void TestStartMenu(void)
{
    static const WCHAR Paths[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\App Paths\\lntslowmenu.exe";
    WCHAR Target[MAX_PATH], Shortcut[MAX_PATH];
    HELD_SERVER Server;
    HRESULT Result;
    LONG Error;

    if (StartCase(&Server, 165, Target, ARRAYSIZE(Target)))
    {
        Error = RegSetKeyValueW(HKEY_LOCAL_MACHINE, Paths, NULL, REG_SZ, Target, (lstrlenW(Target) + 1) * sizeof(WCHAR));
        ok(Error == ERROR_SUCCESS, "The program was not registered: %ld\n", Error);
        CheckMenu(&Server, L"lntslowmenu", "the menu of a program");
        RegDeleteKeyW(HKEY_LOCAL_MACHINE, Paths);
    }
    Result = SHGetFolderPathW(NULL, CSIDL_PROGRAMS | CSIDL_FLAG_CREATE, NULL, SHGFP_TYPE_CURRENT, Shortcut);
    ok(Result == S_OK, "No folder for programs: 0x%08lx\n", Result);
    if (Result == S_OK && StartCase(&Server, 166, Target, ARRAYSIZE(Target)))
    {
        PathAppendW(Shortcut, L"lntslowlink.lnk");
        if (MakeShortcut(Shortcut, Target))
            CheckMenu(&Server, L"lntslowlink", "the menu of a shortcut");
        else
            EndHeldServer(&Server);
        ok(DeleteFileW(Shortcut), "%S stays, error %lu\n", Shortcut, GetLastError());
    }
}

START_TEST(SlowPins)
{
    WSADATA Data;

    Tray = FindWindowW(L"Shell_TrayWnd", NULL);
    if (Tray)
        EnumChildWindows(Tray, FindTaskWindow, 0);
    if (!TaskWindow || !FindWindowW(L"StartMenu2", NULL))
    {
        skip("Requires the taskbar and the Start menu of LiberNT\n");
        return;
    }
    ok(!WSAStartup(MAKEWORD(2, 2), &Data), "WSAStartup failed\n");
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    TestTaskbar();
    TestStart();
    TestStartMenu();
    CoUninitialize();
    WSACleanup();
}
