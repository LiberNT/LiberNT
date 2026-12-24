/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The side of the vertical scroll bar in right to left windows
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define PARENT_LEFT 100
#define KID_OFFSET 10
#define KID_WIDTH 50

typedef struct _SIDE_CASE
{
    const char *Name;
    BOOL Child;
    DWORD ParentExStyle, ExStyle;
    BOOL Left;
} SIDE_CASE;

static const SIDE_CASE Cases[] =
{
    { "plain in plain", TRUE, 0, 0, FALSE },
    { "mirrored in plain", TRUE, 0, WS_EX_LAYOUTRTL, TRUE },
    { "plain in mirrored", TRUE, WS_EX_LAYOUTRTL, 0, FALSE },
    { "mirrored in mirrored", TRUE, WS_EX_LAYOUTRTL, WS_EX_LAYOUTRTL, TRUE },
    { "left bar in plain", TRUE, 0, WS_EX_LEFTSCROLLBAR, TRUE },
    { "mirrored left bar in mirrored", TRUE, WS_EX_LAYOUTRTL, WS_EX_LAYOUTRTL | WS_EX_LEFTSCROLLBAR, FALSE },
    { "plain top", FALSE, 0, 0, FALSE },
    { "mirrored top", FALSE, 0, WS_EX_LAYOUTRTL, TRUE },
};

static int BarWidth, Edge;
static RECT Asked, Answered;
static int Calculated, Position, Moves, MovedTo, LinesDown, Ends;

static LRESULT CALLBACK
Procedure(HWND Window, UINT Message, WPARAM Wide, LPARAM Long)
{
    LRESULT Result;

    if (Message == WM_NCCREATE && ((CREATESTRUCTW *)Long)->lpCreateParams)
        SetWindowLongPtrW(Window, GWLP_USERDATA, 1);
    if (GetWindowLongPtrW(Window, GWLP_USERDATA) == 0)
        return DefWindowProcW(Window, Message, Wide, Long);
    if (Message == WM_MOVE)
    {
        Moves++;
        MovedTo = (short)LOWORD(Long);
    }
    if (Message == WM_VSCROLL)
    {
        LinesDown += LOWORD(Wide) == SB_LINEDOWN;
        Ends += LOWORD(Wide) == SB_ENDSCROLL;
    }
    if (Message != WM_NCCALCSIZE || !Wide)
        return DefWindowProcW(Window, Message, Wide, Long);
    Asked = ((NCCALCSIZE_PARAMS *)Long)->rgrc[0];
    Position = ((NCCALCSIZE_PARAMS *)Long)->lppos->x;
    Result = DefWindowProcW(Window, Message, Wide, Long);
    Answered = ((NCCALCSIZE_PARAMS *)Long)->rgrc[0];
    Calculated++;
    return Result;
}

static VOID
Check(_In_ const SIDE_CASE *Case, _In_ const char *Step, _In_ HWND Window, _In_ HWND Kid, _In_ BOOL Bar)
{
    SCROLLBARINFO Info = { sizeof(Info) };
    RECT Frame, Client, Child;
    int Left = Edge + (Bar && Case->Left ? BarWidth : 0), Right, x, y;

    GetWindowRect(Window, &Frame);
    GetClientRect(Window, &Client);
    MapWindowPoints(Window, NULL, (POINT *)&Client, 2);
    GetWindowRect(Kid, &Child);
    if (Moves != 0)
    {
        int x = Client.left - (Case->Child ? PARENT_LEFT : 0);

        ok(MovedTo == x, "%s, %s: moved to %d, not %d\n", Case->Name, Step, MovedTo, x);
    }
    Moves = 0;
    OffsetRect(&Client, -Frame.left, -Frame.top);
    OffsetRect(&Child, -Frame.left, -Frame.top);
    Right = Frame.right - Frame.left - Edge - (Bar && !Case->Left ? BarWidth : 0);
    ok(Client.left == Left && Client.right == Right, "%s, %s: client area %ld to %ld, not %d to %d\n",
       Case->Name, Step, Client.left, Client.right, Left, Right);
    x = (Case->ExStyle & WS_EX_LAYOUTRTL) ? Right - KID_OFFSET - KID_WIDTH : Left + KID_OFFSET;
    ok(Child.left == x && Child.right == x + KID_WIDTH, "%s, %s: child at %ld to %ld, not %d\n", Case->Name, Step, Child.left, Child.right, x);

    if (!Bar)
        return;
    x = Case->Left ? Edge : Right;
    ok(GetScrollBarInfo(Window, OBJID_VSCROLL, &Info), "%s, %s: no scroll bar\n", Case->Name, Step);
    OffsetRect(&Info.rcScrollBar, -Frame.left, -Frame.top);
    ok(Info.rcScrollBar.left == x && Info.rcScrollBar.right == x + BarWidth, "%s, %s: scroll bar at %ld to %ld, not %d\n",
       Case->Name, Step, Info.rcScrollBar.left, Info.rcScrollBar.right, x);
    y = (Frame.top + Frame.bottom) / 2;
    x += Frame.left + BarWidth / 2;
    ok(SendMessageW(Window, WM_NCHITTEST, 0, MAKELPARAM(x, y)) == HTVSCROLL, "%s, %s: %d is not on the scroll bar\n", Case->Name, Step, x);
    x = Case->Left ? Frame.right - Edge - BarWidth / 2 : Frame.left + Edge + BarWidth / 2;
    ok(SendMessageW(Window, WM_NCHITTEST, 0, MAKELPARAM(x, y)) == HTCLIENT, "%s, %s: %d is not in the client area\n", Case->Name, Step, x);
}

static VOID
CheckClick(_In_ const SIDE_CASE *Case, _In_ HWND Window)
{
    RECT Frame;
    POINT Arrow;
    BOOL Posted;

    GetWindowRect(Window, &Frame);
    Arrow.x = Case->Left ? Frame.left + Edge + BarWidth / 2 : Frame.right - Edge - BarWidth / 2;
    Arrow.y = Frame.bottom - Edge - BarWidth / 2;
    LinesDown = Ends = 0;
    /* The release waits in the queue, so that the press ends at once */
    Posted = PostMessageW(Window, WM_LBUTTONUP, 0, 0);
    ok(Posted, "%s: no release, error %lu\n", Case->Name, GetLastError());
    if (!Posted)
        return;
    SendMessageW(Window, WM_SYSCOMMAND, SC_VSCROLL | HTVSCROLL, MAKELPARAM(Arrow.x, Arrow.y));
    ok(LinesDown == 1, "%s: the arrow scrolled %d lines\n", Case->Name, LinesDown);
    ok(Ends == 1, "%s: the scrolling ended %d times\n", Case->Name, Ends);
}

static VOID
CheckMessage(_In_ const SIDE_CASE *Case, _In_ const char *Step, _In_ BOOL Bar)
{
    int Left = Edge + (Bar && Case->Left ? BarWidth : 0), Right = Edge + (Bar && !Case->Left ? BarWidth : 0);

    ok(Calculated == 1, "%s, %s: calculated %d times\n", Case->Name, Step, Calculated);
    ok(Answered.left == Asked.left + Left && Answered.right == Asked.right - Right, "%s, %s: %ld to %ld became %ld to %ld\n",
       Case->Name, Step, Asked.left, Asked.right, Answered.left, Answered.right);
    ok(Position == Asked.left, "%s, %s: position %d, not %ld\n", Case->Name, Step, Position, Asked.left);
    Calculated = 0;
}

static VOID
TestCase(_In_ const SIDE_CASE *Case, _In_ BOOL Later)
{
    SCROLLINFO Scroll = { sizeof(Scroll), SIF_ALL, 0, 100, 10, 0 };
    DWORD Bar = Later ? 0 : WS_VSCROLL;
    HWND Parent, Window, Kid;
    RECT Frame = { 0 };

    Moves = 0;
    Parent = CreateWindowExW(Case->ParentExStyle | WS_EX_NOINHERITLAYOUT, L"MirroredScrollBar", NULL, WS_POPUP | WS_VISIBLE, PARENT_LEFT, 100, 500, 300, NULL, NULL, NULL, NULL);
    Window = CreateWindowExW(Case->ExStyle | WS_EX_CLIENTEDGE | WS_EX_TOPMOST, L"MirroredScrollBar", NULL,
                             (Case->Child ? WS_CHILD : WS_POPUP) | WS_VISIBLE | Bar,
                             30, 20, 200, 150, Case->Child ? Parent : NULL, NULL, NULL, &Moves);
    Kid = CreateWindowExW(0, L"MirroredScrollBar", NULL, WS_CHILD | WS_VISIBLE, KID_OFFSET, 10, KID_WIDTH, 20, Window, NULL, NULL, NULL);

    ok(Parent != NULL && Window != NULL && Kid != NULL, "no windows, error %lu\n", GetLastError());
    if (Parent == NULL || Window == NULL || Kid == NULL)
    {
        DestroyWindow(Window);
        DestroyWindow(Parent);
        return;
    }
    ok(Moves == 1, "%s: %d moves\n", Case->Name, Moves);
    Check(Case, "made", Window, Kid, !Later);
    Calculated = 0;
    SetScrollInfo(Window, SB_VERT, &Scroll, TRUE);
    if (Later)
        CheckMessage(Case, "bar added", TRUE);
    Check(Case, "bar", Window, Kid, TRUE);
    Calculated = 0;
    ok(SetWindowPos(Window, NULL, 0, 0, 240, 150, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE),
       "%s: not made wider, error %lu\n", Case->Name, GetLastError());
    ok(GetWindowRect(Window, &Frame) && Frame.right - Frame.left == 240, "%s: %ld wide\n", Case->Name, Frame.right - Frame.left);
    CheckMessage(Case, "wider", TRUE);
    Check(Case, "wider", Window, Kid, TRUE);
    ok(SetWindowPos(Window, NULL, 50, 30, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE),
       "%s: not moved, error %lu\n", Case->Name, GetLastError());
    ok(Moves == 1, "%s, moved: %d moves\n", Case->Name, Moves);
    Check(Case, "moved", Window, Kid, TRUE);
    CheckClick(Case, Window);
    Calculated = 0;
    ShowScrollBar(Window, SB_VERT, FALSE);
    CheckMessage(Case, "bar removed", FALSE);
    Check(Case, "bar removed", Window, Kid, FALSE);
    DestroyWindow(Window);
    DestroyWindow(Parent);
}

START_TEST(MirroredScrollBar)
{
    WNDCLASSW Class = { 0 };
    unsigned i;

    Class.lpfnWndProc = Procedure;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"MirroredScrollBar";
    ok(RegisterClassW(&Class), "no class, error %lu\n", GetLastError());
    BarWidth = GetSystemMetrics(SM_CXVSCROLL);
    Edge = GetSystemMetrics(SM_CXEDGE);
    for (i = 0; i < _countof(Cases); i++)
    {
        TestCase(&Cases[i], FALSE);
        TestCase(&Cases[i], TRUE);
    }
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
