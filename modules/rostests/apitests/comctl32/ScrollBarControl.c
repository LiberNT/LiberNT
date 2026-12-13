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

START_TEST(ScrollBarControl)
{
    InitCommonControls();
    TestClass();
    TestScrollApis();
}
