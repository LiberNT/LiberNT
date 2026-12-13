/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A choice of the Settings app is applied when it is picked, not while the list is browsed
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>

#include <windows.h>

typedef struct _SEARCH { DWORD ProcessId; HWND Window; HWND Combo; } SEARCH;

static LONG Menus, Dialogs;

static VOID CALLBACK WindowShown(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread,
                                 DWORD Time)
{
    WCHAR Class[64];

    if (Object != OBJID_WINDOW || !GetClassNameW(Window, Class, _countof(Class)))
        return;
    if (!lstrcmpW(Class, L"LiberNTSettingsMenu"))
        ++Menus;
    else if (!lstrcmpW(Class, L"#32770"))
        ++Dialogs;
}

static void DispatchShown(void)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
}

static BOOL WaitForShown(const LONG *Shown, HANDLE Process)
{
    for (;;)
    {
        DispatchShown();
        if (*Shown)
            return TRUE;
        if (MsgWaitForMultipleObjects(1, &Process, FALSE, INFINITE, QS_ALLINPUT) != WAIT_OBJECT_0 + 1)
            return FALSE;
    }
}

static BOOL CALLBACK FindTop(HWND Window, LPARAM Param)
{
    SEARCH *Search = (SEARCH *)Param;
    DWORD ProcessId = 0;
    WCHAR Class[64];
    GetWindowThreadProcessId(Window, &ProcessId);
    if (ProcessId == Search->ProcessId && IsWindowVisible(Window) && GetClassNameW(Window, Class, _countof(Class)) &&
        lstrcmpW(Class, L"#32770"))
    {
        Search->Window = Window;
        return FALSE;
    }
    return TRUE;
}

static BOOL CALLBACK FindScale(HWND Window, LPARAM Param)
{
    SEARCH *Search = (SEARCH *)Param;
    WCHAR Class[64], Item[64];
    LRESULT Count, i;
    if (!GetClassNameW(Window, Class, _countof(Class)) || lstrcmpiW(Class, L"ComboBox"))
        return TRUE;
    Count = SendMessageW(Window, CB_GETCOUNT, 0, 0);
    for (i = 0; i < Count; i++)
    {
        if (SendMessageW(Window, CB_GETLBTEXTLEN, i, 0) < (LRESULT)_countof(Item) &&
            SendMessageW(Window, CB_GETLBTEXT, i, (LPARAM)Item) != CB_ERR && !wcsncmp(Item, L"125%", 4))
        {
            Search->Combo = Window;
            return FALSE;
        }
    }
    return TRUE;
}

static DWORD LogPixels(void)
{
    DWORD Value = 0, Size = sizeof(Value);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\FontDPI", L"LogPixels",
                     RRF_RT_REG_DWORD, NULL, &Value, &Size) != ERROR_SUCCESS)
        return 0;
    return Value;
}

static void SetLogPixels(DWORD Value)
{
    ok(RegSetKeyValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\FontDPI", L"LogPixels",
                       REG_DWORD, &Value, sizeof(Value)) == ERROR_SUCCESS, "the scale could not be put back\n");
}

static void Key(HWND Window, WPARAM VirtualKey)
{
    SendMessageW(Window, WM_KEYDOWN, VirtualKey, 1);
    SendMessageW(Window, WM_KEYUP, VirtualKey, 0xC0000001);
}

static void FindSettledScale(SEARCH *Search)
{
    HWND Last = Search->Combo;
    DWORD Stable = GetTickCount(), Begin = GetTickCount();

    while (GetTickCount() - Stable < 3000 && GetTickCount() - Begin < 60000)
    {
        Sleep(250);
        Search->Combo = NULL;
        EnumChildWindows(Search->Window, FindScale, (LPARAM)Search);
        if (Search->Combo != Last)
        {
            Last = Search->Combo;
            Stable = GetTickCount();
        }
    }
}

static BOOL OpenDisplayPage(PROCESS_INFORMATION *Info, SEARCH *Search)
{
    WCHAR Path[MAX_PATH], Command[MAX_PATH + 32];
    STARTUPINFOW Startup = { sizeof(Startup) };
    int i;

    GetWindowsDirectoryW(Path, _countof(Path));
    lstrcatW(Path, L"\\ImmersiveControlPanel\\systemsettings.exe");
    wsprintfW(Command, L"\"%s\" ms-settings:display", Path);
    if (!CreateProcessW(Path, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, Info))
        return FALSE;
    ZeroMemory(Search, sizeof(*Search));
    Search->ProcessId = Info->dwProcessId;
    for (i = 0; i < 100 && !Search->Combo; i++)
    {
        Sleep(200);
        Search->Window = NULL;
        EnumWindows(FindTop, (LPARAM)Search);
        if (Search->Window)
            EnumChildWindows(Search->Window, FindScale, (LPARAM)Search);
    }
    FindSettledScale(Search);
    return TRUE;
}

static void CloseDisplayPage(PROCESS_INFORMATION *Info)
{
    TerminateProcess(Info->hProcess, 0);
    WaitForSingleObject(Info->hProcess, 5000);
    CloseHandle(Info->hProcess);
    CloseHandle(Info->hThread);
}

START_TEST(SettingsChoiceCommit)
{
    PROCESS_INFORMATION Info;
    SEARCH Search;
    HWINEVENTHOOK Hook;
    LRESULT Start, Browsed;
    DWORD Before;

    if (!OpenDisplayPage(&Info, &Search))
    {
        skip("systemsettings.exe did not start: %lu\n", GetLastError());
        return;
    }
    ok(Search.Combo != NULL, "the Scale choice of the Display page was not found\n");
    if (!Search.Combo)
        goto done;
    ok(IsWindowEnabled(Search.Combo), "the Scale choice is disabled\n");

    Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, NULL, WindowShown, Info.dwProcessId, 0,
                           WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "the windows of the Settings app cannot be followed\n");
    if (!Hook)
        goto done;
    Before = LogPixels();
    Start = SendMessageW(Search.Combo, CB_GETCURSEL, 0, 0);
    ok(Start == 0, "the Scale choice starts at %Id\n", (INT_PTR)Start);

    SendMessageW(Search.Combo, CB_SHOWDROPDOWN, TRUE, 0);
    ok(SendMessageW(Search.Combo, CB_GETDROPPEDSTATE, 0, 0), "the list did not open\n");
    Key(Search.Combo, VK_DOWN);
    Browsed = SendMessageW(Search.Combo, CB_GETCURSEL, 0, 0);
    ok(Browsed == Start + 1, "browsing moved the selection to %Id\n", (INT_PTR)Browsed);
    ok(LogPixels() == Before, "browsing the open list applied the scale: LogPixels %lu, was %lu\n", LogPixels(), Before);

    Key(Search.Combo, VK_ESCAPE);
    ok(!SendMessageW(Search.Combo, CB_GETDROPPEDSTATE, 0, 0), "Escape did not close the list\n");
    ok(SendMessageW(Search.Combo, CB_GETCURSEL, 0, 0) == Start, "cancelling left the selection at %Id\n",
       (INT_PTR)SendMessageW(Search.Combo, CB_GETCURSEL, 0, 0));

    /* Anything browsing or cancelling posted is handled before this posted message opens the list */
    DispatchShown();
    Menus = 0;
    PostMessageW(Search.Combo, CB_SHOWDROPDOWN, TRUE, 0);
    ok(WaitForShown(&Menus, Info.hProcess), "the Settings app went away before the list opened again\n");
    ok(LogPixels() == Before, "cancelling applied the scale: LogPixels %lu, was %lu\n", LogPixels(), Before);
    ok(Dialogs == 0, "browsing and cancelling opened %ld dialogs\n", Dialogs);
    Key(Search.Combo, VK_DOWN);
    Key(Search.Combo, VK_RETURN);
    ok(WaitForShown(&Dialogs, Info.hProcess), "the Settings app went away without asking for a restart\n");
    ok(LogPixels() == 120, "picking 125%% gave LogPixels %lu\n", LogPixels());

    /* The first window now asks for a restart and takes no other choice */
    UnhookWinEvent(Hook);
    CloseDisplayPage(&Info);
    if (!OpenDisplayPage(&Info, &Search))
    {
        ok(FALSE, "systemsettings.exe did not start again: %lu\n", GetLastError());
        return;
    }
    ok(Search.Combo != NULL, "the Scale choice was not found after picking 125%%\n");
    Start = SendMessageW(Search.Combo, CB_GETCURSEL, 0, 0);
    ok(Start == 1, "the Scale choice starts at %Id after picking 125%%\n", (INT_PTR)Start);
    if (Start != 1)
    {
        SetLogPixels(Before ? Before : 96);
        goto done;
    }
    Dialogs = 0;
    Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, NULL, WindowShown, Info.dwProcessId, 0,
                           WINEVENT_OUTOFCONTEXT);
    SendMessageW(Search.Combo, CB_SHOWDROPDOWN, TRUE, 0);
    Key(Search.Combo, VK_UP);
    Key(Search.Combo, VK_RETURN);
    ok(Hook && WaitForShown(&Dialogs, Info.hProcess), "the Settings app went away without asking for a restart\n");
    UnhookWinEvent(Hook);
    ok(LogPixels() == (Before ? Before : 96), "picking the first scale again gave LogPixels %lu, was %lu\n", LogPixels(),
       Before);

done:
    CloseDisplayPage(&Info);
}
