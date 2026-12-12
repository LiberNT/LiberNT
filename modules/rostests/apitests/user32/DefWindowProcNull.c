/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests DefWindowProc with a NULL window handle
 * COPYRIGHT:   Copyright 2026 Anton Gerber <cagerber@gmail.com>
 */

#include "precomp.h"

typedef struct _NULL_DEFWND_MESSAGE
{
    UINT Msg;
    WPARAM wParam;
    LPARAM lParam;
} NULL_DEFWND_MESSAGE;

static void
TestMessage(BOOL Ansi, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    LRESULT Result;

    SetLastError(0xdeadbeef);
    Result = Ansi ? DefWindowProcA(NULL, Msg, wParam, lParam)
                  : DefWindowProcW(NULL, Msg, wParam, lParam);
    ok(Result == 0, "%c 0x%04x: Result = %p\n", Ansi ? 'A' : 'W', Msg, (PVOID)Result);
    ok(GetLastError() == ERROR_INVALID_WINDOW_HANDLE, "%c 0x%04x: GetLastError() = %lu\n",
       Ansi ? 'A' : 'W', Msg, GetLastError());
}

static void
TestBuffers(BOOL Ansi)
{
    RECT Rect = { 10, 20, 110, 220 };
    NCCALCSIZE_PARAMS Params;
    WINDOWPOS Pos;
    MINMAXINFO MinMax;
    CREATESTRUCTW Create;
    WCHAR Text[16];
    ULONG i;

    TestMessage(Ansi, WM_NCCALCSIZE, FALSE, (LPARAM)&Rect);
    ok(Rect.left == 10 && Rect.top == 20 && Rect.right == 110 && Rect.bottom == 220,
       "%c: NCCALCSIZE rect changed to %ld,%ld,%ld,%ld\n", Ansi ? 'A' : 'W',
       Rect.left, Rect.top, Rect.right, Rect.bottom);

    ZeroMemory(&Pos, sizeof(Pos));
    ZeroMemory(&Params, sizeof(Params));
    Params.rgrc[0] = Params.rgrc[1] = Params.rgrc[2] = Rect;
    Params.lppos = &Pos;
    TestMessage(Ansi, WM_NCCALCSIZE, TRUE, (LPARAM)&Params);
    ok(EqualRect(&Params.rgrc[0], &Rect), "%c: NCCALCSIZE rgrc[0] changed\n", Ansi ? 'A' : 'W');

    ZeroMemory(&Create, sizeof(Create));
    Create.lpszName = L"x";
    TestMessage(Ansi, WM_NCCREATE, 0, (LPARAM)&Create);

    FillMemory(Text, sizeof(Text), 0x41);
    TestMessage(Ansi, WM_GETTEXT, ARRAYSIZE(Text), (LPARAM)Text);
    for (i = 0; i < ARRAYSIZE(Text); i++)
    {
        if (Text[i] != 0x4141)
            break;
    }
    ok(i == ARRAYSIZE(Text), "%c: WM_GETTEXT wrote the buffer at %lu\n", Ansi ? 'A' : 'W', i);

    TestMessage(Ansi, WM_SETTEXT, 0, Ansi ? (LPARAM)"abc" : (LPARAM)L"abc");

    ZeroMemory(&Pos, sizeof(Pos));
    TestMessage(Ansi, WM_WINDOWPOSCHANGING, 0, (LPARAM)&Pos);
    ok(Pos.flags == 0, "%c: WM_WINDOWPOSCHANGING flags = 0x%x\n", Ansi ? 'A' : 'W', Pos.flags);
    TestMessage(Ansi, WM_WINDOWPOSCHANGED, 0, (LPARAM)&Pos);

    FillMemory(&MinMax, sizeof(MinMax), 0x11);
    TestMessage(Ansi, WM_GETMINMAXINFO, 0, (LPARAM)&MinMax);
    ok(MinMax.ptReserved.x == 0x11111111 && MinMax.ptMaxTrackSize.y == 0x11111111,
       "%c: WM_GETMINMAXINFO wrote the structure\n", Ansi ? 'A' : 'W');
}

START_TEST(DefWindowProcNull)
{
    static const NULL_DEFWND_MESSAGE Messages[] =
    {
        { WM_DEVICECHANGE, 0, 0 },
        { WM_GETTEXTLENGTH, 0, 0 },
        { WM_SYSCOMMAND, SC_CLOSE, 0 },
        { WM_CLOSE, 0, 0 },
        { WM_SHOWWINDOW, TRUE, 0 },
        { WM_SETCURSOR, 0, MAKELPARAM(HTCLIENT, WM_MOUSEMOVE) },
        { WM_NCHITTEST, 0, 0 },
        { WM_GETICON, ICON_SMALL, 0 },
        { WM_SETICON, ICON_SMALL, 0 },
        { WM_QUERYUISTATE, 0, 0 },
        { WM_CHANGEUISTATE, MAKEWPARAM(UIS_SET, UISF_HIDEFOCUS), 0 },
        { WM_NCACTIVATE, TRUE, 0 },
        { WM_MOUSEACTIVATE, 0, MAKELPARAM(HTCLIENT, WM_LBUTTONDOWN) },
        { WM_PAINT, 0, 0 },
        { WM_NCPAINT, 1, 0 },
        { WM_ACTIVATE, WA_ACTIVE, 0 },
        { WM_SETFOCUS, 0, 0 },
        { WM_SETREDRAW, TRUE, 0 },
        { WM_CANCELMODE, 0, 0 },
        { WM_CONTEXTMENU, 0, -1 },
        { WM_APPCOMMAND, 0, 0 },
        { WM_NCLBUTTONDOWN, HTCAPTION, 0 },
        { WM_NCMOUSEMOVE, HTCAPTION, 0 },
        { WM_SYSCHAR, VK_RETURN, 0 },
        { WM_KEYF1, 0, 0 },
        { WM_HELP, 0, 0 },
        { WM_GETDPISCALEDSIZE, 0, 0 },
        { WM_INPUTLANGCHANGEREQUEST, 0, 0 },
    };
    HDC hdc;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Messages); i++)
    {
        TestMessage(FALSE, Messages[i].Msg, Messages[i].wParam, Messages[i].lParam);
        TestMessage(TRUE, Messages[i].Msg, Messages[i].wParam, Messages[i].lParam);
    }

    hdc = GetDC(NULL);
    ok(hdc != NULL, "GetDC failed\n");
    TestMessage(FALSE, WM_ERASEBKGND, (WPARAM)hdc, 0);
    TestMessage(TRUE, WM_ERASEBKGND, (WPARAM)hdc, 0);
    TestMessage(FALSE, WM_PRINT, (WPARAM)hdc, PRF_NONCLIENT);
    TestMessage(TRUE, WM_PRINT, (WPARAM)hdc, PRF_NONCLIENT);
    ReleaseDC(NULL, hdc);

    TestBuffers(FALSE);
    TestBuffers(TRUE);
}
