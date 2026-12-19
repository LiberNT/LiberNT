/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test what SWP_FRAMECHANGED repaints in a window and its children
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static HWND Host, Line, First, Second;
static LONG HostErase, HostNcPaint, HostPaint, LineNcPaint, FirstNcPaint;
static RECT HostEraseBox, FirstEraseBox, SecondEraseBox;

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
    else if (hWnd == First && uMsg == WM_NCPAINT)
        FirstNcPaint++;
    else if ((hWnd == First || hWnd == Second) && uMsg == WM_ERASEBKGND)
    {
        RECT Box;

        GetClipBox((HDC)wParam, &Box);
        UnionRect(hWnd == First ? &FirstEraseBox : &SecondEraseBox, hWnd == First ? &FirstEraseBox : &SecondEraseBox,
                  &Box);
    }
    return DefWindowProcW(hWnd, uMsg, wParam, lParam);
}

static void Reset(void)
{
    HostErase = HostNcPaint = HostPaint = LineNcPaint = FirstNcPaint = 0;
    SetRectEmpty(&HostEraseBox);
    SetRectEmpty(&FirstEraseBox);
    SetRectEmpty(&SecondEraseBox);
}

static void GetFrameInSibling(RECT *Box)
{
    RECT Window, Client, SiblingClient;
    HRGN Frame, Inner, Sibling;

    SetRectEmpty(Box);
    GetWindowRect(First, &Window);
    GetClientRect(First, &Client);
    MapWindowPoints(First, NULL, (POINT *)&Client, 2);
    GetClientRect(Second, &SiblingClient);
    MapWindowPoints(Second, NULL, (POINT *)&SiblingClient, 2);
    Frame = CreateRectRgnIndirect(&Window);
    Inner = CreateRectRgnIndirect(&Client);
    Sibling = CreateRectRgnIndirect(&SiblingClient);
    ok(Frame && Inner && Sibling, "CreateRectRgnIndirect failed\n");
    if (Frame && Inner && Sibling &&
        CombineRgn(Frame, Frame, Inner, RGN_DIFF) != ERROR &&
        CombineRgn(Frame, Frame, Sibling, RGN_AND) != ERROR &&
        GetRgnBox(Frame, Box) != ERROR)
    {
        OffsetRect(Box, -SiblingClient.left, -SiblingClient.top);
    }
    if (Frame)
        DeleteObject(Frame);
    if (Inner)
        DeleteObject(Inner);
    if (Sibling)
        DeleteObject(Sibling);
}

static void TestSiblings(PCSTR Name, DWORD HostStyle, DWORD ChildStyle, int SecondLeft, BOOL SiblingSeesFrame)
{
    HINSTANCE Instance = GetModuleHandleW(NULL);
    RECT Expected;

    Host = CreateWindowExW(0, L"FrameChangedErase", L"FrameChangedErase",
                           WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE | HostStyle, 200, 150, 300, 200, NULL, NULL,
                           Instance, NULL);
    ok(Host != NULL, "%s: the parent was not created: %lu\n", Name, GetLastError());
    if (!Host)
        return;
    First = CreateWindowExW(0, L"FrameChangedErase", NULL, WS_CHILD | WS_VISIBLE | WS_BORDER | ChildStyle,
                            10, 60, 120, 24, Host, NULL, Instance, NULL);
    Second = CreateWindowExW(0, L"FrameChangedErase", NULL, WS_CHILD | WS_VISIBLE | WS_BORDER | ChildStyle,
                             SecondLeft, 60, 120, 24, Host, NULL, Instance, NULL);
    ok(First != NULL && Second != NULL, "%s: the children were not created: %lu\n", Name, GetLastError());
    if (First && Second)
    {
        UpdateWindow(Host);
        RedrawWindow(Host, NULL, NULL, RDW_UPDATENOW | RDW_ALLCHILDREN);
        PumpMessages();
        if (SiblingSeesFrame)
        {
            GetFrameInSibling(&Expected);
            ok(!IsRectEmpty(&Expected), "%s: the child's frame does not reach the sibling's client area\n", Name);
        }
        else
        {
            SetRectEmpty(&Expected);
        }

        Reset();
        ok(SetWindowPos(First, NULL, 0, 0, 0, 0,
                        SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED),
           "%s: SetWindowPos failed: %lu\n", Name, GetLastError());
        RedrawWindow(Host, NULL, NULL, RDW_UPDATENOW | RDW_ALLCHILDREN);
        PumpMessages();
        ok(FirstNcPaint == 1, "%s: the child got %ld WM_NCPAINT after its frame changed\n", Name, FirstNcPaint);
        ok(IsRectEmpty(&FirstEraseBox), "%s: the child's client area (%ld,%ld)-(%ld,%ld) was erased\n", Name,
           FirstEraseBox.left, FirstEraseBox.top, FirstEraseBox.right, FirstEraseBox.bottom);
        ok(EqualRect(&SecondEraseBox, &Expected),
           "%s: the sibling's client area (%ld,%ld)-(%ld,%ld) was erased, expected (%ld,%ld)-(%ld,%ld)\n", Name,
           SecondEraseBox.left, SecondEraseBox.top, SecondEraseBox.right, SecondEraseBox.bottom,
           Expected.left, Expected.top, Expected.right, Expected.bottom);
    }
    DestroyWindow(Host);
    Host = First = Second = NULL;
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
    Host = Line = NULL;

    TestSiblings("overlapping", 0, 0, 75, TRUE);
    TestSiblings("separate", 0, 0, 150, FALSE);
    TestSiblings("clipped parent", WS_CLIPCHILDREN, 0, 75, TRUE);
    TestSiblings("clipped children", 0, WS_CLIPSIBLINGS, 75, FALSE);

    UnregisterClassW(L"FrameChangedErase", Class.hInstance);
}
