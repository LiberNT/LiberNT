/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A choice of the Settings app is applied when it is picked, not while the list is browsed
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>

#include <windows.h>

#define IDS_RESTART_SCALE 154
#define FIRST_SCALE 96
#define SECOND_SCALE 120
/* Only a Settings app that stopped answering reaches this limit */
#define ANSWER_LIMIT 10000

typedef struct _SEARCH { DWORD ProcessId; HWND Window; HWND Combo; } SEARCH;

typedef struct _SAVED_VALUE
{
    HKEY Root;
    PCWSTR Key;
    PCWSTR Name;
    LSTATUS Status;
    DWORD Value;
} SAVED_VALUE;

static SAVED_VALUE Saved[] =
{
    { HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\FontDPI", L"LogPixels" },
    { HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Hardware Profiles\\Current\\Software\\Fonts", L"LogPixels" },
    { HKEY_CURRENT_USER, L"Control Panel\\Desktop\\WindowMetrics", L"AppliedDPI" },
};

static LONG Menus, RestartQuestions;
static WCHAR RestartText[128];

static BOOL TryAsk(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam, LRESULT *Answer)
{
    DWORD_PTR Result = 0;
    BOOL Answered = SendMessageTimeoutW(Window, Message, wParam, lParam, SMTO_NORMAL, ANSWER_LIMIT, &Result) != 0;

    *Answer = Answered ? (LRESULT)Result : -1;
    return Answered;
}

static LRESULT Ask(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    LRESULT Answer;

    ok(TryAsk(Window, Message, wParam, lParam, &Answer), "message %04x got no answer: %lu\n", Message, GetLastError());
    return Answer;
}

static LSTATUS ReadSaved(const SAVED_VALUE *Entry, DWORD *Value)
{
    DWORD Size = sizeof(*Value);

    *Value = 0;
    return RegGetValueW(Entry->Root, Entry->Key, Entry->Name, RRF_RT_REG_DWORD, NULL, Value, &Size);
}

static BOOL SaveScale(void)
{
    UINT i;

    for (i = 0; i < _countof(Saved); i++)
    {
        Saved[i].Status = ReadSaved(&Saved[i], &Saved[i].Value);
        ok(Saved[i].Status == ERROR_SUCCESS || Saved[i].Status == ERROR_FILE_NOT_FOUND,
           "%ls could not be read: %ld\n", Saved[i].Key, Saved[i].Status);
        if (Saved[i].Status != ERROR_SUCCESS && Saved[i].Status != ERROR_FILE_NOT_FOUND)
            return FALSE;
    }
    return TRUE;
}

static BOOL StoreFirstScale(void)
{
    DWORD Value = FIRST_SCALE;
    LSTATUS Status;
    UINT i;

    for (i = 0; i < _countof(Saved); i++)
    {
        Status = RegSetKeyValueW(Saved[i].Root, Saved[i].Key, Saved[i].Name, REG_DWORD, &Value, sizeof(Value));
        ok(Status == ERROR_SUCCESS, "%ls could not be set to the first scale: %ld\n", Saved[i].Key, Status);
        if (Status != ERROR_SUCCESS)
            return FALSE;
    }
    return TRUE;
}

static void RestoreScale(void)
{
    LSTATUS Status;
    DWORD Value;
    UINT i;

    for (i = 0; i < _countof(Saved); i++)
    {
        if (Saved[i].Status == ERROR_SUCCESS)
            RegSetKeyValueW(Saved[i].Root, Saved[i].Key, Saved[i].Name, REG_DWORD, &Saved[i].Value, sizeof(DWORD));
        else
            RegDeleteKeyValueW(Saved[i].Root, Saved[i].Key, Saved[i].Name);
        Status = ReadSaved(&Saved[i], &Value);
        ok(Status == Saved[i].Status && Value == Saved[i].Value, "%ls was not put back: %ld, value %lu, was %ld, %lu\n",
           Saved[i].Key, Status, Value, Saved[i].Status, Saved[i].Value);
    }
}

static BOOL CALLBACK FindRestartText(HWND Window, LPARAM Param)
{
    WCHAR Text[_countof(RestartText)];
    LRESULT Length;

    if (!TryAsk(Window, WM_GETTEXT, _countof(Text), (LPARAM)Text, &Length))
        return FALSE;
    if (!Length || lstrcmpW(Text, RestartText))
        return TRUE;
    *(BOOL *)Param = TRUE;
    return FALSE;
}

static VOID CALLBACK WindowShown(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread,
                                 DWORD Time)
{
    WCHAR Class[64];
    BOOL Found = FALSE;

    if (Object != OBJID_WINDOW || !GetClassNameW(Window, Class, _countof(Class)))
        return;
    if (!lstrcmpW(Class, L"LiberNTSettingsMenu"))
        ++Menus;
    else if (!lstrcmpW(Class, L"#32770"))
    {
        EnumChildWindows(Window, FindRestartText, (LPARAM)&Found);
        RestartQuestions += Found;
    }
}

static void DispatchShown(void)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
}

static BOOL WaitForShown(const LONG *Shown, HANDLE Process)
{
    ULONGLONG Now, End = GetTickCount64() + 60000;

    for (;;)
    {
        DispatchShown();
        if (*Shown)
            return TRUE;
        Now = GetTickCount64();
        if (Now >= End ||
            MsgWaitForMultipleObjects(1, &Process, FALSE, (DWORD)(End - Now), QS_ALLINPUT) != WAIT_OBJECT_0 + 1)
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
    LRESULT Count, Length, i;
    if (!GetClassNameW(Window, Class, _countof(Class)) || lstrcmpiW(Class, L"ComboBox"))
        return TRUE;
    if (!TryAsk(Window, CB_GETCOUNT, 0, 0, &Count))
        return FALSE;
    for (i = 0; i < Count; i++)
    {
        if (!TryAsk(Window, CB_GETLBTEXTLEN, i, 0, &Length))
            return FALSE;
        if (Length == CB_ERR || Length >= (LRESULT)_countof(Item))
            continue;
        if (!TryAsk(Window, CB_GETLBTEXT, i, (LPARAM)Item, &Length))
            return FALSE;
        if (Length != CB_ERR && !wcsncmp(Item, L"125%", 4))
        {
            Search->Combo = Window;
            return FALSE;
        }
    }
    return TRUE;
}

static DWORD LogPixels(void)
{
    DWORD Value;

    ReadSaved(&Saved[0], &Value);
    return Value;
}

static void Key(HWND Window, WPARAM VirtualKey)
{
    Ask(Window, WM_KEYDOWN, VirtualKey, 1);
    Ask(Window, WM_KEYUP, VirtualKey, 0xC0000001);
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

static BOOL LoadRestartText(void)
{
    WCHAR Path[MAX_PATH];
    HMODULE Module;
    int Length = 0;

    GetWindowsDirectoryW(Path, _countof(Path));
    lstrcatW(Path, L"\\ImmersiveControlPanel\\systemsettings.exe");
    Module = LoadLibraryExW(Path, NULL, LOAD_LIBRARY_AS_DATAFILE);
    if (Module)
    {
        Length = LoadStringW(Module, IDS_RESTART_SCALE, RestartText, _countof(RestartText));
        FreeLibrary(Module);
    }
    return Length != 0;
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
    HWINEVENTHOOK Hook = NULL;
    LRESULT Start, Browsed;

    if (!SaveScale())
        return;
    if (!StoreFirstScale())
    {
        RestoreScale();
        return;
    }
    if (!OpenDisplayPage(&Info, &Search))
    {
        skip("systemsettings.exe did not start: %lu\n", GetLastError());
        RestoreScale();
        return;
    }
    ok(Search.Combo != NULL, "the Scale choice of the Display page was not found\n");
    if (!Search.Combo)
        goto done;
    ok(IsWindowEnabled(Search.Combo), "the Scale choice is disabled\n");
    ok(LoadRestartText(), "the text of the restart question was not found\n");
    if (!RestartText[0])
        goto done;

    Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, NULL, WindowShown, Info.dwProcessId, 0,
                           WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "the windows of the Settings app cannot be followed\n");
    if (!Hook)
        goto done;
    Start = Ask(Search.Combo, CB_GETCURSEL, 0, 0);
    ok(Start == 0, "the Scale choice starts at %Id\n", (INT_PTR)Start);

    Ask(Search.Combo, CB_SHOWDROPDOWN, TRUE, 0);
    ok(Ask(Search.Combo, CB_GETDROPPEDSTATE, 0, 0), "the list did not open\n");
    Key(Search.Combo, VK_DOWN);
    Browsed = Ask(Search.Combo, CB_GETCURSEL, 0, 0);
    ok(Browsed == Start + 1, "browsing moved the selection to %Id\n", (INT_PTR)Browsed);
    ok(LogPixels() == FIRST_SCALE, "browsing the open list applied the scale: LogPixels %lu\n", LogPixels());

    Key(Search.Combo, VK_ESCAPE);
    ok(!Ask(Search.Combo, CB_GETDROPPEDSTATE, 0, 0), "Escape did not close the list\n");
    ok(Ask(Search.Combo, CB_GETCURSEL, 0, 0) == Start, "cancelling left the selection at %Id\n",
       (INT_PTR)Ask(Search.Combo, CB_GETCURSEL, 0, 0));

    /* Anything browsing or cancelling posted is handled before this posted message opens the list */
    DispatchShown();
    Menus = 0;
    PostMessageW(Search.Combo, CB_SHOWDROPDOWN, TRUE, 0);
    ok(WaitForShown(&Menus, Info.hProcess), "the list did not open again\n");
    ok(LogPixels() == FIRST_SCALE, "cancelling applied the scale: LogPixels %lu\n", LogPixels());
    ok(RestartQuestions == 0, "browsing and cancelling asked %ld times for a restart\n", RestartQuestions);
    Key(Search.Combo, VK_DOWN);
    Key(Search.Combo, VK_RETURN);
    ok(WaitForShown(&RestartQuestions, Info.hProcess), "picking 125%% did not ask for a restart\n");
    ok(LogPixels() == SECOND_SCALE, "picking 125%% gave LogPixels %lu\n", LogPixels());

    /* The first window now asks for a restart and takes no other choice */
    UnhookWinEvent(Hook);
    Hook = NULL;
    CloseDisplayPage(&Info);
    if (!OpenDisplayPage(&Info, &Search))
    {
        ok(FALSE, "systemsettings.exe did not start again: %lu\n", GetLastError());
        RestoreScale();
        return;
    }
    ok(Search.Combo != NULL, "the Scale choice was not found after picking 125%%\n");
    if (!Search.Combo)
        goto done;
    Start = Ask(Search.Combo, CB_GETCURSEL, 0, 0);
    ok(Start == 1, "the Scale choice starts at %Id after picking 125%%\n", (INT_PTR)Start);
    if (Start != 1)
        goto done;
    RestartQuestions = 0;
    Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, NULL, WindowShown, Info.dwProcessId, 0,
                           WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "the windows of the Settings app cannot be followed\n");
    if (!Hook)
        goto done;
    Ask(Search.Combo, CB_SHOWDROPDOWN, TRUE, 0);
    Key(Search.Combo, VK_UP);
    Key(Search.Combo, VK_RETURN);
    ok(WaitForShown(&RestartQuestions, Info.hProcess), "picking the first scale did not ask for a restart\n");
    ok(LogPixels() == FIRST_SCALE, "picking the first scale again gave LogPixels %lu\n", LogPixels());

done:
    if (Hook)
        UnhookWinEvent(Hook);
    CloseDisplayPage(&Info);
    RestoreScale();
}
