/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests which windows a frame change of a child window repaints
 * COPYRIGHT:   Copyright 2026 Sabaoon Ullah <165472223+sabaoongfx@users.noreply.github.com>
 */

#include "precomp.h"

#define FP_CLASS L"FrameChangeParent"
#define FP_CHILD_CLASS L"FrameChangeParentChild"

static HWND Child;
static int NcPaints[2], Erases[2], Paints[2];

static LRESULT CALLBACK CountProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    if (Msg == WM_NCPAINT)
        NcPaints[hWnd == Child]++;
    else if (Msg == WM_ERASEBKGND)
        Erases[hWnd == Child]++;
    else if (Msg == WM_PAINT)
        Paints[hWnd == Child]++;
    return DefWindowProcW(hWnd, Msg, wParam, lParam);
}

static void PumpMessages(void)
{
    MSG msg;

    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&msg);
}

static void CheckParent(PCSTR Name, DWORD ParentStyle, DWORD ChildStyle, BOOL ScrollBar)
{
    SCROLLINFO Info = {sizeof(Info), SIF_RANGE | SIF_PAGE, 0, 1000, 10};
    HWND Parent;
    COLORREF Pixel;
    HDC hdc;

    Parent = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, FP_CLASS, L"", WS_POPUP | WS_VISIBLE | ParentStyle,
                             130, 100, 400, 300, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Parent != NULL, "%s: CreateWindowExW failed with %lu\n", Name, GetLastError());
    if (!Parent)
        return;
    Child = CreateWindowExW(0, FP_CHILD_CLASS, L"", WS_CHILD | WS_VISIBLE | ChildStyle,
                            0, 50, 400, 250, Parent, NULL, GetModuleHandleW(NULL), NULL);
    ok(Child != NULL, "%s: CreateWindowExW failed with %lu\n", Name, GetLastError());
    if (!Child)
    {
        DestroyWindow(Parent);
        return;
    }
    PumpMessages();
    ValidateRect(Parent, NULL);
    ValidateRect(Child, NULL);

    hdc = GetDC(Parent);
    SetPixel(hdc, 20, 20, RGB(255, 0, 0));
    ReleaseDC(Parent, hdc);
    ZeroMemory(NcPaints, sizeof(NcPaints));
    ZeroMemory(Erases, sizeof(Erases));
    ZeroMemory(Paints, sizeof(Paints));

    if (ScrollBar)
        SetScrollInfo(Child, SB_VERT, &Info, TRUE);
    else
        ok(SetWindowPos(Child, NULL, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE),
           "%s: SetWindowPos failed with %lu\n", Name, GetLastError());
    PumpMessages();

    ok(NcPaints[0] == 0, "%s: the parent got %d WM_NCPAINT\n", Name, NcPaints[0]);
    ok(NcPaints[1] == (ScrollBar ? 1 : 0), "%s: the child got %d WM_NCPAINT\n", Name, NcPaints[1]);
    ok(!Erases[0] || Paints[0], "%s: the parent was erased %d times and not painted\n", Name, Erases[0]);
    if (Erases[0] != Paints[0])
        trace("%s: the parent got %d WM_ERASEBKGND and %d WM_PAINT, Windows 11 sends as many\n", Name, Erases[0], Paints[0]);
    if (!ScrollBar)
    {
        ok(Erases[0] == 0, "%s: the parent got %d WM_ERASEBKGND\n", Name, Erases[0]);
        ok(Erases[1] == 0, "%s: the child got %d WM_ERASEBKGND\n", Name, Erases[1]);
        ok(Paints[1] == 0, "%s: the child got %d WM_PAINT\n", Name, Paints[1]);
    }
    hdc = GetDC(Parent);
    Pixel = GetPixel(hdc, 20, 20);
    ReleaseDC(Parent, hdc);
    ok(Pixel == RGB(255, 0, 0), "%s: the parent pixel is %06lx\n", Name, Pixel);

    DestroyWindow(Parent);
    PumpMessages();
    Child = NULL;
}

static void CheckTopLevel(PCSTR Name, DWORD Style)
{
    int Framed = (Style & WS_CAPTION) ? 1 : 0;
    COLORREF Pixel;
    HWND hWnd;
    HDC hdc;

    hWnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, FP_CLASS, L"", WS_POPUP | WS_VISIBLE | Style,
                           130, 100, 400, 300, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(hWnd != NULL, "%s: CreateWindowExW failed with %lu\n", Name, GetLastError());
    if (!hWnd)
        return;
    PumpMessages();
    ValidateRect(hWnd, NULL);
    hdc = GetDC(hWnd);
    SetPixel(hdc, 20, 20, RGB(255, 0, 0));
    ReleaseDC(hWnd, hdc);
    ZeroMemory(NcPaints, sizeof(NcPaints));
    ZeroMemory(Erases, sizeof(Erases));
    ZeroMemory(Paints, sizeof(Paints));

    ok(SetWindowPos(hWnd, NULL, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE),
       "%s: SetWindowPos failed with %lu\n", Name, GetLastError());
    PumpMessages();

    if (Framed)
        ok(NcPaints[0] == 1, "%s: the window got %d WM_NCPAINT\n", Name, NcPaints[0]);
    else if (NcPaints[0])
        trace("%s: the window got %d WM_NCPAINT, Windows 11 sends none without a frame\n", Name, NcPaints[0]);
    ok(Erases[0] == Framed, "%s: the window got %d WM_ERASEBKGND\n", Name, Erases[0]);
    ok(Paints[0] == 0, "%s: the window got %d WM_PAINT\n", Name, Paints[0]);
    hdc = GetDC(hWnd);
    Pixel = GetPixel(hdc, 20, 20);
    ReleaseDC(hWnd, hdc);
    ok(Pixel == RGB(255, 0, 0), "%s: the window pixel is %06lx\n", Name, Pixel);
    DestroyWindow(hWnd);
    PumpMessages();
}

START_TEST(FrameChangeParent)
{
    WNDCLASSW Class;

    ZeroMemory(&Class, sizeof(Class));
    Class.lpfnWndProc = CountProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hbrBackground = (HBRUSH)GetStockObject(WHITE_BRUSH);
    Class.lpszClassName = FP_CLASS;
    RegisterClassW(&Class);
    Class.lpszClassName = FP_CHILD_CLASS;
    RegisterClassW(&Class);

    CheckParent("plain", 0, 0, FALSE);
    CheckParent("clipping parent", WS_CLIPCHILDREN, 0, FALSE);
    CheckParent("clipping child", WS_CLIPCHILDREN, WS_CLIPCHILDREN, FALSE);
    CheckParent("clipped sibling", WS_CLIPCHILDREN, WS_CLIPSIBLINGS, FALSE);
    CheckParent("plain, scroll bar", 0, 0, TRUE);
    CheckParent("clipping parent, scroll bar", WS_CLIPCHILDREN, 0, TRUE);
    CheckParent("clipping child, scroll bar", WS_CLIPCHILDREN, WS_CLIPCHILDREN, TRUE);
    CheckParent("clipped sibling, scroll bar", WS_CLIPCHILDREN, WS_CLIPSIBLINGS, TRUE);

    CheckTopLevel("top-level", 0);
    CheckTopLevel("captioned top-level", WS_CAPTION);
    CheckTopLevel("sizable top-level", WS_CAPTION | WS_THICKFRAME | WS_CLIPSIBLINGS);

    UnregisterClassW(FP_CHILD_CLASS, GetModuleHandleW(NULL));
    UnregisterClassW(FP_CLASS, GetModuleHandleW(NULL));
}
