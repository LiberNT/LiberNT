/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that a window becoming foreground takes the input language the foreground thread chose last
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"
#include <strsafe.h>

static const WCHAR s_szClass[] = L"SharedInputLanguageTest";
static const WCHAR s_szCount[] = L"SharedInputLanguageChanges";
static const WCHAR s_szLast[] = L"SharedInputLanguageLast";
static const WCHAR s_szRequests[] = L"SharedInputLanguageRequests";

static LRESULT CALLBACK WndProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    if (uMsg == WM_INPUTLANGCHANGE)
    {
        SetPropW(hwnd, s_szCount, (HANDLE)((ULONG_PTR)GetPropW(hwnd, s_szCount) + 1));
        SetPropW(hwnd, s_szLast, (HANDLE)lParam);
    }
    if (uMsg == WM_INPUTLANGCHANGEREQUEST)
        SetPropW(hwnd, s_szRequests, (HANDLE)((ULONG_PTR)GetPropW(hwnd, s_szRequests) + 1));
    return DefWindowProcW(hwnd, uMsg, wParam, lParam);
}

static HWND CreateTestWindow(LPCWSTR pszTitle, int x)
{
    WNDCLASSW wc = { 0 };

    wc.lpfnWndProc = WndProc;
    wc.lpszClassName = s_szClass;
    RegisterClassW(&wc);
    return CreateWindowExW(WS_EX_TOPMOST, s_szClass, pszTitle, WS_OVERLAPPEDWINDOW | WS_VISIBLE, x, 100, 200, 150, NULL,
                           NULL, NULL, NULL);
}

static void PumpFor(DWORD dwMilliseconds)
{
    DWORD dwEnd = GetTickCount() + dwMilliseconds;
    MSG msg;

    while ((LONG)(dwEnd - GetTickCount()) > 0)
    {
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Sleep(10);
    }
}

static void Child(BOOL bLate, HANDLE hReady)
{
    HWND hwnd = CreateTestWindow(bLate ? L"C" : L"B", 400);
    MSG msg;

    if (!hwnd)
        ExitProcess(1);
    if (hReady)
        SetEvent(hReady);
    if (bLate)
        Sleep(1500);
    while (GetMessageW(&msg, NULL, 0, 0) > 0)
    {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    ExitProcess(0);
}

static BOOL WaitForChild(HANDLE hReady, HANDLE hProcess)
{
    HANDLE ahWait[2] = { hReady, hProcess };
    DWORD dwStart = GetTickCount(), dwElapsed, dwWait;
    MSG msg;

    while ((dwElapsed = GetTickCount() - dwStart) < 30000)
    {
        dwWait = MsgWaitForMultipleObjects(_countof(ahWait), ahWait, FALSE, 30000 - dwElapsed, QS_ALLINPUT);
        if (dwWait != WAIT_OBJECT_0 + _countof(ahWait))
            return dwWait == WAIT_OBJECT_0;
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    return FALSE;
}

static BOOL ClickAtCursor(void)
{
    INPUT input[2] = { 0 };
    UINT cSent;

    input[0].type = input[1].type = INPUT_MOUSE;
    input[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
    input[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
    cSent = SendInput(_countof(input), input, sizeof(input[0]));
    if (cSent == 1)
        SendInput(1, &input[1], sizeof(input[1]));
    return cSent == _countof(input);
}

static BOOL ClickWindow(HWND hwnd)
{
    POINT ptOld, ptCenter, ptNow;
    RECT rc;
    BOOL fClicked;
    UINT i;

    if (!GetCursorPos(&ptOld) || !GetWindowRect(hwnd, &rc))
        return FALSE;
    ptCenter.x = (rc.left + rc.right) / 2;
    ptCenter.y = (rc.top + rc.bottom) / 2;
    if (!SetCursorPos(ptCenter.x, ptCenter.y))
        return FALSE;
    fClicked = GetCursorPos(&ptNow) && ptNow.x == ptCenter.x && ptNow.y == ptCenter.y &&
               WindowFromPoint(ptCenter) == hwnd && ClickAtCursor();
    for (i = 0; fClicked && i < 100 && GetForegroundWindow() != hwnd; i++)
        PumpFor(100);
    SetCursorPos(ptOld.x, ptOld.y);
    return fClicked;
}

static BOOL MakeForeground(HWND hwnd, const char *pszName)
{
    BOOL fFront = GetForegroundWindow() == hwnd || ClickWindow(hwnd);

    if (fFront)
    {
        PumpFor(300);
        fFront = GetForegroundWindow() == hwnd;
    }
    ok(fFront, "the %s window is not in the foreground\n", pszName);
    return fFront;
}

static BOOL IsLoaded(HKL hkl)
{
    HKL ahkl[64];
    int c = GetKeyboardLayoutList(_countof(ahkl), ahkl), i;

    for (i = 0; i < c; i++)
    {
        if (ahkl[i] == hkl)
            return TRUE;
    }
    return FALSE;
}

static BOOL CheckFollows(HWND hwndA, HWND hwndB, HKL hkl)
{
    DWORD tidB = GetWindowThreadProcessId(hwndB, NULL);
    ULONG_PTR cBefore;

    if (!MakeForeground(hwndA, "first"))
        return FALSE;
    ActivateKeyboardLayout(hkl, 0);
    PumpFor(200);
    ok(GetKeyboardLayout(0) == hkl, "the first window has layout %p, expected %p\n", GetKeyboardLayout(0), hkl);
    cBefore = (ULONG_PTR)GetPropW(hwndB, s_szCount);
    if (!MakeForeground(hwndB, "child"))
        return FALSE;
    ok(GetKeyboardLayout(tidB) == hkl, "the child window has layout %p, expected %p\n", GetKeyboardLayout(tidB), hkl);
    ok((ULONG_PTR)GetPropW(hwndB, s_szCount) > cBefore, "the child window got no WM_INPUTLANGCHANGE\n");
    ok(GetPropW(hwndB, s_szLast) == hkl, "the child window was told %p, expected %p\n", GetPropW(hwndB, s_szLast), hkl);
    return TRUE;
}

static UINT g_uShellMsg;
static HKL volatile g_hklShown;

static LRESULT CALLBACK TrackerProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    if (uMsg == g_uShellMsg && g_uShellMsg)
    {
        HWND hwndFore = NULL;

        if ((wParam & ~HSHELL_HIGHBIT) == HSHELL_WINDOWACTIVATED)
            hwndFore = lParam ? (HWND)lParam : GetForegroundWindow();
        else if (wParam == HSHELL_LANGUAGE)
            hwndFore = GetForegroundWindow();
        if (hwndFore)
            g_hklShown = GetKeyboardLayout(GetWindowThreadProcessId(hwndFore, NULL));
        return 0;
    }
    return DefWindowProcW(hwnd, uMsg, wParam, lParam);
}

static DWORD WINAPI TrackerThread(LPVOID pParam)
{
    WNDCLASSW wc = { 0 };
    HWND hwnd;
    MSG msg;

    wc.lpfnWndProc = TrackerProc;
    wc.lpszClassName = L"SharedInputLanguageTracker";
    RegisterClassW(&wc);
    hwnd = CreateWindowExW(0, wc.lpszClassName, NULL, WS_OVERLAPPED, 0, 0, 0, 0, NULL, NULL, NULL, NULL);
    g_uShellMsg = RegisterWindowMessageW(L"SHELLHOOK");
    *(HWND *)pParam = (hwnd && RegisterShellHookWindow(hwnd)) ? hwnd : (HWND)INVALID_HANDLE_VALUE;
    while (GetMessageW(&msg, NULL, 0, 0) > 0)
        DispatchMessageW(&msg);
    if (hwnd)
    {
        DeregisterShellHookWindow(hwnd);
        DestroyWindow(hwnd);
    }
    return 0;
}

static void SendKey(WORD wVk, DWORD dwFlags)
{
    INPUT input = { 0 };

    input.type = INPUT_KEYBOARD;
    input.ki.wVk = wVk;
    input.ki.dwFlags = dwFlags;
    SendInput(1, &input, sizeof(input));
}

static BOOL CheckLateWindow(HWND hwndA, LPCWSTR pszExe)
{
    STARTUPINFOW si = { sizeof(si) };
    PROCESS_INFORMATION pi;
    WCHAR szCmd[MAX_PATH + 32];
    HWND hwndC = NULL;
    HKL hklBefore, hkl;
    DWORD tidC;
    UINT i;

    if (!MakeForeground(hwndA, "first"))
        return FALSE;
    hklBefore = GetKeyboardLayout(0);
    SendKey(VK_LMENU, 0);
    SendKey(VK_LSHIFT, 0);
    SendKey(VK_LSHIFT, KEYEVENTF_KEYUP);
    SendKey(VK_LMENU, KEYEVENTF_KEYUP);
    PumpFor(500);
    hkl = GetKeyboardLayout(0);
    ok(hkl != hklBefore, "Left Alt+Shift did not switch the layout from %p\n", hklBefore);
    StringCchPrintfW(szCmd, _countof(szCmd), L"\"%s\" SharedInputLanguage late", pszExe);
    if (!CreateProcessW(NULL, szCmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi))
    {
        skip("The late child process could not be started\n");
        return TRUE;
    }
    for (i = 0; i < 50 && !hwndC; i++)
    {
        PumpFor(50);
        hwndC = FindWindowW(s_szClass, L"C");
    }
    ok(hwndC != NULL, "the late child window did not appear\n");
    if (hwndC)
    {
        PumpFor(3000);
        tidC = GetWindowThreadProcessId(hwndC, NULL);
        if (GetForegroundWindow() != hwndC)
        {
            skip("The late child window did not take the foreground\n");
        }
        else
        {
            ok(GetKeyboardLayout(tidC) == hkl, "the late child window has layout %p, expected %p\n",
               GetKeyboardLayout(tidC), hkl);
            ok(g_hklShown == GetKeyboardLayout(tidC), "the shell was last told %p, the late child window has %p\n",
               g_hklShown, GetKeyboardLayout(tidC));
        }
    }
    TerminateProcess(pi.hProcess, 0);
    WaitForSingleObject(pi.hProcess, 5000);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return TRUE;
}

static BOOL CheckHotkey(HWND hwndA, HWND hwndB, BOOL *pfSwitches)
{
    DWORD tidB = GetWindowThreadProcessId(hwndB, NULL);
    HKL hklBefore, hklAfter;

    *pfSwitches = FALSE;
    if (!MakeForeground(hwndA, "first"))
        return FALSE;
    SetPropW(hwndA, s_szRequests, NULL);
    hklBefore = GetKeyboardLayout(0);
    SendKey(VK_LMENU, 0);
    SendKey(VK_LSHIFT, 0);
    SendKey(VK_LSHIFT, KEYEVENTF_KEYUP);
    SendKey(VK_LMENU, KEYEVENTF_KEYUP);
    PumpFor(500);
    hklAfter = GetKeyboardLayout(0);
    if (hklAfter == hklBefore)
    {
        skip("Left Alt+Shift does not switch the input language here\n");
        return TRUE;
    }
    ok(GetPropW(hwndA, s_szRequests) == NULL, "the window got %Iu WM_INPUTLANGCHANGEREQUEST\n",
       (size_t)GetPropW(hwndA, s_szRequests));
    *pfSwitches = TRUE;
    if (!MakeForeground(hwndB, "child"))
        return FALSE;
    ok(GetKeyboardLayout(tidB) == hklAfter, "the child window has layout %p, expected %p\n", GetKeyboardLayout(tidB),
       hklAfter);
    return TRUE;
}

/* Num Lock because Left Alt+Left Shift+Num Lock is the MouseKeys hotkey; pressed twice to leave it as it was */
static BOOL CheckHotkeyCancelled(HWND hwndA)
{
    HKL hklBefore;

    if (!MakeForeground(hwndA, "first"))
        return FALSE;
    hklBefore = GetKeyboardLayout(0);
    SendKey(VK_LMENU, 0);
    SendKey(VK_LSHIFT, 0);
    SendKey(VK_NUMLOCK, 0);
    SendKey(VK_NUMLOCK, KEYEVENTF_KEYUP);
    SendKey(VK_NUMLOCK, 0);
    SendKey(VK_NUMLOCK, KEYEVENTF_KEYUP);
    SendKey(VK_LSHIFT, KEYEVENTF_KEYUP);
    SendKey(VK_LMENU, KEYEVENTF_KEYUP);
    PumpFor(500);
    ok(GetKeyboardLayout(0) == hklBefore, "Left Alt+Shift+Num Lock switched the layout from %p to %p\n", hklBefore,
       GetKeyboardLayout(0));

    SendKey(VK_LMENU, 0);
    SendKey(VK_LSHIFT, 0);
    SendKey(VK_LSHIFT, KEYEVENTF_KEYUP);
    SendKey(VK_LMENU, KEYEVENTF_KEYUP);
    PumpFor(500);
    ok(GetKeyboardLayout(0) != hklBefore, "Left Alt+Shift no longer switches the layout after a cancelled one\n");
    return TRUE;
}

static void CheckLateWindows(HWND hwndA, LPCWSTR pszExe)
{
    HWND hwndTracker = NULL;
    HANDLE hTracker = CreateThread(NULL, 0, TrackerThread, &hwndTracker, 0, NULL);
    UINT i;

    for (i = 0; i < 100 && hTracker && !hwndTracker; i++)
        Sleep(20);
    if (!hTracker || hwndTracker == NULL || hwndTracker == (HWND)INVALID_HANDLE_VALUE)
    {
        skip("The shell hook window could not be registered\n");
    }
    else
    {
        if (CheckLateWindow(hwndA, pszExe))
            CheckLateWindow(hwndA, pszExe);
    }
    if (hTracker)
    {
        PostThreadMessageW(GetThreadId(hTracker), WM_QUIT, 0, 0);
        WaitForSingleObject(hTracker, 5000);
        CloseHandle(hTracker);
    }
}

static void CheckWindows(HWND hwndA, HWND hwndB, LPCWSTR pszExe)
{
    HKL hklUs = (HKL)(ULONG_PTR)0x04090409, hklJa = (HKL)(ULONG_PTR)0x04110411;
    HKL hklFirst = GetKeyboardLayout(GetWindowThreadProcessId(hwndB, NULL)) == hklJa ? hklUs : hklJa;
    BOOL fSwitches;

    if (!CheckFollows(hwndA, hwndB, hklFirst) ||
        !CheckFollows(hwndA, hwndB, hklFirst == hklJa ? hklUs : hklJa) ||
        !CheckHotkey(hwndA, hwndB, &fSwitches) || !fSwitches)
    {
        return;
    }
    if (CheckHotkeyCancelled(hwndA))
        CheckLateWindows(hwndA, pszExe);
}

START_TEST(SharedInputLanguage)
{
    HKL hklUs = (HKL)(ULONG_PTR)0x04090409, hklJa = (HKL)(ULONG_PTR)0x04110411, hklSaved;
    BOOL fUs = IsLoaded(hklUs), fJa = IsLoaded(hklJa);
    STARTUPINFOW si = { sizeof(si) };
    PROCESS_INFORMATION pi;
    SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
    WCHAR szExe[MAX_PATH], szCmd[MAX_PATH + 48];
    HANDLE hReady;
    HWND hwndA, hwndB;
    char **argv;
    int argc = winetest_get_mainargs(&argv);
    BOOL fReady;

    if (argc >= 3 && (!strcmp(argv[2], "child") || !strcmp(argv[2], "late")))
    {
        Child(!strcmp(argv[2], "late"), argc >= 4 ? UlongToHandle(strtoul(argv[3], NULL, 16)) : NULL);
        return;
    }

    LoadKeyboardLayoutW(L"00000409", KLF_NOTELLSHELL);
    LoadKeyboardLayoutW(L"00000411", KLF_NOTELLSHELL);
    if (!IsLoaded(hklUs) || !IsLoaded(hklJa))
    {
        skip("The US and Japanese layouts could not be loaded\n");
        return;
    }
    hklSaved = GetKeyboardLayout(0);

    hwndA = CreateTestWindow(L"A", 100);
    ok(hwndA != NULL, "CreateWindowExW failed with error %lu\n", GetLastError());
    hReady = CreateEventW(&sa, TRUE, FALSE, NULL);
    ok(hReady != NULL, "CreateEventW failed with error %lu\n", GetLastError());
    GetModuleFileNameW(NULL, szExe, _countof(szExe));
    StringCchPrintfW(szCmd, _countof(szCmd), L"\"%s\" SharedInputLanguage child %lx", szExe, HandleToUlong(hReady));
    if (hwndA && hReady && CreateProcessW(NULL, szCmd, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi))
    {
        fReady = WaitForChild(hReady, pi.hProcess);
        ok(fReady, "the child window is not ready\n");
        if (fReady)
        {
            hwndB = FindWindowW(s_szClass, L"B");
            ok(hwndB != NULL, "the child window did not appear\n");
            if (hwndB)
                CheckWindows(hwndA, hwndB, szExe);
        }
        TerminateProcess(pi.hProcess, 0);
        WaitForSingleObject(pi.hProcess, 5000);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
    else
    {
        skip("The child process could not be started\n");
    }

    if (hReady)
        CloseHandle(hReady);
    if (hwndA)
        DestroyWindow(hwndA);
    ActivateKeyboardLayout(hklSaved, 0);
    if (!fJa)
        UnloadKeyboardLayout(hklJa);
    if (!fUs)
        UnloadKeyboardLayout(hklUs);
}
