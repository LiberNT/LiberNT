/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that the taskbar keeps a live font after the classic theme and back
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <commctrl.h>
#include <uxtheme.h>
#include <winddi.h>
#include <include/ntgdityp.h>
#include <include/ntgdihdl.h>
#include "gditools.h"

#define SYNC_TIMEOUT 30000

typedef HRESULT (WINAPI *PSET_SYSTEM_VISUAL_STYLE)(PCWSTR, PCWSTR, PCWSTR, UINT);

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

static BOOL GetMarkerColor(HWND Toolbar, DWORD Timeout, COLORREF *Color)
{
    DWORD_PTR Result;

    if (!SendMessageTimeoutW(Toolbar, TB_GETINSERTMARKCOLOR, 0, 0, SMTO_ABORTIFHUNG, Timeout, &Result))
        return FALSE;
    *Color = (COLORREF)Result;
    return TRUE;
}

static BOOL WaitForMarker(HWND Toolbar, COLORREF Wanted, ULONGLONG Start, DWORD Timeout)
{
    COLORREF Color;
    ULONGLONG Elapsed;
    MSG Message;

    for (;;)
    {
        Elapsed = GetTickCount64() - Start;
        if (Elapsed >= Timeout)
            return FALSE;
        if (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
        else if (!GetMarkerColor(Toolbar, (DWORD)(Timeout - Elapsed), &Color))
            return FALSE;
        else if (Color == Wanted)
            return TRUE;
    }
}

static BOOL FinishTaskbarUpdates(HWND Toolbar)
{
    const ULONGLONG Start = GetTickCount64();
    COLORREF Original;
    BOOL Applied, Restoring;

    if (!GetMarkerColor(Toolbar, SYNC_TIMEOUT, &Original) ||
        !PostMessageW(Toolbar, TB_SETINSERTMARKCOLOR, 0, Original ^ 1))
    {
        ok(0, "The taskbar takes no message: %lu\n", GetLastError());
        return FALSE;
    }
    Applied = WaitForMarker(Toolbar, Original ^ 1, Start, SYNC_TIMEOUT);
    Restoring = PostMessageW(Toolbar, TB_SETINSERTMARKCOLOR, 0, Original);
    if (Applied && Restoring && WaitForMarker(Toolbar, Original, Start, SYNC_TIMEOUT))
        return TRUE;
    ok(0, "The taskbar did not handle its pending messages\n");
    return FALSE;
}

START_TEST(TrayClockFont)
{
    HWND Tray = FindWindowW(L"Shell_TrayWnd", NULL), Toolbar = NULL;
    PSET_SYSTEM_VISUAL_STYLE SetSystemVisualStyle;
    WCHAR Path[MAX_PATH], Color[64], Size[64];
    DWORD_PTR Done;
    HFONT Font;
    HRESULT Result;
    BOOL Classic;

    if (!winetest_interactive || !Tray)
    {
        skip("An interactive taskbar is required\n");
        return;
    }
    EnumChildWindows(Tray, FindTaskToolbar, (LPARAM)&Toolbar);
    if (!Toolbar)
    {
        win_skip("The taskbar has no task toolbar\n");
        return;
    }
    if (!IsThemeActive())
    {
        skip("No visual style is active\n");
        return;
    }
    SetSystemVisualStyle = (PSET_SYSTEM_VISUAL_STYLE)GetProcAddress(GetModuleHandleW(L"uxtheme.dll"),
                                                                    MAKEINTRESOURCEA(65));
    if (!SetSystemVisualStyle)
    {
        win_skip("SetSystemVisualStyle is not exported\n");
        return;
    }
    Result = GetCurrentThemeName(Path, ARRAYSIZE(Path), Color, ARRAYSIZE(Color), Size, ARRAYSIZE(Size));
    ok(Result == S_OK, "GetCurrentThemeName returned 0x%08lx\n", Result);
    if (FAILED(Result))
        return;

    Result = SetSystemVisualStyle(NULL, NULL, NULL, 0);
    ok(Result == S_OK, "Turning the visual style off returned 0x%08lx\n", Result);
    Classic = SUCCEEDED(Result) &&
              SendMessageTimeoutW(Tray, WM_SETTINGCHANGE, SPI_SETNONCLIENTMETRICS, 0, SMTO_ABORTIFHUNG, SYNC_TIMEOUT,
                                  &Done) != 0;
    ok(Classic, "The taskbar did not take the classic metrics\n");
    if (Classic)
        Classic = FinishTaskbarUpdates(Toolbar);

    Result = SetSystemVisualStyle(Path, Color, Size, 0);
    ok(Result == S_OK, "Turning %s back on returned 0x%08lx\n", wine_dbgstr_w(Path), Result);
    if (!FinishTaskbarUpdates(Toolbar) || !Classic)
        return;
    ok(IsThemeActive(), "The visual style did not come back\n");
    if (!SendMessageTimeoutW(Toolbar, WM_GETFONT, 0, 0, SMTO_ABORTIFHUNG, SYNC_TIMEOUT, &Done))
    {
        ok(0, "The taskbar buttons did not report their font: %lu\n", GetLastError());
        return;
    }
    Font = (HFONT)Done;
    ok(Font != NULL, "The taskbar buttons have no font\n");
    ok(GdiIsHandleValid(Font), "The taskbar buttons use the deleted font %p\n", Font);
}
