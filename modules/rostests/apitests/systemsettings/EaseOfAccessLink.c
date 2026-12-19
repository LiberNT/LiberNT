/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that Ease of Access opens in Settings and that no access.cpl is installed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winuser.h>
#include <shellapi.h>
#include <strsafe.h>

#define OPEN_LIMIT 30000

static HWND SettingsWindow;

static BOOL
IsSettingsWindow(HWND Window)
{
    WCHAR Title[64] = L"";

    if (GetAncestor(Window, GA_PARENT) != GetDesktopWindow())
        return FALSE;
    GetWindowTextW(Window, Title, _countof(Title));
    return wcscmp(Title, L"Settings") == 0;
}

static VOID CALLBACK
OnWindowEvent(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    if (SettingsWindow == NULL && Window != NULL && Object == OBJID_WINDOW && Child == CHILDID_SELF &&
        IsSettingsWindow(Window))
    {
        SettingsWindow = Window;
    }
}

static BOOL CALLBACK
FindSettings(HWND Window, LPARAM Param)
{
    if (!IsSettingsWindow(Window))
        return TRUE;
    *(HWND *)Param = Window;
    return FALSE;
}

static VOID
CheckNoAccessCpl(VOID)
{
    WCHAR Path[MAX_PATH];
    DWORD Attributes, Error;
    HRESULT hr;
    UINT Length = GetSystemDirectoryW(Path, _countof(Path));

    ok(Length != 0 && Length < _countof(Path), "GetSystemDirectoryW returned %u\n", Length);
    if (!Length || Length >= _countof(Path))
        return;

    hr = StringCchCatW(Path, _countof(Path), L"\\access.cpl");
    ok(SUCCEEDED(hr), "Cannot build the access.cpl path, hr %#lx\n", hr);
    if (FAILED(hr))
        return;

    Attributes = GetFileAttributesW(Path);
    Error = GetLastError();
    ok(Attributes == INVALID_FILE_ATTRIBUTES, "%ls is installed\n", Path);
    if (Attributes == INVALID_FILE_ATTRIBUTES)
        ok(Error == ERROR_FILE_NOT_FOUND, "GetFileAttributesW(%ls) failed with error %lu\n", Path, Error);
}

static VOID
CheckMouseLink(VOID)
{
    SHELLEXECUTEINFOW Info = { sizeof(Info) };
    HWINEVENTHOOK Hook;
    HWND Existing = NULL;
    DWORD Start;
    MSG Message;

    EnumWindows(FindSettings, (LPARAM)&Existing);
    if (Existing)
    {
        skip("a Settings window is already open\n");
        return;
    }

    SettingsWindow = NULL;
    Hook = SetWinEventHook(EVENT_OBJECT_CREATE, EVENT_OBJECT_NAMECHANGE, NULL, OnWindowEvent, 0, 0,
                           WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "SetWinEventHook failed, error %lu\n", GetLastError());
    if (Hook == NULL)
        return;

    Info.fMask = SEE_MASK_FLAG_NO_UI;
    Info.lpFile = L"ms-settings:easeofaccess-mouse";
    Info.nShow = SW_SHOWNORMAL;
    ok(ShellExecuteExW(&Info), "ShellExecuteEx(%ls) failed, error %lu\n", Info.lpFile, GetLastError());

    EnumWindows(FindSettings, (LPARAM)&SettingsWindow);
    Start = GetTickCount();
    while (SettingsWindow == NULL)
    {
        DWORD Elapsed = GetTickCount() - Start;

        if (Elapsed >= OPEN_LIMIT ||
            MsgWaitForMultipleObjects(0, NULL, FALSE, OPEN_LIMIT - Elapsed, QS_ALLINPUT) != WAIT_OBJECT_0)
        {
            break;
        }
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
    ok(UnhookWinEvent(Hook), "UnhookWinEvent failed, error %lu\n", GetLastError());

    ok(SettingsWindow != NULL, "%ls opened no Settings window\n", Info.lpFile);
    if (SettingsWindow)
        PostMessageW(SettingsWindow, WM_CLOSE, 0, 0);
}

START_TEST(EaseOfAccessLink)
{
    CheckNoAccessCpl();
    CheckMouseLink();
}
