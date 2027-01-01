/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The menus of the internet toolbar: under its buttons, on its bands, and the texts under the pointer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "toolbarworld.h"

static LRESULT DropDown(HOST_TOOLBAR &Bar, int Button, HWND From)
{
    NMTOOLBARW Notice = { { From, 0, TBN_DROPDOWN }, Button };

    return SendMessageW(Bar.Window, WM_NOTIFY, 0, (LPARAM)&Notice);
}

static void TestTravel()
{
    HOST_TOOLBAR Bar;

    HostChoice = 2;
    HOST_CHECK(DropDown(Bar, IDM_GOTO_BACK, HostTools->Window) == TBDDRET_DEFAULT && HostTracks == 1 && HostTravel == -2);
    HOST_CHECK(HostTracked.Count == 2);
    HOST_CHECK(DropDown(Bar, IDM_GOTO_FORWARD, HostTools->Window) == TBDDRET_DEFAULT && HostTravel == 2);
    HostTravel = HostChoice = 0;
    DropDown(Bar, IDM_GOTO_BACK, HostTools->Window);
    HOST_CHECK(HostTracks == 3 && !HostTravel);

    /* The button stands 10 to the right in a tool window at the border's corner */
    HOST_CHECK(HostTrackPoint.x == 15 && HostTrackPoint.y == 7 + HostRowHeight);
    HostNoLog = TRUE;
    DropDown(Bar, IDM_GOTO_BACK, HostTools->Window);
    HOST_CHECK(HostTracks == 3 && HostMenus == 7);
}

/* The history is a bar of the browser, the toolbar has none */
static void TestHistory()
{
    HOST_TOOLBAR Bar;
    UINT Index = 0;

    HostEntries = 2;
    HostChoice = IDM_EXPLORERBAR_HISTORY;
    DropDown(Bar, IDM_GOTO_BACK, HostTools->Window);
    HOST_CHECK(HostTracked.Count == 4 && HostTracked.Items[3].Id == IDM_EXPLORERBAR_HISTORY &&
               !wcscmp(HostTracked.Items[3].Text, L"History"));
    HOST_CHECK(HostSiteCommands.Find(CGID_Explorer, 0x1D, &Index) == 1);
    HOST_CHECK(HostSiteCommands.List[Index].Option == 2 && HostSiteCommands.List[Index].In == 1 && !HostTravel);
    HostHistory |= OLECMDF_LATCHED;
    DropDown(Bar, IDM_GOTO_FORWARD, HostTools->Window);
    HOST_CHECK(HostTracked.Count == 2);
    HOST_CHECK(HostMenus == 7);
}

static void TestViews()
{
    HOST_TOOLBAR Bar;
    CComPtr<HostTarget> Target;
    GUID Group = CGID_DeskBand;

    DropDown(Bar, gViewsCommandID, HostTools->Window);
    Target.Attach(new HostTarget);
    HOST_CHECK(Bar.Object->SetCommandTarget(Target, &Group, 0) == S_OK);
    DropDown(Bar, gViewsCommandID, HostTools->Window);
    HOST_CHECK(HostTargetCommands.Find(CGID_DeskBand, FCIDM_SHVIEW_AUTOARRANGE) == 1 && HostTargetCommands.List[0].Option == 1);

    /* The notice of another band is for that band */
    HOST_CHECK(DropDown(Bar, gViewsCommandID, HostAddress->Window) == 55);
    HOST_CHECK(HostTargetCommands.Count == 1 && HostAddress->Events == 1);
}

static LRESULT ContextMenu(HOST_TOOLBAR &Bar, HWND Window, int X, int Y)
{
    return SendMessageW(Bar.Window, WM_CONTEXTMENU, (WPARAM)Window, MAKELPARAM(X, Y));
}

static void TestContextMenu()
{
    HOST_TOOLBAR Bar;

    /* The first band is the menu: neither its buttons nor a go button can be changed */
    ContextMenu(Bar, HostRebarWindow, 20, 10);
    HOST_CHECK(HostTracks == 1 && HostTrackPoint.x == 20 && HostTrackPoint.y == 10);
    HOST_CHECK(HostItemState(IDM_TOOLBARS_STANDARDBUTTONS) == 1 && HostItemState(IDM_TOOLBARS_ADDRESSBAR) == 1);
    HOST_CHECK(HostItemState(IDM_TOOLBARS_LOCKTOOLBARS) == 1 && HostItemState(IDM_TOOLBARS_LINKSBAR) == 2);
    HOST_CHECK(HostItemState(IDM_TOOLBARS_CUSTOMIZE) == -1 && HostItemState(IDM_TOOLBARS_TEXTLABELS) == -1 &&
               HostItemState(IDM_TOOLBARS_GOBUTTON) == -1);
    HOST_CHECK(HostMenus == 7);

    /* A row of its own for each of the others */
    HostBands[1].Info.fStyle |= RBBS_BREAK;
    HostBands[2].Info.fStyle |= RBBS_BREAK;
    HostLayout();
    HostChoice = IDM_TOOLBARS_CUSTOMIZE;
    ContextMenu(Bar, HostRebarWindow, 20, 10 + HostRowHeight);
    HOST_CHECK(HostItemState(IDM_TOOLBARS_CUSTOMIZE) == 0 && HostItemState(IDM_TOOLBARS_GOBUTTON) == -1 && HostCustomize == 1);
    HostChoice = IDM_TOOLBARS_GOBUTTON;
    ContextMenu(Bar, HostRebarWindow, 20, 10 + 2 * HostRowHeight);
    HOST_CHECK(HostItemState(IDM_TOOLBARS_CUSTOMIZE) == -1 && HostItemState(IDM_TOOLBARS_GOBUTTON) == 1);
    HOST_CHECK(HostWindow(HostAddress->Window)->Last == WM_COMMAND &&
               HostWindow(HostAddress->Window)->LastParameter == IDM_TOOLBARS_GOBUTTON);
    HostChoice = IDM_TOOLBARS_ADDRESSBAR;
    ContextMenu(Bar, HostRebarWindow, 20, 10);
    HOST_CHECK(!HostAddress->Shown && !(Bar.Status(ITID_ADDRESSBANDSHOWN) & OLECMDF_LATCHED));
    HostChoice = IDM_TOOLBARS_STANDARDBUTTONS;
    ContextMenu(Bar, HostRebarWindow, 20, 10);
    HOST_CHECK(HostItemState(IDM_TOOLBARS_ADDRESSBAR) == 0 && !HostTools->Shown);
    HostChoice = IDM_TOOLBARS_LOCKTOOLBARS;
    ContextMenu(Bar, HostRebarWindow, 20, 10);
    HOST_CHECK(!HostLocked);
    HostChoice = 0;
    ContextMenu(Bar, HostRebarWindow, 20, 10);
    HOST_CHECK(HostItemState(IDM_TOOLBARS_LOCKTOOLBARS) == 0);
    HOST_CHECK(HostMenus == 7);

    HostTracks = 0;
    ContextMenu(Bar, HostRebarWindow, 20, 200);
    HOST_CHECK(!HostTracks);
}

/* A screen left of the main one has negative positions */
static void TestSecondScreen()
{
    HOST_TOOLBAR Bar;

    SetWindowPos(Bar.Site->Window, NULL, -500, -300, 0, 0, SWP_NOSIZE);
    ContextMenu(Bar, HostRebarWindow, -450, -285);
    HOST_CHECK(HostTracks == 1 && HostTrackPoint.x == -450 && HostTrackPoint.y == -285);
}

/* The menu key gives no position, the menu opens at the window with the focus */
static void TestMenuKey()
{
    HOST_TOOLBAR Bar;

    ContextMenu(Bar, HostAddress->Window, -1, -1);
    HOST_CHECK(HostTracks == 1 && HostTrackPoint.x == 5 && HostTrackPoint.y == 7);
    HostTrackPoint = {};
    SendMessageW(Bar.Window, WM_CONTEXTMENU, (WPARAM)HostAddress->Window, -1);
    HOST_CHECK(HostTracks == 2 && HostTrackPoint.x == 5 && HostTrackPoint.y == 7);
}

static LRESULT Tip(HOST_TOOLBAR &Bar, UINT_PTR Id, TOOLTIPTEXTW *Notice, UINT Flags = 0)
{
    memset(Notice, 0, sizeof(*Notice));
    memset(Notice->szText, 0xEE, sizeof(Notice->szText));
    Notice->hdr = { HostTools->Window, Id, (UINT)TTN_NEEDTEXTW };
    Notice->uFlags = Flags;
    return SendMessageW(Bar.Window, WM_NOTIFY, Id, (LPARAM)Notice);
}

static UINT Length(const TOOLTIPTEXTW &Notice)
{
    UINT i;

    for (i = 0; i < _countof(Notice.szText) && Notice.szText[i]; i++);
    return i;
}

static void TestTips()
{
    HOST_TOOLBAR Bar;
    TOOLTIPTEXTW Notice;

    /* The page has a longer name than a tip can show */
    Tip(Bar, IDM_GOTO_BACK, &Notice);
    HOST_CHECK(Notice.szText[0] == L'b' && Length(Notice) == _countof(Notice.szText) - 1);
    Tip(Bar, IDM_GOTO_FORWARD, &Notice);
    HOST_CHECK(Notice.szText[0] == L'f' && Length(Notice) == _countof(Notice.szText) - 1);
    Tip(Bar, 4711, &Notice);
    HOST_CHECK(!Length(Notice));
    HostNoTip = TRUE;
    Tip(Bar, IDM_GOTO_BACK, &Notice);
    HOST_CHECK(Notice.szText[0] != L'b');
}

static void TestTipWithoutBrowser()
{
    HOST_TOOLBAR Bar;
    TOOLTIPTEXTW Notice;

    HostNoLog = TRUE;
    Tip(Bar, IDM_GOTO_BACK, &Notice);
    HOST_CHECK(Notice.szText[0] != L'b');
    Bar.Site->NoBrowser = TRUE;
    Tip(Bar, IDM_GOTO_BACK, &Notice);
    HOST_CHECK(Notice.szText[0] != L'b');
}

/* The toolbar draws the views button, the control all others */
static void TestDraw()
{
    HOST_TOOLBAR Bar;
    NMTBCUSTOMDRAW Draw = {};

    Draw.nmcd.hdr = { HostTools->Window, 0, NM_CUSTOMDRAW };
    Draw.nmcd.dwDrawStage = CDDS_PREPAINT;
    Draw.nmcd.rc = { 0, 0, 60, HostRowHeight };
    HOST_CHECK(SendMessageW(Bar.Window, WM_NOTIFY, 0, (LPARAM)&Draw) == CDRF_NOTIFYITEMDRAW);
    Draw.nmcd.dwDrawStage = CDDS_ITEMPREPAINT;
    Draw.nmcd.dwItemSpec = IDM_GOTO_BACK;
    HOST_CHECK(SendMessageW(Bar.Window, WM_NOTIFY, 0, (LPARAM)&Draw) == CDRF_DODEFAULT && !HostImages);
    Draw.nmcd.dwItemSpec = gViewsCommandID;
    HOST_CHECK(SendMessageW(Bar.Window, WM_NOTIFY, 0, (LPARAM)&Draw) == CDRF_SKIPDEFAULT);
    HOST_CHECK(HostImages == 1 && HostTriangles == 1 && !HostIcons && !HostSaved);
    Draw.nmcd.hdr.hwndFrom = HostAddress->Window;
    HOST_CHECK(SendMessageW(Bar.Window, WM_NOTIFY, 0, (LPARAM)&Draw) == 55 && HostImages == 1);
}

int main()
{
    HOST_RUN(TestTravel);
    HOST_RUN(TestHistory);
    HOST_RUN(TestViews);
    HOST_RUN(TestContextMenu);
    HOST_RUN(TestSecondScreen);
    HOST_RUN(TestMenuKey);
    HOST_RUN(TestTips);
    HOST_RUN(TestTipWithoutBrowser);
    HOST_RUN(TestDraw);
    return HOST_CHECK_DONE();
}
