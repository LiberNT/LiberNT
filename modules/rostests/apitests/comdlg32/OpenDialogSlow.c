/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the Open and Save dialogs answer while a server does not
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#define WIN32_NO_STATUS
#include <winsock2.h>
#include <windows.h>
#include <commdlg.h>
#include <strsafe.h>
#include <heldserver.h>
#include "../include/waitlimit.h"

typedef struct _SLOW_CASE
{
    PCSTR What;
    HELD_SERVER Server;
} SLOW_CASE;

static HHOOK Hook;
static HWND Dialog;
static HANDLE Activated, Complained;
static BOOL PressOkNow;
static HANDLE Returned;

static LRESULT CALLBACK CbtProc(int Code, WPARAM wParam, LPARAM lParam)
{
    WCHAR Class[16];

    if (Code != HCBT_ACTIVATE || !GetClassNameW((HWND)wParam, Class, ARRAYSIZE(Class)) || wcscmp(Class, L"#32770"))
        return CallNextHookEx(Hook, Code, wParam, lParam);
    if (Dialog && (HWND)wParam != Dialog)
    {
        PostMessageW((HWND)wParam, WM_CLOSE, 0, 0);
        PostMessageW(Dialog, WM_COMMAND, IDCANCEL, 0);
        SetEvent(Complained);
    }
    else if (!Dialog)
    {
        Dialog = (HWND)wParam;
        if (PressOkNow)
            PostMessageW(Dialog, WM_COMMAND, IDOK, 0);
        SetEvent(Activated);
    }
    return CallNextHookEx(Hook, Code, wParam, lParam);
}

static DWORD WINAPI UserThread(PVOID Parameter)
{
    SLOW_CASE *Case = Parameter;
    HANDLE Events[] = { Case->Server.Asked, Complained, Returned }, First[] = { Activated, Returned };
    DWORD Result;

    Result = WaitForMultipleObjects(ARRAYSIZE(First), First, FALSE, HELD_LIMIT);
    ok(Result == WAIT_OBJECT_0, "%s: No dialog came up, %lu\n", Case->What, Result);
    if (Result != WAIT_OBJECT_0)
        return 0;
    Result = WaitForMultipleObjects(ARRAYSIZE(Events), Events, FALSE, HELD_LIMIT);
    ok(Result == WAIT_OBJECT_0, "%s: The dialog asked no server, %lu\n", Case->What, Result);
    if (Result == WAIT_OBJECT_0 + 2)
        return 0;
    SendMessageW(Dialog, WM_NULL, 0, 0);
    ok(WaitForSingleObject(Case->Server.Left, 0) == WAIT_TIMEOUT, "%s: The dialog waited until the client gave up on the server\n",
       Case->What);
    ok(IsWindowVisible(Dialog), "%s: The dialog is not visible\n", Case->What);
    ok(IsWindowEnabled(Dialog), "%s: The dialog is disabled\n", Case->What);
    PostMessageW(Dialog, WM_COMMAND, IDCANCEL, 0);
    return 0;
}

/* a hook makes it the dialog of before Windows Vista */
static UINT_PTR CALLBACK OldDialogHook(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    return 0;
}

static void TestSlow(PCSTR What, BOOL Old, BOOL Save, PCWSTR Folder, PCWSTR Name)
{
    SLOW_CASE Case = { What };
    WCHAR File[MAX_PATH];
    OPENFILENAMEW Info = { sizeof(Info) };
    HANDLE User;

    ResetEvent(Activated);
    ResetEvent(Complained);
    ResetEvent(Returned);
    Dialog = NULL;
    PressOkNow = *Name != UNICODE_NULL;
    if (!StartHeldServer(&Case.Server))
    {
        skip("Port 445 of this computer is taken: error %d\n", WSAGetLastError());
        return;
    }
    User = CreateThread(NULL, 0, UserThread, &Case, 0, NULL);
    ok(User != NULL, "%s: no thread, error %lu\n", What, GetLastError());
    if (User == NULL)
    {
        EndHeldServer(&Case.Server);
        return;
    }
    StringCchCopyW(File, ARRAYSIZE(File), Name);
    Info.lpstrFile = File;
    Info.nMaxFile = ARRAYSIZE(File);
    Info.lpstrInitialDir = Folder;
    Info.lpstrFilter = L"All\0*.*\0";
    Info.Flags = OFN_EXPLORER | OFN_NOCHANGEDIR | (Save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    if (Old)
    {
        Info.Flags |= OFN_ENABLEHOOK;
        Info.lpfnHook = OldDialogHook;
    }
    ok(!(Save ? GetSaveFileNameW(&Info) : GetOpenFileNameW(&Info)), "%s: The dialog returned %S\n", What, File);
    ok(CommDlgExtendedError() == 0, "%s: The error is %lu\n", What, CommDlgExtendedError());
    SetEvent(Returned);
    AwaitThread(User);
    CloseHandle(User);
    ok(!EndHeldServer(&Case.Server), "%s: The dialog closed after the client gave up on the server\n", What);
}

START_TEST(OpenDialogSlow)
{
    WCHAR Local[MAX_PATH], Path[MAX_PATH];
    WSADATA Data;

    ok(!WSAStartup(MAKEWORD(2, 2), &Data), "WSAStartup failed\n");
    CoInitialize(NULL);
    Activated = CreateEventW(NULL, TRUE, FALSE, NULL);
    Complained = CreateEventW(NULL, TRUE, FALSE, NULL);
    Returned = CreateEventW(NULL, TRUE, FALSE, NULL);
    Hook = SetWindowsHookExW(WH_CBT, CbtProc, NULL, GetCurrentThreadId());
    ok(Hook != NULL, "SetWindowsHookExW failed with error %lu\n", GetLastError());
    ok(Activated != NULL && Complained != NULL && Returned != NULL, "no events\n");
    if (Hook == NULL || Activated == NULL || Complained == NULL || Returned == NULL)
        return;
    GetWindowsDirectoryW(Local, ARRAYSIZE(Local));

    HeldServerPath(21, L"\\lntheld\\folder", Path, ARRAYSIZE(Path));
    TestSlow("Open in a folder of the server", FALSE, FALSE, Path, L"");
    HeldServerPath(22, L"\\lntheld\\file.txt", Path, ARRAYSIZE(Path));
    TestSlow("Open with a typed path", FALSE, FALSE, Local, Path);
    HeldServerPath(23, L"\\lntheld\\file.txt", Path, ARRAYSIZE(Path));
    TestSlow("Save with a typed path", FALSE, TRUE, Local, Path);
    HeldServerPath(181, L"\\lntheld\\folder", Path, ARRAYSIZE(Path));
    TestSlow("Old Open in a folder of the server", TRUE, FALSE, Path, L"");
    HeldServerPath(182, L"\\lntheld\\file.txt", Path, ARRAYSIZE(Path));
    TestSlow("Old Open with a typed path", TRUE, FALSE, Local, Path);
    HeldServerPath(183, L"\\lntheld\\file.txt", Path, ARRAYSIZE(Path));
    TestSlow("Old Save with a typed path", TRUE, TRUE, Local, Path);

    UnhookWindowsHookEx(Hook);
    CloseHandle(Activated);
    CloseHandle(Complained);
    CloseHandle(Returned);
    CoUninitialize();
    WSACleanup();
}
