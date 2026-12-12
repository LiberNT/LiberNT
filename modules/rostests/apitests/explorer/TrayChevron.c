/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a restarted shell shows the overflow chevron once an icon goes to the overflow
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <shellapi.h>
#include <uxtheme.h>

static UINT TaskbarCreated;
static BOOL ShellReady;

static LRESULT CALLBACK
ChevronOwnerProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == TaskbarCreated && TaskbarCreated != 0)
    {
        ShellReady = TRUE;
        PostMessageW(Window, WM_NULL, 0, 0);
        return 0;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static VOID CALLBACK
ChevronShown(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    PostThreadMessageW(GetCurrentThreadId(), WM_NULL, 0, 0);
}

typedef struct _CHEVRON_FIND
{
    PCWSTR Class;
    HWND Found;
} CHEVRON_FIND;

static BOOL CALLBACK
ChevronFindChild(HWND Window, LPARAM Param)
{
    CHEVRON_FIND *Find = (CHEVRON_FIND *)Param;
    WCHAR Class[64];

    if (GetClassNameW(Window, Class, _countof(Class)) && !lstrcmpW(Class, Find->Class))
    {
        Find->Found = Window;
        return FALSE;
    }
    return TRUE;
}

static HWND
ChevronFind(VOID)
{
    static const PCWSTR Roots[] = { L"Shell_TrayWnd", L"PlasmaTrayPanel" };
    CHEVRON_FIND Find = { L"TrayChevronButton", NULL };
    UINT i;

    for (i = 0; i < _countof(Roots) && !Find.Found; i++)
    {
        HWND Root = FindWindowW(Roots[i], NULL);

        if (Root)
            EnumChildWindows(Root, ChevronFindChild, (LPARAM)&Find);
    }
    return Find.Found;
}

START_TEST(TrayChevronRestart)
{
    WNDCLASSW Class = { 0 };
    NOTIFYICONDATAW Icon = { sizeof(Icon) };
    HWND Tray = FindWindowW(L"Shell_TrayWnd", NULL), Owner, Chevron, Overflow;
    PROCESS_INFORMATION Info = { 0 };
    DWORD Pid = 0;
    HANDLE Shell;
    HWINEVENTHOOK Hook;
    MSG Message;

    if (!Tray)
    {
        skip("No taskbar\n");
        return;
    }
    if (!IsThemeActive())
    {
        skip("The Classic taskbar has no overflow chevron\n");
        return;
    }
    TaskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    Class.lpfnWndProc = ChevronOwnerProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"LntChevronOwner";
    RegisterClassW(&Class);
    Owner = CreateWindowExW(WS_EX_TOOLWINDOW, L"LntChevronOwner", L"", WS_POPUP, 0, 0, 1, 1, NULL, NULL,
                            Class.hInstance, NULL);
    GetWindowThreadProcessId(Tray, &Pid);
    Shell = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, Pid);
    ok(Owner != NULL && Shell != NULL, "The shell (pid %lu) could not be opened: %lu\n", Pid, GetLastError());
    if (!Owner || !Shell)
        goto Done;
    ok(TerminateProcess(Shell, 1), "The shell could not be stopped: %lu\n", GetLastError());
    WaitForSingleObject(Shell, INFINITE);
    {
        STARTUPINFOW Startup = { sizeof(Startup) };
        WCHAR Path[MAX_PATH];

        GetWindowsDirectoryW(Path, _countof(Path));
        lstrcatW(Path, L"\\explorer.exe");
        ok(CreateProcessW(Path, NULL, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info),
           "The shell could not be started again: %lu\n", GetLastError());
    }
    while (!ShellReady && GetMessageW(&Message, NULL, 0, 0))
        DispatchMessageW(&Message);

    Icon.hWnd = Owner;
    Icon.uID = 1;
    Icon.uFlags = NIF_ICON | NIF_TIP;
    Icon.hIcon = LoadIconW(NULL, (PCWSTR)IDI_APPLICATION);
    lstrcpyW(Icon.szTip, L"Overflow test icon");
    Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, NULL, ChevronShown, 0, 0, WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "The shown windows could not be watched: %lu\n", GetLastError());
    ok(Shell_NotifyIconW(NIM_ADD, &Icon), "The overflow icon could not be added\n");
    while (Hook && (!(Chevron = ChevronFind()) || !IsWindowVisible(Chevron)) && GetMessageW(&Message, NULL, 0, 0))
        DispatchMessageW(&Message);
    if (Hook)
        UnhookWinEvent(Hook);
    Chevron = ChevronFind();
    ok(Chevron != NULL && IsWindowVisible(Chevron),
       "The restarted shell shows no overflow chevron (%p) for an icon in the overflow\n", Chevron);
    if (Chevron && IsWindowVisible(Chevron))
    {
        SendMessageW(Chevron, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(2, 2));
        SendMessageW(Chevron, WM_LBUTTONUP, 0, MAKELPARAM(2, 2));
        Overflow = FindWindowW(L"TrayOverflowFlyout", NULL);
        ok(Overflow != NULL && IsWindowVisible(Overflow), "The chevron did not open the overflow (%p)\n", Overflow);
        if (Overflow && IsWindowVisible(Overflow))
        {
            SendMessageW(Chevron, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(2, 2));
            SendMessageW(Chevron, WM_LBUTTONUP, 0, MAKELPARAM(2, 2));
        }
    }
    Shell_NotifyIconW(NIM_DELETE, &Icon);

Done:
    if (Info.hProcess)
    {
        CloseHandle(Info.hThread);
        CloseHandle(Info.hProcess);
    }
    if (Shell)
        CloseHandle(Shell);
    if (Owner)
        DestroyWindow(Owner);
    UnregisterClassW(L"LntChevronOwner", GetModuleHandleW(NULL));
}
