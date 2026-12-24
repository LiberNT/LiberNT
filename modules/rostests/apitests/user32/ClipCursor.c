/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The pointer is confined to the whole desktop until ClipCursor confines it further
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"

static void CheckClip(const RECT *Expected, const char *When)
{
    RECT Clip = { -1, -1, -1, -1 };

    ok(GetClipCursor(&Clip), "%s: GetClipCursor failed, error %lu\n", When, GetLastError());
    ok(EqualRect(&Clip, Expected), "%s: the pointer is confined to %ld,%ld-%ld,%ld, expected %ld,%ld-%ld,%ld\n", When,
       Clip.left, Clip.top, Clip.right, Clip.bottom, Expected->left, Expected->top, Expected->right, Expected->bottom);
}

static BOOL CALLBACK ClipToMonitor(HMONITOR Monitor, HDC Dc, LPRECT Rect, LPARAM Param)
{
    RECT Clip = *Rect;

    UNREFERENCED_PARAMETER(Monitor);
    UNREFERENCED_PARAMETER(Dc);
    InflateRect(&Clip, -10, -10);
    ok(ClipCursor(&Clip), "ClipCursor failed, error %lu\n", GetLastError());
    CheckClip(&Clip, "inside one monitor");
    ok(ClipCursor(NULL), "ClipCursor failed, error %lu\n", GetLastError());
    CheckClip((const RECT *)Param, "after the pointer was released");
    return TRUE;
}

static void CheckDesktop(void)
{
    RECT Desktop, Larger;

    SetRect(&Desktop, 0, 0, GetSystemMetrics(SM_CXVIRTUALSCREEN), GetSystemMetrics(SM_CYVIRTUALSCREEN));
    OffsetRect(&Desktop, GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN));

    ok(ClipCursor(NULL), "ClipCursor failed, error %lu\n", GetLastError());
    CheckClip(&Desktop, "not confined");

    EnumDisplayMonitors(NULL, NULL, ClipToMonitor, (LPARAM)&Desktop);

    Larger = Desktop;
    InflateRect(&Larger, 50, 50);
    ok(ClipCursor(&Larger), "ClipCursor failed, error %lu\n", GetLastError());
    CheckClip(&Desktop, "beyond the desktop");
    ok(ClipCursor(NULL), "ClipCursor failed, error %lu\n", GetLastError());
    CheckClip(&Desktop, "released again");
}

typedef struct _FOREGROUND_TEST
{
    HANDLE Shown, Leave;
    HWND Window;
} FOREGROUND_TEST;

static DWORD WINAPI ForegroundThread(PVOID Param)
{
    FOREGROUND_TEST *Test = Param;

    Test->Window = CreateWindowW(L"static", L"other", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 300, 300, 200, 200,
                                 NULL, NULL, NULL, NULL);
    ok(Test->Window != NULL, "CreateWindowW failed, error %lu\n", GetLastError());
    SetEvent(Test->Shown);
    while (MsgWaitForMultipleObjects(1, &Test->Leave, FALSE, INFINITE, QS_ALLINPUT) == WAIT_OBJECT_0 + 1)
    {
        MSG Msg;
        while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Msg);
    }
    DestroyWindow(Test->Window);
    return 0;
}

static void WaitAndDispatch(HANDLE Object)
{
    MSG Msg;

    while (MsgWaitForMultipleObjects(1, &Object, FALSE, INFINITE, QS_ALLINPUT) == WAIT_OBJECT_0 + 1)
    {
        while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Msg);
    }
}

static LRESULT CALLBACK ClipOnActivate(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    static const RECT Clip = { 60, 70, 200, 210 };

    if (Message == WM_ACTIVATE && LOWORD(wParam) != WA_INACTIVE)
        ClipCursor(&Clip);
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static void TestForeground(void)
{
    static const RECT Clip = { 50, 60, 300, 310 }, Again = { 60, 70, 200, 210 };
    FOREGROUND_TEST Test = { 0 };
    HWND Window;
    HANDLE Thread;
    RECT Desktop;

    SetRect(&Desktop, 0, 0, GetSystemMetrics(SM_CXVIRTUALSCREEN), GetSystemMetrics(SM_CYVIRTUALSCREEN));
    OffsetRect(&Desktop, GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN));
    Window = CreateWindowW(L"static", L"game", WS_POPUP | WS_VISIBLE, 0, 0, 400, 400, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "CreateWindowW failed, error %lu\n", GetLastError());
    SetForegroundWindow(Window);
    if (GetForegroundWindow() != Window)
    {
        skip("the window is not in the foreground\n");
        DestroyWindow(Window);
        return;
    }

    ok(ClipCursor(&Clip), "ClipCursor failed, error %lu\n", GetLastError());
    SetWindowPos(Window, NULL, 10, 10, 420, 420, SWP_NOZORDER);
    CheckClip(&Clip, "after the window moved");

    Test.Shown = CreateEventW(NULL, FALSE, FALSE, NULL);
    Test.Leave = CreateEventW(NULL, FALSE, FALSE, NULL);
    Thread = CreateThread(NULL, 0, ForegroundThread, &Test, 0, NULL);
    ok(Thread != NULL, "CreateThread failed, error %lu\n", GetLastError());
    WaitAndDispatch(Test.Shown);
    ok(GetForegroundWindow() == Test.Window, "the new window is not in the foreground\n");
    CheckClip(&Desktop, "another thread showed its window");

    ok(ClipCursor(&Clip), "ClipCursor failed, error %lu\n", GetLastError());
    ok(SetForegroundWindow(Window), "SetForegroundWindow failed\n");
    CheckClip(&Desktop, "back in the foreground");

    ok(ClipCursor(&Clip), "ClipCursor failed, error %lu\n", GetLastError());
    ShowWindow(Window, SW_MINIMIZE);
    CheckClip(&Desktop, "minimized");

    SetWindowLongPtrW(Window, GWLP_WNDPROC, (LONG_PTR)ClipOnActivate);
    ShowWindow(Window, SW_RESTORE);
    ok(GetForegroundWindow() == Window, "the restored window is not in the foreground\n");
    CheckClip(&Again, "confined again on activation");

    ok(ClipCursor(&Clip), "ClipCursor failed, error %lu\n", GetLastError());
    ShowWindow(Window, SW_HIDE);
    CheckClip(&Desktop, "hidden");

    SetEvent(Test.Leave);
    WaitAndDispatch(Thread);
    CloseHandle(Thread);
    CloseHandle(Test.Shown);
    CloseHandle(Test.Leave);
    DestroyWindow(Window);
    ClipCursor(NULL);
}

START_TEST(ClipCursor)
{
    DISPLAYCONFIG_PATH_INFO Paths[16];
    DISPLAYCONFIG_MODE_INFO Modes[32];
    UINT32 PathCount = _countof(Paths), ModeCount = _countof(Modes);
    LONG Result;

    CheckDesktop();
    TestForeground();
    if (GetSystemMetrics(SM_CMONITORS) > 1)
        return;
    if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &PathCount, Paths, &ModeCount, Modes, NULL) != ERROR_SUCCESS ||
        SetDisplayConfig(0, NULL, 0, NULL, SDC_APPLY | SDC_TOPOLOGY_EXTEND) != ERROR_SUCCESS)
    {
        skip("the displays cannot be extended\n");
        return;
    }
    if (GetSystemMetrics(SM_CMONITORS) > 1)
        CheckDesktop();
    else
        skip("one display only\n");
    Result = SetDisplayConfig(PathCount, Paths, ModeCount, Modes,
                              SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_ALLOW_CHANGES);
    ok(Result == ERROR_SUCCESS, "restoring the displays returned %ld\n", Result);
}
