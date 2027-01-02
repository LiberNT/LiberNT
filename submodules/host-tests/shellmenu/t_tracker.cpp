/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What a message loop fetches goes to the open menus
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "menuworld.h"

#define OTHER_WINDOW ((HWND)0x5008)

/* A message as the loop gets it */
static MSG Fetch(UINT Message, POINT Place, WPARAM wParam = 0, LPARAM lParam = 0, WPARAM Remove = PM_REMOVE)
{
    MSG Result = { HostCapture ? HostCapture : OTHER_WINDOW, Message, wParam, lParam, 0, Place };

    HostCursor = Place;
    if (HostHooks[0].Procedure)
        HostHooks[0].Procedure(HC_ACTION, Remove, (LPARAM)&Result);
    if (Remove == PM_REMOVE)
        DispatchMessageW(&Result);
    return Result;
}
static MSG Key(WPARAM Code, UINT Message = WM_KEYDOWN) { return Fetch(Message, HostCursor, Code); }

/* A message as the loop of a system menu gets it. TRUE when the menu does not see it */
static BOOL Filter(UINT Message, POINT Place, WPARAM wParam = 0)
{
    MSG Result = { OTHER_WINDOW, Message, wParam, 0, 0, Place };

    HOST_CHECK(HostHooks[1].Procedure != NULL);
    HostCursor = Place;
    return HostHooks[1].Procedure && HostHooks[1].Procedure(MSGF_MENU, 0, (LPARAM)&Result);
}

/* First, More with a menu below it, a line, Next with a menu, Last */
static void SetMenu(HOST_BAND &Menu, HWND Owner = (HWND)0x50)
{
    HOST_MENU *Entries = HostNewMenu();

    HostAddItem(Entries, 11, L"&First");
    HostAddItem(Entries, 12, L"More", HostAddItem(HostAddItem(HostNewMenu(), 21, L"x"), 23, L"z", HostAddItem(HostNewMenu(), 24, L"t")));
    HostAddItem(Entries, 0, L"", NULL, MFT_SEPARATOR);
    HostAddItem(Entries, 13, L"Ne&xt", HostAddItem(HostNewMenu(), 22, L"y"));
    HostAddItem(Entries, 14, L"Made && f&xed");
    HostCurrent = &Menu;
    HOST_CHECK(Menu.Band->SetMenu((HMENU)Entries, Owner, 0) == S_OK);
}

/* The window around the menu gives it its place */
static void Open(HOST_BAND &Menu)
{
    RECT Room = { 0, 0, 100, 100 };

    Menu.Open();
    if (!Menu.Band->IsVertical())
        Room = { 0, 0, 500, 22 };
    HOST_CHECK(Menu.Band->OnPosRectChangeDB(&Room) == S_OK);
}

static POINT PlaceOf(HOST_BAND &Menu, int Index)
{
    const RECT Rect = HostButtonRect(Menu.Buttons(), Index);
    POINT Place = { (Rect.left + Rect.right) / 2, (Rect.top + Rect.bottom) / 2 };

    ClientToScreen(Menu.Bar(), &Place);
    return Place;
}
static BOOL IsMarked(HOST_BAND &Menu, int Index) { return Menu.Buttons()->Hot == Index; }

/* A menu bar has its keys and its mouse from the system. A menu has them as long as it is open */
static void TestHooks()
{
    HOST_BAND Bar(MENU_BAR);
    HWND Frame;

    SetMenu(Bar);
    Open(Bar);
    HOST_CHECK(!HostHooks[0].Procedure && !HostHooks[1].Procedure && !HostCapture && !HostSlot);
    Bar.Finish();

    HOST_BAND Menu;

    SetMenu(Menu);
    Open(Menu);
    Frame = Menu.Band->SiteWindow();
    HOST_CHECK(HostHooks[0].Procedure && HostHooks[0].Kind == WH_GETMESSAGE && !HostHooks[1].Procedure);
    HOST_CHECK(Frame && HostCapture == Frame);
    HOST_CHECK(SUCCEEDED(Menu.Band->ShowDW(FALSE)));
    HOST_CHECK(!HostHooks[0].Procedure && !HostCapture && !HostSlot);
    HOST_CHECK(SUCCEEDED(Menu.Band->ShowDW(TRUE)));
    HOST_CHECK(HostHooks[0].Procedure && HostCapture == Frame);
    Menu.Finish();
    HOST_CHECK(!HostSlot);
}

/* A program can let go of an open menu without closing it */
static void TestLetGo()
{
    HOST_BAND Menu;

    SetMenu(Menu);
    Open(Menu);
    Fetch(WM_MOUSEMOVE, PlaceOf(Menu, 1));
    HOST_CHECK(HostSlot != NULL);
    Menu.Finish(FALSE);
    HOST_CHECK(!HostSlot);
}

/* The entry below the mouse is marked, although another window has the capture */
static void TestMouse()
{
    const POINT Outside = { 10, 10 };
    HOST_BAND Menu;
    UINT Id = 0;
    MSG Message;

    SetMenu(Menu);
    Open(Menu);
    Message = Fetch(WM_MOUSEMOVE, PlaceOf(Menu, 0), 0, 0, PM_NOREMOVE);
    HOST_CHECK(Message.hwnd == HostCapture && IsMarked(Menu, -1));
    Message = Fetch(WM_MOUSEMOVE, PlaceOf(Menu, 0));
    HOST_CHECK(Message.hwnd == Menu.Bar() && Message.message == WM_MOUSEMOVE);
    HOST_CHECK(Message.lParam == MAKELPARAM(50, 10));
    HOST_CHECK(IsMarked(Menu, 0));
    /* The mouse did not move */
    Menu.Band->TakeKey(VK_DOWN);
    Message = Fetch(WM_MOUSEMOVE, PlaceOf(Menu, 0));
    HOST_CHECK(Message.message == WM_NULL && IsMarked(Menu, 1));
    /* On a line everything stays */
    Fetch(WM_MOUSEMOVE, PlaceOf(Menu, 2));
    HOST_CHECK(IsMarked(Menu, 1));
    Fetch(WM_MOUSEMOVE, PlaceOf(Menu, 3));
    HOST_CHECK(IsMarked(Menu, 3));
    Message = Fetch(WM_MOUSEMOVE, Outside);
    HOST_CHECK(Message.message == WM_MOUSEMOVE && Message.hwnd == HostCapture && IsMarked(Menu, -1));
    /* A click is a press and a release at the same entry */
    Fetch(WM_LBUTTONDOWN, PlaceOf(Menu, 0));
    Fetch(WM_LBUTTONUP, PlaceOf(Menu, 4));
    HOST_CHECK(!HostCallsOf(SMC_EXEC));
    Fetch(WM_LBUTTONDOWN, PlaceOf(Menu, 4));
    HOST_CHECK(!HostCallsOf(SMC_EXEC));
    Fetch(WM_LBUTTONUP, PlaceOf(Menu, 4));
    HOST_CHECK(HostCallsOf(SMC_EXEC, &Id) == 1 && Id == 14);
    Menu.Finish();
}

/* A menu that opens below the mouse marks nothing until the mouse moves */
static void TestOpensBelowMouse()
{
    HOST_BAND Menu;
    POINT Place;

    SetMenu(Menu);
    HostCursor = { 1050, 510 };
    Open(Menu);
    Place = PlaceOf(Menu, 0);
    HOST_CHECK(Place.x == HostCursor.x && Place.y == HostCursor.y);
    Fetch(WM_MOUSEMOVE, Place);
    HOST_CHECK(IsMarked(Menu, -1));
    Place.x++;
    Fetch(WM_MOUSEMOVE, Place);
    HOST_CHECK(IsMarked(Menu, 0));
    Menu.Finish();
}

/* The arrows of a long menu lie outside its client area */
static void TestBorder()
{
    HOST_BAND Menu;
    MSG Message;

    SetMenu(Menu);
    Open(Menu);
    HostPart = HTOBJECT;
    Message = Fetch(WM_MOUSEMOVE, PlaceOf(Menu, 1));
    HOST_CHECK(Message.hwnd == Menu.Bar() && Message.message == WM_NCMOUSEMOVE && Message.wParam == HTOBJECT);
    HOST_CHECK(Message.lParam == MAKELPARAM(1050, 530));
    Message = Fetch(WM_LBUTTONUP, PlaceOf(Menu, 1));
    HOST_CHECK(Message.message == WM_NCLBUTTONUP);
    HostPart = HTCLIENT;
    Message = Fetch(WM_NCRBUTTONDOWN, PlaceOf(Menu, 1));
    HOST_CHECK(Message.message == WM_RBUTTONDOWN && Message.lParam == MAKELPARAM(50, 30));
    Menu.Finish();
}

/* A button that is down has the mouse for itself */
static void TestForeignCapture()
{
    HOST_BAND Menu;
    MSG Message;

    SetMenu(Menu);
    Open(Menu);
    HostCapture = OTHER_WINDOW;
    Message = Fetch(WM_MOUSEMOVE, PlaceOf(Menu, 1));
    HOST_CHECK(Message.hwnd == OTHER_WINDOW && IsMarked(Menu, -1));
    HOST_CHECK(HostCapture == OTHER_WINDOW);
    /* The menus get it back with the next message */
    HostCapture = NULL;
    Message = Fetch(WM_MOUSEMOVE, PlaceOf(Menu, 1));
    HOST_CHECK(Message.hwnd == Menu.Bar() && IsMarked(Menu, 1) && HostCapture);
    Menu.Finish();
}

static void TestKeys()
{
    HOST_BAND Menu;
    UINT Id = 0;
    MSG Message;

    SetMenu(Menu);
    Open(Menu);
    Message = Key(VK_DOWN);
    HOST_CHECK(Message.hwnd == Menu.Bar() && IsMarked(Menu, 0));
    Key(VK_UP);
    HOST_CHECK(IsMarked(Menu, 4));
    Key(VK_HOME);
    Key(VK_END);
    Key(VK_TAB);
    Key(VK_SPACE);
    Key(VK_F10, WM_SYSKEYDOWN);
    HOST_CHECK(IsMarked(Menu, 4) && !HostCallsOf(SMC_EXEC));
    Key(VK_RETURN);
    HOST_CHECK(HostCallsOf(SMC_EXEC, &Id) == 1 && Id == 14);
    Menu.Finish();
}

/* The letter after the sign, or else the first one. A single entry is chosen at once */
static void TestLetters()
{
    HOST_BAND Menu;
    UINT Id = 0;

    SetMenu(Menu);
    Open(Menu);
    Key('q', WM_CHAR);
    HOST_CHECK(IsMarked(Menu, -1) && !HostCallsOf(SMC_EXEC));
    Key('x', WM_CHAR);
    HOST_CHECK(IsMarked(Menu, 3) && !HostPopups);
    Key('X', WM_CHAR);
    HOST_CHECK(IsMarked(Menu, 4) && !HostCallsOf(SMC_EXEC));
    Key('x', WM_CHAR);
    HOST_CHECK(IsMarked(Menu, 3) && !HostPopups);
    Key('m', WM_CHAR);
    HOST_CHECK(IsMarked(Menu, 1) && HostPopups == 1 && HostPopupFlags == (MPPF_RIGHT | MPPF_INITIALSELECT));
    Key('f', WM_CHAR);
    HOST_CHECK(HostCallsOf(SMC_EXEC, &Id) == 1 && Id == 11);
    Menu.Finish();
}

/* Escape closes the last menu and Alt all of them. The program does not see the key */
static void TestClosingKeys()
{
    static const struct { UINT Message, Key; DWORD Select; } Cases[] =
    {
        { WM_KEYDOWN, VK_ESCAPE, MPOS_CANCELLEVEL }, { WM_SYSKEYDOWN, VK_MENU, MPOS_FULLCANCEL }, { WM_KEYDOWN, VK_MENU, MPOS_FULLCANCEL },
    };

    HostHasParent = TRUE;
    for (UINT i = 0; i < _countof(Cases); i++)
    {
        HOST_BAND Menu;
        MSG Message;

        SetMenu(Menu);
        Open(Menu);
        HostParentSelects = 0;
        Key(Cases[i].Key, WM_KEYUP);
        HOST_CHECK_MSG(!HostParentSelects, "case %u", i);
        /* The window around the menu closes it while the key is on its way */
        HostClosing = Menu.Band;
        Message = Key(Cases[i].Key, Cases[i].Message);
        HOST_CHECK_MSG(Message.message == WM_NULL && HostParentSelects == 1 && HostParentSelect == Cases[i].Select, "case %u: %u", i, HostParentSelect);
        HOST_CHECK_MSG(!HostSlot && !HostHooks[0].Procedure && !HostCapture, "case %u", i);
        HostClosing = NULL;
        Menu.Finish();
    }
}

/* The window around the menu lets go of it at once. The bar is still in the middle of the message that caused it */
static void TestGoneAtOnce()
{
    static const struct { UINT Message; WPARAM Key; UINT Selects; } Cases[] =
    {
        { WM_KEYDOWN, VK_ESCAPE, 1 }, { WM_KEYDOWN, VK_RETURN, 1 }, { WM_CHAR, L'f', 2 }, { WM_LBUTTONUP, 0, 1 }
    };

    HostHasParent = HostLetsGo = TRUE;
    for (UINT i = 0; i < _countof(Cases); i++)
    {
        HOST_BAND Menu;

        SetMenu(Menu);
        Open(Menu);
        Key(VK_DOWN);
        HOST_CHECK_MSG(IsMarked(Menu, 0), "case %u", i);
        if (Cases[i].Message == WM_LBUTTONUP)
            Fetch(WM_LBUTTONDOWN, PlaceOf(Menu, 0));
        HostClosing = Menu.Band;
        HostParentSelects = 0;
        Fetch(Cases[i].Message, PlaceOf(Menu, 0), Cases[i].Key);
        HOST_CHECK_MSG(HostParentSelects == Cases[i].Selects, "case %u: %u times", i, HostParentSelects);
        HOST_CHECK_MSG(!HostSlot && !HostHooks[0].Procedure && !HostCapture, "case %u", i);
        HostClosing = NULL;
        Menu.Finish(FALSE);
    }
}

/* A press elsewhere closes the menus, and does what it does there */
static void TestPressOutside()
{
    static const UINT Presses[] = { WM_LBUTTONDOWN, WM_RBUTTONDOWN, WM_MBUTTONDOWN, WM_NCLBUTTONDOWN };
    const POINT Outside = { 20, 20 };

    HostHasParent = TRUE;
    for (UINT i = 0; i < _countof(Presses); i++)
    {
        HOST_BAND Menu;
        MSG Message;

        SetMenu(Menu);
        Open(Menu);
        HostParentSelects = 0;
        Fetch(WM_LBUTTONUP, Outside);
        HOST_CHECK(!HostParentSelects);
        HostClosing = Menu.Band;
        Message = Fetch(Presses[i], Outside);
        HOST_CHECK_MSG(Message.message == Presses[i] && HostParentSelects == 1 && HostParentSelect == MPOS_FULLCANCEL, "case %u", i);
        HOST_CHECK(!HostSlot);
        HostClosing = NULL;
        Menu.Finish();
    }
}

/* The menu that a menu opens */
static HOST_BAND *HostBelow;

static void ShowBelow(BOOL Show)
{
    if (!Show)
    {
        HostBelow->Band->ShowDW(FALSE);
        return;
    }
    HostSitePlace = { 2000, 500 };
    Open(*HostBelow);
}

/* Both menus have windows, so the checks at the end come after the second one is gone */
static void FinishBoth(HOST_BAND &Menu, HOST_BAND &Below)
{
    LONG Left;

    HostWhileShown = NULL;
    HostClosing = NULL;
    Menu.Owner->Child.Release();
    /* The entries let go of the menus that they opened */
    HostCurrent = &Menu;
    Menu.Band->ForgetOpenMenu();
    Menu.Band->InvalidateItem(NULL, 0);
    HostPopupBand.Release();
    HostCurrent = &Below;
    Below.Band->CloseDW(0);
    Below.Band->SetSite(NULL);
    Left = Below.Band->Release();
    HOST_CHECK_MSG(!Left, "%d references", Left);
    Below.Band = NULL;
    Below.Owner.Release();
    Below.Site.Release();
    HostCurrent = &Menu;
    Menu.Finish();
}

/* The keys go to the last menu, the mouse to the one below it */
static void TestTwoMenus()
{
    HOST_BAND Below;
    HOST_BAND Menu;
    MSG Message;
    HWND Lower;

    HostHasParent = TRUE;
    SetMenu(Below);
    SetMenu(Menu);
    Menu.Owner->Child = static_cast<IShellMenu2 *>(Below.Band);
    HostBelow = &Below;
    HostWhileShown = ShowBelow;
    Open(Menu);
    Fetch(WM_MOUSEMOVE, PlaceOf(Menu, 1));
    Fetch(WM_LBUTTONDOWN, PlaceOf(Menu, 1));
    HOST_CHECK(HostPopups == 1 && Menu.Band->HasOpenMenu());
    Lower = Menu.Bar(1);
    Message = Key(VK_DOWN);
    HOST_CHECK(Message.hwnd == Lower && HostWindow(Lower)->Hot == 0 && IsMarked(Menu, 1));
    Message = Fetch(WM_MOUSEMOVE, { 2050, 578 });
    HOST_CHECK(Message.hwnd == Lower && HostWindow(Lower)->Hot == 4 && IsMarked(Menu, 1));
    Message = Fetch(WM_MOUSEMOVE, PlaceOf(Menu, 0));
    HOST_CHECK(Message.hwnd == Menu.Bar() && HostWindow(Lower)->Hot == 4 && IsMarked(Menu, 0));
    /* Back in the open menu, the entry that it belongs to has the mark again. Outside only the last menu loses its mark */
    Message = Fetch(WM_MOUSEMOVE, { 2050, 510 });
    HOST_CHECK(Message.hwnd == Lower && HostWindow(Lower)->Hot == 0 && IsMarked(Menu, 1) && !Menu.Buttons()->Timer);
    Message = Fetch(WM_MOUSEMOVE, { 10, 10 });
    HOST_CHECK(Message.hwnd == HostCapture && HostWindow(Lower)->Hot == -1 && IsMarked(Menu, 1));
    Message = Fetch(WM_MOUSEMOVE, PlaceOf(Menu, 0));
    HOST_CHECK(Message.hwnd == Menu.Bar() && IsMarked(Menu, 0));
    /* To the left closes only the last one */
    HostClosing = Below.Band;
    Key(VK_LEFT);
    HOST_CHECK(!Menu.Band->HasOpenMenu() && HostHooks[0].Procedure && HostCapture);
    Message = Key(VK_DOWN);
    HOST_CHECK(Message.hwnd == Menu.Bar());
    /* The mouse was in the first menu all the time */
    Message = Fetch(WM_MOUSEMOVE, { 10, 10 });
    HOST_CHECK(Message.hwnd == HostCapture && IsMarked(Menu, -1));
    FinishBoth(Menu, Below);
}

/* While a menu of a menu bar is open, the mouse opens its neighbours. A press on the bar closes the menu */
static void TestMenuBar()
{
    HOST_BAND Below;
    HOST_BAND Bar(MENU_BAR);
    MSG Message;

    HostHasParent = TRUE;
    SetMenu(Below);
    SetMenu(Bar);
    Bar.Owner->Child = static_cast<IShellMenu2 *>(Below.Band);
    HostBelow = &Below;
    HostWhileShown = ShowBelow;
    Open(Bar);
    SendMessageW(Bar.Bar(), WM_LBUTTONDOWN, 0, MAKELPARAM(100, 10));
    HOST_CHECK(HostPopups == 1 && HostHooks[0].Procedure);
    Message = Fetch(WM_MOUSEMOVE, PlaceOf(Bar, 1));
    HOST_CHECK(Message.hwnd == Bar.Bar() && HostPopups == 1);
    Fetch(WM_MOUSEMOVE, PlaceOf(Bar, 3));
    HOST_CHECK(HostPopups == 2 && HostPopupPoint.x == 1144);
    HostSelects = 0;
    Message = Fetch(WM_LBUTTONDOWN, PlaceOf(Bar, 3));
    HOST_CHECK(Message.message == WM_NULL && HostSelects == 1 && HostPopups == 2);
    FinishBoth(Bar, Below);
}

/* The hook of a menu of the system is there as long as the menu. What the mouse and the arrows lead to opens after it */
static HOST_BAND *HostSystemOpener;
static HOST_MENU *HostSystemMenu;
static UINT HostStep;

static void WhileSystemMenu()
{
    HOST_BAND &Bar = *HostSystemOpener;

    HostPostCount = HostCancels = 0;
    switch (HostStep++)
    {
        case 0:
            HOST_CHECK(!HostHooks[0].Procedure && HostHooks[1].Kind == WH_MSGFILTER);
            HOST_CHECK(!Filter(WM_MOUSEMOVE, PlaceOf(Bar, 1)));
            HOST_CHECK(!Filter(WM_MOUSEMOVE, PlaceOf(Bar, 2)));
            HOST_CHECK(!Filter(WM_MOUSEMOVE, { 10, 10 }) && !HostCancels);
            /* The mouse leaves the bar when another window gets it. The user is still at the entry */
            SendMessageW(Bar.Bar(), WM_MOUSELEAVE, 0, 0);
            HOST_CHECK(IsMarked(Bar, 1));
            HOST_CHECK(Filter(WM_MOUSEMOVE, PlaceOf(Bar, 3)) && HostCancels == 1);
            HOST_CHECK(!Filter(WM_MOUSEMOVE, PlaceOf(Bar, 3)) && HostCancels == 1);
            break;
        case 1:
            HOST_CHECK(!Filter(WM_KEYDOWN, HostCursor, VK_DOWN) && !HostCancels);
            HOST_CHECK(Filter(WM_KEYDOWN, HostCursor, VK_LEFT) && HostCancels == 1);
            /* On an entry with a menu the right key opens that one, and from there the left key goes back */
            HostSystemMenu->Items[1].State = MF_HILITE;
            HOST_CHECK(!Filter(WM_KEYDOWN, HostCursor, VK_RIGHT) && HostCancels == 1);
            HostSystemMenus = 2;
            HOST_CHECK(!Filter(WM_KEYDOWN, HostCursor, VK_LEFT) && HostCancels == 1);
            HostSystemMenu->Items[1].Menu->Items[0].State = MF_HILITE;
            HOST_CHECK(!Filter(WM_KEYDOWN, HostCursor, VK_LEFT) && HostCancels == 1);
            HOST_CHECK(Filter(WM_KEYDOWN, HostCursor, VK_RIGHT) && HostCancels == 2);
            HostSystemMenus = 1;
            break;
        case 2:
            HOST_CHECK(!Filter(WM_LBUTTONDOWN, PlaceOf(Bar, 1)) && !HostCancels);
            break;
    }
    HOST_CHECK(!HostPostCount);
}

static void TestSystemMenu()
{
    HOST_BAND Bar(MENU_BAR);
    HMENU Entries = NULL;

    HostItemFlags = SMIF_TRACKPOPUP;
    SetMenu(Bar, NULL);
    Open(Bar);
    Bar.Band->GetMenu(&Entries, NULL, NULL);
    HostSystemOpener = &Bar;
    HostSystemMenu = (HOST_MENU *)GetSubMenu(Entries, 1);
    HostWhileTracked = WhileSystemMenu;
    for (UINT i = 0; i < 3; i++)
    {
        SendMessageW(Bar.Bar(), WM_LBUTTONDOWN, 0, MAKELPARAM(100, 10));
        HOST_CHECK_MSG(HostTracks == i + 1 && HostStep == i + 1, "step %u: %u menus", i, HostTracks);
        HOST_CHECK(!HostHooks[1].Procedure && !Bar.Band->HasOpenMenu());
        /* The bar keeps the keys if another menu follows */
        HOST_CHECK_MSG(HostPostCount == (i < 2) && !HostSlot == (i == 2), "step %u: %u messages", i, HostPostCount);
        HOST_CHECK(i == 2 || (HostPosts[0].Message == WM_OPEN_ENTRY && HostPosts[0].wParam == 3));
        HostPostCount = 0;
    }
    /* The press that closed the menu comes to the bar as well */
    SendMessageW(Bar.Bar(), WM_LBUTTONDOWN, 0, MAKELPARAM(100, 10));
    HOST_CHECK(HostTracks == 3);
    SendMessageW(Bar.Bar(), WM_LBUTTONDOWN, 0, MAKELPARAM(100, 10));
    HOST_CHECK(HostTracks == 4);
    HostWhileTracked = NULL;
    Bar.Finish();
}

/* The menu around a menu of the system goes on as usual. What ends the one tells whether the other stays */
static void WhileSystemMenuBelow()
{
    HOST_BAND &Menu = *HostSystemOpener;

    HOST_CHECK(HostPostCount == 1 && HostPosts[0].Message == WM_KEYDOWN && HostPosts[0].wParam == VK_DOWN);
    HostPostCount = HostCancels = HostParentSelects = 0;
    switch (HostStep++)
    {
        case 0:
            HOST_CHECK(!Filter(WM_MOUSEMOVE, PlaceOf(Menu, 0)) && !HostCancels);
            HOST_CHECK(IsMarked(Menu, 0) && Menu.Buttons()->Timer && Menu.Band->HasOpenMenu());
            SendMessageW(Menu.Bar(), WM_TIMER, HOVER_TIMER, 0);
            HOST_CHECK(HostCancels == 1);
            break;
        case 1:
            HOST_CHECK(!Filter(WM_MOUSEMOVE, PlaceOf(Menu, 3)) && IsMarked(Menu, 3));
            SendMessageW(Menu.Bar(), WM_TIMER, HOVER_TIMER, 0);
            HOST_CHECK(HostCancels == 1 && HostTracks == 2 && !HostPostCount);
            break;
        case 2:
            HOST_CHECK(Filter(WM_KEYDOWN, HostCursor, VK_RIGHT) && HostParentSelects == 1 && HostParentSelect == MPOS_SELECTRIGHT);
            HOST_CHECK(Filter(WM_KEYDOWN, HostCursor, VK_LEFT) && HostCancels == 1);
            break;
        case 3:
            HOST_CHECK(!Filter(WM_KEYDOWN, HostCursor, VK_ESCAPE) && !HostCancels);
            break;
        case 4:
            HOST_CHECK(!Filter(WM_KEYDOWN, HostCursor, VK_ESCAPE) && !Filter(WM_KEYDOWN, HostCursor, VK_RETURN));
            break;
        case 5:
            HOST_CHECK(!Filter(WM_KEYDOWN, HostCursor, VK_ESCAPE) && !Filter(WM_LBUTTONDOWN, PlaceOf(Menu, 0)) && !HostCancels);
            break;
    }
    HostParentSelects = 0;
}

static void TestSystemMenuBelow()
{
    HOST_BAND Menu;

    HostHasParent = TRUE;
    HostItemFlags = SMIF_TRACKPOPUP;
    SetMenu(Menu);
    Open(Menu);
    HostSystemOpener = &Menu;
    HostWhileTracked = WhileSystemMenuBelow;
    for (UINT i = 0; i < 6; i++)
    {
        Fetch(WM_MOUSEMOVE, PlaceOf(Menu, 1));
        HostPostCount = 0;
        Menu.Band->TakeKey(VK_RETURN);
        HOST_CHECK_MSG(HostTracks == i + 1 && HostStep == i + 1 && !Menu.Band->HasOpenMenu(), "step %u: %u menus", i, HostTracks);
        if (i < 4)
            HOST_CHECK_MSG(!HostParentSelects, "step %u: %u selections", i, HostParentSelects);
        else
            HOST_CHECK_MSG(HostParentSelects == 1 && HostParentSelect == MPOS_FULLCANCEL, "step %u: %u", i, HostParentSelects);
        HOST_CHECK(HostTakenCharacters == i + 1);
        if (i == 1)
            HOST_CHECK(HostPostCount == 1 && HostPosts[0].Message == WM_OPEN_ENTRY && HostPosts[0].wParam == 3);
    }
    HostWhileTracked = NULL;
    Menu.Finish();
}

/* While the context menu of an entry is open, the menu below it gets nothing */
static void WhileContextMenu()
{
    const MSG Message = Key(VK_DOWN);

    HOST_CHECK(Message.hwnd != HostCurrent->Bar() && !HostHooks[1].Procedure);
    HostCapture = NULL;
}

static void TestContextMenu()
{
    HOST_BAND Menu;

    SetMenu(Menu);
    Open(Menu);
    HostWhileTracked = WhileContextMenu;
    Fetch(WM_RBUTTONDOWN, PlaceOf(Menu, 0));
    Fetch(WM_RBUTTONUP, PlaceOf(Menu, 0));
    HOST_CHECK(HostTracks == 1 && HostCapture);
    HostWhileTracked = NULL;
    Menu.Finish();
}

/* A loop that asks the menu has nothing more to do with a key */
static void TestAsked()
{
    MSG Message = { NULL, WM_KEYDOWN, VK_DOWN };
    HOST_BAND Menu;

    HostHasParent = TRUE;
    SetMenu(Menu);
    HOST_CHECK(Menu.Band->IsMenuMessage(&Message) == E_FAIL);
    Open(Menu);
    Message.hwnd = Menu.Bar();
    HOST_CHECK(Menu.Band->IsMenuMessage(&Message) == S_OK && HostTranslated == 1 && IsMarked(Menu, 0));
    Message.message = WM_TIMER;
    HOST_CHECK(Menu.Band->IsMenuMessage(&Message) == S_FALSE && HostTranslated == 1);
    Message.message = WM_SYSKEYDOWN;
    HOST_CHECK(Menu.Band->IsMenuMessage(&Message) == S_FALSE && HostTranslated == 1);
    /* Another program comes to the front */
    HostParentSelects = 0;
    Message.message = WM_ACTIVATE;
    Message.wParam = WA_ACTIVE;
    HOST_CHECK(Menu.Band->TranslateMenuMessage(&Message, NULL) == S_FALSE && !HostParentSelects);
    Message.wParam = WA_INACTIVE;
    HOST_CHECK(Menu.Band->IsMenuMessage(&Message) == S_FALSE && !HostParentSelects);
    HOST_CHECK(Menu.Band->TranslateMenuMessage(&Message, NULL) == S_FALSE && HostParentSelects == 1 && HostParentSelect == MPOS_FULLCANCEL);
    Menu.Finish();
}

/* The bar keeps the keys without an open menu, until the user or the host ends it */
static void TestBarKeepsKeys()
{
    static const WPARAM Ends[] = { VK_ESCAPE, VK_MENU };
    HOST_BAND Below;
    HOST_BAND Bar(MENU_BAR);
    MSG Message = { NULL, WM_TIMER };

    HostHasParent = TRUE;
    SetMenu(Below);
    SetMenu(Bar);
    Bar.Owner->Child = static_cast<IShellMenu2 *>(Below.Band);
    HostBelow = &Below;
    Open(Bar);
    HOST_CHECK(Bar.Band->HasFocusIO() == S_FALSE && !HostHooks[0].Procedure && Bar.Band->IsMenuMessage(&Message) == E_FAIL);
    HostForeground = Bar.Site->Window;
    for (UINT i = 0; i < ARRAYSIZE(Ends); i++)
    {
        HOST_CHECK(Bar.Band->UIActivateIO(TRUE, NULL) == S_FALSE);
        HOST_CHECK(Bar.Band->HasFocusIO() == S_OK && HostHooks[0].Procedure && Bar.Band->IsMenuMessage(&Message) == S_FALSE);
        HOST_CHECK(Key(VK_RIGHT).hwnd == Bar.Bar() && IsMarked(Bar, 0));
        Key(Ends[i], Ends[i] == VK_MENU ? WM_SYSKEYDOWN : WM_KEYDOWN);
        HOST_CHECK(Bar.Band->HasFocusIO() == S_FALSE && !HostHooks[0].Procedure && !HostSlot && !IsMarked(Bar, 0));
    }
    /* A press somewhere else ends it as well. One on the bar does not */
    Bar.Band->UIActivateIO(TRUE, NULL);
    Message = Fetch(WM_RBUTTONDOWN, PlaceOf(Bar, 0));
    HOST_CHECK(Message.message == WM_RBUTTONDOWN && Bar.Band->HasFocusIO() == S_OK);
    Message = Fetch(WM_LBUTTONDOWN, { 10, 10 });
    HOST_CHECK(Message.message == WM_LBUTTONDOWN && Message.hwnd == OTHER_WINDOW && Bar.Band->HasFocusIO() == S_FALSE);
    /* The keys of another window are not for the bar */
    Bar.Band->UIActivateIO(TRUE, NULL);
    HostForeground = OTHER_WINDOW;
    HOST_CHECK(Key(VK_RIGHT).hwnd == OTHER_WINDOW && Bar.Band->HasFocusIO() == S_FALSE);
    HostForeground = Bar.Site->Window;
    Bar.Band->UIActivateIO(TRUE, NULL);
    HOST_CHECK(Bar.Band->UIActivateIO(FALSE, NULL) == S_FALSE && Bar.Band->HasFocusIO() == S_FALSE && !HostSlot);
    /* Up and down open the menu of the marked entry, with its first entry marked */
    HostWhileShown = ShowBelow;
    for (UINT i = 0; i < 2; i++)
    {
        HostForeground = Bar.Site->Window;
        Bar.Band->UIActivateIO(TRUE, NULL);
        Key(VK_RIGHT);
        Key(VK_RIGHT);
        HostPopups = 0;
        Key(i ? VK_UP : VK_DOWN);
        HOST_CHECK(HostPopups == 1 && HostPopupFlags == (MPPF_BOTTOM | MPPF_INITIALSELECT));
        /* Escape closes it, and the bar goes on */
        Bar.Band->ForgetOpenMenu();
        Below.Band->ShowDW(FALSE);
        HostForeground = Bar.Site->Window;
        HOST_CHECK(Bar.Band->HasFocusIO() == S_OK && HostHooks[0].Procedure);
        Key(VK_ESCAPE);
        HOST_CHECK(Bar.Band->HasFocusIO() == S_FALSE && !HostSlot);
    }
    FinishBoth(Bar, Below);
}

/* Alt and the letter of an entry come to the bar by way of its host */
static void TestBarLetter()
{
    MSG Message = { NULL, WM_SYSCHAR, 'q' };
    HOST_BAND Below;
    HOST_BAND Bar(MENU_BAR);

    HostHasParent = TRUE;
    SetMenu(Below);
    SetMenu(Bar);
    Bar.Owner->Child = static_cast<IShellMenu2 *>(Below.Band);
    HostBelow = &Below;
    HostWhileShown = ShowBelow;
    Open(Bar);
    HOST_CHECK(Bar.Band->IsMenuMessage(&Message) == E_FAIL && Bar.Band->TranslateMenuMessage(&Message, NULL) == S_FALSE && !HostPopups);
    Message.wParam = 'm';
    HOST_CHECK(Bar.Band->IsMenuMessage(&Message) == S_OK && HostPopups == 1 && HostPopupFlags == (MPPF_BOTTOM | MPPF_INITIALSELECT));
    FinishBoth(Bar, Below);
}

int main()
{
    HOST_RUN(TestHooks);
    HOST_RUN(TestLetGo);
    HOST_RUN(TestMouse);
    HOST_RUN(TestOpensBelowMouse);
    HOST_RUN(TestBorder);
    HOST_RUN(TestForeignCapture);
    HOST_RUN(TestKeys);
    HOST_RUN(TestLetters);
    HOST_RUN(TestClosingKeys);
    HOST_RUN(TestGoneAtOnce);
    HOST_RUN(TestPressOutside);
    HOST_RUN(TestTwoMenus);
    HOST_RUN(TestMenuBar);
    HOST_RUN(TestSystemMenu);
    HOST_RUN(TestSystemMenuBelow);
    HOST_RUN(TestContextMenu);
    HOST_RUN(TestBarKeepsKeys);
    HOST_RUN(TestBarLetter);
    HOST_RUN(TestAsked);
    return HOST_CHECK_DONE();
}
