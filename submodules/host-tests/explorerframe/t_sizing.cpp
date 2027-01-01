/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The height of the internet toolbar: what the user drags and what the rebar and the system tell
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "toolbarworld.h"

/* The pointer only passes over a toolbar nobody has touched */
static void TestFirstMove()
{
    HostLocked = 0;
    HOST_TOOLBAR Bar;
    UINT Requests = Bar.Site->Requests, Sent = HostSiteCommands.Count;

    HOST_CHECK(Bar.Height() == HostRowHeight && HostRowCount == 1);
    Bar.Mouse(WM_MOUSEMOVE, 250);
    HOST_CHECK(Bar.Height() == HostRowHeight && HostRowCount == 1 && !HostBreaks());
    HOST_CHECK(Bar.Site->Requests == Requests && HostSiteCommands.Count == Sent);
    Bar.Mouse(WM_LBUTTONUP, 250);
    HOST_CHECK(Bar.Height() == HostRowHeight && !HostReleases);
}

static void TestDrag()
{
    HostLocked = 0;
    HOST_TOOLBAR Bar;

    Bar.Mouse(WM_LBUTTONDOWN, 30);
    HOST_CHECK(HostCapture == Bar.Window);
    Bar.Mouse(WM_MOUSEMOVE, 30 + HostRowHeight / 2);
    HOST_CHECK(Bar.Height() == HostRowHeight);
    Bar.Mouse(WM_MOUSEMOVE, 30 + HostRowHeight);
    HOST_CHECK(Bar.Height() == 2 * HostRowHeight && HostRowCount == 2);
    HOST_CHECK(Bar.Site->Border.top == 2 * HostRowHeight + 3);
    Bar.Mouse(WM_MOUSEMOVE, 30);
    HOST_CHECK(Bar.Height() == HostRowHeight && Bar.Site->Border.top == HostRowHeight + 3);
    Bar.Mouse(WM_LBUTTONUP, 30 + 2 * HostRowHeight);
    HOST_CHECK(Bar.Height() == 3 * HostRowHeight && !HostCapture && HostReleases == 1);
    Bar.Mouse(WM_MOUSEMOVE, 30);
    HOST_CHECK(Bar.Height() == 3 * HostRowHeight);
}

/* The number of rows less one names a band, half of the row that band is in decides */
static void TestRowHeights()
{
    HostLocked = 0;
    HOST_TOOLBAR Bar;

    HostBands[2].Info.fStyle |= RBBS_BREAK;
    HostBands[2].Height = 3 * HostRowHeight;
    HostLayout();
    HOST_CHECK(HostRowCount == 2 && Bar.Height() == 4 * HostRowHeight);
    HOST_CHECK(SendMessageW(HostRebarWindow, RB_GETROWHEIGHT, 1, 0) == HostRowHeight);
    HOST_CHECK(SendMessageW(HostRebarWindow, RB_GETROWHEIGHT, 2, 0) == 3 * HostRowHeight);

    HostSizings = 0;
    Bar.Mouse(WM_LBUTTONDOWN, 100);
    Bar.Mouse(WM_MOUSEMOVE, 100 + HostRowHeight / 2);
    HOST_CHECK(!HostSizings);
    Bar.Mouse(WM_MOUSEMOVE, 100 + HostRowHeight);
    HOST_CHECK(HostSizings == 1);
}

/* Another window can take the pointer away without a button going up */
static void TestCaptureLoss()
{
    HostLocked = 0;
    HOST_TOOLBAR Bar;

    Bar.Mouse(WM_LBUTTONDOWN, 30);
    HOST_CHECK(HostCapture == Bar.Window);
    ReleaseCapture();
    Bar.Mouse(WM_MOUSEMOVE, 30 + 2 * HostRowHeight);
    HOST_CHECK(Bar.Height() == HostRowHeight);
}

static void TestLocked()
{
    HOST_TOOLBAR Bar;

    HOST_CHECK(Bar.Site->Border.top == HostRowHeight);
    Bar.Mouse(WM_LBUTTONDOWN, 30);
    Bar.Mouse(WM_MOUSEMOVE, 30 + 2 * HostRowHeight);
    HOST_CHECK(!HostCapture && Bar.Height() == HostRowHeight);
    SendMessageW(Bar.Window, WM_SETCURSOR, (WPARAM)Bar.Window, HTCLIENT);
    HOST_CHECK(!HostCursors);

    /* The lock comes while the user drags */
    HOST_CHECK(Bar.Command(ITID_TOOLBARLOCKED) == S_OK && !HostLocked);
    HOST_CHECK(Bar.Site->Border.top == HostRowHeight + 3);
    SendMessageW(Bar.Window, WM_SETCURSOR, (WPARAM)Bar.Window, HTCLIENT);
    HOST_CHECK(HostCursors == 1);
    SendMessageW(Bar.Window, WM_SETCURSOR, (WPARAM)HostRebarWindow, HTCLIENT);
    HOST_CHECK(HostCursors == 1);
    Bar.Mouse(WM_LBUTTONDOWN, 30, MK_CONTROL);
    HOST_CHECK(!HostCapture);
    Bar.Mouse(WM_LBUTTONDOWN, 30);
    HOST_CHECK(HostCapture == Bar.Window);
    HOST_CHECK(Bar.Command(ITID_TOOLBARLOCKED) == S_OK && HostLocked == 1 && !HostCapture);
    Bar.Mouse(WM_MOUSEMOVE, 30 + 2 * HostRowHeight);
    HOST_CHECK(Bar.Height() == HostRowHeight && Bar.Site->Border.top == HostRowHeight);
}

/* The host makes room when the rebar needs another row, and only then */
static void TestBorder()
{
    HOST_TOOLBAR Bar;
    RECT Rect;

    HOST_CHECK(!HostBreaks());
    HOST_CHECK(Bar.Object->OnPosRectChangeDB(NULL) == S_OK && !HostBreaks() && Bar.Height() == HostRowHeight);
    GetWindowRect(Bar.Window, &Rect);
    HOST_CHECK(Rect.left == 5 && Rect.top == 7 && Rect.right == 405 && Rect.bottom == 7 + HostRowHeight);

    HostBands[2].Info.fStyle |= RBBS_BREAK;
    HostLayout();
    HOST_CHECK(Bar.Site->Border.top == 2 * HostRowHeight);
    Rect = { 0, 0, 100, 300 };
    HOST_CHECK(Bar.Object->ResizeBorderDW(&Rect, NULL, FALSE) == S_OK && Bar.Site->Border.top == 3 * HostRowHeight);
    HOST_CHECK(Bar.Object->ShowDW(FALSE) == S_OK && !Bar.Site->Border.top && !HostWindow(Bar.Window)->Visible);
    HOST_CHECK(!HostMenuBand->Shown && !HostTools->Shown && !HostAddress->Shown);
    HOST_CHECK(Bar.Object->ShowDW(TRUE) == S_OK && Bar.Site->Border.top == 2 * HostRowHeight && HostTools->Shown);
}

static void TestSystemChanges()
{
    HOST_TOOLBAR Bar;

    HOST_CHECK(SendMessageW(Bar.Window, WM_SYSCOLORCHANGE, 0, 0) == 0);
    HOST_CHECK(HostWindow(HostRebarWindow)->Last == WM_SYSCOLORCHANGE);
    HOST_CHECK(HostMenuBand->Event == WM_SYSCOLORCHANGE && HostTools->Event == WM_SYSCOLORCHANGE &&
               HostAddress->Event == WM_SYSCOLORCHANGE);
    HostTools->EventResult = S_FALSE;
    HOST_CHECK(SendMessageW(Bar.Window, WM_SETTINGCHANGE, 0, 0) == 0);
    HOST_CHECK(HostMenuBand->Event == WM_SETTINGCHANGE && HostTools->Event == WM_SETTINGCHANGE &&
               HostAddress->Event == WM_SETTINGCHANGE);
}

static void TestRebarNotices()
{
    HostLocked = 0;
    HOST_TOOLBAR Bar;
    NMREBARAUTOBREAK Break = { { HostRebarWindow, 0, RBN_AUTOBREAK } };

    HostSiteCommands.Count = 0;
    HOST_CHECK(Bar.Notify(HostRebarWindow, RBN_BEGINDRAG) == 0);
    Bar.Notify(HostRebarWindow, RBN_LAYOUTCHANGED);
    HOST_CHECK(Bar.Object->IsDirty() == S_OK && HostSiteCommands.Count == 1);
    Break.fAutoBreak = TRUE;
    SendMessageW(Bar.Window, WM_NOTIFY, 0, (LPARAM)&Break);
    HOST_CHECK(Break.fAutoBreak);
    Break.fStyleCurrent = RBBS_BREAK;
    SendMessageW(Bar.Window, WM_NOTIFY, 0, (LPARAM)&Break);
    HOST_CHECK(!Break.fAutoBreak);
    Bar.Command(ITID_TOOLBARLOCKED);
    HOST_CHECK(Bar.Notify(HostRebarWindow, RBN_BEGINDRAG) == TRUE);
}

int main()
{
    HOST_RUN(TestFirstMove);
    HOST_RUN(TestDrag);
    HOST_RUN(TestRowHeights);
    HOST_RUN(TestCaptureLoss);
    HOST_RUN(TestLocked);
    HOST_RUN(TestBorder);
    HOST_RUN(TestSystemChanges);
    HOST_RUN(TestRebarNotices);
    return HOST_CHECK_DONE();
}
