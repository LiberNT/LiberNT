/*
 * PROJECT:     LiberNT mpr.dll API Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     WNetConnectionDialog1W and WNetDisconnectDialog1W open and cancel cleanly
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

/*
 * Runs unchanged on Windows 11 and on LiberNT. Lane needed for each check:
 *   M1e - the Map Network Drive and Disconnect Network Drive dialogs. Each
 *   dialog is opened on its own thread; the test waits for its window, posts
 *   WM_CLOSE (the same path as the Cancel button) and checks that the call
 *   returns (DWORD)-1, the documented result for a cancelled dialog, with
 *   the window gone. No input is needed, so the test also runs unattended.
 */

#include <apitest.h>
#include <uncshare.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winnetwk.h>
#include <winuser.h>
#include <winerror.h>
#include <strsafe.h>
#include <stdlib.h>

typedef struct _DIALOG_RUN
{
    HANDLE Done;
    DWORD ThreadId;
    DWORD Result;
    DWORD Dialog;   /* DIALOG_CONNECT or DIALOG_DISCONNECT */
    HWND Owner;
} DIALOG_RUN, *PDIALOG_RUN;

#define DIALOG_CONNECT 1
#define DIALOG_DISCONNECT 2

static
BOOL CALLBACK
FindDialogWindow(
    _In_ HWND Window,
    _In_ LPARAM Context)
{
    PDIALOG_RUN Run = (PDIALOG_RUN)Context;
    WCHAR Class[64];

    if (!IsWindowVisible(Window))
        return TRUE;
    if (GetClassNameW(Window, Class, _countof(Class)) == 0 || wcscmp(Class, L"#32770") != 0)
        return TRUE;
    Run->Owner = Window;
    return FALSE;
}

static
DWORD WINAPI
DialogThread(
    _In_ LPVOID Context)
{
    PDIALOG_RUN Run = Context;
    CONNECTDLGSTRUCTW Connect;
    DISCDLGSTRUCTW Disconnect;
    NETRESOURCEW Resource;

    if (Run->Dialog == DIALOG_CONNECT)
    {
        ZeroMemory(&Connect, sizeof(Connect));
        Connect.cbStructure = sizeof(Connect);
        Connect.hwndOwner = NULL;
        Connect.dwFlags = 0;
        ZeroMemory(&Resource, sizeof(Resource));
        Resource.dwType = RESOURCETYPE_DISK;
        Resource.dwDisplayType = RESOURCEDISPLAYTYPE_SHARE;
        Resource.dwUsage = RESOURCEUSAGE_CONNECTABLE;
        Connect.lpConnRes = &Resource;
        Run->Result = WNetConnectionDialog1W(&Connect);
    }
    else
    {
        ZeroMemory(&Disconnect, sizeof(Disconnect));
        Disconnect.cbStructure = sizeof(Disconnect);
        Disconnect.hwndOwner = NULL;
        Disconnect.lpLocalName = NULL;
        Disconnect.lpRemoteName = NULL;
        Disconnect.dwFlags = 0;
        Run->Result = WNetDisconnectDialog1W(&Disconnect);
    }
    SetEvent(Run->Done);
    return 0;
}

/* Runs one dialog, closes it like Cancel does, and returns the dialog's result */
static
DWORD
RunDialog(
    _In_ DWORD Dialog,
    _In_z_ PCWSTR Display,
    _Out_ LPBOOL Clean)
{
    DIALOG_RUN Run;
    HANDLE Thread;
    DWORD Wait, Ticks;
    WCHAR Title[128];
    WCHAR Hold[16];

    *Clean = FALSE;
    ZeroMemory(&Run, sizeof(Run));
    Run.Dialog = Dialog;
    Run.Done = CreateEventW(NULL, TRUE, FALSE, NULL);
    Thread = CreateThread(NULL, 0, DialogThread, &Run, 0, &Run.ThreadId);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (Thread == NULL)
        return 0;

    /* M1e: the dialog window appears on the dialog thread */
    for (Ticks = 0; Ticks < 10000; Ticks += 50)
    {
        EnumThreadWindows(Run.ThreadId, FindDialogWindow, (LPARAM)&Run);
        if (Run.Owner != NULL)
            break;
        Sleep(50);
    }
    ok(Run.Owner != NULL, "%ls: no dialog window appeared\n", Display);
    if (Run.Owner == NULL)
    {
        WaitForSingleObject(Run.Done, 5000);
        CloseHandle(Thread);
        return Run.Result;
    }
    Title[0] = 0;
    GetWindowTextW(Run.Owner, Title, _countof(Title));
    trace("%ls: window %p title \"%ls\"\n", Display, Run.Owner, Title);
    ok(IsWindowVisible(Run.Owner), "%ls: the dialog window is not visible\n", Display);
    ok(GetWindow(Run.Owner, GW_OWNER) == NULL, "%ls: the dialog has an owner although hwndOwner is NULL\n", Display);

    /* APITEST_DIALOG_HOLD=<seconds> keeps each dialog open that long before Cancel (for screenshots) */
    if (GetEnvironmentVariableW(L"APITEST_DIALOG_HOLD", Hold, _countof(Hold)) != 0)
        Sleep(min(120, (DWORD)_wtoi(Hold)) * 1000);

    /* M1e: WM_CLOSE is the Cancel path: the call returns (DWORD)-1 */
    PostMessageW(Run.Owner, WM_CLOSE, 0, 0);
    Wait = WaitForSingleObject(Run.Done, 10000);
    ok(Wait == WAIT_OBJECT_0, "%ls: the dialog call did not return after WM_CLOSE\n", Display);
    if (Wait == WAIT_OBJECT_0)
    {
        *Clean = (Run.Result == (DWORD)-1) && !IsWindow(Run.Owner);
        ok(Run.Result == (DWORD)-1, "%ls: WNetConnectionDialog1W/WNetDisconnectDialog1W returned %lu after Cancel, expected -1\n", Display, Run.Result);
        ok(!IsWindow(Run.Owner), "%ls: the dialog window still exists after the call returned\n", Display);
    }
    else
    {
        /* do not leave a stuck dialog behind */
        PostMessageW(Run.Owner, WM_CLOSE, 0, 0);
        Sleep(500);
    }
    CloseHandle(Thread);
    CloseHandle(Run.Done);
    return Run.Result;
}

START_TEST(WNetDialog)
{
    BOOL Clean;

    /* M1e: Map Network Drive */
    RunDialog(DIALOG_CONNECT, L"WNetConnectionDialog1W", &Clean);
    ok(Clean, "WNetConnectionDialog1W did not return cleanly after Cancel\n");

    /* M1e: Disconnect Network Drive */
    RunDialog(DIALOG_DISCONNECT, L"WNetDisconnectDialog1W", &Clean);
    ok(Clean, "WNetDisconnectDialog1W did not return cleanly after Cancel\n");
}
