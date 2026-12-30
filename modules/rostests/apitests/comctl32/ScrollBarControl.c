/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the scroll bar control of common controls version 6
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "wine/test.h"

#include <windows.h>
#include <commctrl.h>
#include <oleacc.h>
#include <libernt/lntspi.h>

static WNDPROC OldProc;
static UINT Seen[16];
static UINT SeenCount;

static LRESULT CALLBACK
RecordProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    if (Msg >= SBM_SETPOS && Msg <= SBM_GETSCROLLBARINFO && SeenCount < ARRAYSIZE(Seen))
        Seen[SeenCount++] = Msg;
    return CallWindowProcW(OldProc, hWnd, Msg, wParam, lParam);
}

static BOOL
SawMessage(UINT Msg)
{
    UINT i;

    for (i = 0; i < SeenCount; i++)
    {
        if (Seen[i] == Msg)
            return TRUE;
    }
    return FALSE;
}

static void
TestClass(void)
{
    WNDCLASSEXW Class = { sizeof(Class) };
    WCHAR Name[64];
    HWND hWnd;

    ok(GetClassInfoExW(NULL, L"ScrollBar", &Class), "GetClassInfoExW failed\n");
    ok_hex(Class.style, CS_PARENTDC | CS_DBLCLKS | CS_HREDRAW | CS_VREDRAW | CS_GLOBALCLASS);
    ok(Class.hInstance == NULL, "hInstance %p\n", Class.hInstance);

    hWnd = CreateWindowExW(0, L"ScrollBar", NULL, SBS_HORZ, 0, 0, 100, 20, NULL, NULL, NULL, NULL);
    ok(hWnd != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (!hWnd)
        return;
    ok_int(RealGetWindowClassW(hWnd, Name, ARRAYSIZE(Name)), 9);
    ok(!wcscmp(Name, L"ScrollBar"), "RealGetWindowClassW returned %ls\n", Name);
    ok_hex((ULONG)SendMessageW(hWnd, WM_GETOBJECT, 0, OBJID_QUERYCLASSNAMEIDX), 0x1000a);
    DestroyWindow(hWnd);
}

static void
TestScrollApis(void)
{
    SCROLLINFO Info = { sizeof(Info) };
    SCROLLBARINFO BarInfo = { sizeof(BarInfo) };
    SCROLLBARINFO Message;
    HWND hParent, hWnd;
    BOOL Ret;

    hParent = CreateWindowExW(0, L"Static", NULL, WS_POPUP | WS_VISIBLE, 10, 10, 200, 100, NULL, NULL, NULL, NULL);
    ok(hParent != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    hWnd = CreateWindowExW(0, L"ScrollBar", NULL, WS_CHILD | WS_VISIBLE | SBS_HORZ, 0, 0, 150, 20, hParent, NULL, NULL, NULL);
    ok(hWnd != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (!hParent || !hWnd)
        return;

    OldProc = (WNDPROC)SetWindowLongPtrW(hWnd, GWLP_WNDPROC, (LONG_PTR)RecordProc);

    SeenCount = 0;
    Info.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    Info.nMin = 0;
    Info.nMax = 100;
    Info.nPage = 10;
    Info.nPos = 20;
    ok_int(SetScrollInfo(hWnd, SB_CTL, &Info, FALSE), 20);
    ok(SawMessage(SBM_SETSCROLLINFO), "SetScrollInfo did not send SBM_SETSCROLLINFO\n");

    SeenCount = 0;
    ZeroMemory(&Info, sizeof(Info));
    Info.cbSize = sizeof(Info);
    Info.fMask = SIF_ALL;
    ok(GetScrollInfo(hWnd, SB_CTL, &Info), "GetScrollInfo failed\n");
    ok(SawMessage(SBM_GETSCROLLINFO), "GetScrollInfo did not send SBM_GETSCROLLINFO\n");
    ok_int(Info.nMin, 0);
    ok_int(Info.nMax, 100);
    ok_int(Info.nPage, 10);
    ok_int(Info.nPos, 20);
    ok_int(GetScrollPos(hWnd, SB_CTL), 20);
    ok_int((int)SendMessageW(hWnd, SBM_GETPOS, 0, 0), 20);

    SeenCount = 0;
    Ret = GetScrollBarInfo(hWnd, OBJID_CLIENT, &BarInfo);
    ok(Ret, "GetScrollBarInfo failed, error %lu\n", GetLastError());
    ok(SawMessage(SBM_GETSCROLLBARINFO), "GetScrollBarInfo did not send SBM_GETSCROLLBARINFO\n");
    ok_hex(BarInfo.rgstate[0], 0);
    ok_hex(BarInfo.rgstate[1], 0);
    ok_hex(BarInfo.rgstate[3], 0);
    ok_hex(BarInfo.rgstate[5], 0);
    ZeroMemory(&Message, sizeof(Message));
    Message.cbSize = sizeof(Message);
    ok(SendMessageW(hWnd, SBM_GETSCROLLBARINFO, 0, (LPARAM)&Message), "SBM_GETSCROLLBARINFO failed\n");
    ok(EqualRect(&Message.rcScrollBar, &BarInfo.rcScrollBar), "rcScrollBar %s, message %s\n",
       wine_dbgstr_rect(&BarInfo.rcScrollBar), wine_dbgstr_rect(&Message.rcScrollBar));

    SeenCount = 0;
    SetLastError(0xdeadbeef);
    Ret = EnableScrollBar(hWnd, SB_CTL, ESB_DISABLE_BOTH);
    ok(!Ret, "EnableScrollBar succeeded\n");
    ok(!SawMessage(SBM_ENABLE_ARROWS), "EnableScrollBar sent SBM_ENABLE_ARROWS\n");
    ok(IsWindowEnabled(hWnd), "scroll bar disabled\n");

    ok(SendMessageW(hWnd, SBM_ENABLE_ARROWS, ESB_DISABLE_BOTH, 0), "SBM_ENABLE_ARROWS failed\n");
    ok(IsWindowEnabled(hWnd), "scroll bar disabled\n");
    ZeroMemory(&BarInfo, sizeof(BarInfo));
    BarInfo.cbSize = sizeof(BarInfo);
    ok(GetScrollBarInfo(hWnd, OBJID_CLIENT, &BarInfo), "GetScrollBarInfo failed\n");
    ok_hex(BarInfo.rgstate[0], STATE_SYSTEM_UNAVAILABLE);
    ok_hex(BarInfo.rgstate[1], STATE_SYSTEM_UNAVAILABLE);
    ok_hex(BarInfo.rgstate[3], 0);
    ok_hex(BarInfo.rgstate[5], STATE_SYSTEM_UNAVAILABLE);

    DestroyWindow(hWnd);
    DestroyWindow(hParent);
}

static WNDPROC OldParentProc;
static UINT ScrollCodes[16];
static UINT ScrollCount;

static LRESULT CALLBACK
ParentProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    if ((Msg == WM_HSCROLL || Msg == WM_VSCROLL) && ScrollCount < ARRAYSIZE(ScrollCodes))
        ScrollCodes[ScrollCount++] = LOWORD(wParam);
    return CallWindowProcW(OldParentProc, hWnd, Msg, wParam, lParam);
}

/* The button is up again before the control waits for it */
static UINT
FirstScrollCode(HWND hWnd, INT x, INT y)
{
    ScrollCount = 0;
    PostMessageW(hWnd, WM_LBUTTONUP, 0, MAKELPARAM(x, y));
    SendMessageW(hWnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y));
    return ScrollCount ? ScrollCodes[0] : ~0u;
}

static void
TestNoArrows(void)
{
    LNTSCROLLMETRICS Saved = { sizeof(Saved) }, Metrics = { sizeof(Metrics), TRUE, 0 };
    SCROLLINFO Info = { sizeof(Info), SIF_RANGE | SIF_PAGE | SIF_POS, 0, 99, 50, 0 };
    HWND hParent, hWnd;
    INT Vertical;

    if (!SystemParametersInfoW(SPI_GETLNTSCROLLMETRICS, 0, &Saved, 0))
    {
        skip("No LiberNT scroll metrics\n");
        return;
    }
    ok(SystemParametersInfoW(SPI_SETLNTSCROLLMETRICS, 0, &Metrics, 0), "SPI_SETLNTSCROLLMETRICS failed, error %lu\n",
       GetLastError());

    hParent = CreateWindowExW(0, L"Static", NULL, WS_POPUP | WS_VISIBLE, 10, 10, 250, 250, NULL, NULL, NULL, NULL);
    ok(hParent != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    OldParentProc = (WNDPROC)SetWindowLongPtrW(hParent, GWLP_WNDPROC, (LONG_PTR)ParentProc);

    for (Vertical = 0; Vertical < 2; Vertical++)
    {
        hWnd = CreateWindowExW(0, L"ScrollBar", NULL, WS_CHILD | WS_VISIBLE | (Vertical ? SBS_VERT : SBS_HORZ), 0, 0,
                               Vertical ? 20 : 200, Vertical ? 200 : 20, hParent, NULL, NULL, NULL);
        ok(hWnd != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());

        /* Without arrows the thumb of a bar at its start is at 0 */
        Info.nPos = 0;
        SetScrollInfo(hWnd, SB_CTL, &Info, TRUE);
        ok_int(FirstScrollCode(hWnd, Vertical ? 10 : 50, Vertical ? 50 : 10), SB_THUMBTRACK);
        ok_int(FirstScrollCode(hWnd, Vertical ? 10 : 150, Vertical ? 150 : 10), SB_PAGEDOWN);

        Info.nPos = 50;
        SetScrollInfo(hWnd, SB_CTL, &Info, TRUE);
        ok_int(FirstScrollCode(hWnd, Vertical ? 10 : 50, Vertical ? 50 : 10), SB_PAGEUP);
        ok_int(FirstScrollCode(hWnd, Vertical ? 10 : 150, Vertical ? 150 : 10), SB_THUMBTRACK);
        DestroyWindow(hWnd);
    }

    DestroyWindow(hParent);
    SystemParametersInfoW(SPI_SETLNTSCROLLMETRICS, 0, &Saved, 0);
}

START_TEST(ScrollBarControl)
{
    InitCommonControls();
    TestClass();
    TestScrollApis();
    TestNoArrows();
}
