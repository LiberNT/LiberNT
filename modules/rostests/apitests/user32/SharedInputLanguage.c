/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that a window becoming foreground takes the input language the foreground thread chose last
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"
#include <ndk/kbd.h>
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
    return CreateWindowExW(0, s_szClass, pszTitle, WS_OVERLAPPEDWINDOW | WS_VISIBLE, x, 100, 200, 150, NULL, NULL,
                           NULL, NULL);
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

static void Child(BOOL bLate)
{
    MSG msg;

    AllowSetForegroundWindow(ASFW_ANY);
    if (!CreateTestWindow(bLate ? L"C" : L"B", 400))
        ExitProcess(1);
    if (bLate)
        Sleep(1500);
    while (GetMessageW(&msg, NULL, 0, 0) > 0)
    {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    ExitProcess(0);
}

static BOOL MakeForeground(HWND hwnd)
{
    UINT i;

    for (i = 0; i < 20 && GetForegroundWindow() != hwnd; i++)
    {
        SetForegroundWindow(hwnd);
        PumpFor(100);
    }
    PumpFor(300);
    return GetForegroundWindow() == hwnd;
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

static void CheckFollows(HWND hwndA, HWND hwndB, HKL hkl)
{
    DWORD tidB = GetWindowThreadProcessId(hwndB, NULL);
    ULONG_PTR cBefore;

    ok(MakeForeground(hwndA), "the first window is not in the foreground\n");
    ActivateKeyboardLayout(hkl, 0);
    PumpFor(200);
    ok(GetKeyboardLayout(0) == hkl, "the first window has layout %p, expected %p\n", GetKeyboardLayout(0), hkl);
    cBefore = (ULONG_PTR)GetPropW(hwndB, s_szCount);
    ok(MakeForeground(hwndB), "the child window is not in the foreground\n");
    ok(GetKeyboardLayout(tidB) == hkl, "the child window has layout %p, expected %p\n", GetKeyboardLayout(tidB), hkl);
    ok((ULONG_PTR)GetPropW(hwndB, s_szCount) > cBefore, "the child window got no WM_INPUTLANGCHANGE\n");
    ok(GetPropW(hwndB, s_szLast) == hkl, "the child window was told %p, expected %p\n", GetPropW(hwndB, s_szLast), hkl);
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

static void CheckLateWindow(HWND hwndA, LPCWSTR pszExe)
{
    STARTUPINFOW si = { sizeof(si) };
    PROCESS_INFORMATION pi;
    WCHAR szCmd[MAX_PATH + 32];
    HWND hwndC = NULL;
    HKL hklBefore, hkl;
    DWORD tidC;
    UINT i;

    ok(MakeForeground(hwndA), "the first window is not in the foreground\n");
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
        return;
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
}

static BOOL CheckHotkey(HWND hwndA, HWND hwndB)
{
    DWORD tidB = GetWindowThreadProcessId(hwndB, NULL);
    HKL hklBefore, hklAfter;

    ok(MakeForeground(hwndA), "the first window is not in the foreground\n");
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
        return FALSE;
    }
    ok(GetPropW(hwndA, s_szRequests) == NULL, "the window got %Iu WM_INPUTLANGCHANGEREQUEST\n",
       (size_t)GetPropW(hwndA, s_szRequests));
    ok(MakeForeground(hwndB), "the child window is not in the foreground\n");
    ok(GetKeyboardLayout(tidB) == hklAfter, "the child window has layout %p, expected %p\n", GetKeyboardLayout(tidB),
       hklAfter);
    return TRUE;
}

/* Num Lock because Left Alt+Left Shift+Num Lock is the MouseKeys hotkey; pressed twice to leave it as it was */
static void CheckHotkeyCancelled(HWND hwndA)
{
    HKL hklBefore;

    ok(MakeForeground(hwndA), "the first window is not in the foreground\n");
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
}

START_TEST(SharedInputLanguage)
{
    HKL hklUs = (HKL)(ULONG_PTR)0x04090409, hklJa = (HKL)(ULONG_PTR)0x04110411, hklSaved;
    BOOL fUs = IsLoaded(hklUs), fJa = IsLoaded(hklJa);
    STARTUPINFOW si = { sizeof(si) };
    PROCESS_INFORMATION pi;
    WCHAR szExe[MAX_PATH], szCmd[MAX_PATH + 32];
    HWND hwndA, hwndB = NULL;
    char **argv;
    UINT i;

    if (winetest_get_mainargs(&argv) >= 3 && (!strcmp(argv[2], "child") || !strcmp(argv[2], "late")))
    {
        Child(!strcmp(argv[2], "late"));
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
    GetModuleFileNameW(NULL, szExe, _countof(szExe));
    StringCchPrintfW(szCmd, _countof(szCmd), L"\"%s\" SharedInputLanguage child", szExe);
    if (hwndA && CreateProcessW(NULL, szCmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi))
    {
        for (i = 0; i < 50 && !hwndB; i++)
        {
            PumpFor(100);
            hwndB = FindWindowW(s_szClass, L"B");
        }
        ok(hwndB != NULL, "the child window did not appear\n");
        if (hwndB && MakeForeground(hwndA))
        {
            HKL hklFirst = GetKeyboardLayout(GetWindowThreadProcessId(hwndB, NULL)) == hklJa ? hklUs : hklJa;

            HWND hwndTracker = NULL;
            HANDLE hTracker;

            BOOL bHotkey;

            CheckFollows(hwndA, hwndB, hklFirst);
            CheckFollows(hwndA, hwndB, hklFirst == hklJa ? hklUs : hklJa);
            bHotkey = CheckHotkey(hwndA, hwndB);
            if (bHotkey)
                CheckHotkeyCancelled(hwndA);

            hTracker = CreateThread(NULL, 0, TrackerThread, &hwndTracker, 0, NULL);
            for (i = 0; i < 100 && hTracker && !hwndTracker; i++)
                Sleep(20);
            if (!bHotkey || !hTracker || hwndTracker == NULL || hwndTracker == (HWND)INVALID_HANDLE_VALUE)
            {
                skip("Left Alt+Shift does not switch the layout or the shell hook window could not be registered\n");
            }
            else
            {
                CheckLateWindow(hwndA, szExe);
                CheckLateWindow(hwndA, szExe);
            }
            if (hTracker)
            {
                PostThreadMessageW(GetThreadId(hTracker), WM_QUIT, 0, 0);
                WaitForSingleObject(hTracker, 5000);
                CloseHandle(hTracker);
            }
        }
        else if (hwndB)
        {
            skip("The test window could not be brought to the foreground\n");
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

    if (hwndA)
        DestroyWindow(hwndA);
    ActivateKeyboardLayout(hklSaved, 0);
    if (!fJa)
        UnloadKeyboardLayout(hklJa);
    if (!fUs)
        UnloadKeyboardLayout(hklUs);
}

enum LayoutModifiers
{
    LayoutShift = 1,
    LayoutAltGr = 2,
    LayoutCapsLock = 4,
    LayoutCtrl = 8,
    LayoutRightAlt = 16,
};

struct LayoutKey
{
    UINT scan;
    UINT vk;
    UINT modifiers;
    WCHAR character;
};

static const struct LayoutKey sharedScanKeys[] =
{
    {0x61, 0, 0, 0},
    {0x64, VK_F13, 0, 0},
    {0x76, VK_F24, 0, 0},
};

static const struct LayoutKey abntKeys[] =
{
    {0x27, VK_OEM_1, 0, 0x00e7},
    {0x27, VK_OEM_1, LayoutShift, 0x00c7},
    {0x73, VK_ABNT_C1, 0, L'/'},
    {0x73, VK_ABNT_C1, LayoutShift, L'?'},
    {0x7e, VK_ABNT_C2, 0, L'.'},
};

static const struct LayoutKey ukrainianKeys[] =
{
    {0x29, VK_OEM_3, 0, 0x0451},
    {0x29, VK_OEM_3, LayoutShift, 0x0401},
    {0x29, VK_OEM_3, LayoutCapsLock, 0x0401},
};

static const struct LayoutKey enhancedUkrainianKeys[] =
{
    {0x29, VK_OEM_3, 0, L'\''},
    {0x29, VK_OEM_3, LayoutShift, 0x20b4},
    {0x29, VK_OEM_3, LayoutCapsLock, L'\''},
    {0x29, VK_OEM_3, LayoutShift | LayoutCapsLock, 0x20b4},
    {0x16, 'U', LayoutAltGr | LayoutCapsLock, 0x0491},
    {0x16, 'U', LayoutShift | LayoutAltGr | LayoutCapsLock, 0x0490},
    {0x16, 'U', LayoutRightAlt, 0x0433},
    {0x16, 'U', LayoutRightAlt | LayoutCapsLock, 0x0413},
    {0x1e, 'A', LayoutRightAlt | LayoutCapsLock, 0x0424},
    {0x21, 'F', LayoutRightAlt | LayoutCapsLock, 0x0410},
    {0x0c, VK_OEM_MINUS, LayoutCtrl, 0},
    {0x1b, VK_OEM_6, LayoutCtrl, 0},
    {0x27, VK_OEM_1, LayoutCtrl, 0},
    {0x2b, VK_OEM_5, LayoutCtrl, 0},
    {0x56, VK_OEM_102, LayoutCtrl, 0},
};

static const struct LayoutKey latvianStandardKeys[] =
{
    {0x10, 'Q', LayoutCtrl | LayoutShift, 0},
    {0x12, 'E', LayoutAltGr, 0x0113},
    {0x12, 'E', LayoutShift | LayoutAltGr, 0x0112},
    {0x18, 'O', LayoutAltGr, 0x014d},
    {0x18, 'O', LayoutShift | LayoutAltGr, 0x014c},
    {0x18, 'O', LayoutCapsLock | LayoutAltGr, 0x014c},
    {0x29, VK_OEM_3, LayoutShift | LayoutAltGr, 0},
    {0x2b, VK_OEM_5, LayoutAltGr, 0},
};

static const struct LayoutKey macedonianStandardKeys[] =
{
    {0x15, 'Z', 0, 0x0455},
    {0x15, 'Z', LayoutShift, 0x0405},
    {0x15, 'Z', LayoutCapsLock, 0x0405},
    {0x2c, 'Y', 0, 0x0437},
    {0x2c, 'Y', LayoutShift, 0x0417},
    {0x0c, VK_OEM_2, 0, 0x002d},
    {0x0c, VK_OEM_2, LayoutAltGr, 0x2014},
    {0x35, VK_OEM_MINUS, 0, 0x002f},
    {0x35, VK_OEM_MINUS, LayoutShift, 0x003f},
    {0x35, VK_OEM_MINUS, LayoutAltGr, 0x005c},
    {0x1a, VK_OEM_4, LayoutAltGr, 0x005b},
};

static const struct LayoutKey georgianQwertyKeys[] =
{
    {0x10, 'Q', 0, 0x10e5},
    {0x10, 'Q', LayoutShift, 0},
    {0x10, 'Q', LayoutCtrl, 0x0011},
    {0x13, 'R', LayoutShift, 0x10e6},
    {0x13, 'R', LayoutAltGr, 0x00ae},
    {0x1e, 'A', 0, 0x10d0},
    {0x1e, 'A', LayoutAltGr, 0x10fa},
    {0x1e, 'A', LayoutAltGr | LayoutCapsLock, 0x10fa},
    {0x1e, 'A', LayoutShift | LayoutAltGr, 0},
    {0x1e, 'A', LayoutRightAlt, 0x10d0},
    {0x24, 'J', LayoutCapsLock, 0x10ef},
    {0x24, 'J', LayoutShift | LayoutCapsLock, 0x10df},
    {0x26, 'L', LayoutShift, 0x20be},
    {0x56, VK_OEM_102, 0, 0x005c},
    {0x56, VK_OEM_102, LayoutShift, 0},
};

static const struct LayoutKey armenianPhoneticKeys[] =
{
    {0x02, '1', 0, 0x0567},
    {0x02, '1', LayoutAltGr, 0x0031},
    {0x02, '1', LayoutShift | LayoutAltGr, 0x0021},
    {0x1e, 'A', 0, 0x0561},
    {0x1e, 'A', LayoutCapsLock, 0x0531},
    {0x1e, 'A', LayoutShift | LayoutCapsLock, 0x0561},
    {0x56, VK_OEM_102, 0, 0x00bb},
    {0x56, VK_OEM_102, LayoutShift, 0x00ab},
};

static const struct LayoutKey armenianTypewriterKeys[] =
{
    {0x02, '1', 0, 0x0586},
    {0x02, '1', LayoutCapsLock, 0x0556},
    {0x05, '4', LayoutShift, 0x058f},
    {0x1e, 'A', 0, 0x057b},
    {0x1e, 'A', LayoutShift, 0x054b},
    {0x28, VK_OEM_3, 0, 0x0580},
    {0x28, VK_OEM_3, LayoutAltGr, 0x0027},
    {0x56, VK_OEM_102, 0, 0},
};

static const struct LayoutKey persianStandardKeys[] =
{
    {0x02, '1', 0, 0x06f1},
    {0x02, '1', LayoutCtrl | LayoutShift, 0x200d},
    {0x05, '4', 0, 0x06f4},
    {0x05, '4', LayoutCtrl | LayoutShift, 0x200f},
    {0x1e, 'A', 0, 0x0634},
    {0x1e, 'A', LayoutShift, 0x0624},
    {0x1e, 'A', LayoutCapsLock, 0x0634},
    {0x28, VK_OEM_7, LayoutShift, 0x061b},
};

static const struct LayoutKey tatarStandardKeys[] =
{
    {0x10, 'Q', 0, 0x0439},
    {0x10, 'Q', LayoutShift, 0x0419},
    {0x10, 'Q', LayoutCapsLock, 0x0419},
    {0x10, 'Q', LayoutShift | LayoutCapsLock, 0x0439},
    {0x11, 'W', LayoutAltGr, 0x0446},
    {0x11, 'W', LayoutShift | LayoutAltGr, 0x0426},
    {0x11, 'W', LayoutCapsLock | LayoutAltGr, 0x0426},
    {0x11, 'W', LayoutShift | LayoutCapsLock | LayoutAltGr, 0x0446},
    {0x1b, VK_OEM_6, LayoutShift | LayoutAltGr, 0x042a},
    {0x27, VK_OEM_1, 0, 0x04a3},
    {0x27, VK_OEM_1, LayoutCapsLock | LayoutAltGr, 0x0416},
    {0x56, VK_OEM_102, 0, 0x005c},
    {0x56, VK_OEM_102, LayoutShift, 0x002f},
};

static const struct LayoutKey kyrgyzCyrillicKeys[] =
{
    {0x12, 'E', 0, 0x0443},
    {0x12, 'E', LayoutAltGr, 0x04af},
    {0x12, 'E', LayoutCapsLock | LayoutAltGr, 0x04ae},
    {0x15, 'Y', LayoutShift | LayoutAltGr, 0x04a2},
    {0x24, 'J', LayoutCapsLock | LayoutAltGr, 0x04e8},
    {0x0a, '9', LayoutAltGr, 0x20c0},
    {0x56, VK_OEM_102, 0, 0x005c},
};

static const struct LayoutKey mongolianCyrillicKeys[] =
{
    {0x10, 'Q', 0, 0x0444},
    {0x10, 'Q', LayoutShift, 0x0424},
    {0x10, 'Q', LayoutCapsLock, 0x0424},
    {0x10, 'Q', LayoutShift | LayoutCapsLock, 0x0444},
    {0x1e, 'A', 0, 0x0439},
    {0x1e, 'A', LayoutShift, 0x0419},
    {0x56, VK_OEM_102, 0, 0x005c},
};

static const struct LayoutKey usControlKeys[] =
{
    {0x1e, 'A', LayoutCtrl | LayoutShift, 0x0001},
    {0x2c, 'Z', LayoutCtrl | LayoutShift, 0x001a},
    {0x07, '6', LayoutCtrl | LayoutShift, 0x001e},
};

static const struct LayoutKey tajikKeys[] =
{
    {0x0c, VK_OEM_MINUS, 0, 0x0493},
    {0x0c, VK_OEM_MINUS, LayoutCapsLock, 0x0492},
    {0x1f, 'S', 0, 0x04b7},
    {0x1f, 'S', LayoutShift, 0x04b6},
    {0x10, 'Q', LayoutCtrl, 0x0011},
    {0x10, 'Q', LayoutCtrl | LayoutShift, 0},
    {0x56, VK_OEM_102, 0, 0x005c},
    {0x56, VK_OEM_102, LayoutCapsLock, 0x002f},
};

static const struct LayoutKey turkmenKeys[] =
{
    {0x10, 'Q', LayoutCtrl, 0x0011},
    {0x10, 'Q', LayoutCtrl | LayoutShift, 0},
    {0x12, 'E', 0, 0x0065},
    {0x12, 'E', LayoutCapsLock, 0x0045},
    {0x2b, VK_OEM_5, LayoutAltGr, 0x007c},
    {0x2b, VK_OEM_5, LayoutShift | LayoutAltGr, 0},
    {0x35, VK_OEM_2, LayoutAltGr, 0x005c},
    {0x56, VK_OEM_102, LayoutShift, 0x007c},
};

static const struct LayoutKey bashkirKeys[] =
{
    {0x10, 'Q', LayoutCtrl, 0x0011},
    {0x10, 'Q', LayoutCtrl | LayoutShift, 0},
    {0x03, '2', 0, 0x04e9},
    {0x03, '2', LayoutCapsLock, 0x04e8},
    {0x09, '8', LayoutAltGr, 0x20bd},
    {0x27, VK_OEM_1, LayoutShift, 0x0416},
    {0x56, VK_OEM_102, 0, 0},
};

static const struct LayoutKey sakhaKeys[] =
{
    {0x10, 'Q', LayoutCtrl, 0x0011},
    {0x10, 'Q', LayoutCtrl | LayoutShift, 0},
    {0x07, '6', 0, 0x04e9},
    {0x07, '6', LayoutCapsLock, 0x04e8},
    {0x09, '8', LayoutAltGr, 0x20bd},
    {0x56, VK_OEM_102, LayoutShift, 0x2116},
};

static const struct LayoutKey bosnianCyrillicKeys[] =
{
    {0x04, '3', LayoutAltGr, 0x005e},
    {0x06, '5', LayoutAltGr, 0x00b0},
    {0x10, 'Q', LayoutAltGr, 0x005c},
    {0x11, 'W', LayoutAltGr, 0x007c},
    {0x21, 'F', LayoutAltGr, 0x005b},
    {0x22, 'G', LayoutAltGr, 0x005d},
    {0x2f, 'V', LayoutAltGr, 0x0040},
    {0x30, 'B', LayoutAltGr, 0x007b},
    {0x31, 'N', LayoutAltGr, 0x007d},
    {0x32, 'M', LayoutAltGr, 0x00a7},
    {0x10, 'Q', 0, 0x0459},
    {0x10, 'Q', LayoutCapsLock | LayoutAltGr, 0x005c},
    {0x10, 'Q', LayoutShift | LayoutAltGr, 0},
};

static const struct LayoutKey aotearoaKeys[] =
{
    {0x10, 'Q', 0, L'q'},
    {0x10, 'Q', LayoutCapsLock, L'Q'},
    {0x29, VK_OEM_3, LayoutShift, L'~'},
    {0x5a, VK_OEM_WSCTRL, 0, 0},
    {0x62, VK_ZOOM, 0, 0},
};

static const struct LayoutKey nordicPunctuationKeys[] =
{
    {0x33, VK_OEM_COMMA, LayoutCapsLock, L','},
    {0x33, VK_OEM_COMMA, LayoutShift | LayoutCapsLock, L';'},
    {0x33, VK_OEM_COMMA, LayoutRightAlt | LayoutCapsLock, L','},
    {0x33, VK_OEM_COMMA, LayoutRightAlt | LayoutShift | LayoutCapsLock, L';'},
    {0x34, VK_OEM_PERIOD, LayoutCapsLock, L'.'},
    {0x34, VK_OEM_PERIOD, LayoutShift | LayoutCapsLock, L':'},
    {0x34, VK_OEM_PERIOD, LayoutRightAlt | LayoutCapsLock, L'.'},
    {0x34, VK_OEM_PERIOD, LayoutRightAlt | LayoutShift | LayoutCapsLock, L':'},
};

static const struct LayoutKey samiKeys[] =
{
    {0x1e, 'A', LayoutAltGr, 0x00e1},
    {0x1e, 'A', LayoutShift | LayoutAltGr, 0x00c1},
    {0x1e, 'A', LayoutAltGr | LayoutCapsLock, 0x00c1},
    {0x1e, 'A', LayoutCtrl, 0x0001},
    {0x1e, 'A', LayoutShift | LayoutCtrl, 0},
    {0x2e, 'C', LayoutAltGr, 0x010d},
    {0x12, 'E', LayoutRightAlt | LayoutCapsLock, L'E'},
    {0x12, 'E', LayoutRightAlt | LayoutShift | LayoutCapsLock, L'e'},
    {0x12, 'E', LayoutAltGr | LayoutCapsLock, 0x20ac},
    {0x12, 'E', LayoutAltGr | LayoutShift | LayoutCapsLock, 0},
    {0x31, 'N', LayoutAltGr, 0x014b},
    {0x1f, 'S', LayoutAltGr, 0x0161},
    {0x14, 'T', LayoutAltGr, 0x0167},
    {0x2c, 'Z', LayoutAltGr, 0x017e},
};

static const struct LayoutKey swissFrenchKeys[] =
{
    {0x15, 'Z', 0, L'z'},
    {0x15, 'Z', LayoutCapsLock, L'Z'},
    {0x2c, 'Y', 0, L'y'},
    {0x1a, VK_OEM_1, 0, 0x00e8},
    {0x1a, VK_OEM_1, LayoutAltGr, L'['},
    {0x27, VK_OEM_7, LayoutCapsLock, 0x00e9},
    {0x29, VK_OEM_2, 0, 0x00a7},
    {0x2b, VK_OEM_8, LayoutCtrl, 0x001c},
    {0x2b, VK_OEM_8, LayoutAltGr, L'}'},
    {0x02, '1', LayoutAltGr, 0x00a6},
    {0x08, '7', LayoutAltGr, L'|'},
    {0x10, 'Q', LayoutAltGr, 0},
    {0x56, VK_OEM_102, LayoutCtrl, 0x001c},
    {0x56, VK_OEM_102, LayoutAltGr, L'\\'},
    {0x7c, VK_TAB, 0, L'\t'},
};

static void SetLayoutKeyboardState(BYTE *state, UINT modifiers)
{
    if (modifiers & LayoutShift)
        state[VK_SHIFT] = state[VK_LSHIFT] = 0x80;
    if (modifiers & (LayoutCtrl | LayoutAltGr))
        state[VK_CONTROL] = state[VK_LCONTROL] = 0x80;
    if (modifiers & (LayoutAltGr | LayoutRightAlt))
        state[VK_MENU] = state[VK_RMENU] = 0x80;
    if (modifiers & LayoutCapsLock)
        state[VK_CAPITAL] = 1;
}

static void CheckLayoutKey(HKL layout, const WCHAR *name, const struct LayoutKey *key)
{
    const UINT preserveKeyboardState = 4;
    BYTE state[256] = {0};
    WCHAR text[8] = {0};
    UINT vk;
    int length;

    SetLayoutKeyboardState(state, key->modifiers);

    vk = MapVirtualKeyExW(key->scan, MAPVK_VSC_TO_VK_EX, layout);
    ok(vk == key->vk, "%ls scan %#x mapped to %#x, expected %#x\n", name, key->scan, vk, key->vk);
    if (!vk || vk != key->vk)
        return;

    length = ToUnicodeEx(vk, key->scan, state, text, ARRAYSIZE(text), preserveKeyboardState, layout);
    ok(length == (key->character ? 1 : 0), "%ls scan %#x modifiers %#x returned %d\n",
       name, key->scan, key->modifiers, length);
    if (key->character)
        ok(text[0] == key->character, "%ls scan %#x modifiers %#x produced U+%04x, expected U+%04x\n",
           name, key->scan, key->modifiers, text[0], key->character);
}

static void CheckAotearoaComposition(HKL layout)
{
    static const struct
    {
        UINT scan;
        UINT vk;
        WCHAR lower;
        WCHAR upper;
    } vowels[] =
    {
        {0x1e, 'A', 0x0101, 0x0100},
        {0x12, 'E', 0x0113, 0x0112},
        {0x17, 'I', 0x012b, 0x012a},
        {0x18, 'O', 0x014d, 0x014c},
        {0x16, 'U', 0x016b, 0x016a},
        {0x39, VK_SPACE, L'~', L'~'},
    };
    BYTE plain[256] = {0};
    WCHAR text[8] = {0};
    UINT i, shift;
    int count;

    for (i = 0; i < ARRAYSIZE(vowels); ++i)
    {
        for (shift = 0; shift < 2; ++shift)
        {
            BYTE state[256] = {0};
            WCHAR expected = shift ? vowels[i].upper : vowels[i].lower;

            if (shift)
                SetLayoutKeyboardState(state, LayoutShift);
            count = ToUnicodeEx(VK_OEM_3, 0x29, plain, text, ARRAYSIZE(text), 0, layout);
            ok(count == -1 && text[0] == L'`', "Aotearoa grave returned %d, U+%04x\n",
               count, (UINT)text[0]);
            count = ToUnicodeEx(vowels[i].vk, vowels[i].scan, state, text, ARRAYSIZE(text), 0, layout);
            ok(count == 1 && text[0] == expected,
               "Aotearoa character %#x shift %u returned %d, U+%04x, expected U+%04x\n",
               vowels[i].vk, shift, count, (UINT)text[0], (UINT)expected);
        }
    }
    count = ToUnicodeEx(VK_OEM_3, 0x29, plain, text, ARRAYSIZE(text), 0, layout);
    ok(count == -1, "Aotearoa grave returned %d\n", count);
    count = ToUnicodeEx('Q', 0x10, plain, text, ARRAYSIZE(text), 0, layout);
    ok(count == 2 && text[0] == L'`' && text[1] == L'q',
       "Aotearoa grave followed by q returned %d, U+%04x U+%04x\n",
       count, (UINT)text[0], (UINT)text[1]);

    count = ToUnicodeEx(VK_OEM_3, 0x29, plain, text, ARRAYSIZE(text), 4, layout);
    ok(count == -1 && text[0] == 0x0060, "Aotearoa grave preview returned %d, U+%04x\n",
       count, (UINT)text[0]);
    count = ToUnicodeEx('A', 0x1e, plain, text, ARRAYSIZE(text), 0, layout);
    ok(count == 1 && text[0] == L'a', "Aotearoa A after grave preview returned %d, U+%04x\n",
       count, (UINT)text[0]);

    count = ToUnicodeEx(VK_OEM_3, 0x29, plain, text, ARRAYSIZE(text), 0, layout);
    ok(count == -1 && text[0] == 0x0060, "Aotearoa grave returned %d, U+%04x\n",
       count, (UINT)text[0]);
    {
        BYTE ctrl[256] = {0};

        SetLayoutKeyboardState(ctrl, LayoutCtrl);
        count = ToUnicodeEx('A', 0x1e, ctrl, text, ARRAYSIZE(text), 0, layout);
        ok(count == 1 && text[0] == 1, "Aotearoa Ctrl+A returned %d, U+%04x\n", count, (UINT)text[0]);
    }
    count = ToUnicodeEx('A', 0x1e, plain, text, ARRAYSIZE(text), 4, layout);
    ok(count == 1 && text[0] == 0x0101, "Aotearoa A preview after grave returned %d, U+%04x\n",
       count, (UINT)text[0]);
    count = ToUnicodeEx('A', 0x1e, plain, text, ARRAYSIZE(text), 0, layout);
    ok(count == 1 && text[0] == 0x0101, "Aotearoa A after its preview returned %d, U+%04x\n",
       count, (UINT)text[0]);
}

static void CheckSamiComposition(HKL layout, const WCHAR *name, BOOL norwegian)
{
    const struct LayoutKey keys[] =
    {
        {0x27, VK_OEM_3, LayoutAltGr, norwegian ? 0x00f6 : 0x00f8},
        {0x28, VK_OEM_7, LayoutAltGr, norwegian ? 0x00e4 : 0x00e6},
    };
    const struct
    {
        UINT vk, scan, modifiers;
        WCHAR accent, letter;
    } cases[] =
    {
        {VK_OEM_1, 0x1b, 0, 0x00a8, 0x00e4},
        {VK_OEM_4, 0x0d, norwegian ? LayoutAltGr : 0, 0x00b4, 0x00e1},
    };
    BYTE plain[256] = {0};
    WCHAR text[8] = {0};
    UINT i;
    int length;

    for (i = 0; i < ARRAYSIZE(keys); ++i)
        CheckLayoutKey(layout, name, &keys[i]);

    for (i = 0; i < ARRAYSIZE(cases); ++i)
    {
        BYTE state[256] = {0};

        SetLayoutKeyboardState(state, cases[i].modifiers);
        length = ToUnicodeEx(cases[i].vk, cases[i].scan, state, text, ARRAYSIZE(text), 0, layout);
        ok(length == -1 && text[0] == cases[i].accent,
           "%ls dead key %#x returned %d, U+%04x\n", name, cases[i].vk, length, text[0]);
        length = ToUnicodeEx('A', 0x1e, plain, text, ARRAYSIZE(text), 0, layout);
        ok(length == 1 && text[0] == cases[i].letter,
           "%ls dead key %#x followed by A returned %d, U+%04x\n", name, cases[i].vk, length, text[0]);
    }
    ToUnicodeEx(VK_SPACE, 0x39, plain, text, ARRAYSIZE(text), 0, layout);
}

static void CheckLatvianStandardComposition(HKL layout)
{
    static const struct
    {
        UINT modifiers;
        WCHAR mark;
        UINT scan;
        UINT vk;
        int length;
        WCHAR output[2];
    } cases[] =
    {
        {0, L'\'', 0x12, 'E', 1, {0x0113}},
        {LayoutShift, L'"', 0x12, 'E', 1, {0x0112}},
        {LayoutAltGr, 0x00b4, 0x12, 'E', 1, {0x0113}},
        {LayoutShift | LayoutAltGr, 0x00a8, 0x12, 'E', 1, {0x0112}},
        {0, L'\'', 0x10, 'Q', 2, {L'\'', L'q'}},
        {LayoutAltGr, 0x00b4, 0x39, VK_SPACE, 1, {0x00b4}},
    };
    BYTE plainState[256] = {0};
    WCHAR text[8] = {0};
    UINT i;
    int length;

    for (i = 0; i < ARRAYSIZE(cases); ++i)
    {
        BYTE deadState[256] = {0};

        length = ToUnicodeEx(VK_SPACE, 0x39, plainState, text, ARRAYSIZE(text), 0, layout);
        ok(length >= 0, "Could not clear the Latvian dead key state: %d\n", length);

        SetLayoutKeyboardState(deadState, cases[i].modifiers);
        text[0] = text[1] = 0xcccc;
        length = ToUnicodeEx(VK_OEM_7, 0x28, deadState, text, ARRAYSIZE(text), 0, layout);
        ok(length == -1, "Latvian dead key with modifiers %#x returned %d\n", cases[i].modifiers, length);
        if (length < 0)
            ok(text[0] == cases[i].mark, "Latvian dead key with modifiers %#x returned U+%04x, expected U+%04x\n",
               cases[i].modifiers, text[0], cases[i].mark);

        text[0] = text[1] = 0xcccc;
        length = ToUnicodeEx(cases[i].vk, cases[i].scan, plainState, text, ARRAYSIZE(text), 0, layout);
        ok(length == cases[i].length, "Latvian composition case %u returned %d, expected %d\n",
           i, length, cases[i].length);
        if (length == cases[i].length)
            ok(!memcmp(text, cases[i].output, length * sizeof(WCHAR)),
               "Latvian composition case %u returned the wrong characters\n", i);
    }
    ToUnicodeEx(VK_SPACE, 0x39, plainState, text, ARRAYSIZE(text), 0, layout);
}

static void CheckLatvianStandardDecimalKey(HKL layout)
{
    static const struct
    {
        UINT modifiers;
        WCHAR character;
    } cases[] =
    {
        {0, L','},
        {LayoutCtrl, 0},
        {LayoutAltGr, L'.'},
    };
    UINT i;

    for (i = 0; i < ARRAYSIZE(cases); ++i)
    {
        BYTE state[256] = {0};
        WCHAR text[8] = {0};
        int length;

        SetLayoutKeyboardState(state, cases[i].modifiers);
        length = ToUnicodeEx(VK_DECIMAL, 0x53, state, text, ARRAYSIZE(text), 4, layout);
        ok(length == (cases[i].character ? 1 : 0),
           "Latvian decimal key with modifiers %#x returned %d\n", cases[i].modifiers, length);
        if (cases[i].character)
            ok(text[0] == cases[i].character,
               "Latvian decimal key with modifiers %#x returned U+%04x, expected U+%04x\n",
               cases[i].modifiers, text[0], cases[i].character);
    }
}

static void CheckGeorgianQwertyDecimalKey(HKL layout)
{
    BYTE state[256] = {0};
    WCHAR text[8] = {0};
    int length;

    length = ToUnicodeEx(VK_DECIMAL, 0x53, state, text, ARRAYSIZE(text), 4, layout);
    ok(length == 1, "Georgian QWERTY decimal key returned %d\n", length);
    if (length == 1)
        ok(text[0] == L',', "Georgian QWERTY decimal key returned U+%04x, expected comma\n", text[0]);
}

static void CheckPersianStandardLigature(HKL layout)
{
    static const WCHAR expected[] = {0x0631, 0x06cc, 0x0627, 0x0644};
    BYTE state[256] = {0};
    WCHAR text[8] = {0};
    int length;
    UINT i;

    SetLayoutKeyboardState(state, LayoutShift);
    length = ToUnicodeEx('4', 0x05, state, text, ARRAYSIZE(text), 4, layout);
    ok(length == ARRAYSIZE(expected), "Persian Standard Shift+4 returned %d\n", length);
    if (length == ARRAYSIZE(expected))
        for (i = 0; i < ARRAYSIZE(expected); ++i)
            ok(text[i] == expected[i], "Persian ligature unit %u returned U+%04x, expected U+%04x\n",
               i, text[i], expected[i]);
}

static void CheckSakhaLigatures(HKL layout)
{
    static const struct
    {
        UINT scan;
        UINT vk;
        UINT modifiers;
        WCHAR text[2];
    } cases[] =
    {
        {0x03, '2', 0, {0x043d, 0x044c}},
        {0x03, '2', LayoutShift, {0x041d, 0x044c}},
        {0x03, '2', LayoutCapsLock, {0x041d, 0x044c}},
        {0x03, '2', LayoutShift | LayoutCapsLock, {0x043d, 0x044c}},
        {0x04, '3', 0, {0x0434, 0x044c}},
        {0x04, '3', LayoutShift, {0x0414, 0x044c}},
    };
    UINT i;

    for (i = 0; i < ARRAYSIZE(cases); ++i)
    {
        BYTE state[256] = {0};
        WCHAR buffer[8] = {0};
        UINT vk;
        int length;

        vk = MapVirtualKeyExW(cases[i].scan, MAPVK_VSC_TO_VK_EX, layout);
        ok(vk == cases[i].vk, "Sakha scan %#x mapped to %#x, expected %#x\n", cases[i].scan, vk, cases[i].vk);
        if (vk != cases[i].vk)
            continue;

        SetLayoutKeyboardState(state, cases[i].modifiers);
        length = ToUnicodeEx(vk, cases[i].scan, state, buffer, ARRAYSIZE(buffer), 4, layout);
        ok(length == ARRAYSIZE(cases[i].text), "Sakha scan %#x with modifiers %#x returned %d\n",
           cases[i].scan, cases[i].modifiers, length);
        if (length == ARRAYSIZE(cases[i].text))
            ok(!memcmp(buffer, cases[i].text, sizeof(cases[i].text)),
               "Sakha scan %#x with modifiers %#x returned U+%04x U+%04x\n",
               cases[i].scan, cases[i].modifiers, buffer[0], buffer[1]);
    }
}

static const struct LayoutKey cherokeeNationKeys[] =
{
    {0x1e, 'A', 0, 0x13a0},
    {0x1e, 'A', LayoutShift, 0x13cc},
    {0x1e, 'A', LayoutCapsLock, 0x13a0},
    {0x1e, 'A', LayoutAltGr, L'a'},
    {0x1e, 'A', LayoutAltGr | LayoutCapsLock, L'A'},
    {0x1e, 'A', LayoutCtrl | LayoutShift, 0},
    {0x28, VK_OEM_3, 0, 0x0027},
    {0x29, VK_OEM_7, 0, 0x0060},
};

static void CheckCherokeeNationLigatures(HKL layout)
{
    static const struct
    {
        UINT scan, vk, count;
        WCHAR expected[3];
    } cases[] =
    {
        {0x02, '1', 3, {0x13e3, 0x13b3, 0x13a9}},
        {0x03, '2', 3, {0x13a3, 0x13cf, 0x13f2}},
        {0x04, '3', 2, {0x13e9, 0x13d9}},
    };
    BYTE state[256] = {0};
    UINT i;

    for (i = 0; i < ARRAYSIZE(cases); ++i)
    {
        WCHAR text[8] = {0};
        int count = ToUnicodeEx(cases[i].vk, cases[i].scan, state, text, ARRAYSIZE(text), 4, layout);
        UINT unit;

        ok(count == cases[i].count, "Cherokee Nation scan %#x returned %d UTF-16 units\n",
           cases[i].scan, count);
        if (count == cases[i].count)
            for (unit = 0; unit < cases[i].count; ++unit)
                ok(text[unit] == cases[i].expected[unit],
                   "Cherokee Nation scan %#x unit %u returned U+%04x, expected U+%04x\n",
                   cases[i].scan, unit, (UINT)text[unit], (UINT)cases[i].expected[unit]);
    }
}

static void CheckSwissFrenchComposition(HKL layout, const WCHAR *name)
{
    static const struct
    {
        UINT scan, vk, modifiers, followingScan, followingVk;
        WCHAR accent, result;
    } cases[] =
    {
        {0x0d, VK_OEM_6, 0, 0x1e, 'A', L'^', 0x00e2},
        {0x0d, VK_OEM_6, LayoutShift, 0x12, 'E', L'`', 0x00e8},
        {0x0d, VK_OEM_6, LayoutAltGr, 0x31, 'N', L'~', 0x00f1},
        {0x1b, VK_OEM_3, 0, 0x39, VK_SPACE, 0x00a8, L'"'},
    };
    BYTE plain[256] = {0};
    WCHAR text[8] = {0};
    UINT i;
    int length;

    for (i = 0; i < ARRAYSIZE(cases); ++i)
    {
        BYTE state[256] = {0};

        SetLayoutKeyboardState(state, cases[i].modifiers);
        length = ToUnicodeEx(cases[i].vk, cases[i].scan, state, text, ARRAYSIZE(text), 0, layout);
        ok(length == -1 && text[0] == cases[i].accent,
           "%ls dead key %#x returned %d, U+%04x\n", name, cases[i].vk, length, text[0]);
        length = ToUnicodeEx(cases[i].followingVk, cases[i].followingScan,
                             plain, text, ARRAYSIZE(text), 0, layout);
        ok(length == 1 && text[0] == cases[i].result,
           "%ls dead key followed by %#x returned %d, U+%04x\n",
           name, cases[i].followingVk, length, text[0]);
    }
    ToUnicodeEx(VK_SPACE, 0x39, plain, text, ARRAYSIZE(text), 0, layout);
}

static const struct LayoutKey cherokeePhoneticKeys[] =
{
    {0x1e, 'A', 0, 0x13a0},
    {0x1e, 'A', LayoutShift, 0x13a0},
    {0x1e, 'A', LayoutCapsLock, L'a'},
    {0x1e, 'A', LayoutShift | LayoutCapsLock, L'A'},
    {0x20, 'D', LayoutCapsLock, L'd'},
    {0x30, 'B', 0, 0},
    {0x30, 'B', LayoutCapsLock, L'b'},
    {0x1e, 'A', LayoutAltGr, 0},
    {0x28, VK_OEM_7, 0, 0x0027},
    {0x29, VK_OEM_3, 0, 0x0060},
};

static void CheckCherokeePhoneticComposition(HKL layout)
{
    static const struct
    {
        UINT scan, vk, modifiers, flags;
        int count;
        WCHAR character;
    } cases[] =
    {
        {0x20, 'D', 0, 0, -1, L'd'},
        {0x26, 'L', 0, 0, -1, 0},
        {0x1e, 'A', 0, 4, 1, 0x13dc},
        {0x1e, 'A', 0, 0, 1, 0x13dc},
        {0x14, 'T', 0, 0, -1, L't'},
        {0x26, 'L', 0, 0, -1, 0},
        {0x1e, 'A', 0, 0, 1, 0x13dd},
        {0x14, 'T', 0, 0, -1, L't'},
        {0x17, 'I', LayoutCapsLock, 0, -1, 0},
        {0x1e, 'A', 0, 0, 1, 0x13d4},
        {0x10, 'Q', 0, 0, -1, L'q'},
        {0x16, 'U', 0, 0, -1, 0},
        {0x1e, 'A', 0, 0, 1, 0x13c6},
        {0x20, 'D', 0, 0, -1, L'd'},
        {0x1e, 'A', LayoutCtrl, 0, 1, 1},
        {0x30, 'B', 0, 0, 0, 0},
        {0x1e, 'A', 0, 0, 1, 0x13d3},
    };
    BYTE plain[256] = {0};
    WCHAR text[8] = {0};
    UINT i;

    ToUnicodeEx(VK_SPACE, 0x39, plain, text, ARRAYSIZE(text), 0, layout);
    for (i = 0; i < ARRAYSIZE(cases); ++i)
    {
        BYTE state[256] = {0};
        int count;

        SetLayoutKeyboardState(state, cases[i].modifiers);
        text[0] = 0xffff;
        count = ToUnicodeEx(cases[i].vk, cases[i].scan, state, text, ARRAYSIZE(text), cases[i].flags, layout);
        ok(count == cases[i].count && (!count || text[0] == cases[i].character),
           "Cherokee Phonetic step %u returned %d, U+%04x, expected %d, U+%04x\n",
           i, count, (UINT)text[0], cases[i].count, (UINT)cases[i].character);
    }
    ToUnicodeEx(VK_SPACE, 0x39, plain, text, ARRAYSIZE(text), 0, layout);
}

static const struct LayoutKey inuktitutLatinKeys[] =
{
    {0x1e, 'A', 0, L'a'},
    {0x1e, 'A', LayoutCapsLock, 0x1591},
    {0x1e, 'A', LayoutAltGr, 0x1592},
    {0x1e, 'A', LayoutCtrl | LayoutShift, 0},
    {0x02, '1', LayoutShift, L'1'},
    {0x56, VK_OEM_5, LayoutCapsLock, L'/'},
    {0x29, VK_OEM_8, LayoutShift, L'~'},
};

static const struct LayoutKey inuktitutNaqittautKeys[] =
{
    {0x1e, 'A', LayoutCapsLock, 0x1591},
    {0x1e, 'A', LayoutAltGr, 0x1592},
    {0x02, '1', LayoutShift, L'!'},
    {0x29, VK_OEM_8, LayoutShift, L'~'},
    {0x56, VK_OEM_5, LayoutCapsLock, L'/'},
};

static const struct LayoutKey inuktitutNattilikKeys[] =
{
    {0x1e, 'A', 0, 0x1591},
    {0x1e, 'A', LayoutShift, 0x148d},
    {0x1e, 'A', LayoutCapsLock, L'a'},
    {0x1e, 'A', LayoutCtrl | LayoutShift, 1},
    {0x56, VK_OEM_102, 0, L'/'},
    {0x56, VK_OEM_102, LayoutCapsLock, 0x005c},
};

static const struct LayoutKey hawaiianKeys[] =
{
    {0x1e, 'A', 0, L'a'},
    {0x1e, 'A', LayoutAltGr, 0x0101},
    {0x1e, 'A', LayoutAltGr | LayoutCapsLock, 0x0100},
    {0x12, 'E', LayoutShift | LayoutAltGr, 0x0112},
    {0x1e, 'A', LayoutCtrl | LayoutShift, 0},
};

static void CheckInuktitutComposition(HKL layout, BOOL nattilik)
{
    BYTE plain[256] = {0}, state[256] = {0};
    WCHAR text[8] = {0};
    int count;

    count = ToUnicodeEx(VK_OEM_6, 0x1b, plain, text, ARRAYSIZE(text), 0, layout);
    ok(count == -1 && text[0] == L']', "Inuktitut dead bracket returned %d, U+%04x\n",
       count, (UINT)text[0]);

    if (!nattilik)
        SetLayoutKeyboardState(state, LayoutCapsLock);
    count = ToUnicodeEx('W', 0x11, state, text, ARRAYSIZE(text), 0, layout);
    ok(count == 1 && text[0] == 0x1404, "Inuktitut dead bracket followed by W returned %d, U+%04x\n",
       count, (UINT)text[0]);

    if (nattilik)
    {
        ZeroMemory(state, sizeof(state));
        SetLayoutKeyboardState(state, LayoutShift | LayoutAltGr);
        count = ToUnicodeEx('3', 0x04, state, text, ARRAYSIZE(text), 4, layout);
        ok(count == 2 && text[0] == 0xd806 && text[1] == 0xdeb5,
           "Nattilik Shift+AltGr+3 returned %d, U+%04x U+%04x\n",
           count, (UINT)text[0], (UINT)text[1]);
    }
}

START_TEST(RegionalKeyboardLayouts)
{
    static const struct
    {
        const WCHAR *name;
        const struct LayoutKey *keys;
        UINT count;
    } cases[] =
    {
        {L"00000409", usControlKeys, ARRAYSIZE(usControlKeys)},
        {L"00000416", abntKeys, ARRAYSIZE(abntKeys)},
        {L"00010416", abntKeys, ARRAYSIZE(abntKeys)},
        {L"00000422", ukrainianKeys, ARRAYSIZE(ukrainianKeys)},
        {L"00020422", enhancedUkrainianKeys, ARRAYSIZE(enhancedUkrainianKeys)},
        {L"00020426", latvianStandardKeys, ARRAYSIZE(latvianStandardKeys)},
        {L"0001042F", macedonianStandardKeys, ARRAYSIZE(macedonianStandardKeys)},
        {L"00010437", georgianQwertyKeys, ARRAYSIZE(georgianQwertyKeys)},
        {L"0002042B", armenianPhoneticKeys, ARRAYSIZE(armenianPhoneticKeys)},
        {L"0003042B", armenianTypewriterKeys, ARRAYSIZE(armenianTypewriterKeys)},
        {L"00050429", persianStandardKeys, ARRAYSIZE(persianStandardKeys)},
        {L"00010444", tatarStandardKeys, ARRAYSIZE(tatarStandardKeys)},
        {L"00000440", kyrgyzCyrillicKeys, ARRAYSIZE(kyrgyzCyrillicKeys)},
        {L"00000450", mongolianCyrillicKeys, ARRAYSIZE(mongolianCyrillicKeys)},
        {L"00000428", tajikKeys, ARRAYSIZE(tajikKeys)},
        {L"00000442", turkmenKeys, ARRAYSIZE(turkmenKeys)},
        {L"0000046D", bashkirKeys, ARRAYSIZE(bashkirKeys)},
        {L"00000485", sakhaKeys, ARRAYSIZE(sakhaKeys)},
        {L"0000201A", bosnianCyrillicKeys, ARRAYSIZE(bosnianCyrillicKeys)},
        {L"00001409", aotearoaKeys, ARRAYSIZE(aotearoaKeys)},
        {L"00000414", nordicPunctuationKeys, ARRAYSIZE(nordicPunctuationKeys)},
        {L"0000041D", nordicPunctuationKeys, ARRAYSIZE(nordicPunctuationKeys)},
        {L"0000043B", samiKeys, ARRAYSIZE(samiKeys)},
        {L"0000083B", samiKeys, ARRAYSIZE(samiKeys)},
        {L"0001083B", samiKeys, ARRAYSIZE(samiKeys)},
        {L"0000100C", swissFrenchKeys, ARRAYSIZE(swissFrenchKeys)},
        {L"0000046E", swissFrenchKeys, ARRAYSIZE(swissFrenchKeys)},
        {L"0000045C", cherokeeNationKeys, ARRAYSIZE(cherokeeNationKeys)},
        {L"0001045C", cherokeePhoneticKeys, ARRAYSIZE(cherokeePhoneticKeys)},
        {L"0000085D", inuktitutLatinKeys, ARRAYSIZE(inuktitutLatinKeys)},
        {L"0001045D", inuktitutNaqittautKeys, ARRAYSIZE(inuktitutNaqittautKeys)},
        {L"0002045D", inuktitutNattilikKeys, ARRAYSIZE(inuktitutNattilikKeys)},
        {L"00000475", hawaiianKeys, ARRAYSIZE(hawaiianKeys)},
    };
    HKL saved, *loaded;
    HWND window;
    int count;
    UINT i;

    window = CreateTestWindow(L"Regional keyboard layouts", 100);
    if (window && MakeForeground(window))
        SetFocus(window);
    if (!window || GetForegroundWindow() != window || GetFocus() != window)
    {
        skip("The layout test window could not take keyboard focus\n");
        if (window)
            DestroyWindow(window);
        return;
    }

    saved = GetKeyboardLayout(0);
    count = GetKeyboardLayoutList(0, NULL);
    loaded = count > 0 ? HeapAlloc(GetProcessHeap(), 0, count * sizeof(*loaded)) : NULL;
    if (!loaded || GetKeyboardLayoutList(count, loaded) != count)
    {
        skip("Could not save the loaded keyboard layouts\n");
        if (loaded)
            HeapFree(GetProcessHeap(), 0, loaded);
        DestroyWindow(window);
        return;
    }

    for (i = 0; i < ARRAYSIZE(cases); ++i)
    {
        WCHAR name[KL_NAMELENGTH] = {0};
        HKL layout, previous;
        BOOL nameMatches;
        int j;
        UINT k;

        if (GetForegroundWindow() != window || GetFocus() != window)
        {
            skip("The layout test window lost keyboard focus\n");
            break;
        }

        layout = LoadKeyboardLayoutW(cases[i].name, 0);
        ok(layout != NULL, "LoadKeyboardLayoutW(%ls) failed with error %lu\n", cases[i].name, GetLastError());
        if (!layout)
            continue;

        previous = ActivateKeyboardLayout(layout, 0);
        ok(previous != NULL, "ActivateKeyboardLayout(%ls) failed with error %lu\n", cases[i].name, GetLastError());
        nameMatches = previous && GetKeyboardLayoutNameW(name) && !lstrcmpiW(name, cases[i].name);
        ok(nameMatches, "Requested layout %ls, active layout %ls\n", cases[i].name, name);
        if (nameMatches)
        {
            if (cases[i].keys != nordicPunctuationKeys)
                for (k = 0; k < ARRAYSIZE(sharedScanKeys); ++k)
                    CheckLayoutKey(layout, name, &sharedScanKeys[k]);
            for (k = 0; k < cases[i].count; ++k)
                CheckLayoutKey(layout, name, &cases[i].keys[k]);
            if (!lstrcmpiW(name, L"00020426"))
            {
                CheckLatvianStandardComposition(layout);
                CheckLatvianStandardDecimalKey(layout);
            }
            else if (!lstrcmpiW(name, L"00010437"))
                CheckGeorgianQwertyDecimalKey(layout);
            else if (!lstrcmpiW(name, L"00001409"))
                CheckAotearoaComposition(layout);
            else if (!lstrcmpiW(name, L"00050429"))
                CheckPersianStandardLigature(layout);
            else if (!lstrcmpiW(name, L"00000485"))
                CheckSakhaLigatures(layout);
            else if (cases[i].keys == samiKeys)
                CheckSamiComposition(layout, name, !lstrcmpiW(name, L"0000043B"));
            else if (cases[i].keys == swissFrenchKeys)
                CheckSwissFrenchComposition(layout, name);
            else if (cases[i].keys == cherokeeNationKeys)
                CheckCherokeeNationLigatures(layout);
            else if (cases[i].keys == cherokeePhoneticKeys)
                CheckCherokeePhoneticComposition(layout);
            else if (cases[i].keys == inuktitutNaqittautKeys || cases[i].keys == inuktitutNattilikKeys)
                CheckInuktitutComposition(layout, cases[i].keys == inuktitutNattilikKeys);
        }

        if (GetKeyboardLayout(0) != saved)
        {
            BOOL restored = ActivateKeyboardLayout(saved, 0) != NULL;
            ok(restored, "Could not restore the original keyboard layout\n");
            if (!restored)
                break;
        }

        for (j = 0; j < count && loaded[j] != layout; ++j)
            ;
        if (nameMatches && j == count)
            ok(UnloadKeyboardLayout(layout), "Could not unload %ls\n", name);
    }

    HeapFree(GetProcessHeap(), 0, loaded);
    DestroyWindow(window);
}
