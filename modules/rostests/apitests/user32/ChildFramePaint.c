/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the frame painting of child windows that are partly outside their parent or ignore WM_PAINT
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static HWND Parent, Child;
static BOOL ChildIgnoresPaint, ChildValidates;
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
            if (ChildValidates)
                ValidateRect(hwnd, NULL);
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

/* A window ignores WM_PAINT. An area in the border alone counts only with RDW_FRAME, painting the frame or erasing
 * drops what is invalid outside the client area, and an area that the client area has left stays invalid otherwise.
 */
static void
Test_InvalidFrame(void)
{
    static const UINT Flags[] =
    {
        RDW_INVALIDATE, RDW_INVALIDATE | RDW_ERASE, RDW_INVALIDATE | RDW_FRAME, RDW_INVALIDATE | RDW_FRAME | RDW_ERASE,
        RDW_INVALIDATE | RDW_NOFRAME, RDW_INVALIDATE | RDW_NOFRAME | RDW_ERASE,
    };
    static const RECT Areas[] = { { -1, -1, 39, 0 }, { -1, -1, 39, 5 }, { 0, 20, 38, 28 }, { 0, 5, 38, 28 } };
    const RECT Place = { 10, 10, 50, 40 };
    RECT Start, End;
    BOOL Frame, Client, Erase, Dirty, Stays, Kept;
    HRGN Region;
    MSG msg;
    UINT i, k, m, n;

    for (i = 0; i < _countof(Flags); i++)
    for (m = 0; m < _countof(Areas); m++)
    for (n = 0; n < 4; n++)
    {
        Open(&Place, 0);
        ShowWindow(Parent, SW_SHOWNA);
        Dispatch();
        RedrawWindow(Child, NULL, NULL, RDW_VALIDATE | RDW_NOFRAME | RDW_NOERASE);

        ChildIgnoresPaint = TRUE;
        Reset();
        Region = CreateRectRgnIndirect(&Areas[m]);
        RedrawWindow(Child, n & 1 ? NULL : &Areas[m], n & 1 ? Region : NULL, Flags[i]);
        if (n & 2)
            SetWindowPos(Child, NULL, 0, 0, 40, 22, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW);
        SetRectEmpty(&Start);
        SetRectEmpty(&End);
        GetUpdateRect(Child, &Start, FALSE);
        for (k = 0; k < 10 && PeekMessageW(&msg, NULL, WM_PAINT, WM_PAINT, PM_REMOVE); k++)
            DispatchMessageW(&msg);
        Kept = GetUpdateRect(Child, &End, FALSE);
        Frame = (Flags[i] & RDW_FRAME) != 0;
        Erase = (Flags[i] & RDW_ERASE) != 0;
        Client = m != 0 && !(m == 2 && (n & 2));
        Dirty = m != 0 || Frame;
        Stays = Client || (Dirty && !Frame && !Erase);
        ok(Kept == Stays, "%u %u %u: kept %d %s\n", i, m, n, Kept, wine_dbgstr_rect(&End));
        ok((!IsRectEmpty(&Start)) == Client, "%u %u %u: started with %s\n", i, m, n, wine_dbgstr_rect(&Start));
        ok(EqualRect(&Start, &End), "%u %u %u: %s became %s\n", i, m, n, wine_dbgstr_rect(&Start), wine_dbgstr_rect(&End));
        ok(ChildPaints == (Stays ? 10 : Dirty), "%u %u %u: %u paints\n", i, m, n, ChildPaints);
        ok(ChildFrames == Frame, "%u %u %u: %u frame paints\n", i, m, n, ChildFrames);
        ok(ChildErases == (Dirty && Erase), "%u %u %u: %u erases\n", i, m, n, ChildErases);
        ChildIgnoresPaint = FALSE;
        Dispatch();
        DeleteObject(Region);
        Close();
    }
}

/* The border part of an area counts for a top-level window, and for a child window only with RDW_FRAME */
static void
Test_BorderArea(void)
{
    static const UINT Flags[] = { RDW_INVALIDATE, RDW_INVALIDATE | RDW_ERASE, RDW_INVALIDATE | RDW_FRAME };
    static const RECT Areas[] = { { -1, -1, 39, 0 }, { 0, 28, 3, 29 }, { 0, -1, 5, 3 } };
    static const DWORD Styles[] = { WS_CHILD | WS_BORDER, WS_POPUP | WS_BORDER };
    BOOL Client, Dirty;
    RECT Rect, Expected;
    POINT Origin;
    UINT i, k, m;

    Parent = CreateWindowW(L"ChildFramePaint", NULL, WS_POPUP | WS_VISIBLE, 50, 50, 300, 300, NULL, NULL, NULL, NULL);
    ok(Parent != NULL, "No parent: %lu\n", GetLastError());
    for (i = 0; i < _countof(Styles); i++)
    for (k = 0; k < _countof(Flags); k++)
    for (m = 0; m < _countof(Areas); m++)
    {
        Child = CreateWindowW(L"ChildFramePaint", NULL, Styles[i] | WS_VISIBLE, 10, 10, 40, 30, i == 0 ? Parent : NULL, NULL, NULL, NULL);
        ok(Child != NULL, "No window: %lu\n", GetLastError());
        Dispatch();
        RedrawWindow(Child, NULL, NULL, RDW_VALIDATE | RDW_NOFRAME | RDW_NOERASE);
        RedrawWindow(Child, &Areas[m], NULL, Flags[k]);

        Client = m == 2;
        Dirty = Client || i == 1 || (Flags[k] & RDW_FRAME);
        SetRectEmpty(&Expected);
        if (Client)
            SetRect(&Expected, 0, 0, 5, 3);
        Origin.x = Origin.y = 0;
        ClientToScreen(Child, &Origin);
        if (i == 1 && !Client)
            OffsetRect(&Expected, -Origin.x, -Origin.y);
        SetRectEmpty(&Rect);
        ok(GetUpdateRect(Child, &Rect, FALSE) == Dirty, "%u %u %u: dirty is not %d\n", i, k, m, Dirty);
        ok(EqualRect(&Rect, &Expected), "%u %u %u: %s, expected %s\n", i, k, m, wine_dbgstr_rect(&Rect), wine_dbgstr_rect(&Expected));
        DestroyWindow(Child);
        Child = NULL;
        Dispatch();
    }
    DestroyWindow(Parent);
    Dispatch();
}

/* A window validates itself in WM_PAINT: a frame that is due is painted then or never, unless the message was only sent */
static void
Test_ValidatedFrame(void)
{
    static const DWORD Styles[] = { WS_CHILD | WS_BORDER, WS_CHILD, WS_POPUP | WS_BORDER, WS_POPUP };
    const RECT Area = { 0, 0, 5, 5 };
    BOOL Border, Sent;
    MSG msg;
    UINT i, k, m;

    Parent = CreateWindowW(L"ChildFramePaint", NULL, WS_POPUP | WS_VISIBLE, 50, 50, 300, 300, NULL, NULL, NULL, NULL);
    ok(Parent != NULL, "No parent: %lu\n", GetLastError());
    for (i = 0; i < _countof(Styles); i++)
    for (k = 0; k < 3; k++)
    for (m = 0; m < 2; m++)
    {
        Child = CreateWindowW(L"ChildFramePaint", NULL, Styles[i] | WS_VISIBLE, 10, 10, 40, 30, (Styles[i] & WS_CHILD) ? Parent : NULL, NULL, NULL, NULL);
        ok(Child != NULL, "No window: %lu\n", GetLastError());
        Dispatch();
        RedrawWindow(Child, NULL, NULL, RDW_VALIDATE | RDW_NOFRAME | RDW_NOERASE);
        ChildIgnoresPaint = TRUE;
        Border = (Styles[i] & WS_BORDER) != 0;
        Sent = k == 0;

        Reset();
        RedrawWindow(Child, NULL, NULL, RDW_INVALIDATE | RDW_FRAME | (m ? RDW_ERASE : 0));
        ChildValidates = TRUE;
        if (Sent)
            SendMessageW(Child, WM_PAINT, 0, 0);
        else if (k == 1)
            UpdateWindow(Child);
        else if (PeekMessageW(&msg, Child, WM_PAINT, WM_PAINT, PM_REMOVE))
            DispatchMessageW(&msg);
        ChildValidates = FALSE;
        ok(ChildPaints == 1, "%u %u %u: %u paints\n", i, k, m, ChildPaints);
        ok(ChildFrames == (!Sent && Border), "%u %u %u: %u frame paints\n", i, k, m, ChildFrames);
        ok(ChildErases == (!Sent && Border && m), "%u %u %u: %u erases\n", i, k, m, ChildErases);

        Reset();
        InvalidateRect(Child, &Area, FALSE);
        if (PeekMessageW(&msg, Child, WM_PAINT, WM_PAINT, PM_REMOVE))
            DispatchMessageW(&msg);
        ok(ChildPaints == 1, "%u %u %u: then %u paints\n", i, k, m, ChildPaints);
        ok(ChildFrames == Sent, "%u %u %u: then %u frame paints\n", i, k, m, ChildFrames);
        ok(ChildErases == (Sent && Border && m), "%u %u %u: then %u erases\n", i, k, m, ChildErases);
        ChildIgnoresPaint = FALSE;
        DestroyWindow(Child);
        Child = NULL;
        Dispatch();
    }
    DestroyWindow(Parent);
    Dispatch();
}

static
VOID
Dispatch_Paints(
    _In_ UINT Count)
{
    MSG msg;

    while (Count-- != 0 && PeekMessageW(&msg, Child, WM_PAINT, WM_PAINT, PM_REMOVE))
        DispatchMessageW(&msg);
}

/* A top-level window without a client area: invalid as a whole, and clean again after ValidateRect */
static
VOID
Test_EmptyClient(VOID)
{
    static const DWORD Styles[] = { WS_OVERLAPPED, WS_POPUP | WS_BORDER };
    static const UINT Flags[] = { 0, RDW_ERASE, RDW_FRAME, RDW_FRAME | RDW_ERASE };
    UINT i, k, m;
    BOOL Frame, Erase;
    RECT Rect;

    for (i = 0; i < _countof(Styles); i++)
    for (k = 0; k < _countof(Flags); k++)
    for (m = 0; m < 4; m++)
    {
        Frame = (Flags[k] & RDW_FRAME) != 0;
        Erase = (Flags[k] & RDW_ERASE) != 0;
        Child = CreateWindowW(L"ChildFramePaint", NULL, Styles[i], 10, 10, i ? 2 : 20, i ? 2 : 20, NULL, NULL, NULL, NULL);
        ok(Child != NULL, "No window: %lu\n", GetLastError());
        ok(GetClientRect(Child, &Rect) && IsRectEmpty(&Rect), "%u: client area %s\n", i, wine_dbgstr_rect(&Rect));
        ShowWindow(Child, SW_SHOWNA);
        ok(GetUpdateRect(Child, NULL, FALSE), "%u %u %u: clean when shown\n", i, k, m);
        RedrawWindow(Child, NULL, NULL, RDW_VALIDATE | RDW_NOFRAME | RDW_NOERASE);
        ok(!GetUpdateRect(Child, NULL, FALSE), "%u %u %u: dirty when validated\n", i, k, m);
        ChildIgnoresPaint = TRUE;
        Reset();
        RedrawWindow(Child, NULL, NULL, RDW_INVALIDATE | Flags[k]);
        ok(GetUpdateRect(Child, NULL, FALSE), "%u %u %u: clean after RDW_INVALIDATE\n", i, k, m);
        if (m == 0)
        {
            Dispatch_Paints(3);
            ok(GetUpdateRect(Child, NULL, FALSE), "%u %u %u: clean\n", i, k, m);
            ok(ChildPaints == 3, "%u %u %u: %u paints\n", i, k, m, ChildPaints);
        }
        else if (m == 1)
        {
            ValidateRect(Child, NULL);
            ok(GetUpdateRect(Child, NULL, FALSE) == Frame, "%u %u %u: wrong state after ValidateRect\n", i, k, m);
            Dispatch_Paints(3);
            ok(!GetUpdateRect(Child, NULL, FALSE), "%u %u %u: dirty\n", i, k, m);
            ok(ChildPaints == Frame, "%u %u %u: %u paints\n", i, k, m, ChildPaints);
            Erase = Erase && Frame;
        }
        else if (m == 2)
        {
            RedrawWindow(Child, NULL, NULL, RDW_ERASENOW);
            ok(ChildErases == Erase, "%u %u %u: %u erases at once\n", i, k, m, ChildErases);
            Dispatch_Paints(3);
            ok(ChildPaints == 3, "%u %u %u: %u paints\n", i, k, m, ChildPaints);
        }
        else
        {
            UpdateWindow(Child);
            ok(ChildPaints == 1, "%u %u %u: %u paints at once\n", i, k, m, ChildPaints);
            Dispatch_Paints(3);
            ok(ChildPaints == 4, "%u %u %u: %u paints\n", i, k, m, ChildPaints);
        }
        ok(ChildFrames == Frame, "%u %u %u: %u frame paints\n", i, k, m, ChildFrames);
        ok(ChildErases == Erase, "%u %u %u: %u erases\n", i, k, m, ChildErases);
        ChildIgnoresPaint = FALSE;
        DestroyWindow(Child);
        Child = NULL;
        Dispatch();
    }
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
    Test_InvalidFrame();
    Test_BorderArea();
    Test_ValidatedFrame();
    Test_EmptyClient();
    UnregisterClassW(L"ChildFramePaint", GetModuleHandleW(NULL));
}
