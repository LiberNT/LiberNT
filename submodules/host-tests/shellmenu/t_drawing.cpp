/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Windows, sizes, pictures and colours of a menu
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "menuworld.h"

static void SetFolder(HOST_BAND &Menu, UINT Count = 3)
{
    static const HOST_ENTRY Entries[] = { { L"a", TRUE }, { L"b", FALSE }, { L"c", TRUE } };

    HostEntryCount = Count;
    for (UINT i = 0; i < Count; i++)
        HostEntries[i] = Entries[i];
    HostCurrent = &Menu;
    HOST_CHECK(Menu.SetFolder(4) == S_OK);
}
static void SetMenu(HOST_BAND &Menu)
{
    HOST_MENU *Entries = HostNewMenu();

    HostAddItem(Entries, 11, L"First");
    HostAddItem(Entries, 12, L"More", HostAddItem(HostNewMenu(), 21, L"x"));
    HostCurrent = &Menu;
    HOST_CHECK(Menu.Band->SetMenu((HMENU)Entries, NULL, 0) == S_OK);
}

static HOST_WINDOW *Pager(HOST_BAND &Menu) { return HostWindow(GetParent(Menu.Bar())); }

/* The buttons of a folder stand in a pager, those of a menu in the site itself */
static void TestWindows()
{
    const DWORD Common = WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN | TBSTYLE_TOOLTIPS | TBSTYLE_TRANSPARENT |
                         TBSTYLE_REGISTERDROP | TBSTYLE_LIST | TBSTYLE_FLAT | TBSTYLE_CUSTOMERASE | CCS_NODIVIDER | CCS_NOPARENTALIGN |
                         CCS_NORESIZE | CCS_TOP;
    HOST_BAND Folder;
    HOST_BAND Bar(SMINIT_TOPLEVEL);
    HWND Window = NULL;

    SetFolder(Folder);
    HOST_CHECK(Folder.Band->GetWindow(&Window) == S_OK && !Window);
    Folder.Open();
    HOST_CHECK(Folder.Band->GetWindow(&Window) == S_OK && Window == Folder.Bar());
    HOST_CHECK(Folder.Band->GetWindow(NULL) == E_FAIL);
    HOST_CHECK_MSG(Folder.Buttons()->Style == (Common | CCS_VERT), "style %x", Folder.Buttons()->Style);
    HOST_CHECK(Pager(Folder)->Class == HostPager && Pager(Folder)->Child == Window && Pager(Folder)->Parent == Folder.Site->Window);
    HOST_CHECK(Pager(Folder)->Style == (WS_CHILD | WS_VISIBLE | PGS_VERT));
    HOST_CHECK(Pager(Folder)->Rect.right == 300 && Pager(Folder)->Rect.bottom == 200);
    HOST_CHECK(HostThemes == 1);
    Folder.Band->ShowDW(FALSE);
    HOST_CHECK(!Folder.Buttons()->Visible);
    Folder.Band->ShowDW(TRUE);
    HOST_CHECK(Folder.Buttons()->Visible);
    Folder.Finish();

    SetMenu(Bar);
    Bar.Open();
    HOST_CHECK(Bar.Buttons()->Style == Common && Bar.Buttons()->Parent == Bar.Site->Window);
    Bar.Finish();
}

/* The band moves to another site: one set of windows, with all buttons */
static void TestNewSite()
{
    CComPtr<HostSite> First;
    HOST_BAND Menu;

    SetFolder(Menu);
    SetMenu(Menu);
    Menu.Open();
    HOST_CHECK(HostAliveWindows(HostButtons) == 2 && HostAliveWindows(HostPager) == 1);
    First = Menu.Site;
    Menu.Site.Release();
    Menu.Site.Attach(new HostSite);
    HOST_CHECK(Menu.Band->SetSite(NULL) == S_OK && Menu.Band->SetSite(Menu.Site) == S_OK);
    HOST_CHECK_MSG(HostAliveWindows(HostButtons) == 2 && HostAliveWindows(HostPager) == 1, "%u bars, %u pagers", HostAliveWindows(HostButtons),
                   HostAliveWindows(HostPager));
    HOST_CHECK(Menu.Buttons(0)->Count + Menu.Buttons(1)->Count == 5);
    First.Release();
    HOST_CHECK(HostAliveWindows(HostButtons) == 2);
    Menu.Finish();
}

/* The site destroys its window before the band goes */
static void TestSiteFirst()
{
    HOST_BAND Menu;

    SetFolder(Menu);
    SetMenu(Menu);
    Menu.Open();
    DestroyWindow(Menu.Site->Window);
    HOST_CHECK(!HostAliveWindows(HostButtons) && !HostAliveWindows(HostPager));
    Menu.Finish();
}

/* The site lets go of the band first, so that nobody hands on what the buttons say */
static void TestSiteLetsGo()
{
    HOST_BAND Menu;

    SetFolder(Menu);
    SetMenu(Menu);
    Menu.Open();
    HostCurrent = NULL;
    DestroyWindow(Menu.Site->Window);
    HOST_CHECK(!HostAllocated);
    HOST_CHECK(Menu.Band->SetSite(NULL) == S_OK);
    Menu.Finish();
}

/* The last reference goes while the menu is still open */
static void TestNotClosed()
{
    HOST_BAND Menu;

    SetFolder(Menu);
    SetMenu(Menu);
    Menu.Open();
    Menu.Finish(FALSE);
}

/* Without windows there is no menu, but nothing breaks either */
static void TestNoWindows()
{
    HOST_BAND Menu;

    HostNoWindow = TRUE;
    SetFolder(Menu);
    SetMenu(Menu);
    Menu.Site.Attach(new HostSite);
    HOST_CHECK(FAILED(Menu.Band->SetSite(Menu.Site)));
    HOST_CHECK(FAILED(Menu.Band->ShowDW(TRUE)));
    Menu.Finish();
}

/* A band is as large as its buttons */
static void TestSizes()
{
    DESKBANDINFO Info = {};
    RECT Place = { 5, 6, 155, 46 };
    HOST_BAND Menu;
    HOST_WINDOW *Bar;

    SetFolder(Menu);
    HOST_CHECK(Menu.Band->GetBandInfo(0, 0, &Info) == S_OK && !Info.ptMinSize.y && !Info.ptIntegral.y);
    Menu.Open();
    HOST_CHECK(Menu.Band->GetBandInfo(0, 0, &Info) == S_OK);
    HOST_CHECK(Info.ptMinSize.x == 120 && Info.ptMinSize.y == 60 && Info.ptMaxSize.x == 120 && Info.ptMaxSize.y == 60);
    HOST_CHECK(Info.ptIntegral.x == 100 && Info.ptIntegral.y == 20);
    HOST_CHECK(Menu.Band->OnPosRectChangeDB(&Place) == S_OK);
    Bar = Menu.Buttons();
    /* The pager has the place, the buttons in it their full height */
    HOST_CHECK(Pager(Menu)->Rect.left == 5 && Pager(Menu)->Rect.top == 6 && Pager(Menu)->Rect.right == 155 && Pager(Menu)->Rect.bottom == 46);
    HOST_CHECK(Bar->Rect.right - Bar->Rect.left == 150 && Bar->Rect.bottom - Bar->Rect.top == 60);
    HOST_CHECK(Bar->ButtonSize == MAKELPARAM(150, 20));
    /* The size is asked for again when there are other buttons */
    SetFolder(Menu, 1);
    HOST_CHECK(Menu.Band->GetBandInfo(0, 0, &Info) == S_OK && Info.ptMinSize.y == 20);
    Menu.Finish();

    HOST_BAND Bars(SMINIT_TOPLEVEL);

    SetMenu(Bars);
    Bars.Open();
    HOST_CHECK(Bars.Band->GetBandInfo(0, 0, &Info) == S_OK && Info.ptMinSize.x == 100 && Info.ptMinSize.y == 40);
    HOST_CHECK(Bars.Band->OnPosRectChangeDB(&Place) == S_OK);
    HOST_CHECK(Bars.Buttons()->Rect.left == 5 && Bars.Buttons()->Rect.right == 155 && Bars.Buttons()->ButtonSize == MAKELPARAM(100, 20));
    Bars.Finish();
}

/* The pager asks how large its buttons are */
static void TestPager()
{
    NMPGCALCSIZE Size = {};
    HOST_BAND Menu;
    HWND Window;

    SetFolder(Menu);
    Menu.Open();
    Window = GetParent(Menu.Bar());
    Size.dwFlag = PGF_CALCHEIGHT;
    Menu.Notify(Window, &Size.hdr, PGN_CALCSIZE);
    HOST_CHECK(Size.iHeight == 60 && !Size.iWidth);
    Size.dwFlag = PGF_CALCWIDTH;
    Menu.Notify(Window, &Size.hdr, PGN_CALCSIZE);
    HOST_CHECK(Size.iWidth == 100);
    /* It scrolls by a timer of its own, which can have the number of ours */
    SendMessageW(Window, WM_TIMER, 1, 0);
    SendMessageW(Window, WM_TIMER, 2, 0);
    HOST_CHECK_MSG(HostPagerTimers == 2, "%u timers", HostPagerTimers);
    Menu.Finish();
}

/* The pictures are those of the system, in the size that the owner wants. Each reference goes back */
static void TestImages()
{
    HOST_BAND Menu;
    HOST_BAND Bar(SMINIT_TOPLEVEL);

    SetFolder(Menu);
    Menu.Open();
    HOST_CHECK(Menu.Buttons()->Images == (HIMAGELIST)&HostImageLists[SHIL_SMALL].List && Menu.Buttons()->Padding == MAKELPARAM(4, 4));
    HOST_CHECK(Menu.Band->Exec(&CLSID_MenuBand, 16, 2, NULL, NULL) == S_OK);
    Menu.Band->ShowDW(FALSE);
    Menu.Band->ShowDW(TRUE);
    HOST_CHECK(Menu.Buttons()->Images == (HIMAGELIST)&HostImageLists[SHIL_LARGE].List && Menu.Buttons()->Padding == MAKELPARAM(4, 0));
    /* The list in use is held */
    HOST_CHECK(HostImageLists[SHIL_LARGE].References > 1);
    HostImagesResult = E_FAIL;
    Menu.Band->ShowDW(FALSE);
    Menu.Band->ShowDW(TRUE);
    HOST_CHECK(!Menu.Buttons()->Images);
    HostImagesResult = S_OK;
    Menu.Band->ShowDW(FALSE);
    Menu.Band->ShowDW(TRUE);
    Menu.Finish();

    SetMenu(Bar);
    Bar.Open();
    HOST_CHECK(!Bar.Buttons()->Images && !Bar.Buttons()->Padding);
    Bar.Finish();
    HOST_CHECK_MSG(HostImageLists[SHIL_LARGE].References == 1 && HostImageLists[SHIL_SMALL].References == 1, "%d and %d references",
                   HostImageLists[SHIL_LARGE].References, HostImageLists[SHIL_SMALL].References);
}

static LRESULT Draw(HOST_BAND &Menu, NMTBCUSTOMDRAW &Info, DWORD Stage, UINT Id, UINT State = 0)
{
    HRESULT hr;
    LRESULT Answer;

    Info = {};
    Info.nmcd.dwDrawStage = Stage;
    Info.nmcd.dwItemSpec = Id;
    Info.nmcd.uItemState = State;
    Info.nmcd.rc = { 0, 20, 100, 40 };
    Info.nmcd.hdc = (HDC)0x33;
    HostFills = HostTexts = 0;
    Answer = Menu.Notify(Menu.Bar(), &Info.nmcd.hdr, NM_CUSTOMDRAW, &hr);
    HOST_CHECK(hr == S_OK);
    return Answer;
}

/* A menu draws its background itself, in one of two colours */
static void TestColors()
{
    const DWORD Own = CDRF_NOTIFYPOSTPAINT | TBCDRF_NOBACKGROUND | TBCDRF_NOEDGES | TBCDRF_NOOFFSET | TBCDRF_NOMARK | TBCDRF_USECDCOLORS;

    for (UINT Flat = 0; Flat < 2; Flat++)
    {
        NMTBCUSTOMDRAW Info;
        HOST_BAND Menu;

        HostFlat = Flat;
        SetFolder(Menu);
        Menu.Open();
        HOST_CHECK(Draw(Menu, Info, CDDS_PREPAINT, 0) == CDRF_NOTIFYITEMDRAW);
        HOST_CHECK(Draw(Menu, Info, CDDS_ITEMPREPAINT, 1, CDIS_HOT | CDIS_CHECKED | CDIS_FOCUS) == (LRESULT)Own);
        HOST_CHECK(HostFills == 1 && HostFillBrush == GetSysColorBrush(COLOR_MENU) && HostTextColor == GetSysColor(COLOR_MENUTEXT));
        HOST_CHECK(Info.clrText == GetSysColor(COLOR_MENUTEXT) && Info.iListGap == 4 && Info.nmcd.uItemState == CDIS_FOCUS);
        SendMessageW(Menu.Bar(), WM_APP + 42, 0, MAKELPARAM(FALSE, TRUE));
        HOST_CHECK(Draw(Menu, Info, CDDS_ITEMPREPAINT, 1) == (LRESULT)Own && Info.nmcd.uItemState == CDIS_HOT);
        HOST_CHECK(HostFillBrush == GetSysColorBrush(Flat ? COLOR_MENUHILIGHT : COLOR_HIGHLIGHT) && Info.clrText == GetSysColor(COLOR_HIGHLIGHTTEXT));
        /* The open menu keeps its item marked when the mouse is gone */
        SendMessageW(Menu.Bar(), WM_TIMER, Menu.Buttons()->Timer, 0);
        SendMessageW(Menu.Bar(), WM_APP + 42, -1, MAKELPARAM(FALSE, TRUE));
        Draw(Menu, Info, CDDS_ITEMPREPAINT, 1);
        HOST_CHECK(Info.nmcd.uItemState == CDIS_HOT);
        Draw(Menu, Info, CDDS_ITEMPREPAINT, 2);
        HOST_CHECK(!Info.nmcd.uItemState);
        HOST_CHECK(!Draw(Menu, Info, CDDS_POSTPAINT, 0));
        Menu.Finish();
    }
}

/* A folder has an arrow at its right edge */
static void TestArrow()
{
    NMTBCUSTOMDRAW Info;
    HOST_BAND Menu;

    SetFolder(Menu);
    Menu.Open();
    HOST_CHECK(Draw(Menu, Info, CDDS_ITEMPOSTPAINT, 1) == TRUE && HostTexts == 1 && !HostSelected);
    HOST_CHECK(HostTextRect.right == 101 && HostTextFormat == (DT_NOCLIP | DT_VCENTER | DT_RIGHT | DT_SINGLELINE));
    HOST_CHECK(Draw(Menu, Info, CDDS_ITEMPOSTPAINT, 2) == TRUE && !HostTexts);
    HOST_CHECK(Draw(Menu, Info, CDDS_ITEMPOSTPAINT, 77) == TRUE && !HostTexts);
    Menu.Finish();
}

/* A menu bar lets the system draw, and is grey while its window is not in front */
static void TestMenuBar()
{
    NMTBCUSTOMDRAW Info;
    HOST_BAND Menu(SMINIT_TOPLEVEL);

    SetMenu(Menu);
    Menu.Open();
    HOST_CHECK(!Draw(Menu, Info, CDDS_ITEMPREPAINT, 11, CDIS_HOT) && !HostFills);
    HOST_CHECK(Info.clrText == GetSysColor(COLOR_MENUTEXT) && !Info.nmcd.uItemState);
    HostForeground = (HWND)0x999;
    Draw(Menu, Info, CDDS_ITEMPREPAINT, 11);
    HOST_CHECK(Info.clrText == GetSysColor(COLOR_GRAYTEXT));
    HostForeground = Menu.Site->Window;
    SendMessageW(Menu.Bar(), WM_APP + 42, 0, MAKELPARAM(FALSE, TRUE));
    HOST_CHECK(!Draw(Menu, Info, CDDS_ITEMPREPAINT, 11) && Info.nmcd.uItemState == CDIS_HOT && !HostFills);
    /* The user turns flat menus on */
    HostFlat = TRUE;
    Menu.Band->OnWinEvent(Menu.Site->Window, WM_WININICHANGE, SPI_SETFLATMENU, 0, NULL);
    HOST_CHECK(Draw(Menu, Info, CDDS_ITEMPREPAINT, 11) && HostFillBrush == GetSysColorBrush(COLOR_MENUHILIGHT));
    HOST_CHECK(!Draw(Menu, Info, CDDS_ITEMPREPAINT, 12));
    Menu.Finish();
}

/* Another item under the mouse is a reason to draw */
static void TestRedraw()
{
    HOST_BAND Menu;
    UINT Before;

    SetFolder(Menu);
    Menu.Open();
    Before = Menu.Buttons()->Invalid;
    SendMessageW(Menu.Bar(), WM_APP + 42, 0, MAKELPARAM(FALSE, TRUE));
    HOST_CHECK(Menu.Buttons()->Invalid > Before);
    Before = Menu.Buttons()->Invalid;
    Menu.Band->_ChangePopupItem(NULL, 5);
    HOST_CHECK(Menu.Buttons()->Invalid > Before);
    Menu.Finish();
}

int main()
{
    HOST_RUN(TestWindows);
    HOST_RUN(TestNewSite);
    HOST_RUN(TestSiteFirst);
    HOST_RUN(TestSiteLetsGo);
    HOST_RUN(TestNotClosed);
    HOST_RUN(TestNoWindows);
    HOST_RUN(TestSizes);
    HOST_RUN(TestPager);
    HOST_RUN(TestImages);
    HOST_RUN(TestColors);
    HOST_RUN(TestArrow);
    HOST_RUN(TestMenuBar);
    HOST_RUN(TestRedraw);
    return HOST_CHECK_DONE();
}
