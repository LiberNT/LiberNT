/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Installed apps follows changes to uninstall registrations
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include "resource.h"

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
    DWORD Disposition, Pid = 0;
    HANDLE Change;
    LONG Error;
    int Before = 0;

    wsprintfW(Key, L"LiberNT_InstalledApps_%lu", GetCurrentProcessId());
    Error = RegCreateKeyExW(HKEY_CURRENT_USER, UNINSTALL, 0, NULL, 0, KEY_READ | KEY_WRITE, NULL, &Parent, NULL);
    ok_long(Error, ERROR_SUCCESS);
    if (Error)
        return;
    Error = RegCreateKeyExW(Parent, Key, 0, NULL, 0, KEY_WRITE, NULL, &App, &Disposition);
    ok_long(Error, ERROR_SUCCESS);
    if (Error || Disposition != REG_CREATED_NEW_KEY)
    {
        if (!Error)
        {
            RegCloseKey(App);
            skip("The private application key already exists\n");
        }
        RegCloseKey(Parent);
        return;
    }
    ok_long(RegSetValueExW(App, L"DisplayName", 0, REG_SZ, (const BYTE *)Name, sizeof(Name)), ERROR_SUCCESS);
    ok_long(RegSetValueExW(App, L"UninstallString", 0, REG_SZ, (const BYTE *)Command, sizeof(Command)), ERROR_SUCCESS);
    RegCloseKey(App);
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
            WaitForInputIdle(Info.hProcess, INFINITE);
            Window = FindWindowW(L"LiberNTSettingsWindow", NULL);
            GetWindowThreadProcessId(Window, &Pid);
            ok(Pid == Info.dwProcessId, "No Settings window for %lu\n", Info.dwProcessId);
            if (Pid != Info.dwProcessId)
                Window = NULL;
        }
    }
    else
        skip("Requires an available LiberNT Settings window\n");
    if (Module)
        FreeLibrary(Module);

    if (Window)
    {
        Before = CountButtons(Window, Caption);
        ok(Before > 0, "No uninstall actions\n");
    }
    Change = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(Change != NULL, "CreateEvent failed: %lu\n", GetLastError());
    ok_long(RegNotifyChangeKeyValue(Parent, TRUE, REG_NOTIFY_CHANGE_NAME | REG_NOTIFY_CHANGE_LAST_SET,
                                   Change, TRUE), ERROR_SUCCESS);
    ok_long(RegDeleteKeyW(Parent, Key), ERROR_SUCCESS);
    ok_long(WaitForSingleObject(Change, 0), WAIT_OBJECT_0);
    ok_long(RegOpenKeyExW(Parent, Key, 0, KEY_READ, &App), ERROR_FILE_NOT_FOUND);
    if (Window)
    {
        SendMessageW(Window, WM_ACTIVATE, WA_ACTIVE, 0);
        ok_int(CountButtons(Window, Caption), Before - 1);
        SendMessageW(Window, WM_CLOSE, 0, 0);
        WaitForSingleObject(Info.hProcess, INFINITE);
    }
    if (Info.hProcess)
    {
        CloseHandle(Info.hThread);
        CloseHandle(Info.hProcess);
    }
    RegCloseKey(Parent);
    if (Change)
        CloseHandle(Change);
}
