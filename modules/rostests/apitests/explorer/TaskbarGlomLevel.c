/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check how the taskbar combines buttons and shows labels for each TaskbarGlomLevel
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <commctrl.h>
#include <shlwapi.h>
#include <strsafe.h>
#include <uxtheme.h>

#define ADVANCED_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced"
#define MAX_WINDOWS 64
#define SYNC_TIMEOUT 30000

static const WCHAR ClassName[] = L"ExplorerApiTestTaskbarGlomLevel";
static const WCHAR ShortTitle[] = L"Glom";
static const WCHAR LongTitle[] = L"Taskbar Glom Level Window With A Title Longer Than Any Label";

static BOOL CALLBACK FindTaskToolbar(HWND Window, LPARAM Parameter)
{
    WCHAR Name[32];
    HWND *Toolbar = (HWND *)Parameter;

    if (GetClassNameW(Window, Name, ARRAYSIZE(Name)) && !lstrcmpW(Name, L"MSTaskSwWClass"))
    {
        *Toolbar = FindWindowExW(Window, NULL, TOOLBARCLASSNAMEW, NULL);
        if (*Toolbar)
            return FALSE;
    }
    return TRUE;
}

static BOOL Ask(HWND Toolbar, UINT Message, WPARAM wParam, LPARAM lParam, LRESULT *Answer)
{
    DWORD_PTR Result = 0;

    if (!SendMessageTimeoutW(Toolbar, Message, wParam, lParam, SMTO_ABORTIFHUNG, SYNC_TIMEOUT, &Result))
        return FALSE;
    *Answer = (LRESULT)Result;
    return TRUE;
}

static INT ButtonCount(HWND Toolbar)
{
    LRESULT Count;

    if (Ask(Toolbar, TB_BUTTONCOUNT, 0, 0, &Count))
        return (INT)Count;
    ok(0, "The taskbar did not report its button count: %lu\n", GetLastError());
    return -1;
}

static BOOL GetMarkerColor(HWND Toolbar, DWORD Timeout, COLORREF *Color)
{
    DWORD_PTR Result;

    if (!SendMessageTimeoutW(Toolbar, TB_GETINSERTMARKCOLOR, 0, 0, SMTO_ABORTIFHUNG, Timeout, &Result))
        return FALSE;
    *Color = (COLORREF)Result;
    return TRUE;
}

static BOOL WaitForMarker(HWND Toolbar, COLORREF Wanted, ULONGLONG Start, DWORD Timeout)
{
    COLORREF Color;
    ULONGLONG Elapsed;
    MSG Message;

    for (;;)
    {
        Elapsed = GetTickCount64() - Start;
        if (Elapsed >= Timeout)
            return FALSE;
        if (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
        else if (!GetMarkerColor(Toolbar, (DWORD)(Timeout - Elapsed), &Color))
            return FALSE;
        else if (Color == Wanted)
            return TRUE;
    }
}

static BOOL FinishTaskbarUpdates(HWND Toolbar)
{
    const ULONGLONG Start = GetTickCount64();
    COLORREF Original;
    BOOL Applied, Restoring;

    if (!GetMarkerColor(Toolbar, SYNC_TIMEOUT, &Original) ||
        !PostMessageW(Toolbar, TB_SETINSERTMARKCOLOR, 0, Original ^ 1))
    {
        ok(0, "The taskbar takes no message: %lu\n", GetLastError());
        return FALSE;
    }
    Applied = WaitForMarker(Toolbar, Original ^ 1, Start, SYNC_TIMEOUT);
    Restoring = PostMessageW(Toolbar, TB_SETINSERTMARKCOLOR, 0, Original);
    if (Applied && Restoring && WaitForMarker(Toolbar, Original, Start, SYNC_TIMEOUT))
        return TRUE;
    ok(0, "The taskbar did not handle its pending messages\n");
    return FALSE;
}

typedef struct
{
    TBBUTTONINFOW Info;
    WCHAR Text[256];
} REMOTE_BUTTON;

static BOOL RemoteButton(HWND Toolbar, INT Index, PWSTR Text, SIZE_T cchText, RECT *Rect)
{
    DWORD Process = 0;
    HANDLE Handle;
    REMOTE_BUTTON *Remote, Local;
    SIZE_T Done = 0;
    LRESULT Answer;
    BOOL Found = FALSE, Answered = TRUE;

    Text[0] = 0;
    SetRectEmpty(Rect);
    if (!GetWindowThreadProcessId(Toolbar, &Process))
        return FALSE;
    Handle = OpenProcess(PROCESS_VM_OPERATION | PROCESS_VM_READ | PROCESS_VM_WRITE, FALSE, Process);
    if (!Handle)
        return FALSE;
    Remote = VirtualAllocEx(Handle, NULL, sizeof(*Remote), MEM_COMMIT, PAGE_READWRITE);
    if (Remote)
    {
        ZeroMemory(&Local, sizeof(Local));
        Local.Info.cbSize = sizeof(Local.Info);
        Local.Info.dwMask = TBIF_BYINDEX | TBIF_TEXT;
        Local.Info.pszText = Remote->Text;
        Local.Info.cchText = ARRAYSIZE(Local.Text);
        Found = WriteProcessMemory(Handle, Remote, &Local, sizeof(Local), &Done) && Done == sizeof(Local) &&
                (Answered = Ask(Toolbar, TB_GETBUTTONINFOW, Index, (LPARAM)&Remote->Info, &Answer)) &&
                Answer == Index &&
                ReadProcessMemory(Handle, Remote, &Local, sizeof(Local), &Done) && Done == sizeof(Local) &&
                (Answered = Ask(Toolbar, TB_GETITEMRECT, Index, (LPARAM)&Remote->Info, &Answer)) && Answer &&
                ReadProcessMemory(Handle, &Remote->Info, Rect, sizeof(*Rect), &Done) && Done == sizeof(*Rect);
        ok(Answered, "The taskbar did not answer about button %d, its buffer stays allocated\n", Index);
        if (Answered)
            VirtualFreeEx(Handle, Remote, 0, MEM_RELEASE);
    }
    CloseHandle(Handle);
    if (Found)
    {
        Local.Text[ARRAYSIZE(Local.Text) - 1] = 0;
        StringCchCopyW(Text, cchText, Local.Text);
    }
    return Found;
}

static INT ButtonsLabelled(HWND Toolbar, PCWSTR Label, RECT *Rect)
{
    WCHAR Text[256];
    RECT Item;
    INT Count = ButtonCount(Toolbar), Found = 0;

    for (INT i = 0; i < Count; i++)
    {
        ok(RemoteButton(Toolbar, i, Text, ARRAYSIZE(Text), &Item), "Button %d could not be read\n", i);
        if (!lstrcmpW(Text, Label))
        {
            Found++;
            if (Rect)
                *Rect = Item;
        }
    }
    return Found;
}

static LONG ButtonsWidth(HWND Toolbar, INT Count)
{
    WCHAR Text[256];
    RECT Item;
    LONG Width = 0;

    for (INT i = 0; i < Count; i++)
    {
        ok(RemoteButton(Toolbar, i, Text, ARRAYSIZE(Text), &Item), "Button %d could not be read\n", i);
        Width += Item.right - Item.left;
    }
    return Width;
}

static VOID AppName(PWSTR Name, SIZE_T cchName)
{
    WCHAR Path[MAX_PATH], SubBlock[64];
    struct { WORD Language, CodePage; } *Translation;
    PWSTR Description;
    UINT Size;
    DWORD Handle, Bytes;
    PVOID Data;

    Name[0] = 0;
    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    Bytes = GetFileVersionInfoSizeW(Path, &Handle);
    Data = Bytes ? HeapAlloc(GetProcessHeap(), 0, Bytes) : NULL;
    if (Data && GetFileVersionInfoW(Path, 0, Bytes, Data) &&
        VerQueryValueW(Data, L"\\VarFileInfo\\Translation", (PVOID *)&Translation, &Size) && Size >= 4)
    {
        StringCchPrintfW(SubBlock, ARRAYSIZE(SubBlock), L"\\StringFileInfo\\%04x%04x\\FileDescription",
                         Translation->Language, Translation->CodePage);
        if (VerQueryValueW(Data, SubBlock, (PVOID *)&Description, &Size) && Description && Description[0])
            StringCchCopyW(Name, cchName, Description);
    }
    if (Data)
        HeapFree(GetProcessHeap(), 0, Data);
    if (!Name[0])
    {
        StringCchCopyW(Name, cchName, PathFindFileNameW(Path));
        PathRemoveExtensionW(Name);
    }
}

static BOOL NotifyTaskbar(HWND Toolbar)
{
    DWORD_PTR Result;
    BOOL Sent;

    Sent = SendMessageTimeoutW(FindWindowW(L"Shell_TrayWnd", NULL), WM_SETTINGCHANGE, 0, (LPARAM)L"TraySettings",
                               SMTO_ABORTIFHUNG, SYNC_TIMEOUT, &Result) != 0;
    ok(Sent, "The taskbar did not take the new TaskbarGlomLevel\n");
    return Sent && FinishTaskbarUpdates(Toolbar);
}

static BOOL SetValue(PCWSTR Value, DWORD Data)
{
    LSTATUS Status = RegSetKeyValueW(HKEY_CURRENT_USER, ADVANCED_KEY, Value, REG_DWORD, &Data, sizeof(Data));

    ok(Status == ERROR_SUCCESS, "%s could not be set to %lu: %ld\n", wine_dbgstr_w(Value), Data, Status);
    return Status == ERROR_SUCCESS;
}

static BOOL SetLevel(HWND Toolbar, DWORD Level)
{
    return SetValue(L"TaskbarGlomLevel", Level) && NotifyTaskbar(Toolbar);
}

static HWND OpenWindow(PCWSTR Title, INT Offset)
{
    HWND Window = CreateWindowExW(WS_EX_APPWINDOW, ClassName, Title, WS_OVERLAPPEDWINDOW, 40 + Offset, 40 + Offset,
                                  240, 120, NULL, NULL, GetModuleHandleW(NULL), NULL);

    ok(Window != NULL, "The window could not be created: %lu\n", GetLastError());
    if (Window)
        ShowWindow(Window, SW_SHOWNOACTIVATE);
    return Window;
}

static BOOL CloseWindows(HWND Toolbar, HWND *Windows, UINT Count)
{
    for (UINT i = 0; i < Count; i++)
    {
        if (Windows[i])
            DestroyWindow(Windows[i]);
        Windows[i] = NULL;
    }
    return FinishTaskbarUpdates(Toolbar);
}

static INT NeverButtons;
static BOOL NeverShrank;

static BOOL CheckLevel(HWND Toolbar, DWORD Level, PCWSTR Name, BOOL Modern)
{
    HWND Windows[MAX_WINDOWS] = { NULL };
    WCHAR Title[64];
    RECT Short = { 0 }, Long = { 0 }, Client;
    BOOL Labels = Level != 0;
    INT Initial, Full;
    LONG Width = 0;

    Initial = ButtonCount(Toolbar);
    if (Level == 2)
    {
        NeverButtons = Initial;
        Width = ButtonsWidth(Toolbar, Initial);
    }
    if (Level == 1 && (Initial != NeverButtons || NeverShrank))
    {
        skip("The taskbar has no room for two more labelled buttons\n");
        return TRUE;
    }
    Windows[0] = OpenWindow(ShortTitle, 0);
    Windows[1] = OpenWindow(LongTitle, 20);
    if (!FinishTaskbarUpdates(Toolbar))
    {
        CloseWindows(Toolbar, Windows, 2);
        return FALSE;
    }
    if (Level == 2)
        NeverShrank = ButtonsWidth(Toolbar, Initial) < Width;

    ok(ButtonCount(Toolbar) == Initial + (Labels ? 2 : 1), "TaskbarGlomLevel %lu: %d buttons, %d before\n", Level,
       ButtonCount(Toolbar), Initial);
    ok(ButtonsLabelled(Toolbar, ShortTitle, &Short) == (Labels ? 1 : 0),
       "TaskbarGlomLevel %lu: wrong number of buttons labelled with the short title\n", Level);
    ok(ButtonsLabelled(Toolbar, LongTitle, &Long) == (Labels ? 1 : 0),
       "TaskbarGlomLevel %lu: wrong number of buttons labelled with the long title\n", Level);
    if (Labels && Modern)
    {
        ok(Long.right - Long.left > Short.right - Short.left,
           "TaskbarGlomLevel %lu: the long label's button is %ld wide, the short one's %ld\n", Level,
           Long.right - Long.left, Short.right - Short.left);
    }

    if (Level == 1)
    {
        GetClientRect(Toolbar, &Client);
        Full = min(MAX_WINDOWS, Client.right / 40 + 2);
        for (INT i = 2; i < Full; i++)
        {
            StringCchPrintfW(Title, ARRAYSIZE(Title), L"%s %d", ShortTitle, i);
            Windows[i] = OpenWindow(Title, i);
        }
        if (!FinishTaskbarUpdates(Toolbar))
        {
            CloseWindows(Toolbar, Windows, Full);
            return FALSE;
        }
        ok(ButtonsLabelled(Toolbar, ShortTitle, NULL) == 0, "A full taskbar still shows the window title\n");
        ok(ButtonsLabelled(Toolbar, LongTitle, NULL) == 0, "A full taskbar still shows the long window title\n");
        ok(ButtonsLabelled(Toolbar, Name, NULL) == 1, "A full taskbar does not combine the windows under %s\n",
           wine_dbgstr_w(Name));

        if (!CloseWindows(Toolbar, Windows + 2, Full - 2))
        {
            CloseWindows(Toolbar, Windows, 2);
            return FALSE;
        }
        ok(ButtonsLabelled(Toolbar, ShortTitle, NULL) == 1, "The taskbar does not split the windows again\n");
        ok(ButtonsLabelled(Toolbar, LongTitle, NULL) == 1, "The taskbar does not show the long title again\n");
        ok(ButtonCount(Toolbar) == Initial + 2, "%d buttons after the taskbar emptied, %d before\n",
           ButtonCount(Toolbar), Initial);
    }

    if (!CloseWindows(Toolbar, Windows, 2))
        return FALSE;
    ok(ButtonCount(Toolbar) == Initial, "TaskbarGlomLevel %lu: %d buttons once the windows closed, %d before\n",
       Level, ButtonCount(Toolbar), Initial);
    return TRUE;
}

static BOOL TestLevel(HWND Toolbar, DWORD Level, PCWSTR Name, BOOL Modern)
{
    return SetLevel(Toolbar, Level) && CheckLevel(Toolbar, Level, Name, Modern);
}

static BOOL TestLegacyGlomming(HWND Toolbar, PCWSTR Name, BOOL Modern)
{
    LSTATUS Status;

    for (DWORD Glomming = 0; Glomming < 2; Glomming++)
    {
        Status = RegDeleteKeyValueW(HKEY_CURRENT_USER, ADVANCED_KEY, L"TaskbarGlomLevel");
        ok(Status == ERROR_SUCCESS || Status == ERROR_FILE_NOT_FOUND, "TaskbarGlomLevel could not be removed: %ld\n",
           Status);
        Status = RegSetKeyValueW(HKEY_CURRENT_USER, ADVANCED_KEY, L"TaskbarGlomming", REG_DWORD, &Glomming,
                                 sizeof(Glomming));
        ok(Status == ERROR_SUCCESS, "TaskbarGlomming %lu could not be set: %ld\n", Glomming, Status);
        if (Status != ERROR_SUCCESS || !NotifyTaskbar(Toolbar) ||
            !CheckLevel(Toolbar, Glomming ? 0 : 2, Name, Modern))
        {
            return FALSE;
        }
    }
    return TRUE;
}

static VOID TestOtherTaskbar(HWND Toolbar)
{
    HWND Tray = FindWindowW(L"Shell_SecondaryTrayWnd", NULL), Other = NULL, Windows[2];

    if (Tray)
        EnumChildWindows(Tray, FindTaskToolbar, (LPARAM)&Other);
    if (!Other)
    {
        skip("No taskbar on a second display\n");
        return;
    }
    Windows[0] = OpenWindow(ShortTitle, 0);
    Windows[1] = OpenWindow(LongTitle, 20);
    for (DWORD Level = 0; Level <= 2; Level += 2)
    {
        const INT Main = Level ? 0 : 1, Second = Level ? 1 : 0;

        if (!SetValue(L"TaskbarGlomLevel", 2 - Level) || !SetValue(L"MMTaskbarGlomLevel", Level) ||
            !NotifyTaskbar(Toolbar) || !FinishTaskbarUpdates(Other))
        {
            break;
        }
        ok(ButtonsLabelled(Toolbar, ShortTitle, NULL) == Main,
           "MMTaskbarGlomLevel %lu: wrong number of labelled buttons on the main taskbar\n", Level);
        ok(ButtonsLabelled(Other, ShortTitle, NULL) == Second,
           "MMTaskbarGlomLevel %lu: wrong number of labelled buttons on the other taskbar\n", Level);
        ok(ButtonsLabelled(Other, LongTitle, NULL) == Second,
           "MMTaskbarGlomLevel %lu: wrong number of long labels on the other taskbar\n", Level);
    }
    CloseWindows(Toolbar, Windows, ARRAYSIZE(Windows));
}

static VOID RestoreValue(PCWSTR Value, BOOL Present, DWORD Saved)
{
    LSTATUS Status;

    if (Present)
        Status = RegSetKeyValueW(HKEY_CURRENT_USER, ADVANCED_KEY, Value, REG_DWORD, &Saved, sizeof(Saved));
    else
        Status = RegDeleteKeyValueW(HKEY_CURRENT_USER, ADVANCED_KEY, Value);
    ok(Status == ERROR_SUCCESS || (!Present && Status == ERROR_FILE_NOT_FOUND), "%s could not be restored: %ld\n",
       wine_dbgstr_w(Value), Status);
}

START_TEST(TaskbarGlomLevel)
{
    HWND Tray = FindWindowW(L"Shell_TrayWnd", NULL), Toolbar = NULL;
    WNDCLASSW Class = { 0 };
    WCHAR Name[MAX_PATH];
    static const PCWSTR Values[] = { L"TaskbarGlomLevel", L"MMTaskbarGlomLevel", L"MMTaskbarMode",
                                     L"TaskbarGlomming" };
    DWORD Saved[ARRAYSIZE(Values)], Size;
    BOOL Present[ARRAYSIZE(Values)];
    LSTATUS Status;

    if (!winetest_interactive || !Tray)
    {
        skip("An interactive taskbar is required\n");
        return;
    }
    EnumChildWindows(Tray, FindTaskToolbar, (LPARAM)&Toolbar);
    if (!Toolbar)
    {
        win_skip("The taskbar has no task toolbar\n");
        return;
    }

    for (UINT i = 0; i < ARRAYSIZE(Values); i++)
    {
        Size = sizeof(Saved[i]);
        Status = RegGetValueW(HKEY_CURRENT_USER, ADVANCED_KEY, Values[i], RRF_RT_REG_DWORD, NULL, &Saved[i], &Size);
        ok(Status == ERROR_SUCCESS || Status == ERROR_FILE_NOT_FOUND, "%s could not be read: %ld\n",
           wine_dbgstr_w(Values[i]), Status);
        Present[i] = Status == ERROR_SUCCESS;
    }

    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hIcon = LoadIconW(NULL, (PCWSTR)IDI_APPLICATION);
    Class.lpszClassName = ClassName;
    ok(RegisterClassW(&Class) != 0, "The window class could not be registered: %lu\n", GetLastError());
    AppName(Name, ARRAYSIZE(Name));

    if (SetValue(L"MMTaskbarMode", 0))
        TestOtherTaskbar(Toolbar);
    if (TestLevel(Toolbar, 0, Name, IsThemeActive()) && TestLevel(Toolbar, 2, Name, IsThemeActive()) &&
        TestLevel(Toolbar, 1, Name, IsThemeActive()))
    {
        TestLegacyGlomming(Toolbar, Name, IsThemeActive());
    }

    for (UINT i = 0; i < ARRAYSIZE(Values); i++)
        RestoreValue(Values[i], Present[i], Saved[i]);
    NotifyTaskbar(Toolbar);
    UnregisterClassW(ClassName, GetModuleHandleW(NULL));
}
