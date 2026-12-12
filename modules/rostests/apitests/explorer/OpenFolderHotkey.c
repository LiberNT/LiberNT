/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that the shell keeps answering when Win+E opens folder windows
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <exdisp.h>
#include "boundedchild.h"

/* Only a hang uses up this limit, which turns it into a failure */
#define HANG_LIMIT_MS 60000
#define WINDOW_COUNT 2
#define EXPLORER_CLASS L"CabinetWClass"

static HWND Windows[WINDOW_COUNT], Existing[256], OwnWindow;
static ULONG Opened, ExistingCount;
static BOOL OwnWindowShown, OwnWindowClosed;

static BOOL
IsExplorerWindow(HWND Window)
{
    WCHAR Class[32];

    return GetClassNameW(Window, Class, ARRAYSIZE(Class)) && !wcscmp(Class, EXPLORER_CLASS);
}

static BOOL CALLBACK
AddExistingWindow(HWND Window, LPARAM Parameter)
{
    /* Windows 11 keeps a hidden window ready, which the next Win+E shows */
    if (!IsExplorerWindow(Window) || !IsWindowVisible(Window))
        return TRUE;
    if (ExistingCount == ARRAYSIZE(Existing))
        return FALSE;
    Existing[ExistingCount++] = Window;
    return TRUE;
}

static LRESULT CALLBACK
OwnWindowProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_CLOSE)
    {
        OwnWindowClosed = TRUE;
        return 0;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static void CALLBACK
WindowShown(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    ULONG i;

    if (Object != OBJID_WINDOW || Child != CHILDID_SELF || !IsExplorerWindow(Window))
        return;
    if (Window == OwnWindow)
        OwnWindowShown = TRUE;
    for (i = 0; i < ExistingCount; i++)
    {
        if (Existing[i] == Window)
            return;
    }
    if (Opened == WINDOW_COUNT)
        return;
    for (i = 0; i < Opened; i++)
    {
        if (Windows[i] == Window)
            return;
    }
    Windows[Opened++] = Window;
}

static void
DispatchMessages(void)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
}

static BOOL
WaitForWindows(ULONG Count, BOOL Own)
{
    ULONGLONG End = GetTickCount64() + HANG_LIMIT_MS, Now;

    while ((Opened < Count || (Own && !OwnWindowShown)) && (Now = GetTickCount64()) < End)
    {
        MsgWaitForMultipleObjects(0, NULL, FALSE, (DWORD)(End - Now), QS_ALLINPUT);
        DispatchMessages();
    }
    return Opened >= Count && (!Own || OwnWindowShown);
}

static void
PressWinE(void)
{
    INPUT Input[4] = { 0 };
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Input); i++)
    {
        Input[i].type = INPUT_KEYBOARD;
        Input[i].ki.wVk = (i == 0 || i == 3) ? VK_LWIN : 'E';
        Input[i].ki.dwFlags = i >= 2 ? KEYEVENTF_KEYUP : 0;
    }
    ok(SendInput(ARRAYSIZE(Input), Input, sizeof(INPUT)) == ARRAYSIZE(Input), "Win+E was not sent, error %lu\n",
       GetLastError());
}

static HRESULT
AskShellWindows(void)
{
    IShellWindows *Shell = NULL;
    LONG Count;
    HRESULT Result = CoInitializeEx(NULL, COINIT_MULTITHREADED);

    if (FAILED(Result))
        return Result;
    Result = CoCreateInstance(&CLSID_ShellWindows, NULL, CLSCTX_LOCAL_SERVER, &IID_IShellWindows, (void **)&Shell);
    if (SUCCEEDED(Result))
    {
        Result = IShellWindows_get_Count(Shell, &Count);
        IShellWindows_Release(Shell);
    }
    CoUninitialize();
    return Result;
}

static void
CheckShellAnswers(ULONG Count)
{
    DWORD Result = E_PENDING;
    BOOL Ended = RunBoundedChild(L"OpenFolderHotkey", L"ask", CREATE_NO_WINDOW, HANG_LIMIT_MS, &Result);

    ok(Ended, "The shell does not answer after %lu folder windows\n", Count);
    if (Ended)
        ok(Result == S_OK, "The shell answered 0x%08lx after %lu folder windows\n", Result, Count);
}

static void
PressAndCheck(void)
{
    ULONG i;

    for (i = 1; i <= WINDOW_COUNT; i++)
    {
        BOOL Shown;

        PressWinE();
        Shown = WaitForWindows(i, FALSE);
        ok(Shown, "Win+E number %lu opened no folder window\n", i);
        if (!Shown)
            break;
        CheckShellAnswers(i);
    }
}

START_TEST(OpenFolderHotkey)
{
    WNDCLASSW Class = { 0 };
    HWINEVENTHOOK Hook;
    char **Arguments;
    BOOL Listed, Shown;
    ULONG i;

    if (winetest_get_mainargs(&Arguments) > 2)
        ExitProcess(AskShellWindows());
    if (!FindWindowW(L"Shell_TrayWnd", NULL))
    {
        skip("No taskbar is running\n");
        return;
    }
    Class.lpfnWndProc = OwnWindowProc;
    Class.lpszClassName = EXPLORER_CLASS;
    ok(RegisterClassW(&Class) != 0, "The window class was not registered, error %lu\n", GetLastError());
    OwnWindow = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, EXPLORER_CLASS, NULL, WS_POPUP, 0, 0, 1, 1, NULL,
                                NULL, NULL, NULL);
    ok(OwnWindow != NULL, "The existing window was not created, error %lu\n", GetLastError());
    if (OwnWindow)
        ShowWindow(OwnWindow, SW_SHOWNOACTIVATE);
    Listed = EnumWindows(AddExistingWindow, 0);
    ok(Listed, "The existing windows were not listed, error %lu\n", GetLastError());
    Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, NULL, WindowShown, 0, 0, WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "SetWinEventHook failed, error %lu\n", GetLastError());

    if (OwnWindow && Hook && Listed)
    {
        ShowWindow(OwnWindow, SW_HIDE);
        ShowWindow(OwnWindow, SW_SHOWNOACTIVATE);
        Shown = WaitForWindows(0, TRUE);
        ok(Shown, "No event reported the existing window\n");
        ok(Opened == 0, "The existing window counts as a new one\n");
        if (Shown && Opened == 0)
            PressAndCheck();
    }
    if (Hook)
        UnhookWinEvent(Hook);
    for (i = 0; i < Opened; i++)
        PostMessageW(Windows[i], WM_CLOSE, 0, 0);
    DispatchMessages();
    ok(!OwnWindowClosed && IsWindow(OwnWindow), "The existing window was closed\n");
    if (OwnWindow)
        DestroyWindow(OwnWindow);
    UnregisterClassW(EXPLORER_CLASS, NULL);
}
