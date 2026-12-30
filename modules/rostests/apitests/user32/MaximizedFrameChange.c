/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Test the frame of a maximized window and its place after a frame change
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define FRAME_ONLY (SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE)

static RECT s_Monitor;
static RECT s_Work;
static POINT s_MaxPosition;
static POINT s_MaxSize;
static LONG s_cChanged;
static WINDOWPOS s_Changed;
static WINDOWPOS s_Calc;

static LRESULT CALLBACK
FrameProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_GETMINMAXINFO)
    {
        s_MaxPosition = ((MINMAXINFO *)lParam)->ptMaxPosition;
        s_MaxSize = ((MINMAXINFO *)lParam)->ptMaxSize;
    }
    if (Message == WM_NCCALCSIZE && wParam)
        s_Calc = *((NCCALCSIZE_PARAMS *)lParam)->lppos;
    if (Message == WM_WINDOWPOSCHANGED)
    {
        s_cChanged++;
        s_Changed = *(WINDOWPOS *)lParam;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static HWND
CreateMaximized(DWORD Style)
{
    HWND Window = CreateWindowExW(0, L"MaximizedFrameChange", L"Frame", Style, 72, 42, 400, 300, NULL, NULL,
                                  GetModuleHandleW(NULL), NULL);

    ok(Window != NULL, "CreateWindowExW failed for style %08lx, error %lu\n", Style, GetLastError());
    if (Window)
        ShowWindow(Window, SW_MAXIMIZE);
    return Window;
}

static VOID
CheckRect(HWND Window, const RECT *Area, INT Overhang, PCSTR What, DWORD Style)
{
    RECT Rect, Expected = *Area;

    InflateRect(&Expected, Overhang, Overhang);
    GetWindowRect(Window, &Rect);
    ok(EqualRect(&Rect, &Expected), "%s, style %08lx: %ld,%ld-%ld,%ld instead of %ld,%ld-%ld,%ld\n", What, Style,
       Rect.left, Rect.top, Rect.right, Rect.bottom, Expected.left, Expected.top, Expected.right, Expected.bottom);
}

static VOID
TestFrameSize(VOID)
{
    INT Sizing = GetSystemMetrics(SM_CXSIZEFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER);
    INT Dialog = GetSystemMetrics(SM_CXDLGFRAME);
    INT Border = GetSystemMetrics(SM_CXBORDER);
    struct
    {
        DWORD Style;
        INT Overhang;
        BOOL Work;
    } Tests[] =
    {
        { WS_POPUP, 0, FALSE },
        { WS_POPUP | WS_MAXIMIZEBOX, 0, FALSE },
        { WS_POPUP | WS_BORDER, Border, FALSE },
        { WS_POPUP | WS_DLGFRAME, Dialog, FALSE },
        { WS_POPUP | WS_DLGFRAME | WS_MAXIMIZEBOX, Dialog, FALSE },
        { WS_POPUP | WS_CAPTION, Sizing, FALSE },
        { WS_POPUP | WS_CAPTION | WS_MAXIMIZEBOX, Sizing, TRUE },
        { WS_POPUP | WS_CAPTION | WS_THICKFRAME, Sizing, FALSE },
        { WS_OVERLAPPED | WS_SYSMENU, Sizing, FALSE },
        { WS_OVERLAPPEDWINDOW, Sizing, TRUE },
    };
    HWND Window;
    UINT i;

    for (i = 0; i < _countof(Tests); i++)
    {
        Window = CreateMaximized(Tests[i].Style);
        if (!Window)
            continue;
        ok(s_MaxPosition.x == -Tests[i].Overhang && s_MaxPosition.y == -Tests[i].Overhang,
           "Style %08lx: maximized position %ld,%ld instead of %d\n", Tests[i].Style, s_MaxPosition.x, s_MaxPosition.y,
           -Tests[i].Overhang);
        ok(s_MaxSize.x == s_Monitor.right - s_Monitor.left + 2 * Tests[i].Overhang &&
           s_MaxSize.y == s_Monitor.bottom - s_Monitor.top + 2 * Tests[i].Overhang,
           "Style %08lx: maximized size %ldx%ld\n", Tests[i].Style, s_MaxSize.x, s_MaxSize.y);
        CheckRect(Window, Tests[i].Work ? &s_Work : &s_Monitor, Tests[i].Overhang, "Maximized", Tests[i].Style);
        DestroyWindow(Window);
    }
}

static VOID
TestFrameChange(VOID)
{
    INT Sizing = GetSystemMetrics(SM_CXSIZEFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER);
    struct
    {
        DWORD Before;
        DWORD After;
        UINT Flags;
        BOOL Fits;
    } Tests[] =
    {
        { WS_POPUP, WS_OVERLAPPEDWINDOW, FRAME_ONLY, TRUE },
        { WS_POPUP, WS_OVERLAPPEDWINDOW, FRAME_ONLY | SWP_NOSENDCHANGING, TRUE },
        { WS_POPUP, WS_OVERLAPPEDWINDOW, FRAME_ONLY & ~SWP_FRAMECHANGED, FALSE },
        { WS_POPUP, WS_OVERLAPPEDWINDOW & ~WS_MAXIMIZEBOX, FRAME_ONLY, FALSE },
        { WS_POPUP, WS_OVERLAPPEDWINDOW & ~WS_THICKFRAME, FRAME_ONLY, TRUE },
        { WS_POPUP, WS_POPUP | WS_THICKFRAME | WS_MAXIMIZEBOX, FRAME_ONLY, FALSE },
        { WS_POPUP, WS_POPUP | WS_DLGFRAME | WS_MAXIMIZEBOX, FRAME_ONLY, FALSE },
        { WS_POPUP | WS_CAPTION, WS_OVERLAPPEDWINDOW, FRAME_ONLY, TRUE },
        { WS_OVERLAPPEDWINDOW, WS_POPUP, FRAME_ONLY, FALSE },
        { WS_OVERLAPPEDWINDOW, WS_OVERLAPPEDWINDOW, FRAME_ONLY, FALSE },
    };
    RECT Before, Rect, Client;
    HWND Window;
    UINT i;

    for (i = 0; i < _countof(Tests); i++)
    {
        Window = CreateMaximized(Tests[i].Before);
        if (!Window)
            continue;
        GetWindowRect(Window, &Before);
        SetWindowLongW(Window, GWL_STYLE, Tests[i].After | WS_VISIBLE | WS_MAXIMIZE);
        s_cChanged = 0;
        ZeroMemory(&s_Changed, sizeof(s_Changed));
        ZeroMemory(&s_Calc, sizeof(s_Calc));
        ok(SetWindowPos(Window, NULL, 0, 0, 0, 0, Tests[i].Flags), "SetWindowPos failed, error %lu\n", GetLastError());
        GetWindowRect(Window, &Rect);
        GetClientRect(Window, &Client);
        trace("%u: %08lx to %08lx flags %x: %ld,%ld-%ld,%ld client %ldx%ld, %ld changed, flags %x %d,%d %dx%d\n", i,
              Tests[i].Before, Tests[i].After, Tests[i].Flags, Rect.left, Rect.top, Rect.right, Rect.bottom,
              Client.right, Client.bottom, s_cChanged, s_Changed.flags, s_Changed.x, s_Changed.y, s_Changed.cx,
              s_Changed.cy);
        if (Tests[i].Fits)
            CheckRect(Window, &s_Work, Sizing, "Frame changed", Tests[i].After);
        else
            CheckRect(Window, &Before, 0, "Frame changed", Tests[i].After);
        if (Tests[i].Flags & SWP_FRAMECHANGED)
        {
            ok(s_cChanged == 1, "Style %08lx: %ld WM_WINDOWPOSCHANGED\n", Tests[i].After, s_cChanged);
            ok((s_Changed.flags & (SWP_NOMOVE | SWP_NOSIZE)) == (SWP_NOMOVE | SWP_NOSIZE), "Style %08lx: flags %x\n",
               Tests[i].After, s_Changed.flags);
            ok(s_Changed.x == Rect.left && s_Changed.y == Rect.top && s_Changed.cx == Rect.right - Rect.left &&
               s_Changed.cy == Rect.bottom - Rect.top, "Style %08lx: notified %d,%d %dx%d\n", Tests[i].After,
               s_Changed.x, s_Changed.y, s_Changed.cx, s_Changed.cy);
            ok(s_Calc.x == Rect.left && s_Calc.y == Rect.top && s_Calc.cx == Rect.right - Rect.left &&
               s_Calc.cy == Rect.bottom - Rect.top, "Style %08lx: WM_NCCALCSIZE got %d,%d %dx%d\n", Tests[i].After,
               s_Calc.x, s_Calc.y, s_Calc.cx, s_Calc.cy);
        }
        ok(IsZoomed(Window), "Style %08lx: the window is no longer maximized\n", Tests[i].After);
        DestroyWindow(Window);
    }
}

START_TEST(MaximizedFrameChange)
{
    WNDCLASSW Class = { 0, FrameProc, 0, 0, GetModuleHandleW(NULL), NULL, NULL, NULL, NULL, L"MaximizedFrameChange" };
    RECT Original;

    ok(SystemParametersInfoW(SPI_GETWORKAREA, 0, &Original, 0), "SPI_GETWORKAREA failed, error %lu\n", GetLastError());
    SetRect(&s_Monitor, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
    s_Work = Original;
    s_Work.bottom -= 50;
    ok(SystemParametersInfoW(SPI_SETWORKAREA, 0, &s_Work, 0), "SPI_SETWORKAREA failed, error %lu\n", GetLastError());
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed, error %lu\n", GetLastError());

    TestFrameSize();
    TestFrameChange();

    UnregisterClassW(L"MaximizedFrameChange", GetModuleHandleW(NULL));
    SystemParametersInfoW(SPI_SETWORKAREA, 0, &Original, 0);
}
