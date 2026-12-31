/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the frame painting of child windows that are partly outside their parent or ignore WM_PAINT
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static HWND Parent, Child;
static BOOL ChildIgnoresPaint;
static UINT ChildFrames, ChildErases, ChildPaints;
static WPARAM FrameRegion;
static RECT FrameBox;

static LRESULT CALLBACK
FrameProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    PAINTSTRUCT ps;

    if (hwnd == Child)
    {
        if (message == WM_NCPAINT)
        {
            ChildFrames++;
            FrameRegion = wParam;
            SetRectEmpty(&FrameBox);
            if (wParam != 1)
                GetRgnBox((HRGN)wParam, &FrameBox);
        }
        else if (message == WM_ERASEBKGND)
        {
            ChildErases++;
        }
        else if (message == WM_PAINT)
        {
            ChildPaints++;
            if (ChildIgnoresPaint)
                return 0;
        }
    }
    if (message == WM_PAINT)
    {
        BeginPaint(hwnd, &ps);
        EndPaint(hwnd, &ps);
        return 0;
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

static void
Dispatch(void)
{
    MSG msg;

    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&msg);
}

static void
Reset(void)
{
    ChildFrames = ChildErases = ChildPaints = 0;
    FrameRegion = 0;
    SetRectEmpty(&FrameBox);
}

static void
Open(const RECT *Place, DWORD Style)
{
    Parent = CreateWindowW(L"ChildFramePaint", NULL, WS_POPUP | WS_BORDER | Style, 100, 100, 116, 68, NULL, NULL, NULL, NULL);
    ok(Parent != NULL, "No parent: %lu\n", GetLastError());
    Child = CreateWindowW(L"ChildFramePaint", NULL, WS_CHILD | WS_VISIBLE | WS_BORDER, Place->left, Place->top,
                          Place->right - Place->left, Place->bottom - Place->top, Parent, NULL, NULL, NULL);
    ok(Child != NULL, "No child: %lu\n", GetLastError());
}

static void
Close(void)
{
    Child = NULL;
    DestroyWindow(Parent);
    Dispatch();
}

static void
Test_ClippedChild(void)
{
    static const RECT Places[] = { { 0, 0, 120, 100 }, { 10, 10, 50, 40 }, { -20, -20, 40, 40 }, { 60, 10, 200, 40 } };
    static const DWORD Styles[] = { 0, WS_CLIPCHILDREN };
    const RECT Client = { 0, 0, 114, 66 };
    const RECT Part = { 0, 0, 60, 66 };
    UINT i, k;

    for (k = 0; k < _countof(Styles); k++)
    {
        for (i = 0; i < _countof(Places); i++)
        {
            Open(&Places[i], Styles[k]);
            Reset();
            ShowWindow(Parent, SW_SHOWNA);
            Dispatch();
            ok(ChildFrames == 1, "%u %u: %u frames on show\n", k, i, ChildFrames);
            ok(FrameRegion == 1, "%u %u: region %p on show\n", k, i, (void *)FrameRegion);

            Reset();
            RedrawWindow(Parent, &Client, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
            Dispatch();
            ok(ChildFrames == 1, "%u %u: %u frames for the client area\n", k, i, ChildFrames);
            ok(FrameRegion == 1, "%u %u: region %p for the client area\n", k, i, (void *)FrameRegion);

            Reset();
            RedrawWindow(Child, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME);
            Dispatch();
            ok(ChildFrames == 1, "%u %u: %u frames for the child\n", k, i, ChildFrames);
            ok(FrameRegion == 1, "%u %u: region %p for the child\n", k, i, (void *)FrameRegion);
            Close();
        }

        /* A part of what shows of the child is not all of its frame */
        Open(&Places[0], Styles[k]);
        ShowWindow(Parent, SW_SHOWNA);
        Dispatch();
        Reset();
        RedrawWindow(Parent, &Part, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
        Dispatch();
        ok(ChildFrames == 1, "%u: %u frames for a part\n", k, ChildFrames);
        ok(FrameRegion > 1, "%u: region %p for a part\n", k, (void *)FrameRegion);
        ok(FrameBox.left == 101 && FrameBox.top == 101 && FrameBox.right == 161 && FrameBox.bottom == 167,
           "%u: box %s\n", k, wine_dbgstr_rect(&FrameBox));
        Close();
    }
}

static void
Test_IgnoredPaint(void)
{
    const RECT Place = { 10, 10, 50, 40 };

    Open(&Place, 0);
    ShowWindow(Parent, SW_SHOWNA);
    Dispatch();

    /* The parent still waits for its own WM_PAINT when the child gets one */
    ChildIgnoresPaint = TRUE;
    InvalidateRect(Parent, NULL, TRUE);
    Reset();
    UpdateWindow(Child);
    ok(ChildPaints == 1, "%u paints\n", ChildPaints);
    ok(ChildFrames == 1, "%u frames\n", ChildFrames);
    ok(FrameRegion == 1, "region %p\n", (void *)FrameRegion);
    ok(ChildErases == 1, "%u erases\n", ChildErases);
    ok(GetUpdateRect(Child, NULL, FALSE), "The child was validated\n");
    ok(GetUpdateRect(Parent, NULL, FALSE), "The parent was validated\n");

    ChildIgnoresPaint = FALSE;
    Dispatch();
    Close();
}

START_TEST(ChildFramePaint)
{
    WNDCLASSW Class = { 0 };

    Class.lpfnWndProc = FrameProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    Class.lpszClassName = L"ChildFramePaint";
    ok(RegisterClassW(&Class), "No class: %lu\n", GetLastError());

    Test_ClippedChild();
    Test_IgnoredPaint();
    UnregisterClassW(L"ChildFramePaint", GetModuleHandleW(NULL));
}
