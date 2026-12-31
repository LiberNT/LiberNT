/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the return value and error behavior of SetScrollInfo and NtUserSetScrollInfo
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

int (WINAPI *pNtUserSetScrollInfo)(HWND hwnd, int nBar, LPCSCROLLINFO lpsi, BOOL bRedraw);

typedef struct _SETRANGE
{
    HWND Target;
    INT Bar;
    INT Min;
    INT Max;
    UINT Page;
    INT Pos;
} SETRANGE, *PSETRANGE;

static VOID
SetPosRange(PSETRANGE Range)
{
    SCROLLINFO Scroll;

    ZeroMemory(&Scroll, sizeof(Scroll));
    Scroll.cbSize = sizeof(Scroll);
    Scroll.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    Scroll.nMin = Range->Min;
    Scroll.nMax = Range->Max;
    Scroll.nPage = Range->Page;
    Scroll.nPos = Range->Pos;
    SetScrollInfo(Range->Target, Range->Bar, &Scroll, TRUE);
}

START_TEST(SetScrollInfoError)
{
    WNDCLASSW Class = { 0 };
    SCROLLINFO Scroll;
    SETRANGE Range;
    HWND Window, Control, Static;
    HMODULE Win32u;
    INT Result;

    Win32u = GetModuleHandleW(L"win32u.dll");
    if (!Win32u)
        Win32u = LoadLibraryW(L"win32u.dll");
    if (Win32u)
        pNtUserSetScrollInfo = (PVOID)GetProcAddress(Win32u, "NtUserSetScrollInfo");
    if (!pNtUserSetScrollInfo)
    {
        skip("NtUserSetScrollInfo is not exported by win32u.dll\n");
        return;
    }

    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hCursor = LoadCursorW(NULL, (PCWSTR)IDC_ARROW);
    Class.hbrBackground = (HBRUSH)(COLOR_3DFACE + 1);
    Class.lpszClassName = L"SetScrollInfoError";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed: %lu\n", GetLastError());

    Window = CreateWindowExW(0, Class.lpszClassName, L"Errors", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                             60, 60, 320, 300, NULL, NULL, Class.hInstance, NULL);
    Control = CreateWindowExW(0, L"SCROLLBAR", L"", WS_CHILD | WS_VISIBLE | SBS_VERT,
                              10, 10, 20, 250, Window, NULL, Class.hInstance, NULL);
    Static = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE,
                             40, 10, 100, 20, Window, NULL, Class.hInstance, NULL);
    ok(Window != NULL && Control != NULL && Static != NULL, "The test windows could not be created: %lu\n", GetLastError());
    if (!Window || !Control || !Static)
    {
        skip("No test windows\n");
        return;
    }

    ZeroMemory(&Scroll, sizeof(Scroll));
    Scroll.cbSize = sizeof(Scroll);
    Scroll.fMask = SIF_POS;

    /* Windows 11 sets the position even for a window without the style bit */
    Range.Target = Window;
    Range.Bar = SB_VERT;
    Range.Min = 0;
    Range.Max = 99;
    Range.Page = 10;
    Range.Pos = 5;
    SetPosRange(&Range);

    SetLastError(0xdeadbeef);
    Scroll.nPos = 7;
    Result = SetScrollInfo(Window, SB_VERT, &Scroll, TRUE);
    ok(Result == 7, "SB_VERT on a barless window returned %d instead of the new position\n", Result);

    /* The return value is the position that was set, not the previous one */
    Range.Target = Control;
    Range.Bar = SB_CTL;
    SetPosRange(&Range);

    SetLastError(0xdeadbeef);
    Scroll.nPos = 8;
    Result = SetScrollInfo(Control, SB_CTL, &Scroll, TRUE);
    ok(Result == 8, "SB_CTL returned %d instead of the new position\n", Result);

    /* Windows 11 rejects SB_CTL through the raw syscall, even for scroll bar controls */
    SetLastError(0xdeadbeef);
    Result = pNtUserSetScrollInfo(Static, SB_CTL, &Scroll, TRUE);
    ok(Result == 0, "NtUserSetScrollInfo accepted SB_CTL for a static control\n");
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "SB_CTL for a static control left error %lu instead of %lu\n",
       GetLastError(), (DWORD)ERROR_INVALID_PARAMETER);

    /* Non-client bars do go through */
    SetLastError(0xdeadbeef);
    Scroll.nPos = 11;
    Result = pNtUserSetScrollInfo(Window, SB_VERT, &Scroll, TRUE);
    ok(Result == 11, "NtUserSetScrollInfo rejected SB_VERT (result %d, error %lu)\n", Result, GetLastError());

    DestroyWindow(Window);
}
