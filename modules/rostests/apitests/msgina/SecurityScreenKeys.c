/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that typed keys choose an option on the Ctrl+Alt+Del screen
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <winwlx.h>

#define WM_TYPE_KEYS (WM_APP + 100)

static DLGPROC ScreenProc;
static WORD Keys[4];
static ULONG KeyCount;

static INT_PTR CALLBACK
DialogProc(HWND Dialog, UINT Message, WPARAM wParam, LPARAM lParam)
{
    ULONG i;

    if (Message == WM_ACTIVATE && LOWORD(wParam) != WA_INACTIVE && KeyCount)
        PostMessageW(Dialog, WM_TYPE_KEYS, 0, 0);
    if (Message == WM_TYPE_KEYS)
    {
        HWND Focus = GetFocus();

        ok(Focus == Dialog, "The focus is on %p, the screen is %p\n", Focus, Dialog);
        ok(IsWindowVisible(Focus), "The focus is on a hidden window\n");
        for (i = 0; i < KeyCount; i++)
            PostMessageW(Focus, WM_KEYDOWN, Keys[i], 0);
        KeyCount = 0;
        return TRUE;
    }
    return ScreenProc(Dialog, Message, wParam, lParam);
}

static int WINAPI
ScreenDialogBoxParam(HANDLE Wlx, HANDLE Instance, LPWSTR Template, HWND Owner, DLGPROC Proc, LPARAM Parameter)
{
    ScreenProc = Proc;
    return (int)DialogBoxParamW(Instance, Template, Owner, DialogProc, Parameter);
}

static VOID WINAPI
ScreenUseCtrlAltDel(HANDLE Wlx)
{
}

static VOID WINAPI
ScreenSasNotify(HANDLE Wlx, DWORD Type)
{
}

START_TEST(SecurityScreenKeys)
{
    WLX_DISPATCH_VERSION_1_4 Dispatch = { 0 };
    BOOL (WINAPI *Initialize)(LPWSTR, HANDLE, PVOID, PVOID, PVOID *);
    int (WINAPI *LoggedOnSas)(PVOID, DWORD, PVOID);
    HMODULE Module = LoadLibraryW(L"msgina.dll");
    PVOID Context = NULL;
    WCHAR Station[] = L"WinSta0";
    int Action;

    Initialize = Module ? (void *)GetProcAddress(Module, "WlxInitialize") : NULL;
    LoggedOnSas = Module ? (void *)GetProcAddress(Module, "WlxLoggedOnSAS") : NULL;
    if (!Initialize || !LoggedOnSas)
    {
        skip("This system has no msgina.dll\n");
        return;
    }
    Dispatch.WlxUseCtrlAltDel = ScreenUseCtrlAltDel;
    Dispatch.WlxSasNotify = ScreenSasNotify;
    Dispatch.WlxDialogBoxParam = ScreenDialogBoxParam;
    ok(Initialize(Station, NULL, NULL, &Dispatch, &Context), "WlxInitialize failed\n");
    if (!Context)
        return;

    Keys[0] = VK_RETURN;
    KeyCount = 1;
    Action = LoggedOnSas(Context, WLX_SAS_TYPE_CTRL_ALT_DEL, NULL);
    ok(KeyCount == 0, "No key was typed\n");
    if (Action != WLX_SAS_ACTION_LOCK_WKSTA)
    {
        skip("The screen does not start with Lock, action %d\n", Action);
        return;
    }

    Keys[0] = VK_DOWN;
    Keys[1] = VK_RETURN;
    KeyCount = 2;
    Action = LoggedOnSas(Context, WLX_SAS_TYPE_CTRL_ALT_DEL, NULL);
    ok(Action == WLX_SAS_ACTION_LOGOFF, "Down and Enter chose action %d\n", Action);

    Keys[0] = VK_UP;
    Keys[1] = VK_RETURN;
    KeyCount = 2;
    Action = LoggedOnSas(Context, WLX_SAS_TYPE_CTRL_ALT_DEL, NULL);
    ok(Action == WLX_SAS_ACTION_TASKLIST, "Up and Enter chose action %d\n", Action);
}
