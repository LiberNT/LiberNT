/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Installed apps follows changes to uninstall registrations
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include "resource.h"

#define STAGE_TIMEOUT 5000
#define UNINSTALL L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall"

static int
CountButtons(HWND Window, PCWSTR Caption)
{
    HWND Child = NULL;
    int Count = 0;

    while ((Child = FindWindowExW(Window, Child, L"Button", Caption)) != NULL)
        Count++;
    return Count;
}

static BOOL Tabbed;

static void CALLBACK
OnFocus(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    if (Window && Object == OBJID_CLIENT)
        Tabbed = TRUE;
}

static DWORD
DispatchTab(HWND Window, const PROCESS_INFORMATION *Info)
{
    HWINEVENTHOOK Hook;
    MSG Message;
    DWORD Start, Elapsed, Result = WAIT_FAILED;

    Hook = SetWinEventHook(EVENT_OBJECT_FOCUS, EVENT_OBJECT_FOCUS, NULL, OnFocus,
                           Info->dwProcessId, Info->dwThreadId, WINEVENT_OUTOFCONTEXT);
    if (!Hook)
        return WAIT_FAILED;
    Tabbed = FALSE;
    Start = GetTickCount();
    if (PostMessageW(Window, WM_KEYDOWN, VK_TAB, 1))
    {
        while (!Tabbed)
        {
            Elapsed = GetTickCount() - Start;
            if (Elapsed >= STAGE_TIMEOUT)
            {
                Result = WAIT_TIMEOUT;
                break;
            }
            Result = MsgWaitForMultipleObjectsEx(1, &Info->hProcess, STAGE_TIMEOUT - Elapsed,
                                                 QS_ALLINPUT, MWMO_INPUTAVAILABLE);
            if (Result != WAIT_OBJECT_0 + 1)
                break;
            if (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
                DispatchMessageW(&Message);
        }
    }
    UnhookWinEvent(Hook);
    return Tabbed ? WAIT_OBJECT_0 + 1 : Result;
}

START_TEST(InstalledApps)
{
    static const WCHAR Name[] = L"LiberNT InstalledApps test";
    static const WCHAR Command[] = L"cmd.exe /c exit";
    WCHAR Path[MAX_PATH], Args[MAX_PATH * 2], Key[64], Caption[80];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info = { 0 };
    HKEY Parent, App;
    HWND Window = NULL;
    HMODULE Module;
    DWORD Disposition, ParentDisposition, Result, Pid = 0;
    HANDLE Change;
    LONG Error;
    int Before = 0;

    wsprintfW(Key, L"LiberNT_InstalledApps_%lu", GetCurrentProcessId());
    GetWindowsDirectoryW(Path, _countof(Path));
    lstrcatW(Path, L"\\ImmersiveControlPanel\\SystemSettings.exe");
    Module = LoadLibraryExW(Path, NULL, LOAD_LIBRARY_AS_DATAFILE);
    if (Module && LoadStringW(Module, IDS_UNINSTALL, Caption, _countof(Caption)) &&
        !FindWindowW(L"LiberNTSettingsWindow", NULL))
    {
        wsprintfW(Args, L"\"%s\" ms-settings:appsfeatures", Path);
        ok(CreateProcessW(Path, Args, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info),
           "Cannot start Settings: %lu\n", GetLastError());
        if (Info.hProcess)
        {
            Result = WaitForInputIdle(Info.hProcess, STAGE_TIMEOUT);
            ok(!Result, "Settings input idle wait returned %lu (timeout %u)\n", Result, WAIT_TIMEOUT);
            if (Result)
                goto cleanup;
            Window = FindWindowW(L"LiberNTSettingsWindow", NULL);
            GetWindowThreadProcessId(Window, &Pid);
            ok(Pid == Info.dwProcessId, "No Settings window for %lu\n", Info.dwProcessId);
            if (Pid != Info.dwProcessId)
            {
                Window = NULL;
                goto cleanup;
            }
        }
    }
    else
        skip("Requires an available LiberNT Settings window\n");
    if (Window)
        Before = CountButtons(Window, Caption);
    Error = RegCreateKeyExW(HKEY_CURRENT_USER, UNINSTALL, 0, NULL, 0, KEY_READ | KEY_WRITE, NULL, &Parent, &ParentDisposition);
    ok_long(Error, ERROR_SUCCESS);
    if (Error)
        goto cleanup;
    trace("Uninstall root after launch: %s\n", ParentDisposition == REG_CREATED_NEW_KEY ? "REG_CREATED_NEW_KEY" : "REG_OPENED_EXISTING_KEY");
    Error = RegCreateKeyExW(Parent, Key, 0, NULL, 0, KEY_WRITE, NULL, &App, &Disposition);
    ok_long(Error, ERROR_SUCCESS);
    if (Error || Disposition != REG_CREATED_NEW_KEY)
    {
        if (!Error)
        {
            RegCloseKey(App);
            skip("The private application key already exists\n");
        }
        goto close_parent;
    }
    ok_long(RegSetValueExW(App, L"DisplayName", 0, REG_SZ, (const BYTE *)Name, sizeof(Name)), ERROR_SUCCESS);
    ok_long(RegSetValueExW(App, L"UninstallString", 0, REG_SZ, (const BYTE *)Command, sizeof(Command)), ERROR_SUCCESS);
    RegCloseKey(App);
    if (Window)
    {
        Result = DispatchTab(Window, &Info);
        ok(Result == WAIT_OBJECT_0 + 1, "Focus wait after installation returned %lu (timeout %u)\n", Result, WAIT_TIMEOUT);
        if (Result != WAIT_OBJECT_0 + 1)
        {
            RegDeleteKeyW(Parent, Key);
            goto close_parent;
        }
        ok_int(CountButtons(Window, Caption), Before + 1);
    }
    Change = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(Change != NULL, "CreateEvent failed: %lu\n", GetLastError());
    ok_long(RegNotifyChangeKeyValue(Parent, TRUE, REG_NOTIFY_CHANGE_NAME | REG_NOTIFY_CHANGE_LAST_SET,
                                   Change, TRUE), ERROR_SUCCESS);
    ok_long(RegDeleteKeyW(Parent, Key), ERROR_SUCCESS);
    ok_long(WaitForSingleObject(Change, 0), WAIT_OBJECT_0);
    Error = RegOpenKeyExW(Parent, Key, 0, KEY_READ, &App);
    ok_long(Error, ERROR_FILE_NOT_FOUND);
    if (!Error)
        RegCloseKey(App);
    if (Window)
    {
        Result = DispatchTab(Window, &Info);
        ok(Result == WAIT_OBJECT_0 + 1, "Focus wait after removal returned %lu (timeout %u)\n", Result, WAIT_TIMEOUT);
        ok_int(CountButtons(Window, Caption), Before);
    }
    if (Change)
        CloseHandle(Change);
close_parent:
    RegCloseKey(Parent);
    if (ParentDisposition == REG_CREATED_NEW_KEY)
        RegDeleteKeyW(HKEY_CURRENT_USER, UNINSTALL);

cleanup:
    if (Module)
        FreeLibrary(Module);
    if (Info.hProcess)
    {
        if (Window)
            PostMessageW(Window, WM_CLOSE, 0, 0);
        Result = WaitForSingleObject(Info.hProcess, Window ? STAGE_TIMEOUT : 0);
        if (Window)
            ok(Result == WAIT_OBJECT_0, "Settings close wait returned %lu (timeout %u)\n", Result, WAIT_TIMEOUT);
        if (Result != WAIT_OBJECT_0)
            ok(TerminateProcess(Info.hProcess, 1), "TerminateProcess failed: %lu\n", GetLastError());
        CloseHandle(Info.hThread);
        CloseHandle(Info.hProcess);
    }
}

static HKEY TestRoot;
static LSTATUS DeleteStatus, NotifyStatus;

static LSTATUS WINAPI
DeleteBeforeNotify(HKEY Key, BOOL Subtree, DWORD Filter, HANDLE Event, BOOL Async)
{
    if (!Subtree)
        return RegNotifyChangeKeyValue(Key, Subtree, Filter, Event, Async);

    DeleteStatus = RegDeleteKeyW(TestRoot, UNINSTALL);
    NotifyStatus = RegNotifyChangeKeyValue(Key, Subtree, Filter, Event, Async);
    return NotifyStatus;
}

#define RegNotifyChangeKeyValue DeleteBeforeNotify
#include "appwatch.h"
#undef RegNotifyChangeKeyValue

START_TEST(AppWatch)
{
    WCHAR Path[96];
    DWORD Disposition;
    HKEY Key, Watch;
    HANDLE Event;
    LSTATUS Status;

    wsprintfW(Path, L"Software\\LiberNTAppWatch%lu", GetCurrentProcessId());
    Status = RegCreateKeyExW(HKEY_CURRENT_USER, Path, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &TestRoot, &Disposition);
    ok(Status == ERROR_SUCCESS, "Creating test root returned %ld\n", Status);
    if (Status != ERROR_SUCCESS)
        return;
    ok(Disposition == REG_CREATED_NEW_KEY, "Test root already exists\n");
    if (Disposition != REG_CREATED_NEW_KEY)
    {
        RegCloseKey(TestRoot);
        return;
    }

    Event = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(Event != NULL, "CreateEvent failed, error %lu\n", GetLastError());
    if (!Event)
        goto Cleanup;
    Status = RegCreateKeyExW(TestRoot, UNINSTALL, 0, NULL, 0, KEY_READ, NULL, &Key, NULL);
    ok(Status == ERROR_SUCCESS, "Creating child returned %ld\n", Status);
    if (Status != ERROR_SUCCESS)
        goto Cleanup;
    RegCloseKey(Key);

    Watch = WatchApps(TestRoot, 0, Event);
    ok(DeleteStatus == ERROR_SUCCESS, "Deleting child returned %ld\n", DeleteStatus);
    ok(NotifyStatus == ERROR_KEY_DELETED, "Notification on deleted key returned %ld\n", NotifyStatus);
    ok(Watch != NULL, "No watch left after deletion\n");
    ok(WaitForSingleObject(Event, 0) == WAIT_TIMEOUT, "Event already signaled\n");
    Status = RegCreateKeyExW(TestRoot, UNINSTALL, 0, NULL, 0, KEY_READ, NULL, &Key, NULL);
    ok(Status == ERROR_SUCCESS, "Recreating child returned %ld\n", Status);
    if (Status == ERROR_SUCCESS)
    {
        RegCloseKey(Key);
        ok(WaitForSingleObject(Event, 0) == WAIT_OBJECT_0, "Missed replacement key\n");
    }
    if (Watch)
        RegCloseKey(Watch);

Cleanup:
    if (Event)
        CloseHandle(Event);
    RegCloseKey(TestRoot);
    Status = RegDeleteTreeW(HKEY_CURRENT_USER, Path);
    ok(Status == ERROR_SUCCESS, "Removing test root returned %ld\n", Status);
}
