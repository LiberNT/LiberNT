/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests when replacing the selection scrolls a rich edit control
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <wingdi.h>
#include <winuser.h>
#include <richedit.h>

static const char NineLines[] = "{\\rtf 1\\par 2\\par 3\\par 4\\par 5\\par 6\\par 7\\par 8\\par 9\\par}";

static INT
ScrollAfterSetText(HWND Parent, BOOL Focus, INT Op, DWORD Extra, BOOL *HadFocus)
{
    SETTEXTEX SetText = { ST_SELECTION, CP_ACP };
    SCROLLINFO Info = { sizeof(Info), SIF_ALL };
    HWND hWnd;

    hWnd = CreateWindowExA(0, RICHEDIT_CLASS20A, NULL,
                           ES_MULTILINE | WS_VSCROLL | WS_VISIBLE | Extra | (Parent ? WS_CHILD : WS_POPUP),
                           0, 0, 200, 60, Parent, NULL, NULL, NULL);
    ok(hWnd != NULL, "CreateWindowExA failed: %lu\n", GetLastError());
    if (!hWnd)
        return -1;
    if (Focus)
        SetFocus(hWnd);
    *HadFocus = (GetFocus() == hWnd);
    if (Op == 1)
        SendMessageA(hWnd, EM_REPLACESEL, FALSE, (LPARAM)"1\r2\r3\r4\r5\r6\r7\r8\r9\r");
    else if (Op == 0)
        SendMessageA(hWnd, EM_SETTEXTEX, (WPARAM)&SetText, (LPARAM)NineLines);
    else
    {
        SendMessageA(hWnd, WM_SETTEXT, 0, (LPARAM)"1\r2\r3\r4\r5\r6\r7\r8\r9\r");
        SendMessageA(hWnd, EM_SETSEL, 18, 18);
    }
    GetScrollInfo(hWnd, SB_VERT, &Info);
    DestroyWindow(hWnd);
    return Info.nPos;
}

START_TEST(SelectionScroll)
{
    HWND Parent;
    BOOL HadFocus;
    INT Pos;
    UINT i;

    LoadLibraryA("riched20.dll");
    Parent = CreateWindowExA(0, "STATIC", NULL, WS_POPUP | WS_VISIBLE, 0, 0, 200, 60, NULL, NULL, NULL, NULL);
    ok(Parent != NULL, "CreateWindowExA failed: %lu\n", GetLastError());
    for (i = 0; i < 24; i++)
    {
        DWORD Extra = (i & 4) ? ES_NOHIDESEL : 0;
        Pos = ScrollAfterSetText((i & 1) ? NULL : Parent, (i & 2) != 0, i / 8, Extra, &HadFocus);
        if (!HadFocus && !Extra)
            ok(Pos == 0, "case %u: unfocused control scrolled to %d\n", i, Pos);
        else
            ok(Pos > 0, "case %u: focus %d nohidesel %d did not scroll\n", i, HadFocus, Extra != 0);
    }
    DestroyWindow(Parent);
}
