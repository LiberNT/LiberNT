/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Task Manager pages, dialogs and data on a user32 and kernel32 of the test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "base/applications/taskmgr/data.cpp"
#include "base/applications/taskmgr/dialogs.cpp"
#define s_page ProcessesPageWindow
#include "base/applications/taskmgr/page_processes.cpp"
#undef s_page
#define s_page DetailsPageWindow
#include "base/applications/taskmgr/page_details.cpp"
#undef s_page
#define s_page UsersPageWindow
#include "base/applications/taskmgr/page_users.cpp"
#undef s_page
#include <hostkernel32.h>
#include <hostuser32.h>

enum Change { Stable, Reorder, Leave, Reuse };
static Change InMenu, InDialog;
static UINT Command;
static int Calls, Dialogs;
static BOOL Confirm, Explorer, EfficiencyEnabled;
static UINT FirstItem;
static DWORD_PTR ChosenMask;
static WCHAR Prompt[512];
static Dlg* Open;

/* What the refresh timer does to the rows while a menu or a dialog dispatches its messages */
static void Refresh(Change change);

AppState g_app;
Theme g_t;

int S(int px) { return px; }
void Settings_Save(void) { HOST_CHECK(FALSE); }
void Frame_UpdateCommandStates(void) {}
void Frame_SwitchToDetails(ULONG) { HOST_CHECK(FALSE); }

UINT Menu_Show(HWND, POINT, const MItem* items, int n)
{
    FirstItem = items[0].id;
    for (int i = 0; i < n; ++i)
        if (items[i].text && !wcscmp(items[i].text, L"Efficiency mode"))
            EfficiencyEnabled = !(items[i].flags & MIF_DISABLED);
    Refresh(InMenu);
    return Command;
}

void BtnStrip::Add(int, const WCHAR*, IconId, UINT, BOOL) {}

extern "C" {

/* Every process is the shell when Explorer is set, and another program otherwise */
DWORD WINAPI GetCurrentProcessId(void) { return 1; }
BOOL WINAPI ProcessIdToSessionId(DWORD, DWORD* Session) { *Session = 1; return TRUE; }
HWND WINAPI GetShellWindow(void) { return (HWND)1; }
LSTATUS WINAPI RegGetValueW(HKEY, LPCWSTR, LPCWSTR, DWORD, LPDWORD, PVOID, LPDWORD) { return ERROR_FILE_NOT_FOUND; }

UINT WINAPI
GetWindowsDirectoryW(LPWSTR Path, UINT)
{
    lstrcpyW(Path, L"C:\\Windows");
    return lstrlenW(Path);
}

BOOL WINAPI
QueryFullProcessImageNameW(HANDLE, DWORD, LPWSTR Path, PDWORD)
{
    lstrcpyW(Path, Explorer ? L"C:\\Windows\\explorer.exe" : L"C:\\Windows\\notepad.exe");
    return TRUE;
}

ATOM WINAPI RegisterClassW(const WNDCLASSW*) { return 1; }
HCURSOR WINAPI LoadCursorW(HINSTANCE, LPCWSTR) { return NULL; }
BOOL WINAPI AdjustWindowRectEx(LPRECT, DWORD, BOOL, DWORD) { return TRUE; }
BOOL WINAPI GetWindowRect(HWND, LPRECT Rect) { return SetRect(Rect, 0, 0, 1000, 800); }
HMONITOR WINAPI MonitorFromWindow(HWND, DWORD) { return NULL; }
BOOL WINAPI GetMonitorInfoW(HMONITOR, LPMONITORINFO Info) { return SetRect(&Info->rcWork, 0, 0, 1000, 800); }
BOOL WINAPI EnableWindow(HWND, BOOL) { return FALSE; }
BOOL WINAPI ShowWindow(HWND, int) { return FALSE; }
BOOL WINAPI SetForegroundWindow(HWND) { return TRUE; }
HWND WINAPI SetFocus(HWND) { return NULL; }
HWND WINAPI SetActiveWindow(HWND) { return NULL; }
BOOL WINAPI DestroyWindow(HWND) { Open = NULL; return TRUE; }
HDC WINAPI GetDC(HWND) { return NULL; }
int WINAPI ReleaseDC(HWND, HDC) { return 1; }
HGDIOBJ WINAPI SelectObject(HDC, HGDIOBJ) { return NULL; }
BOOL WINAPI TranslateMessage(const MSG*) { return FALSE; }
LRESULT WINAPI DispatchMessageW(const MSG*) { return 0; }

int WINAPI
DrawTextW(HDC, LPCWSTR Text, int, LPRECT, UINT)
{
    StringCchCopyW(Prompt, _countof(Prompt), Text);
    return 0;
}

HWND WINAPI
CreateWindowExW(DWORD, LPCWSTR Class, LPCWSTR, DWORD, int, int, int, int, HWND, HMENU, HINSTANCE, LPVOID Parameter)
{
    HOST_CHECK(!wcscmp(Class, DLG_CLASS) && !Open);
    Open = (Dlg*)Parameter;
    ++Dialogs;
    return NULL;
}

/* The one message of a dialog: the rows change, then a button is clicked */
BOOL WINAPI
GetMessageW(LPMSG Message, HWND, UINT, UINT)
{
    HOST_CHECK(Open != NULL);
    Refresh(InDialog);
    if (!wcsncmp(Open->title, L"Processor affinity", 18))
        static_cast<AffinityDlg*>(Open)->mask = ChosenMask;
    Open->OnCommandId(Confirm ? 1 : 2);
    ZeroMemory(Message, sizeof(*Message));
    return TRUE;
}

}
