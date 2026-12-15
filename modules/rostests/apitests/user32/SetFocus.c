/*
 * PROJECT:     ReactOS API tests
 * LICENSE:     LGPL-2.1+ (https://spdx.org/licenses/LGPL-2.1+)
 * PURPOSE:     Test for SetFocus/GetFocus/GetGUIThreadInfo
 * COPYRIGHT:   Copyright 2021 Katayama Hirofumi MZ <katayama.hirofumi.mz@gmail.com>
 */

#include "precomp.h"
#include <dlgs.h> // psh1, ...
#include <process.h>

#define INTERVAL 80

static DWORD s_dwMainThreadID;
static HANDLE s_hTabHandled;

static LRESULT CALLBACK GetMsgProc(int nCode, WPARAM wParam, LPARAM lParam)
{
    const MSG *pMsg = (const MSG *)lParam;

    if (nCode == HC_ACTION && (wParam & PM_REMOVE) && pMsg->wParam == VK_TAB &&
        (pMsg->message == WM_KEYUP || pMsg->message == WM_SYSKEYUP))
    {
        SetEvent(s_hTabHandled);
    }
    return CallNextHookEx(NULL, nCode, wParam, lParam);
}

static void PressTab(HWND hwnd)
{
    BOOL bForeground = (GetForegroundWindow() == hwnd);

    ok(bForeground, "The dialog is not the foreground window\n");
    if (!bForeground)
        return;
    keybd_event(VK_TAB, 0, 0, 0);
    keybd_event(VK_TAB, 0, KEYEVENTF_KEYUP, 0);
    WaitForSingleObject(s_hTabHandled, INFINITE);
}

static HWND GetMainThreadFocus(void)
{
    GUITHREADINFO gui = { sizeof(gui) };
    GetGUIThreadInfo(s_dwMainThreadID, &gui);
    return gui.hwndFocus;
}

static unsigned __stdcall thread_proc_0(void *arg)
{
    HWND hwnd = arg;

    ok_int(GetFocus() == NULL, TRUE);
    ok_int(GetMainThreadFocus() == GetDlgItem(hwnd, IDOK), TRUE);
    SendMessageA(hwnd, WM_NEXTDLGCTL, FALSE, FALSE);

    ok_int(GetFocus() == NULL, TRUE);
    ok_int(GetMainThreadFocus() == GetDlgItem(hwnd, IDCANCEL), TRUE);
    SendMessageA(hwnd, WM_NEXTDLGCTL, FALSE, FALSE);

    ok_int(GetFocus() == NULL, TRUE);
    ok_int(GetMainThreadFocus() == GetDlgItem(hwnd, psh1), TRUE);
    SendMessageA(hwnd, WM_NEXTDLGCTL, FALSE, FALSE);

    ok_int(GetFocus() == NULL, TRUE);
    ok_int(GetMainThreadFocus() == GetDlgItem(hwnd, IDOK), TRUE);
    SendMessageA(hwnd, WM_NEXTDLGCTL, TRUE, FALSE);

    ok_int(GetFocus() == NULL, TRUE);
    ok_int(GetMainThreadFocus() == GetDlgItem(hwnd, psh1), TRUE);
    PressTab(hwnd);

    ok_int(GetFocus() == NULL, TRUE);
    ok_int(GetMainThreadFocus() == GetDlgItem(hwnd, IDOK), TRUE);
    PressTab(hwnd);

    ok_int(GetFocus() == NULL, TRUE);
    ok_int(GetMainThreadFocus() == GetDlgItem(hwnd, IDCANCEL), TRUE);
    PressTab(hwnd);

    ok_int(GetFocus() == NULL, TRUE);
    ok_int(GetMainThreadFocus() == GetDlgItem(hwnd, psh1), TRUE);
    PressTab(hwnd);

    ok_int(GetFocus() == NULL, TRUE);
    ok_int(GetMainThreadFocus() == GetDlgItem(hwnd, IDOK), TRUE);

    PostMessageA(hwnd, WM_COMMAND, psh3, 0);
    return 0;
}

static unsigned __stdcall thread_proc_1(void *arg)
{
    HWND hwnd = arg;

    ok_int(GetFocus() == NULL, TRUE);
    ok_int(GetMainThreadFocus() == NULL, TRUE);
    PressTab(hwnd);

    ok_int(GetFocus() == NULL, TRUE);
    ok_int(GetMainThreadFocus() == NULL, TRUE);
    PressTab(hwnd);

    ok_int(GetFocus() == NULL, TRUE);
    ok_int(GetMainThreadFocus() == NULL, TRUE);

    PostMessageA(hwnd, WM_COMMAND, psh3, 0);
    return 0;
}

static unsigned __stdcall thread_proc_2(void *arg)
{
    HWND hwnd = arg;

    ok_int(GetFocus() == NULL, TRUE);
    ok_int(GetMainThreadFocus() == GetDlgItem(hwnd, IDCANCEL), TRUE);
    PressTab(hwnd);

    ok_int(GetFocus() == NULL, TRUE);
    ok_int(GetMainThreadFocus() == GetDlgItem(hwnd, psh1), TRUE);
    PressTab(hwnd);

    ok_int(GetFocus() == NULL, TRUE);
    ok_int(GetMainThreadFocus() == GetDlgItem(hwnd, IDOK), TRUE);
    PressTab(hwnd);

    PostMessageA(hwnd, WM_COMMAND, psh4, 0);
    return 0;
}

static INT_PTR CALLBACK
DialogProc_0(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    HANDLE hThread;
    switch (uMsg)
    {
        case WM_INITDIALOG:
            ok_int(GetFocus() == NULL, TRUE);
            SetFocus(GetDlgItem(hwnd, IDOK));
            ok_int(GetFocus() == GetDlgItem(hwnd, IDOK), TRUE);
            SendMessageA(hwnd, WM_NEXTDLGCTL, FALSE, FALSE);

            ok_int(GetFocus() == GetDlgItem(hwnd, IDCANCEL), TRUE);
            SendMessageA(hwnd, WM_NEXTDLGCTL, TRUE, FALSE);

            ok_int(GetFocus() == GetDlgItem(hwnd, IDOK), TRUE);
            SendMessageA(hwnd, WM_NEXTDLGCTL, FALSE, FALSE);

            ok_int(GetFocus() == GetDlgItem(hwnd, IDCANCEL), TRUE);
            SendMessageA(hwnd, WM_NEXTDLGCTL, FALSE, FALSE);

            ok_int(GetFocus() == GetDlgItem(hwnd, psh1), TRUE);
            SendMessageA(hwnd, WM_NEXTDLGCTL, FALSE, FALSE);

            ok_int(GetFocus() == GetDlgItem(hwnd, IDOK), TRUE);
            SetFocus(GetDlgItem(hwnd, IDCANCEL));
            PostMessageA(hwnd, WM_COMMAND, psh2, 0);
            return TRUE;

        case WM_COMMAND:
            switch (LOWORD(wParam))
            {
                case psh2:
                    ok_int(GetFocus() == GetDlgItem(hwnd, IDOK), TRUE);
                    hThread = (HANDLE)_beginthreadex(NULL, 0, thread_proc_0, hwnd, 0, NULL);
                    CloseHandle(hThread);
                    break;

                case psh3:
                    ok_int(GetFocus() == GetDlgItem(hwnd, IDOK), TRUE);
                    EndDialog(hwnd, IDCLOSE);
                    break;
            }
            break;
    }
    return 0;
}

static INT_PTR CALLBACK
DialogProc_1(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    HANDLE hThread;
    switch (uMsg)
    {
        case WM_INITDIALOG:
            SetFocus(GetDlgItem(hwnd, IDCANCEL));
            PostMessageA(hwnd, WM_COMMAND, psh2, 0);
            return FALSE;

        case WM_COMMAND:
            switch (LOWORD(wParam))
            {
                case psh2:
                    ok_int(GetFocus() == GetDlgItem(hwnd, IDCANCEL), TRUE);
                    EnableWindow(GetDlgItem(hwnd, IDCANCEL), FALSE);
                    ok_int(GetFocus() == NULL, TRUE);

                    hThread = (HANDLE)_beginthreadex(NULL, 0, thread_proc_1, hwnd, 0, NULL);
                    CloseHandle(hThread);
                    break;

                case psh3:
                    ok_int(GetFocus() == NULL, TRUE);
                    EnableWindow(GetDlgItem(hwnd, IDCANCEL), TRUE);

                    ok_int(GetFocus() == NULL, TRUE);
                    SetFocus(GetDlgItem(hwnd, IDCANCEL));
                    ok_int(GetFocus() == GetDlgItem(hwnd, IDCANCEL), TRUE);

                    hThread = (HANDLE)_beginthreadex(NULL, 0, thread_proc_2, hwnd, 0, NULL);
                    CloseHandle(hThread);
                    break;

                case psh4:
                    ok_int(GetFocus() == GetDlgItem(hwnd, IDCANCEL), TRUE);
                    ShowWindow(GetDlgItem(hwnd, IDCANCEL), SW_HIDE);

                    ok_int(GetFocus() == GetDlgItem(hwnd, IDOK), TRUE);
                    ShowWindow(GetDlgItem(hwnd, IDCANCEL), SW_SHOW);

                    ok_int(GetFocus() == GetDlgItem(hwnd, IDOK), TRUE);
                    EndDialog(hwnd, IDCLOSE);
                    break;
            }
            break;
    }
    return 0;
}

START_TEST(SetFocus)
{
    HHOOK hHook;

    s_dwMainThreadID = GetCurrentThreadId();
    s_hTabHandled = CreateEventA(NULL, FALSE, FALSE, NULL);
    hHook = SetWindowsHookExA(WH_GETMESSAGE, GetMsgProc, NULL, s_dwMainThreadID);
    ok(s_hTabHandled != NULL && hHook != NULL, "The Tab key could not be watched\n");
    if (!s_hTabHandled || !hHook)
        return;
    Sleep(INTERVAL);
    ok_int((INT)DialogBoxA(GetModuleHandleA(NULL), "SETFOCUS", NULL, DialogProc_0), IDCLOSE);
    ok_int((INT)DialogBoxA(GetModuleHandleA(NULL), "SETFOCUS", NULL, DialogProc_1), IDCLOSE);
    UnhookWindowsHookEx(hHook);
    CloseHandle(s_hTabHandled);
}
