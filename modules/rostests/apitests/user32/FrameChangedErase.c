/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test what SWP_FRAMECHANGED repaints in a window and its children
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static HWND Host, Line;
static LONG HostErase, HostNcPaint, HostPaint, LineNcPaint;
static RECT HostEraseBox;

static void PumpMessages(void)
{
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&Msg);
        DispatchMessageW(&Msg);
    }
}

static LRESULT CALLBACK WndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    if (hWnd == Host && uMsg == WM_ERASEBKGND)
    {
        RECT Box;

        HostErase++;
        GetClipBox((HDC)wParam, &Box);
        UnionRect(&HostEraseBox, &HostEraseBox, &Box);
    }
    else if (hWnd == Host && uMsg == WM_NCPAINT)
        HostNcPaint++;
    else if (hWnd == Host && uMsg == WM_PAINT)
        HostPaint++;
    else if (hWnd == Line && uMsg == WM_NCPAINT)
        LineNcPaint++;
    return DefWindowProcW(hWnd, uMsg, wParam, lParam);
}

static void Reset(void)
{
    HostErase = HostNcPaint = HostPaint = LineNcPaint = 0;
    SetRectEmpty(&HostEraseBox);
}

START_TEST(FrameChangedErase)
{
    WNDCLASSW Class;
    RECT LineRect, Client;

    ZeroMemory(&Class, sizeof(Class));
    Class.lpfnWndProc = WndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hbrBackground = GetStockObject(WHITE_BRUSH);
    Class.lpszClassName = L"FrameChangedErase";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed with %lu\n", GetLastError());

    Host = CreateWindowExW(0, L"FrameChangedErase", L"FrameChangedErase", WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                           200, 150, 300, 200, NULL, NULL, Class.hInstance, NULL);
    Line = CreateWindowExW(WS_EX_STATICEDGE, L"FrameChangedErase", NULL, WS_CHILD | WS_VISIBLE,
                           0, 40, 300, 2, Host, NULL, Class.hInstance, NULL);
    ok(Host != NULL && Line != NULL, "the windows were not created\n");
    if (!Host || !Line)
        return;
    UpdateWindow(Host);
    RedrawWindow(Host, NULL, NULL, RDW_UPDATENOW | RDW_ALLCHILDREN);
    PumpMessages();

    Reset();
    SetWindowPos(Host, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    ok(HostErase == 1, "SWP_FRAMECHANGED sent %ld WM_ERASEBKGND\n", HostErase);
    ok(IsRectEmpty(&HostEraseBox), "SWP_FRAMECHANGED erased (%ld,%ld)-(%ld,%ld) of the client area\n",
       HostEraseBox.left, HostEraseBox.top, HostEraseBox.right, HostEraseBox.bottom);
    ok(HostNcPaint == 1, "SWP_FRAMECHANGED sent %ld WM_NCPAINT\n", HostNcPaint);
    RedrawWindow(Host, NULL, NULL, RDW_UPDATENOW | RDW_ALLCHILDREN);
    PumpMessages();

    Reset();
    DrawMenuBar(Host);
    ok(HostErase == 1, "DrawMenuBar sent %ld WM_ERASEBKGND\n", HostErase);
    ok(IsRectEmpty(&HostEraseBox), "DrawMenuBar erased (%ld,%ld)-(%ld,%ld) of the client area\n",
       HostEraseBox.left, HostEraseBox.top, HostEraseBox.right, HostEraseBox.bottom);
    RedrawWindow(Host, NULL, NULL, RDW_UPDATENOW | RDW_ALLCHILDREN);
    PumpMessages();

    Reset();
    GetWindowRect(Line, &LineRect);
    MapWindowPoints(NULL, Host, (POINT *)&LineRect, 2);
    GetClientRect(Host, &Client);
    IntersectRect(&LineRect, &LineRect, &Client);
    SetWindowPos(Line, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    ok(HostErase == 1, "SWP_FRAMECHANGED on the child sent %ld WM_ERASEBKGND to the parent\n", HostErase);
    ok(EqualRect(&HostEraseBox, &LineRect), "SWP_FRAMECHANGED on the child erased (%ld,%ld)-(%ld,%ld), expected (%ld,%ld)-(%ld,%ld)\n",
       HostEraseBox.left, HostEraseBox.top, HostEraseBox.right, HostEraseBox.bottom,
       LineRect.left, LineRect.top, LineRect.right, LineRect.bottom);
    Reset();
    RedrawWindow(Host, NULL, NULL, RDW_UPDATENOW | RDW_ALLCHILDREN);
    PumpMessages();
    ok(LineNcPaint == 1, "the child got %ld WM_NCPAINT after its frame changed\n", LineNcPaint);

    DestroyWindow(Host);
    UnregisterClassW(L"FrameChangedErase", Class.hInstance);
}
