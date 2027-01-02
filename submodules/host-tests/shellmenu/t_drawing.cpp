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

/* First, More with a menu below it, a line */
static void SetMenu(HOST_BAND &Menu, DWORD Flags = 0)
{
    HOST_MENU *Entries = HostNewMenu();

    HostAddItem(Entries, 11, L"&First");
    HostAddItem(Entries, 12, L"More", HostAddItem(HostNewMenu(), 21, L"x"));
    HostAddItem(Entries, 0, L"", NULL, MFT_SEPARATOR);
    HostCurrent = &Menu;
    HOST_CHECK(Menu.Band->SetMenu((HMENU)Entries, NULL, Flags) == S_OK);
}

/* A menu that is as wide as its entries need it */
static void OpenNarrow(HOST_BAND &Menu)
{
    RECT Room = { 0, 0, 100, 200 };

    Menu.Open();
    HOST_CHECK(Menu.Band->OnPosRectChangeDB(&Room) == S_OK);
}

static HOST_WINDOW *Pager(HOST_BAND &Menu, UINT Bar = 0) { return HostWindow(GetParent(Menu.Bar(Bar))); }
static BOOL IsAt(const HOST_WINDOW *Window, LONG Left, LONG Top, LONG Right, LONG Bottom)
{
    return Window->Rect.left == Left && Window->Rect.top == Top && Window->Rect.right == Right && Window->Rect.bottom == Bottom;
}

/* The buttons of a folder stand in a pager, those of a menu in the site itself */
static void TestWindows()
{
    const DWORD Child = WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN;
    const DWORD Common = Child | TBSTYLE_REGISTERDROP | TBSTYLE_LIST | TBSTYLE_FLAT | CCS_NODIVIDER | CCS_NOPARENTALIGN | CCS_NORESIZE | CCS_TOP;
    HOST_BAND Folder;
    HOST_BAND Bar(MENU_BAR);
    HWND Window = NULL;

    SetFolder(Folder);
    HOST_CHECK(Folder.Band->GetWindow(&Window) == S_OK && !Window);
    Folder.Open();
    HOST_CHECK(Folder.Band->GetWindow(&Window) == S_OK && Window == Folder.Bar());
    HOST_CHECK(Folder.Band->GetWindow(NULL) == E_FAIL);
    HOST_CHECK_MSG(Folder.Buttons()->Style == (Common | TBSTYLE_CUSTOMERASE | CCS_VERT), "style %x", Folder.Buttons()->Style);
    HOST_CHECK(Folder.Buttons()->ExStyle == WS_EX_TOOLWINDOW && Folder.Buttons()->Extended == TBSTYLE_EX_DOUBLEBUFFER);
    HOST_CHECK(Pager(Folder)->Class == HostPager && Pager(Folder)->Child == Window && Pager(Folder)->Parent == Folder.Site->Window);
    HOST_CHECK_MSG(Pager(Folder)->Style == (Child | WS_TABSTOP | PGS_VERT | PGS_AUTOSCROLL | PGS_DRAGNDROP), "style %x", Pager(Folder)->Style);
    HOST_CHECK(IsAt(Pager(Folder), 0, 0, 300, 200) && IsAt(Folder.Buttons(), 0, 0, 300, 60));
    HOST_CHECK(Folder.Buttons()->Font);
    HOST_CHECK_MSG(HostSizes == 1 && HostShows == 1 && HostFrames == (HostFlat ? 1 : 0), "%u sizes, %u shows, %u frames", HostSizes, HostShows, HostFrames);
    Folder.Band->ShowDW(FALSE);
    HOST_CHECK(!Folder.Buttons()->Visible);
    Folder.Band->ShowDW(TRUE);
    HOST_CHECK(HostSizes == 1 && HostShows == 2);
    HOST_CHECK(Folder.Buttons()->Visible);
    Folder.Finish();

    SetMenu(Bar);
    Bar.Open();
    HOST_CHECK(Bar.Buttons()->Style == (Common | TBSTYLE_TRANSPARENT) && Bar.Buttons()->Parent == Bar.Site->Window);
    HOST_CHECK(Bar.Buttons()->ExStyle == WS_EX_TOOLWINDOW && Bar.Buttons()->Extended == TBSTYLE_EX_DOUBLEBUFFER && Bar.Buttons()->Font);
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
    HOST_CHECK(Menu.Buttons(0)->Count + Menu.Buttons(1)->Count == 6);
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
    HOST_CHECK(Menu.Band->SetSite(Menu.Site) == S_OK);
    HOST_CHECK(Menu.Band->ShowDW(TRUE) == S_FALSE);
    Menu.Finish();
}

/* A band is as large as its entries. What it does not say stays as the caller left it */
static void TestSizes()
{
    DESKBANDINFO Info = { DBIM_TITLE | DBIM_MODEFLAGS, {}, {}, { 77, 78 }, { 79, 80 } };
    RECT Place = { 5, 6, 155, 46 };
    HOST_BAND Menu;
    HOST_BAND Bar(MENU_BAR);

    SetFolder(Menu);
    HOST_CHECK(Menu.Band->GetBandInfo(0, 0, &Info) == S_OK && !Info.ptMinSize.x && !Info.ptMinSize.y);
    Menu.Open();
    HOST_CHECK(Menu.Buttons()->Padding == MAKELPARAM(4, 4));
    HOST_CHECK(Menu.Band->GetBandInfo(0, 0, &Info) == S_OK && Info.dwMask == DBIM_MODEFLAGS && Info.dwModeFlags == DBIMF_USECHEVRON);
    HOST_CHECK(Info.ptMinSize.x == 100 && Info.ptMinSize.y == 60 && Info.ptMaxSize.x == 100 && Info.ptMaxSize.y == 60);
    HOST_CHECK(Info.ptIntegral.x == 77 && Info.ptIntegral.y == 78 && Info.ptActual.x == 79 && Info.ptActual.y == 80);
    HOST_CHECK(Menu.Band->OnPosRectChangeDB(&Place) == S_OK);
    /* The pager has the place, the buttons in it their full height */
    HOST_CHECK(IsAt(Pager(Menu), 5, 6, 155, 46) && IsAt(Menu.Buttons(), 0, 0, 150, 60) && Menu.Buttons()->ButtonSize == MAKELPARAM(150, 20));
    /* The size is asked for again when there are other buttons */
    SetFolder(Menu, 1);
    HOST_CHECK(Menu.Band->GetBandInfo(0, 0, &Info) == S_OK && Info.ptMinSize.y == 20);
    /* A menu below the folder has one free pixel, and a line is less high than an entry */
    SetMenu(Menu, SMSET_BOTTOM);
    HOST_CHECK(Menu.Band->GetBandInfo(0, 0, &Info) == S_OK && Info.ptMinSize.y == 20 + 49 && Info.ptMinSize.x == 100);
    Menu.Finish();

    SetMenu(Bar);
    Bar.Open();
    Info.ptMaxSize = { 75, 76 };
    HOST_CHECK(Bar.Band->GetBandInfo(0, 0, &Info) == S_OK && Info.dwModeFlags == DBIMF_USECHEVRON);
    HOST_CHECK_MSG(Info.ptMinSize.x == 66 && Info.ptMinSize.y == 22 && Info.ptActual.x == 66 * 2 + 12 && Info.ptActual.y == 22, "%d, %d and %d, %d",
                   (int)Info.ptMinSize.x, (int)Info.ptMinSize.y, (int)Info.ptActual.x, (int)Info.ptActual.y);
    HOST_CHECK(Info.ptMaxSize.x == 75 && Info.ptMaxSize.y == 76 && Info.ptIntegral.x == 77 && Info.ptIntegral.y == 78);
    HOST_CHECK(Bar.Band->OnPosRectChangeDB(&Place) == S_OK && IsAt(Bar.Buttons(), 0, 0, 155, 22));
    HOST_CHECK(Bar.Buttons()->Buttons[0].Width == 66 && Bar.Buttons()->Buttons[2].Width == 12 && HIWORD(Bar.Buttons()->ButtonSize) == 20);
    Bar.Finish();
}

/* A hidden entry takes no room */
static void TestHiddenSize()
{
    DESKBANDINFO Info = {};
    HOST_BAND Menu;

    HostOddItem = 12;
    HostOddFlags = SMIF_HIDDEN;
    SetMenu(Menu);
    Menu.Open();
    HOST_CHECK(Menu.Band->GetBandInfo(0, 0, &Info) == S_OK && Info.ptMaxSize.y == 28);
    Menu.Finish();
}

/* The parts of a menu bar stand below one another. What it says about its size is that of the menu */
static void TestBarOfTwo()
{
    DESKBANDINFO Info = {};
    RECT Place = { 10, 5, 410, 65 };
    HOST_BAND Bar(MENU_BAR);

    SetFolder(Bar);
    SetMenu(Bar, SMSET_TOP);
    Bar.Open();
    HOST_CHECK(Bar.Band->GetBandInfo(0, 0, &Info) == S_OK && Info.ptActual.x == 144 && Info.ptActual.y == 20);
    HOST_CHECK(Bar.Band->OnPosRectChangeDB(&Place) == S_OK);
    for (UINT i = 0; i < 2; i++)
    {
        if (Pager(Bar, i)->Class != HostPager)
            HOST_CHECK(IsAt(Bar.Buttons(i), 0, 0, 410, 20));
        else
            HOST_CHECK(IsAt(Pager(Bar, i), 10, 25, 410, 65) && (Pager(Bar, i)->Style & PGS_HORZ) && IsAt(Bar.Buttons(i), 0, 0, 400, 40));
    }
    Bar.Finish();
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
    HOST_CHECK(Size.iWidth == 100 && Size.iHeight == 60);
    Menu.Finish();
}

/* The pictures are those of the system, in the size that the owner wants. Each reference goes back */
static void TestImages()
{
    HOST_BAND Menu;
    HOST_BAND Bar(MENU_BAR);

    SetFolder(Menu);
    Menu.Open();
    HOST_CHECK(Menu.Buttons()->Images == (HIMAGELIST)&HostImageLists[SHIL_SMALL].List && HIWORD(Menu.Buttons()->ButtonSize) == 20);
    HOST_CHECK(Menu.Band->Exec(&CLSID_MenuBand, 16, 2, NULL, NULL) == S_OK);
    HOST_CHECK(Menu.Buttons()->Images == (HIMAGELIST)&HostImageLists[SHIL_LARGE].List && HIWORD(Menu.Buttons()->ButtonSize) == 32);
    /* The list in use is held */
    HOST_CHECK(HostImageLists[SHIL_LARGE].References > 1 && HostImageLists[SHIL_SMALL].References == 1);
    HostImagesResult = E_FAIL;
    HOST_CHECK(Menu.Band->Exec(&CLSID_MenuBand, 16, 1, NULL, NULL) == S_OK && !Menu.Buttons()->Images);
    HOST_CHECK(HIWORD(Menu.Buttons()->ButtonSize) == 18);
    HostImagesResult = S_OK;
    Menu.Finish();

    SetMenu(Bar);
    Bar.Open();
    HOST_CHECK(!Bar.Buttons()->Images);
    Bar.Finish();
    HOST_CHECK_MSG(HostImageLists[SHIL_LARGE].References == 1 && HostImageLists[SHIL_SMALL].References == 1, "%d and %d references",
                   HostImageLists[SHIL_LARGE].References, HostImageLists[SHIL_SMALL].References);
}

/* The user changes the font or the kind of menus while the menu is open. The window around it tells the band */
static void TestNewSettings()
{
    DESKBANDINFO Info = {};
    HOST_BAND Menu;
    HFONT First;

    SetFolder(Menu);
    Menu.Open();
    First = Menu.Buttons()->Font;
    HostFontHeight = -24;
    HostFlat = TRUE;
    HOST_CHECK(Menu.Band->OnWinEvent(Menu.Site->Window, WM_SETTINGCHANGE, SPI_SETWORKAREA, 0, NULL) == S_OK && Menu.Buttons()->Font == First);
    HOST_CHECK(Menu.Band->OnWinEvent(Menu.Site->Window, WM_SETTINGCHANGE, SPI_SETNONCLIENTMETRICS, 0, NULL) == S_OK);
    HOST_CHECK(Menu.Buttons()->Font != First && HostFonts == 1 && HIWORD(Menu.Buttons()->ButtonSize) == 30);
    HOST_CHECK(Menu.Band->GetBandInfo(0, 0, &Info) == S_OK && Info.ptMaxSize.x == 106 && Info.ptMaxSize.y == 90);
    HostFlat = FALSE;
    HOST_CHECK(Menu.Band->OnWinEvent(Menu.Site->Window, WM_SETTINGCHANGE, SPI_SETFLATMENU, 0, NULL) == S_OK && !Menu.Band->Look().IsFlat());
    Menu.Finish();
}

/* Has the bar draw one of its buttons, or its background */
static LRESULT Draw(HOST_BAND &Menu, DWORD Stage, INT Index = 0)
{
    const HOST_WINDOW *Bar = Menu.Buttons();
    NMTBCUSTOMDRAW Info = {};
    LRESULT Answer;
    HRESULT hr;

    Info.nmcd.dwDrawStage = Stage;
    Info.nmcd.hdc = HOST_CANVAS;
    if (Stage == CDDS_ITEMPREPAINT)
    {
        Info.nmcd.dwItemSpec = Bar->Buttons[Index].Info.idCommand;
        Info.nmcd.lItemlParam = Bar->Buttons[Index].Info.dwData;
        Info.nmcd.rc = { 0, 0, HostButtonRect(Bar, Index).right - HostButtonRect(Bar, Index).left, HIWORD(Bar->ButtonSize) };
    }
    memset(HostCanvas, 0xFF, sizeof(HostCanvas));
    memset(HostTexts, 0, sizeof(HostTexts));
    HostTextCount = 0;
    HostPicture = { -9 };
    Answer = Menu.Notify(Menu.Bar(), &Info.nmcd.hdr, NM_CUSTOMDRAW, &hr);
    HOST_CHECK(hr == S_OK && !HostSelected);
    return Answer;
}

static BOOL IsFilled(LONG Left, LONG Top, LONG Right, LONG Bottom, BYTE Value)
{
    for (LONG y = Top; y < Bottom; y++)
    {
        for (LONG x = Left; x < Right; x++)
        {
            if (HostCanvas[y][x] != Value)
                return FALSE;
        }
    }
    return TRUE;
}
static BOOL IsText(UINT Index, PCWSTR Text, LONG Left, LONG Top, INT Color, UINT Format)
{
    const HOST_TEXT &Drawn = HostTexts[Index];

    return Index < HostTextCount && !wcscmp(Drawn.Text, Text) && Drawn.Rect.left == Left && Drawn.Rect.top == Top && Drawn.Color == Color &&
           Drawn.Format == (DT_SINGLELINE | DT_VCENTER | DT_NOCLIP | Format);
}

/* Four columns that end six pixels from the right edge, each two pixels shorter than the one before it */
static BOOL IsArrow(BYTE Color, BYTE Background)
{
    BOOL Result = IsFilled(98, 1, 99, 19, Background) && IsFilled(89, 1, 90, 19, Background);

    for (LONG i = 0; i < 4; i++)
    {
        Result = Result && IsFilled(90 + i, 6 + i, 91 + i, 13 - i, Color);
        Result = Result && IsFilled(90 + i, 1, 91 + i, 6 + i, Background) && IsFilled(90 + i, 13 - i, 91 + i, 19, Background);
    }
    return Result;
}

/* A menu draws everything itself. A flat one has two colours for the mark */
static void TestRows()
{
    for (UINT Flat = 0; Flat < 2; Flat++)
    {
        const BYTE Mark = Flat ? COLOR_MENUHILIGHT : COLOR_HIGHLIGHT;
        HOST_BAND Menu;

        HostFlat = Flat;
        SetFolder(Menu);
        OpenNarrow(Menu);
        HOST_CHECK(Draw(Menu, CDDS_PREPAINT) == (CDRF_NOTIFYITEMDRAW | CDRF_NOTIFYPOSTPAINT));
        HOST_CHECK(Draw(Menu, CDDS_PREERASE) == CDRF_SKIPDEFAULT && IsFilled(0, 0, 100, 32, COLOR_MENU));
        HOST_CHECK(Draw(Menu, CDDS_ITEMPREPAINT, 0) == CDRF_SKIPDEFAULT && IsArrow(COLOR_MENUTEXT, COLOR_MENU) && IsFilled(0, 0, 90, 20, COLOR_MENU));
        HOST_CHECK(HostTextCount == 1 && IsText(0, L"a", 25, 0, COLOR_MENUTEXT, DT_NOPREFIX) && IsFilled(100, 0, 160, 20, 0xFF));
        HOST_CHECK(HostPicture.Image == 51 && HostPicture.X == 2 && HostPicture.Y == 2);
        /* An item without a menu has no arrow */
        HOST_CHECK(Draw(Menu, CDDS_ITEMPREPAINT, 1) == CDRF_SKIPDEFAULT && IsFilled(0, 0, 100, 20, COLOR_MENU) && HostPicture.Image == 52);

        SendMessageW(Menu.Bar(), WM_MOUSEMOVE, 0, MAKELPARAM(50, 10));
        HOST_CHECK(Draw(Menu, CDDS_ITEMPREPAINT, 0) == CDRF_SKIPDEFAULT && IsFilled(1, 1, 89, 19, Mark));
        HOST_CHECK(IsFilled(0, 0, 100, 1, COLOR_HIGHLIGHT) && IsFilled(0, 19, 100, 20, COLOR_HIGHLIGHT) && IsFilled(99, 0, 100, 20, COLOR_HIGHLIGHT));
        HOST_CHECK(IsArrow(Flat ? COLOR_MENUTEXT : COLOR_HIGHLIGHTTEXT, Mark) && IsText(0, L"a", 25, 0, COLOR_HIGHLIGHTTEXT, DT_NOPREFIX));
        /* The entry of the open menu stands out when nothing has the mark */
        SendMessageW(Menu.Bar(), WM_TIMER, Menu.Buttons()->Timer, 0);
        Menu.Band->LoseMark();
        HOST_CHECK(Menu.Buttons()->Hot == -1 && Draw(Menu, CDDS_ITEMPREPAINT, 0) && IsFilled(1, 1, 89, 19, Mark));
        SendMessageW(Menu.Bar(), WM_MOUSEMOVE, 0, MAKELPARAM(50, 30));
        HOST_CHECK(Draw(Menu, CDDS_ITEMPREPAINT, 0) && IsFilled(0, 0, 89, 20, COLOR_MENU));
        HOST_CHECK(Draw(Menu, CDDS_ITEMPREPAINT, 1) && IsFilled(1, 1, 99, 19, Mark));
        Menu.Finish();
    }
}

/* A line goes through the whole width. A grey entry looks cut into the menu and never stands out */
static void TestLinesAndGrey()
{
    for (UINT Flat = 0; Flat < 2; Flat++)
    {
        HOST_BAND Menu;

        HostFlat = Flat;
        HostOddItem = 12;
        HostOddFlags = SMIF_DISABLED;
        SetMenu(Menu);
        OpenNarrow(Menu);
        SendMessageW(Menu.Bar(), WM_MOUSEMOVE, 0, MAKELPARAM(50, 30));
        HOST_CHECK(Draw(Menu, CDDS_ITEMPREPAINT, 1) == CDRF_SKIPDEFAULT && HostTextCount == 2);
        HOST_CHECK(IsText(0, L"More", 26, 1, COLOR_3DHILIGHT, 0) && IsText(1, L"More", 25, 0, COLOR_3DSHADOW, 0));
        HOST_CHECK(IsFilled(0, 0, 90, 20, COLOR_MENU) && IsArrow(COLOR_MENUTEXT, COLOR_MENU));
        HOST_CHECK(HostPicture.Image == 112 && HostPicture.State == ILS_SATURATE);
        HOST_CHECK(Draw(Menu, CDDS_ITEMPREPAINT, 0) && HostPicture.Image == 111 && HostPicture.State == ILS_NORMAL);
        Menu.Finish();

        HOST_BAND Line;
        HOST_MENU *Entries = HostNewMenu();

        HostAddItem(Entries, 0, L"", NULL, MFT_SEPARATOR);
        HostAddItem(Entries, 11, L"&First");
        HostCurrent = &Line;
        HOST_CHECK(Line.Band->SetMenu((HMENU)Entries, NULL, 0) == S_OK);
        OpenNarrow(Line);
        HOST_CHECK(Draw(Line, CDDS_POSTPAINT) == CDRF_DODEFAULT);
        HOST_CHECK(IsFilled(0, 0, 100, 3, COLOR_MENU) && IsFilled(0, 3, 2, 5, COLOR_MENU) && IsFilled(2, 3, 98, 4, COLOR_3DSHADOW));
        HOST_CHECK(IsFilled(98, 3, 100, 5, COLOR_MENU) && IsFilled(2, 4, 98, 5, Flat ? COLOR_MENU : COLOR_3DHILIGHT) && IsFilled(0, 5, 100, 8, COLOR_MENU));
        /* The sign of the letter shows only if the user wants it */
        HOST_CHECK(Draw(Line, CDDS_ITEMPREPAINT, 1) && IsText(0, L"&First", 25, 0, COLOR_MENUTEXT, 0));
        HostHidesSigns = TRUE;
        HOST_CHECK(Draw(Line, CDDS_ITEMPREPAINT, 1) && IsText(0, L"&First", 25, 0, COLOR_MENUTEXT, DT_HIDEPREFIX));
        HostHidesSigns = FALSE;
        Line.Finish();
    }
}

/* The check lies on the picture, in the middle of a square at the start of the row. New entries have a color of their own */
static void TestChecks()
{
    static const PCSTR Check[] = { "......x", ".....xx", "x...xxx", "xx.xxx.", "xxxxx..", ".xxx...", "..x...." };

    for (UINT Case = 0; Case < 4; Case++)
    {
        const BYTE Back = Case == 3 ? COLOR_INFOBK : COLOR_MENU;
        HOST_BAND Menu;

        HostFlat = Case & 1;
        HostItemFlags = SMIF_CHECKED | (Case == 3 ? SMIF_NEW : 0);
        SetMenu(Menu);
        OpenNarrow(Menu);
        SendMessageW(Menu.Bar(), WM_MOUSEMOVE, 0, MAKELPARAM(50, 10));
        for (INT i = 0; i < 2; i++)
        {
            const BYTE Ground = i ? Back : Case & 1 ? COLOR_MENUHILIGHT : COLOR_HIGHLIGHT;
            const BYTE Color = i || (Case & 1) ? COLOR_MENUTEXT : COLOR_HIGHLIGHTTEXT;

            HOST_CHECK(Draw(Menu, CDDS_ITEMPREPAINT, i) == CDRF_SKIPDEFAULT && IsFilled(2, 2, 6, 18, Ground) && IsFilled(13, 2, 89, 18, Ground));
            for (LONG y = 0; y < 7; y++)
            {
                for (LONG x = 0; x < 7; x++)
                    HOST_CHECK_MSG(HostCanvas[6 + y][6 + x] == (Check[y][x] == 'x' ? Color : Ground), "case %u, entry %d: %d, %d", Case, i, (int)x, (int)y);
            }
        }
        Menu.Finish();
    }
}

/* A menu bar shows the background of its window. The mark is a color if the menus are flat, and an edge that goes down if they are not */
static void TestMenuBar()
{
    for (UINT Flat = 0; Flat < 2; Flat++)
    {
        const INT Lit = Flat ? COLOR_HIGHLIGHTTEXT : COLOR_MENUTEXT;
        const BYTE Inside = Flat ? COLOR_HIGHLIGHT : 0xFF, Edge = Flat ? COLOR_HIGHLIGHT : HOST_EDGE, Low = Flat ? COLOR_HIGHLIGHT : HOST_LOW_EDGE;
        HOST_BAND Menu(MENU_BAR);

        HostFlat = Flat;
        HostOddItem = 0;
        SetMenu(Menu);
        Menu.Open();
        HOST_CHECK(Draw(Menu, CDDS_ITEMPREPAINT, 0) == CDRF_SKIPDEFAULT && IsFilled(0, 0, 160, 32, 0xFF));
        HOST_CHECK(HostTextCount == 1 && IsText(0, L"&First", 8, 0, COLOR_MENUTEXT, 0) && HostPicture.Image == -9);
        /* A window that is not in front changes nothing */
        HostForeground = (HWND)0x999;
        HOST_CHECK(Draw(Menu, CDDS_ITEMPREPAINT, 0) && IsText(0, L"&First", 8, 0, COLOR_MENUTEXT, 0));
        HostForeground = Menu.Site->Window;
        SendMessageW(Menu.Bar(), WM_MOUSEMOVE, 0, MAKELPARAM(30, 10));
        HOST_CHECK(Draw(Menu, CDDS_ITEMPREPAINT, 0) && IsFilled(1, 1, 65, 19, Inside) && IsText(0, L"&First", 8, 0, Lit, 0));
        HOST_CHECK(IsFilled(0, 0, 66, 1, Edge) && IsFilled(0, 19, 66, 20, Edge) && IsFilled(65, 0, 66, 20, Edge));
        HOST_CHECK(Draw(Menu, CDDS_ITEMPREPAINT, 1) && IsFilled(0, 0, 160, 32, 0xFF));
        /* As long as the menu is open, the button is down */
        HOST_CHECK(Menu.Band->TakeKey(VK_RIGHT) && Menu.Band->TakeKey(VK_DOWN) && Menu.Band->HasOpenMenu());
        HOST_CHECK(Menu.Buttons()->Buttons[1].Info.fsState == (TBSTATE_ENABLED | TBSTATE_PRESSED));
        HOST_CHECK(Draw(Menu, CDDS_ITEMPREPAINT, 1) && IsFilled(1, 1, 65, 19, Inside) && IsFilled(0, 0, 66, 1, Low) && IsFilled(65, 0, 66, 20, Low));
        HOST_CHECK(HostTextCount == 1 && IsText(0, L"More", Flat ? 8 : 9, Flat ? 0 : 1, Lit, 0));
        Menu.Band->ForgetOpenMenu();
        HostPopupBand.Release();
        HOST_CHECK(Menu.Buttons()->Buttons[1].Info.fsState == TBSTATE_ENABLED && Draw(Menu, CDDS_ITEMPREPAINT, 1) && IsFilled(0, 0, 66, 1, Edge));
        /* The line has two shades */
        HOST_CHECK(Draw(Menu, CDDS_POSTPAINT) == CDRF_DODEFAULT && IsFilled(0, 0, 137, 32, 0xFF) && IsFilled(139, 0, 160, 32, 0xFF));
        HOST_CHECK(IsFilled(137, 2, 138, 18, COLOR_3DSHADOW) && IsFilled(138, 2, 139, 18, COLOR_3DHILIGHT) && IsFilled(137, 18, 139, 32, 0xFF));
        Menu.Finish();

        HOST_BAND Grey(MENU_BAR);

        HostOddItem = 11;
        HostOddFlags = SMIF_DISABLED;
        SetMenu(Grey);
        Grey.Open();
        SendMessageW(Grey.Bar(), WM_MOUSEMOVE, 0, MAKELPARAM(30, 10));
        HOST_CHECK(Draw(Grey, CDDS_ITEMPREPAINT, 0) && HostTextCount == 2 && IsText(0, L"&First", 9, 1, COLOR_3DHILIGHT, 0));
        HOST_CHECK(IsText(1, L"&First", 8, 0, COLOR_3DSHADOW, 0));
        Grey.Finish();
    }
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
    HOST_RUN(TestHiddenSize);
    HOST_RUN(TestBarOfTwo);
    HOST_RUN(TestPager);
    HOST_RUN(TestImages);
    HOST_RUN(TestNewSettings);
    HOST_RUN(TestRows);
    HOST_RUN(TestLinesAndGrey);
    HOST_RUN(TestChecks);
    HOST_RUN(TestMenuBar);
    return HOST_CHECK_DONE();
}
