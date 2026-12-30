/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that ITaskbarList::AddTab gives no taskbar button to a hidden window
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#define COBJMACROS
#include <windows.h>
#include <commctrl.h>
#include <shobjidl.h>

static BOOL CALLBACK FindTaskToolbar(HWND Window, LPARAM Parameter)
{
    WCHAR Name[32];
    HWND *Toolbar = (HWND *)Parameter;

    if (GetClassNameW(Window, Name, ARRAYSIZE(Name)) && !lstrcmpW(Name, L"MSTaskSwWClass"))
    {
        *Toolbar = FindWindowExW(Window, NULL, TOOLBARCLASSNAMEW, NULL);
        if (*Toolbar)
            return FALSE;
    }
    return TRUE;
}

static INT ButtonCount(HWND Toolbar)
{
    const COLORREF Color = (COLORREF)SendMessageW(Toolbar, TB_GETINSERTMARKCOLOR, 0, 0);
    MSG Message;

    for (UINT i = 0; i < 2; i++)
    {
        const COLORREF Wanted = i ? Color : Color ^ 1;

        ok(PostMessageW(Toolbar, TB_SETINSERTMARKCOLOR, 0, Wanted), "PostMessage failed: %lu\n", GetLastError());
        while ((COLORREF)SendMessageW(Toolbar, TB_GETINSERTMARKCOLOR, 0, 0) != Wanted)
        {
            while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
                DispatchMessageW(&Message);
        }
    }
    return (INT)SendMessageW(Toolbar, TB_BUTTONCOUNT, 0, 0);
}

START_TEST(TaskbarAddTab)
{
    HWND Tray, Window, Toolbar = NULL;
    ITaskbarList *List = NULL;
    INT Before, After;
    HRESULT hr;

    Tray = FindWindowW(L"Shell_TrayWnd", NULL);
    if (Tray)
        EnumChildWindows(Tray, FindTaskToolbar, (LPARAM)&Toolbar);
    if (!Toolbar)
    {
        skip("The taskbar has no task toolbar\n");
        return;
    }

    hr = CoInitialize(NULL);
    ok(SUCCEEDED(hr), "CoInitialize returned 0x%lx\n", hr);
    hr = CoCreateInstance(&CLSID_TaskbarList, NULL, CLSCTX_INPROC_SERVER, &IID_ITaskbarList, (void **)&List);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        goto Done;
    ok_hex(ITaskbarList_HrInit(List), S_OK);

    Window = CreateWindowExW(0, L"STATIC", L"TaskbarAddTab", WS_OVERLAPPEDWINDOW, 50, 50, 300, 120,
                             NULL, NULL, NULL, NULL);
    ok(Window != NULL, "CreateWindowEx failed: %lu\n", GetLastError());

    Before = ButtonCount(Toolbar);
    ok_hex(ITaskbarList_AddTab(List, Window), S_OK);
    After = ButtonCount(Toolbar);
    ok(After == Before, "%d buttons before AddTab of a hidden window, %d after\n", Before, After);

    ShowWindow(Window, SW_SHOWNORMAL);
    After = ButtonCount(Toolbar);
    ok(After == Before + 1, "%d buttons with the window shown, expected %d\n", After, Before + 1);

    ok_hex(ITaskbarList_DeleteTab(List, Window), S_OK);
    DestroyWindow(Window);
    ITaskbarList_Release(List);
Done:
    CoUninitialize();
}
