/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the progress dialog never makes the reporting thread wait for its window
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <shlobj.h>
#include <shobjidl.h>

/* Only breaks a deadlock: the result is which event came first, never how long it took */
#define HANG_GUARD 15000

static HWND g_Dialog;
static HANDLE g_Entered, g_Updated, g_Left;
static LONG g_Armed;
static DWORD g_WaitResult = WAIT_FAILED;

static LRESULT CALLBACK CallWndProc(int Code, WPARAM wParam, LPARAM lParam)
{
    const CWPSTRUCT *Message = (const CWPSTRUCT *)lParam;

    if (Code == HC_ACTION && Message->message == WM_SETTEXT &&
        (Message->hwnd == g_Dialog || IsChild(g_Dialog, Message->hwnd)) &&
        InterlockedCompareExchange(&g_Armed, 0, 1) == 1)
    {
        SetEvent(g_Entered);
        g_WaitResult = WaitForSingleObject(g_Updated, HANG_GUARD);
        SetEvent(g_Left);
    }
    return CallNextHookEx(NULL, Code, wParam, lParam);
}

static void CheckProgressDuringRefresh(IProgressDialog *Dialog, HWND DialogWindow)
{
    DWORD Thread = GetWindowThreadProcessId(DialogWindow, NULL), Entered;
    HHOOK Hook;
    HRESULT Hr;

    ok(Thread != GetCurrentThreadId(), "The dialog runs on the calling thread\n");
    g_Dialog = DialogWindow;
    Hook = SetWindowsHookExW(WH_CALLWNDPROC, CallWndProc, NULL, Thread);
    ok(Hook != NULL, "SetWindowsHookEx failed with %lu\n", GetLastError());
    if (!Hook)
        return;

    /* The dialog thread stops inside its next text update until the operation has reported progress */
    InterlockedExchange(&g_Armed, 1);
    IProgressDialog_SetProgress64(Dialog, 2, 100);
    Entered = WaitForSingleObject(g_Entered, HANG_GUARD);
    ok(Entered == WAIT_OBJECT_0, "The dialog did not update its text, wait %#lx\n", Entered);
    if (Entered == WAIT_OBJECT_0)
    {
        Hr = IProgressDialog_SetProgress64(Dialog, 50, 100);
        ok(Hr == S_OK, "SetProgress64 returned %#lx\n", Hr);
        SetEvent(g_Updated);
        ok(WaitForSingleObject(g_Left, HANG_GUARD) == WAIT_OBJECT_0, "The dialog thread did not leave its text update\n");
    }
    InterlockedExchange(&g_Armed, 0);
    UnhookWindowsHookEx(Hook);
    if (Entered == WAIT_OBJECT_0)
        ok(g_WaitResult == WAIT_OBJECT_0,
           "Reporting progress waited for the dialog window, the dialog thread saw %#lx\n", g_WaitResult);
}

static void CheckRunningDialog(IProgressDialog *Dialog)
{
    IOleWindow *Window = NULL;
    HWND DialogWindow = NULL;
    HRESULT Hr;

    IProgressDialog_SetProgress64(Dialog, 1, 100);

    Hr = IProgressDialog_QueryInterface(Dialog, &IID_IOleWindow, (void **)&Window);
    ok(Hr == S_OK, "QueryInterface(IOleWindow) returned %#lx\n", Hr);
    if (FAILED(Hr))
        return;
    Hr = IOleWindow_GetWindow(Window, &DialogWindow);
    ok(Hr == S_OK && IsWindow(DialogWindow), "GetWindow returned %#lx, window %p\n", Hr, DialogWindow);
    if (SUCCEEDED(Hr) && IsWindow(DialogWindow))
        CheckProgressDuringRefresh(Dialog, DialogWindow);
    IOleWindow_Release(Window);
}

static DWORD WINAPI StartOwnedDialog(void *Parameter)
{
    IOperationsProgressDialog *Dialog = NULL;
    HWND Owner;
    HRESULT Hr;

    Hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    if (FAILED(Hr))
        return Hr;

    Owner = CreateWindowExW(WS_EX_TOOLWINDOW, L"STATIC", L"Progress owner", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                            0, 0, 240, 100, NULL, NULL, GetModuleHandleW(NULL), NULL);
    if (!Owner)
        Hr = E_FAIL;
    else
    {
        Hr = CoCreateInstance(&CLSID_ProgressDialog, NULL, CLSCTX_INPROC_SERVER,
                              &IID_IOperationsProgressDialog, (void **)&Dialog);
        if (SUCCEEDED(Hr))
        {
            Hr = IOperationsProgressDialog_StartProgressDialog(Dialog, Owner, OPPROGDLG_ENABLEPAUSE);
            if (SUCCEEDED(Hr))
                Hr = IOperationsProgressDialog_StopProgressDialog(Dialog);
            IOperationsProgressDialog_Release(Dialog);
        }
        DestroyWindow(Owner);
    }
    CoUninitialize();
    return Hr;
}

static void CheckOwnedDialog(void)
{
    HANDLE Thread;
    DWORD Wait, Result;

    Thread = CreateThread(NULL, 0, StartOwnedDialog, NULL, 0, NULL);
    ok(Thread != NULL, "CreateThread failed with %lu\n", GetLastError());
    if (!Thread)
        return;

    Wait = WaitForSingleObject(Thread, HANG_GUARD);
    ok(Wait == WAIT_OBJECT_0, "Owned progress dialog did not finish, wait %#lx\n", Wait);
    if (Wait == WAIT_OBJECT_0)
    {
        if (GetExitCodeThread(Thread, &Result))
            ok(Result == S_OK, "Owned progress dialog returned %#lx\n", Result);
        else
            ok(0, "GetExitCodeThread failed with %lu\n", GetLastError());
    }
    CloseHandle(Thread);
}

START_TEST(ProgressDialog)
{
    IProgressDialog *Dialog = NULL;
    HRESULT Hr;

    Hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(SUCCEEDED(Hr), "CoInitializeEx returned %#lx\n", Hr);
    g_Entered = CreateEventW(NULL, TRUE, FALSE, NULL);
    g_Updated = CreateEventW(NULL, TRUE, FALSE, NULL);
    g_Left = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(g_Entered && g_Updated && g_Left, "Cannot create the events\n");
    Hr = CoCreateInstance(&CLSID_ProgressDialog, NULL, CLSCTX_INPROC_SERVER,
                          &IID_IProgressDialog, (void **)&Dialog);
    ok(Hr == S_OK, "Creating the progress dialog returned %#lx\n", Hr);
    if (SUCCEEDED(Hr) && g_Entered && g_Updated && g_Left)
    {
        Hr = IProgressDialog_StartProgressDialog(Dialog, NULL, NULL, PROGDLG_NORMAL, NULL);
        ok(Hr == S_OK, "StartProgressDialog returned %#lx\n", Hr);
        if (SUCCEEDED(Hr))
        {
            CheckRunningDialog(Dialog);
            Hr = IProgressDialog_StopProgressDialog(Dialog);
            ok(Hr == S_OK, "StopProgressDialog returned %#lx\n", Hr);
        }
    }
    if (Dialog)
        IProgressDialog_Release(Dialog);
    if (g_Entered)
        CloseHandle(g_Entered);
    if (g_Updated)
        CloseHandle(g_Updated);
    if (g_Left)
        CloseHandle(g_Left);
    CoUninitialize();
    CheckOwnedDialog();
}
