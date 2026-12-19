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
#include <winddi.h>
#include <include/ntgdityp.h>
#include <include/ntgdihdl.h>
#include "gditools.h"

#define ADVANCED_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced"
#define MAX_WINDOWS 64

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

static INT ButtonCount(HWND Toolbar)
{
    return (INT)SendMessageW(Toolbar, TB_BUTTONCOUNT, 0, 0);
}

static VOID FinishTaskbarUpdates(HWND Toolbar)
{
    const COLORREF Color = (COLORREF)SendMessageW(Toolbar, TB_GETINSERTMARKCOLOR, 0, 0);
    MSG Message;

    for (UINT i = 0; i < 2; i++)
    {
        const COLORREF Wanted = i ? Color : Color ^ 1;

        ok(PostMessageW(Toolbar, TB_SETINSERTMARKCOLOR, 0, Wanted), "The taskbar takes no message: %lu\n",
           GetLastError());
        while ((COLORREF)SendMessageW(Toolbar, TB_GETINSERTMARKCOLOR, 0, 0) != Wanted)
        {
            while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
                DispatchMessageW(&Message);
        }
    }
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
    BOOL Found = FALSE;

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
                SendMessageW(Toolbar, TB_GETBUTTONINFOW, Index, (LPARAM)&Remote->Info) == Index &&
                ReadProcessMemory(Handle, Remote, &Local, sizeof(Local), &Done) && Done == sizeof(Local) &&
                SendMessageW(Toolbar, TB_GETITEMRECT, Index, (LPARAM)&Remote->Info) &&
                ReadProcessMemory(Handle, &Remote->Info, Rect, sizeof(*Rect), &Done) && Done == sizeof(*Rect);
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

static VOID NotifyTaskbar(HWND Toolbar)
{
    DWORD_PTR Result;

    ok(SendMessageTimeoutW(FindWindowW(L"Shell_TrayWnd", NULL), WM_SETTINGCHANGE, 0, (LPARAM)L"TraySettings",
                           SMTO_ABORTIFHUNG, 30000, &Result) != 0,
       "The taskbar did not take the new TaskbarGlomLevel\n");
    FinishTaskbarUpdates(Toolbar);
}

static VOID SetLevel(HWND Toolbar, DWORD Level)
{
    LSTATUS Status;

    Status = RegSetKeyValueW(HKEY_CURRENT_USER, ADVANCED_KEY, L"TaskbarGlomLevel", REG_DWORD, &Level, sizeof(Level));
    ok(Status == ERROR_SUCCESS, "TaskbarGlomLevel %lu could not be set: %ld\n", Level, Status);
    NotifyTaskbar(Toolbar);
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

static VOID CloseWindows(HWND Toolbar, HWND *Windows, UINT Count)
{
    for (UINT i = 0; i < Count; i++)
    {
        if (Windows[i])
            DestroyWindow(Windows[i]);
        Windows[i] = NULL;
    }
    FinishTaskbarUpdates(Toolbar);
}

static INT NeverButtons;
static BOOL NeverShrank;

static VOID TestLevel(HWND Toolbar, DWORD Level, PCWSTR Name, BOOL Modern)
{
    HWND Windows[MAX_WINDOWS] = { NULL };
    WCHAR Title[64];
    RECT Short = { 0 }, Long = { 0 }, Client;
    BOOL Labels = Level != 0;
    INT Initial, Full;
    LONG Width = 0;

    SetLevel(Toolbar, Level);
    Initial = ButtonCount(Toolbar);
    if (Level == 2)
    {
        NeverButtons = Initial;
        Width = ButtonsWidth(Toolbar, Initial);
    }
    if (Level == 1 && (Initial != NeverButtons || NeverShrank))
    {
        skip("The taskbar has no room for two more labelled buttons\n");
        return;
    }
    Windows[0] = OpenWindow(ShortTitle, 0);
    Windows[1] = OpenWindow(LongTitle, 20);
    FinishTaskbarUpdates(Toolbar);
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
        FinishTaskbarUpdates(Toolbar);
        ok(ButtonsLabelled(Toolbar, ShortTitle, NULL) == 0, "A full taskbar still shows the window title\n");
        ok(ButtonsLabelled(Toolbar, LongTitle, NULL) == 0, "A full taskbar still shows the long window title\n");
        ok(ButtonsLabelled(Toolbar, Name, NULL) == 1, "A full taskbar does not combine the windows under %s\n",
           wine_dbgstr_w(Name));

        CloseWindows(Toolbar, Windows + 2, Full - 2);
        ok(ButtonsLabelled(Toolbar, ShortTitle, NULL) == 1, "The taskbar does not split the windows again\n");
        ok(ButtonsLabelled(Toolbar, LongTitle, NULL) == 1, "The taskbar does not show the long title again\n");
        ok(ButtonCount(Toolbar) == Initial + 2, "%d buttons after the taskbar emptied, %d before\n",
           ButtonCount(Toolbar), Initial);
    }

    CloseWindows(Toolbar, Windows, 2);
    ok(ButtonCount(Toolbar) == Initial, "TaskbarGlomLevel %lu: %d buttons once the windows closed, %d before\n",
       Level, ButtonCount(Toolbar), Initial);
}

typedef HRESULT (WINAPI *PSET_SYSTEM_VISUAL_STYLE)(PCWSTR, PCWSTR, PCWSTR, UINT);

static VOID TestClassicRoundTrip(HWND Toolbar, PCWSTR Name)
{
    PSET_SYSTEM_VISUAL_STYLE SetSystemVisualStyle;
    WCHAR Path[MAX_PATH], Color[64], Size[64];
    DWORD_PTR Done;
    HFONT Font;
    HRESULT Result;

    if (!IsThemeActive())
    {
        skip("No visual style is active\n");
        return;
    }
    SetSystemVisualStyle = (PSET_SYSTEM_VISUAL_STYLE)GetProcAddress(GetModuleHandleW(L"uxtheme.dll"), MAKEINTRESOURCEA(65));
    if (!SetSystemVisualStyle)
    {
        win_skip("SetSystemVisualStyle is not exported\n");
        return;
    }
    Result = GetCurrentThemeName(Path, ARRAYSIZE(Path), Color, ARRAYSIZE(Color), Size, ARRAYSIZE(Size));
    ok(Result == S_OK, "GetCurrentThemeName returned 0x%08lx\n", Result);
    if (FAILED(Result))
        return;

    Result = SetSystemVisualStyle(NULL, NULL, NULL, 0);
    ok(Result == S_OK, "Turning the visual style off returned 0x%08lx\n", Result);
    ok(SendMessageTimeoutW(GetAncestor(Toolbar, GA_ROOT), WM_SETTINGCHANGE, SPI_SETNONCLIENTMETRICS, 0,
                           SMTO_ABORTIFHUNG, 30000, &Done) != 0,
       "The taskbar did not take the classic metrics\n");
    FinishTaskbarUpdates(Toolbar);
    Result = SetSystemVisualStyle(Path, Color, Size, 0);
    ok(Result == S_OK, "Turning %s back on returned 0x%08lx\n", wine_dbgstr_w(Path), Result);
    FinishTaskbarUpdates(Toolbar);
    ok(IsThemeActive(), "The visual style did not come back\n");
    Font = (HFONT)SendMessageW(Toolbar, WM_GETFONT, 0, 0);
    ok(GdiIsHandleValid(Font), "The taskbar buttons use the deleted font %p\n", Font);
    if (IsThemeActive())
        TestLevel(Toolbar, 2, Name, TRUE);
}

START_TEST(TaskbarGlomLevel)
{
    HWND Tray = FindWindowW(L"Shell_TrayWnd", NULL), Toolbar = NULL;
    WNDCLASSW Class = { 0 };
    WCHAR Name[MAX_PATH];
    DWORD Saved = 0, Size = sizeof(Saved);
    LSTATUS Status;
    BOOL Present;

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

    Status = RegGetValueW(HKEY_CURRENT_USER, ADVANCED_KEY, L"TaskbarGlomLevel", RRF_RT_REG_DWORD, NULL, &Saved, &Size);
    ok(Status == ERROR_SUCCESS || Status == ERROR_FILE_NOT_FOUND, "TaskbarGlomLevel could not be read: %ld\n", Status);
    Present = Status == ERROR_SUCCESS;

    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hIcon = LoadIconW(NULL, (PCWSTR)IDI_APPLICATION);
    Class.lpszClassName = ClassName;
    ok(RegisterClassW(&Class) != 0, "The window class could not be registered: %lu\n", GetLastError());
    AppName(Name, ARRAYSIZE(Name));

    TestLevel(Toolbar, 0, Name, IsThemeActive());
    TestLevel(Toolbar, 2, Name, IsThemeActive());
    TestLevel(Toolbar, 1, Name, IsThemeActive());
    TestClassicRoundTrip(Toolbar, Name);

    if (Present)
        Status = RegSetKeyValueW(HKEY_CURRENT_USER, ADVANCED_KEY, L"TaskbarGlomLevel", REG_DWORD, &Saved, sizeof(Saved));
    else
        Status = RegDeleteKeyValueW(HKEY_CURRENT_USER, ADVANCED_KEY, L"TaskbarGlomLevel");
    ok(Status == ERROR_SUCCESS, "TaskbarGlomLevel could not be restored: %ld\n", Status);
    NotifyTaskbar(Toolbar);
    UnregisterClassW(ClassName, GetModuleHandleW(NULL));
}
