/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Win+Space and Win+Shift+Space hotkeys toggle input language forward/backward and suppress Start menu
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/user/ntuser/hotkey.c"
#include <hostrt.h>

static USER_MESSAGE_QUEUE ForegroundQueue;
PUSER_MESSAGE_QUEUE gpqForeground = &ForegroundQueue;

static WINSTATION_OBJECT InputStation;
static WND ShellWindow;
static THREADINFO TestThread;
static PROCESSINFO TestProcess;
PPROCESSINFO gppiLastInput = NULL;

static int ToggleCount;
static INT LastToggleDirection;
static KEYBOARD_LAYOUT_FILTER LastToggleFilter;
static PUSER_MESSAGE_QUEUE LastToggleQueue;
static int StartMenuCount;
static DWORD LastErrorCode;

PVOID NTAPI
PsGetCurrentThreadWin32Thread(VOID)
{
    return &TestThread;
}

PVOID NTAPI
PsGetCurrentProcessWin32Process(VOID)
{
    return &TestProcess;
}

PWINSTATION_OBJECT
UserGetDisplayInputWindowStation(VOID)
{
    return &InputStation;
}

PWND FASTCALL
ValidateHwndNoErr(HWND hWnd)
{
    return (hWnd == (HWND)&ShellWindow) ? &ShellWindow : NULL;
}

BOOL FASTCALL
UserPostMessage(HWND Wnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    UNREFERENCED_PARAMETER(Wnd);
    UNREFERENCED_PARAMETER(lParam);
    if (Msg == WM_SYSCOMMAND && wParam == SC_TASKLIST)
        StartMenuCount++;
    return TRUE;
}

VOID FASTCALL
co_IntShellHookNotify(WPARAM Message, WPARAM wParam, LPARAM lParam)
{
    UNREFERENCED_PARAMETER(Message);
    UNREFERENCED_PARAMETER(wParam);
    UNREFERENCED_PARAMETER(lParam);
}

VOID APIENTRY
EngSetLastError(ULONG iError)
{
    LastErrorCode = iError;
}

VOID FASTCALL
IntLanguageToggle(
    _In_ PUSER_MESSAGE_QUEUE pFocusQueue,
    _In_ KEYBOARD_LAYOUT_FILTER Filter,
    _In_ INT nKeyState)
{
    ToggleCount++;
    LastToggleQueue = pFocusQueue;
    LastToggleFilter = Filter;
    LastToggleDirection = nKeyState;
}

int main(void)
{
    BOOL Consumed;

    RtlZeroMemory(&TestThread, sizeof(TestThread));
    RtlZeroMemory(&TestProcess, sizeof(TestProcess));
    TestThread.ppi = &TestProcess;
    RtlZeroMemory(&InputStation, sizeof(InputStation));
    InputStation.ShellWindow = (HWND)&ShellWindow;
    ShellWindow.head.h = (HANDLE)&ShellWindow;

    HOST_CHECK_MSG(UserRegisterHotKey(PWND_BOTTOM, IDHK_WINKEY, MOD_WIN, 0), "register IDHK_WINKEY failed");
    HOST_CHECK_MSG(UserRegisterHotKey(PWND_BOTTOM, IDHK_LANG_NEXT, MOD_WIN, VK_SPACE), "register IDHK_LANG_NEXT failed");
    HOST_CHECK_MSG(UserRegisterHotKey(PWND_BOTTOM, IDHK_LANG_PREV, MOD_WIN | MOD_SHIFT, VK_SPACE), "register IDHK_LANG_PREV failed");

    /* User-mode duplicate registration must fail with ERROR_HOTKEY_ALREADY_REGISTERED */
    LastErrorCode = 0;
    HOST_CHECK_MSG(!UserRegisterHotKey(NULL, 5, MOD_WIN, VK_SPACE), "duplicate MOD_WIN+VK_SPACE succeeded");
    HOST_CHECK_MSG(LastErrorCode == ERROR_HOTKEY_ALREADY_REGISTERED, "duplicate MOD_WIN+VK_SPACE error %lu", (unsigned long)LastErrorCode);

    LastErrorCode = 0;
    HOST_CHECK_MSG(!UserRegisterHotKey(NULL, 6, MOD_WIN | MOD_SHIFT, VK_SPACE), "duplicate MOD_WIN|MOD_SHIFT+VK_SPACE succeeded");
    HOST_CHECK_MSG(LastErrorCode == ERROR_HOTKEY_ALREADY_REGISTERED, "duplicate MOD_WIN|MOD_SHIFT+VK_SPACE error %lu", (unsigned long)LastErrorCode);

    /* Win + Space toggles forward and suppresses Start menu */
    ToggleCount = 0;
    StartMenuCount = 0;
    co_UserProcessHotKeys(VK_LWIN, TRUE, FALSE, MOD_WIN);
    Consumed = co_UserProcessHotKeys(VK_SPACE, TRUE, FALSE, MOD_WIN);
    co_UserProcessHotKeys(VK_SPACE, FALSE, FALSE, MOD_WIN);
    co_UserProcessHotKeys(VK_LWIN, FALSE, FALSE, 0);
    HOST_CHECK_MSG(Consumed, "Win+Space was not consumed");
    HOST_CHECK_MSG(ToggleCount == 1 && LastToggleDirection == INPUTLANGCHANGE_FORWARD &&
                   LastToggleFilter == KeyboardLayoutAnyLanguage && LastToggleQueue == gpqForeground,
                   "Win+Space did not toggle forward (count=%d, dir=%d)", ToggleCount, LastToggleDirection);
    HOST_CHECK_MSG(StartMenuCount == 0, "Win+Space triggered Start menu");

    /* Win + Shift + Space toggles backward and suppresses Start menu */
    ToggleCount = 0;
    StartMenuCount = 0;
    co_UserProcessHotKeys(VK_LWIN, TRUE, FALSE, MOD_WIN);
    co_UserProcessHotKeys(VK_SHIFT, TRUE, FALSE, MOD_WIN | MOD_SHIFT);
    Consumed = co_UserProcessHotKeys(VK_SPACE, TRUE, FALSE, MOD_WIN | MOD_SHIFT);
    co_UserProcessHotKeys(VK_SPACE, FALSE, FALSE, MOD_WIN | MOD_SHIFT);
    co_UserProcessHotKeys(VK_SHIFT, FALSE, FALSE, MOD_WIN);
    co_UserProcessHotKeys(VK_LWIN, FALSE, FALSE, 0);
    HOST_CHECK_MSG(Consumed, "Win+Shift+Space was not consumed");
    HOST_CHECK_MSG(ToggleCount == 1 && LastToggleDirection == INPUTLANGCHANGE_BACKWARD &&
                   LastToggleFilter == KeyboardLayoutAnyLanguage && LastToggleQueue == gpqForeground,
                   "Win+Shift+Space did not toggle backward (count=%d, dir=%d)", ToggleCount, LastToggleDirection);
    HOST_CHECK_MSG(StartMenuCount == 0, "Win+Shift+Space triggered Start menu");

    UserUnregisterHotKey(PWND_BOTTOM, IDHK_LANG_PREV);
    UserUnregisterHotKey(PWND_BOTTOM, IDHK_LANG_NEXT);
    UserUnregisterHotKey(PWND_BOTTOM, IDHK_WINKEY);
    return HOST_CHECK_DONE();
}
