/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the pointer never lands on a window of the compositor
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <tlhelp32.h>

#define AREA 200

static HWND Own;
static ULONG Windows, Raised;

static
DWORD
FindCompositor(VOID)
{
    PROCESSENTRY32W Entry = { sizeof(Entry) };
    HANDLE Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    DWORD Process = 0;
    BOOL More;

    if (Snapshot == INVALID_HANDLE_VALUE)
        return 0;
    for (More = Process32FirstW(Snapshot, &Entry); More && !Process; More = Process32NextW(Snapshot, &Entry))
    {
        if (!_wcsicmp(Entry.szExeFile, L"dwm.exe"))
            Process = Entry.th32ProcessID;
    }
    CloseHandle(Snapshot);
    return Process;
}

static
VOID
CheckHit(
    _In_ HWND Window,
    _In_ PCSTR State)
{
    POINT Point = { AREA / 2, AREA / 2 };
    WCHAR Class[64] = L"";
    HWND Hit = WindowFromPoint(Point);

    GetClassNameW(Window, Class, ARRAYSIZE(Class));
    ok(Hit == Own, "%S %s: the pointer lands on window %p, expected %p\n", Class, State, Hit, Own);
}

/* A window of the compositor can be on the screen at any time, such as while it changes its output */
static
BOOL
CALLBACK
CheckWindow(
    _In_ HWND Window,
    _In_ LPARAM Param)
{
    DWORD Process = 0;
    RECT Rect;

    GetWindowThreadProcessId(Window, &Process);
    if (Process != (DWORD)Param)
        return TRUE;
    Windows++;
    if (IsWindowVisible(Window))
    {
        CheckHit(Window, "as it is");
        return TRUE;
    }

    if (GetWindowRect(Window, &Rect) &&
        SetWindowPos(Window, HWND_TOPMOST, 0, 0, AREA, AREA, SWP_NOACTIVATE | SWP_SHOWWINDOW))
    {
        Raised += IsWindowVisible(Window) != FALSE;
        CheckHit(Window, "raised");
        ok(SetWindowPos(Window, HWND_NOTOPMOST, Rect.left, Rect.top, Rect.right - Rect.left, Rect.bottom - Rect.top,
                        SWP_NOACTIVATE | SWP_HIDEWINDOW), "SetWindowPos failed with %lu\n", GetLastError());
    }
    return TRUE;
}

START_TEST(CompositorWindows)
{
    DWORD Compositor = FindCompositor();

    if (!Compositor)
    {
        skip("No compositor\n");
        return;
    }

    Own = CreateWindowExW(WS_EX_TOPMOST, L"Static", NULL, WS_POPUP | WS_VISIBLE | SS_NOTIFY, 0, 0, AREA, AREA, NULL, NULL,
                          NULL, NULL);
    ok(Own != NULL, "CreateWindowExW failed with %lu\n", GetLastError());
    if (!Own)
        return;
    SetWindowPos(Own, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    CheckHit(Own, "alone");
    EnumWindows(CheckWindow, Compositor);
    trace("%lu top-level windows of the compositor, %lu raised\n", Windows, Raised);
    CheckHit(Own, "afterwards");
    DestroyWindow(Own);
}
