/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a frame change or resize which moves the client area inside the window
 *              moves the old client bits and pending invalid areas with it
 * COPYRIGHT:   Copyright 2026 Sabaoon <sabaoongfx@gmail.com>
 */

#include "precomp.h"

#define FC_CLASS L"FrameChangeUpdateRegion"
#define FC_INSET_CLASS L"FrameChangeUpdateRegionInset"

static int g_Inset;

static LRESULT CALLBACK InsetProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    if (Msg == WM_NCCALCSIZE)
    {
        RECT *Rect = (RECT *)lParam;

        Rect->left += 5;
        Rect->top += g_Inset;
        return 0;
    }
    return DefWindowProcW(hWnd, Msg, wParam, lParam);
}

static void CheckClientMove(BOOL Child, BOOL FrameChanged, PCSTR Name)
{
    HWND Parent, hWnd;
    RECT Pending = {10, 10, 40, 40};
    HRGN Update;
    COLORREF Marker;
    UINT Flags = SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE;
    HDC hdc;

    g_Inset = 20;
    Parent = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, FC_CLASS, L"", WS_POPUP | WS_VISIBLE,
                             100, 100, 500, 400, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Parent != NULL, "%s: CreateWindowExW failed with %lu\n", Name, GetLastError());
    if (!Parent)
        return;
    if (Child)
        hWnd = CreateWindowExW(0, FC_INSET_CLASS, L"", WS_CHILD | WS_VISIBLE,
                               10, 10, 200, 150, Parent, NULL, GetModuleHandleW(NULL), NULL);
    else
        hWnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, FC_INSET_CLASS, L"", WS_POPUP | WS_VISIBLE,
                               120, 120, 200, 150, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(hWnd != NULL, "%s: CreateWindowExW failed with %lu\n", Name, GetLastError());
    if (!hWnd)
    {
        DestroyWindow(Parent);
        return;
    }
    UpdateWindow(Parent);
    UpdateWindow(hWnd);
    ValidateRect(hWnd, NULL);

    hdc = GetDC(hWnd);
    SetPixel(hdc, 0, 0, RGB(255, 0, 0));
    SetPixel(hdc, 50, 50, RGB(0, 0, 255));
    ReleaseDC(hWnd, hdc);
    InvalidateRect(hWnd, &Pending, FALSE);

    g_Inset = 40;
    if (FrameChanged)
        Flags |= SWP_FRAMECHANGED;
    ok(SetWindowPos(hWnd, NULL, 0, 0, 260, 200, Flags), "%s: SetWindowPos failed with %lu\n", Name, GetLastError());

    Update = CreateRectRgn(0, 0, 0, 0);
    GetUpdateRgn(hWnd, Update, FALSE);
    ok(!PtInRegion(Update, 0, 0), "%s: the moved client bits are in the update region\n", Name);
    ok(PtInRegion(Update, 20, 30), "%s: the pending invalid area did not move with the client\n", Name);
    DeleteObject(Update);

    hdc = GetDC(hWnd);
    Marker = GetPixel(hdc, 0, 0);
    ok(Marker == RGB(255, 0, 0), "%s: the client origin pixel did not move (%06lx)\n", Name, Marker);
    Marker = GetPixel(hdc, 50, 50);
    ok(Marker == RGB(0, 0, 255), "%s: the inner client pixel did not move (%06lx)\n", Name, Marker);
    ReleaseDC(hWnd, hdc);

    DestroyWindow(hWnd);
    DestroyWindow(Parent);
}

START_TEST(FrameChangeUpdateRegion)
{
    WNDCLASSW Class;
    HWND hWnd;
    RECT WindowRect, ClientRect, Box;
    POINT ClientOrigin = {0, 0};
    POINT OldOffset, OldSize;
    HRGN Update;
    HDC hdc;
    COLORREF Marker;
    int Kind;

    ZeroMemory(&Class, sizeof(Class));
    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hbrBackground = (HBRUSH)GetStockObject(WHITE_BRUSH);
    Class.lpszClassName = FC_CLASS;
    RegisterClassW(&Class);

    hWnd = CreateWindowW(FC_CLASS, L"FrameChangeUpdateRegion", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                         100, 100, 400, 300, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(hWnd != NULL, "CreateWindowW failed with %lu\n", GetLastError());
    if (!hWnd)
        return;
    UpdateWindow(hWnd);
    ValidateRect(hWnd, NULL);

    GetWindowRect(hWnd, &WindowRect);
    GetClientRect(hWnd, &ClientRect);
    ClientToScreen(hWnd, &ClientOrigin);
    OldOffset.x = ClientOrigin.x - WindowRect.left;
    OldOffset.y = ClientOrigin.y - WindowRect.top;
    ok(OldOffset.x > 0 && OldOffset.y > 0, "The captioned window has client offset %ld,%ld\n",
       OldOffset.x, OldOffset.y);
    hdc = GetDC(hWnd);
    SetPixel(hdc, 0, 0, RGB(255, 0, 0));
    SetPixel(hdc, ClientRect.right - 1, ClientRect.bottom - 1, RGB(0, 0, 255));
    ReleaseDC(hWnd, hdc);
    OldSize.x = ClientRect.right;
    OldSize.y = ClientRect.bottom;

    SetWindowLongPtrW(hWnd, GWL_STYLE, WS_POPUP | WS_VISIBLE);
    ok(SetWindowPos(hWnd, NULL, 0, 0, 600, 450, SWP_FRAMECHANGED | SWP_NOZORDER | SWP_NOACTIVATE),
       "SetWindowPos failed with %lu\n", GetLastError());

    GetClientRect(hWnd, &ClientRect);
    ok(ClientRect.right == 600 && ClientRect.bottom == 450, "The client is %ldx%ld\n",
       ClientRect.right, ClientRect.bottom);

    /* Read before any WM_PAINT is dispatched */
    Update = CreateRectRgn(0, 0, 0, 0);
    Kind = GetUpdateRgn(hWnd, Update, FALSE);
    ok(Kind == SIMPLEREGION || Kind == COMPLEXREGION, "GetUpdateRgn returned %d\n", Kind);
    GetRgnBox(Update, &Box);
    ok(Box.left == 0 && Box.top == 0 && Box.right == 600 && Box.bottom == 450,
       "The update region box is %ld,%ld-%ld,%ld\n", Box.left, Box.top, Box.right, Box.bottom);
    ok(PtInRegion(Update, OldSize.x + 2, 2), "The new strip on the right is not in the update region\n");
    ok(PtInRegion(Update, 2, OldSize.y + 2), "The new strip at the bottom is not in the update region\n");
    ok(PtInRegion(Update, 590, 440), "The new area is not in the update region\n");
    ok(!PtInRegion(Update, 0, 0), "The moved client bits at the new origin are in the update region\n");
    ok(!PtInRegion(Update, OldSize.x - 1, OldSize.y - 1), "The moved client bits at the new corner are in the update region\n");

    hdc = GetDC(hWnd);
    Marker = GetPixel(hdc, 0, 0);
    ok(Marker == RGB(255, 0, 0), "The old client origin pixel did not move to the new origin (%06lx)\n", Marker);
    Marker = GetPixel(hdc, OldSize.x - 1, OldSize.y - 1);
    ok(Marker == RGB(0, 0, 255), "The old client corner pixel did not move to the new position (%06lx)\n", Marker);
    ReleaseDC(hWnd, hdc);

    DeleteObject(Update);
    DestroyWindow(hWnd);

    Class.lpfnWndProc = InsetProc;
    Class.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    Class.lpszClassName = FC_INSET_CLASS;
    RegisterClassW(&Class);

    CheckClientMove(FALSE, FALSE, "top-level resize");
    CheckClientMove(FALSE, TRUE, "top-level frame change");
    CheckClientMove(TRUE, FALSE, "child resize");
    CheckClientMove(TRUE, TRUE, "child frame change");

    UnregisterClassW(FC_INSET_CLASS, GetModuleHandleW(NULL));
    UnregisterClassW(FC_CLASS, GetModuleHandleW(NULL));
}
