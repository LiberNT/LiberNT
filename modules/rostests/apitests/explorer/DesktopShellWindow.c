/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that ShellWindows finds the desktop of the running shell, and that the shell can exit
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <exdisp.h>
#include <shlobj.h>
#include <shlguid.h>
#include <shlwapi.h>

#define SHELL_LIMIT 30000
#define TRAY_EXIT_EXPLORER (WM_USER + 436)

static UINT TaskbarCreated;
static BOOL TaskbarReady;

START_TEST(DesktopShellWindow)
{
    HWND Shell = GetShellWindow();
    IShellWindows *Windows = NULL;
    IShellBrowser *Browser = NULL;
    IDispatch *Dispatch = NULL;
    IShellView *View = NULL;
    VARIANT Folder, Root;
    LONG Window = 0;
    HRESULT Result;

    if (!Shell || !FindWindowW(L"Shell_TrayWnd", NULL))
    {
        skip("No shell is running\n");
        return;
    }
    Result = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(Result == S_OK, "CoInitializeEx returned 0x%08lx\n", Result);
    Result = CoCreateInstance(&CLSID_ShellWindows, NULL, CLSCTX_LOCAL_SERVER, &IID_IShellWindows, (void **)&Windows);
    ok(Result == S_OK, "The shell windows were not created: 0x%08lx\n", Result);
    if (Result != S_OK)
        goto Cleanup;

    V_VT(&Folder) = VT_I4;
    V_I4(&Folder) = CSIDL_DESKTOP;
    VariantInit(&Root);
    Result = IShellWindows_FindWindowSW(Windows, &Folder, &Root, SWC_DESKTOP, &Window, SWFO_NEEDDISPATCH, &Dispatch);
    ok(Result == S_OK, "FindWindowSW returned 0x%08lx\n", Result);
    ok(LongToHandle(Window) == Shell, "FindWindowSW found window %p instead of %p\n", LongToHandle(Window), Shell);
    ok(Dispatch != NULL, "FindWindowSW returned no object\n");
    if (Dispatch)
    {
        Result = IUnknown_QueryService((IUnknown *)Dispatch, &SID_STopLevelBrowser, &IID_IShellBrowser,
                                       (void **)&Browser);
        ok(Result == S_OK, "The desktop has no browser: 0x%08lx\n", Result);
    }
    if (Browser)
    {
        Result = IShellBrowser_QueryActiveShellView(Browser, &View);
        ok(Result == S_OK && View != NULL, "The desktop has no view: 0x%08lx\n", Result);
    }

    if (View)
        IShellView_Release(View);
    if (Browser)
        IShellBrowser_Release(Browser);
    if (Dispatch)
        IDispatch_Release(Dispatch);
    IShellWindows_Release(Windows);

Cleanup:
    CoUninitialize();
}

static LRESULT CALLBACK
ShellOwnerProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == TaskbarCreated && TaskbarCreated != 0)
        TaskbarReady = TRUE;
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static VOID CALLBACK
ShellWindowEvent(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    PostThreadMessageW(GetCurrentThreadId(), WM_NULL, 0, 0);
}

START_TEST(DesktopShellExit)
{
    HWND Tray = FindWindowW(L"Shell_TrayWnd", NULL), Owner = NULL;
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    WNDCLASSW Class = { 0 };
    WCHAR Path[MAX_PATH];
    HWINEVENTHOOK Hook = NULL;
    HANDLE Shell = NULL;
    DWORD Pid = 0, Wait;
    BOOL Result;
    MSG Message;

    if (!Tray || !GetShellWindow())
    {
        skip("No shell is running\n");
        return;
    }
    TaskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    Class.lpfnWndProc = ShellOwnerProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"LntShellExitOwner";
    RegisterClassW(&Class);
    Owner = CreateWindowExW(WS_EX_TOOLWINDOW, Class.lpszClassName, L"", WS_POPUP, 0, 0, 1, 1, NULL, NULL,
                            Class.hInstance, NULL);
    Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, NULL, ShellWindowEvent, 0, 0, WINEVENT_OUTOFCONTEXT);
    GetWindowThreadProcessId(Tray, &Pid);
    Shell = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, Pid);
    ok(Owner && Hook && Shell, "The shell (pid %lu) cannot be watched: %lu\n", Pid, GetLastError());
    if (!Owner || !Hook || !Shell)
        goto Cleanup;

    /* Windows 11 exits on the first message and ignores WM_QUIT, LiberNT the other way round */
    Result = PostMessageW(Tray, TRAY_EXIT_EXPLORER, 0, 0) && PostMessageW(Tray, WM_QUIT, 0, 0);
    ok(Result, "The shell was not asked to exit: %lu\n", GetLastError());
    Wait = WaitForSingleObject(Shell, SHELL_LIMIT);
    ok(Wait == WAIT_OBJECT_0, "The shell does not exit: %lu\n", Wait);
    if (Wait != WAIT_OBJECT_0)
    {
        TerminateProcess(Shell, 1);
        WaitForSingleObject(Shell, SHELL_LIMIT);
    }

    GetWindowsDirectoryW(Path, _countof(Path));
    PathAppendW(Path, L"explorer.exe");
    Result = CreateProcessW(Path, NULL, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info);
    ok(Result, "The shell was not started again: %lu\n", GetLastError());
    if (!Result)
        goto Cleanup;
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
    while (!TaskbarReady || !GetShellWindow())
    {
        Wait = MsgWaitForMultipleObjects(0, NULL, FALSE, SHELL_LIMIT, QS_ALLINPUT);
        if (Wait != WAIT_OBJECT_0)
            break;
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
    ok(TaskbarReady && GetShellWindow(), "The shell did not come back\n");

Cleanup:
    if (Shell)
        CloseHandle(Shell);
    if (Hook)
        UnhookWinEvent(Hook);
    if (Owner)
        DestroyWindow(Owner);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
