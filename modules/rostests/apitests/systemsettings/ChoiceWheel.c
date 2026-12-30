/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The wheel over a closed list of the Settings app scrolls the page and leaves the choice alone
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>

#define UNINSTALL L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall"
#define APPS 20
/* Only a Settings app that stopped answering reaches this limit */
#define ANSWER_LIMIT 10000

static HWND Choice;
static BOOL Left;

static void
AppKey(PWSTR Key, UINT Index)
{
    wsprintfW(Key, UNINSTALL L"\\LiberNT_ChoiceWheel_%u", Index);
}

/* Enough apps to have a page that scrolls */
static void
AddApps(void)
{
    WCHAR Key[MAX_PATH], Name[64];
    LSTATUS Status;
    UINT Index;

    for (Index = 0; Index < APPS; Index++)
    {
        AppKey(Key, Index);
        wsprintfW(Name, L"Choice wheel %02u", Index);
        Status = RegSetKeyValueW(HKEY_CURRENT_USER, Key, L"DisplayName", REG_SZ, Name, (lstrlenW(Name) + 1) * sizeof(WCHAR));
        ok(Status == ERROR_SUCCESS, "App %u could not be registered: %ld\n", Index, Status);
    }
}

static void
RemoveApps(void)
{
    WCHAR Key[MAX_PATH];
    UINT Index;

    for (Index = 0; Index < APPS; Index++)
    {
        AppKey(Key, Index);
        RegDeleteKeyW(HKEY_CURRENT_USER, Key);
    }
}

static BOOL CALLBACK
FindChoice(HWND Window, LPARAM Param)
{
    WCHAR Class[16];

    if (!IsWindowVisible(Window) || !GetClassNameW(Window, Class, _countof(Class)) || lstrcmpiW(Class, L"ComboBox"))
        return TRUE;
    Choice = Window;
    return FALSE;
}

static void CALLBACK
OnHide(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    if (Window == Choice && Object == OBJID_WINDOW)
        Left = TRUE;
}

static LRESULT
Ask(UINT Message, WPARAM WParam)
{
    DWORD_PTR Answer = 0;

    ok(SendMessageTimeoutW(Choice, Message, WParam, 0, SMTO_NORMAL, ANSWER_LIMIT, &Answer) != 0,
       "Message %#x got no answer: %lu\n", Message, GetLastError());
    return (LRESULT)Answer;
}

static BOOL
WaitUntilLeft(HANDLE Process)
{
    MSG Message;

    while (!Left)
    {
        if (MsgWaitForMultipleObjects(1, &Process, FALSE, ANSWER_LIMIT, QS_ALLINPUT) != WAIT_OBJECT_0 + 1)
            return FALSE;
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
    return TRUE;
}

START_TEST(ChoiceWheel)
{
    WCHAR Path[MAX_PATH], Command[MAX_PATH * 2];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    HWINEVENTHOOK Hook;
    LRESULT Before, After;
    BOOL Kept;
    HWND Window;

    GetWindowsDirectoryW(Path, _countof(Path));
    lstrcatW(Path, L"\\ImmersiveControlPanel\\SystemSettings.exe");
    if (FindWindowW(L"LiberNTSettingsWindow", NULL))
    {
        skip("Settings is open already\n");
        return;
    }
    AddApps();
    wsprintfW(Command, L"\"%s\" ms-settings:appsfeatures", Path);
    if (!CreateProcessW(Path, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info))
    {
        skip("Settings did not start: %lu\n", GetLastError());
        RemoveApps();
        return;
    }
    WaitForInputIdle(Info.hProcess, INFINITE);
    Window = FindWindowW(L"LiberNTSettingsWindow", NULL);
    ok(Window != NULL, "The Settings window is missing\n");
    if (Window)
        EnumChildWindows(Window, FindChoice, 0);
    ok(Choice != NULL, "The page of the installed apps has no list to sort by\n");
    if (Choice)
    {
        Hook = SetWinEventHook(EVENT_OBJECT_HIDE, EVENT_OBJECT_HIDE, NULL, OnHide, Info.dwProcessId, Info.dwThreadId,
                               WINEVENT_OUTOFCONTEXT);
        ok(Hook != NULL, "SetWinEventHook failed: %lu\n", GetLastError());
        Before = Ask(CB_GETCURSEL, 0);
        Ask(WM_MOUSEWHEEL, MAKEWPARAM(0, (WORD)(-8 * WHEEL_DELTA)));
        After = Ask(CB_GETCURSEL, 0);
        /* Settings builds the page and its list again when the choice changes */
        Kept = After == Before && IsWindow(Choice);
        ok(Kept, "The wheel changed the choice: %I64d was %I64d, the list is %s\n", (LONGLONG)After, (LONGLONG)Before, IsWindow(Choice) ? "kept" : "new");
        if (Hook && Kept)
        {
            ok(WaitUntilLeft(Info.hProcess), "The wheel over the list did not scroll the page\n");
            ok(IsWindow(Choice), "The page was built again instead of scrolled\n");
        }
        if (Hook)
            UnhookWinEvent(Hook);
    }
    if (Window)
        PostMessageW(Window, WM_CLOSE, 0, 0);
    ok(WaitForSingleObject(Info.hProcess, ANSWER_LIMIT) == WAIT_OBJECT_0, "Settings did not close\n");
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
    RemoveApps();
}
