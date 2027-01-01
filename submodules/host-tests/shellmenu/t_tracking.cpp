/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Mouse, keyboard and the menus that open from a menu
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "menuworld.h"

/* The messages by which the hooks of the menus speak to a button bar */
#define IS_TRACKED      (WM_APP + 41)
#define CHANGE_TRACKED  (WM_APP + 42)

/* Items 1 and 3 are folders */
static void SetFolder(HOST_BAND &Menu, HKEY Key = NULL)
{
    HostEntries[0] = { L"a", TRUE };
    HostEntries[1] = { L"b", FALSE };
    HostEntries[2] = { L"c", TRUE };
    HostEntryCount = 3;
    HostCurrent = &Menu;
    HOST_CHECK(Menu.SetFolder(4, Key) == S_OK);
}

/* First, More with a menu below it, a line, Next with a menu, Last */
static void SetMenu(HOST_BAND &Menu, DWORD Flags = 0)
{
    HOST_MENU *Entries = HostNewMenu();

    HostAddItem(Entries, 11, L"First");
    HostAddItem(Entries, 12, L"More", HostAddItem(HostNewMenu(), 21, L"x"));
    HostAddItem(Entries, 0, L"", NULL, MFT_SEPARATOR);
    HostAddItem(Entries, 13, L"Next", HostAddItem(HostNewMenu(), 22, L"y"));
    HostAddItem(Entries, 14, L"Last");
    HostCurrent = &Menu;
    HOST_CHECK(Menu.Band->SetMenu((HMENU)Entries, (HWND)0x50, Flags) == S_OK);
}

static LRESULT Hover(HOST_BAND &Menu, int Index, BOOL Tracking = FALSE, UINT Bar = 0, BOOL Mouse = TRUE)
{
    return SendMessageW(Menu.Bar(Bar), CHANGE_TRACKED, Index, MAKELPARAM(Tracking, Mouse));
}
static BOOL IsTracked(HOST_BAND &Menu, int Index, UINT Bar = 0)
{
    return SendMessageW(Menu.Bar(Bar), IS_TRACKED, Index, 0) == S_OK;
}
static BOOL IsChecked(HOST_BAND &Menu, UINT Index) { return !!(Menu.Buttons()->Buttons[Index].Info.fsState & TBSTATE_CHECKED); }
static void Wait(HOST_BAND &Menu, UINT Bar = 0)
{
    HOST_CHECK(Menu.Buttons(Bar)->Timer);
    SendMessageW(Menu.Bar(Bar), WM_TIMER, Menu.Buttons(Bar)->Timer, 0);
}

/* The mouse rests on a folder: its menu opens after a while */
static void TestHover()
{
    CComPtr<IShellMenuCallback> Owner;
    CComPtr<IShellFolder> Folder;
    CComPtr<IShellMenu> Child;
    UINT Id = 1, Ancestor = 1;
    DWORD Flags = 0;
    HOST_BAND Menu;

    SetFolder(Menu);
    Menu.Open();
    HOST_CHECK(!IsTracked(Menu, 0));
    HOST_CHECK(Hover(Menu, 0) == S_OK);
    HOST_CHECK(IsTracked(Menu, 0) && !IsTracked(Menu, 1) && !IsTracked(Menu, -1));
    HOST_CHECK(SendMessageW(Menu.Bar(), IS_TRACKED, 9, 0) == E_FAIL && Hover(Menu, 9) == E_FAIL);
    HOST_CHECK(Menu.Buttons()->Delay == HostMenuDelay && !HostPopups);
    HOST_CHECK(Hover(Menu, 0) == S_FALSE);
    /* Another timer is not ours */
    SendMessageW(Menu.Bar(), WM_TIMER, Menu.Buttons()->Timer + 1, 0);
    HOST_CHECK(Menu.Buttons()->Timer && !HostPopups);
    Wait(Menu);
    HOST_CHECK(!Menu.Buttons()->Timer && HostPopups == 1 && HostPopupFlags == MPPF_RIGHT && IsChecked(Menu, 0));
    HOST_CHECK_MSG(HostPopupPoint.x == 1000 + 97 && HostPopupPoint.y == 500 - 3, "%d, %d", HostPopupPoint.x, HostPopupPoint.y);
    HOST_CHECK(HostPopupExclude.left == 1000 && HostPopupExclude.top == 500 && HostPopupExclude.right == 1100 && HostPopupExclude.bottom == 520);
    HOST_CHECK(HostPopupBand && HostPopupBand->QueryInterface(IID_PPV_ARG(IShellMenu, &Child)) == S_OK);
    HOST_CHECK(Child->GetMenuInfo(&Owner, &Id, &Ancestor, &Flags) == S_OK);
    HOST_CHECK(Owner == Menu.Owner && !Id && Ancestor == 7 && Flags == SMINIT_VERTICAL);
    HOST_CHECK(Child->GetShellFolder(&Flags, NULL, IID_PPV_ARG(IShellFolder, &Folder)) == S_OK);
    HOST_CHECK(static_cast<HostFolder *>(Folder.p)->Number == 41 && Flags == SMSET_TOP);
    Child.Release();
    Folder.Release();
    Owner.Release();
    /* The mouse stays on it, or comes back */
    HOST_CHECK(Hover(Menu, 0) == S_FALSE && !Menu.Buttons()->Timer);
    /* An item without a menu closes the open one */
    HOST_CHECK(Hover(Menu, 1) == S_OK && !HostSelects);
    Wait(Menu);
    HOST_CHECK(HostSelects == 1 && HostPopups == 1);
    /* Another folder closes it and opens its own */
    HOST_CHECK(Hover(Menu, 2) == S_OK);
    Wait(Menu);
    HOST_CHECK(HostSelects == 2 && HostPopups == 2 && IsChecked(Menu, 2));
    HOST_CHECK(HostPopupPoint.y == 500 + 40 - 3);
    HOST_CHECK(Hover(Menu, -1) == S_OK && !IsTracked(Menu, 2));
    Menu.Finish();
}

/* The menu of a themed desktop stands closer */
static void TestThemed()
{
    HOST_BAND Menu;

    HostThemed = TRUE;
    SetFolder(Menu);
    Menu.Open();
    Hover(Menu, 0);
    Wait(Menu);
    HOST_CHECK(HostPopupPoint.x == 1000 + 99 && HostPopupPoint.y == 500 - 1);
    Menu.Finish();
}

/* The mouse leaves before the time is over */
static void TestLeft()
{
    HOST_BAND Menu;
    UINT_PTR Timer;

    SetFolder(Menu);
    Menu.Open();
    Hover(Menu, 0);
    Timer = Menu.Buttons()->Timer;
    HOST_CHECK(Hover(Menu, -1) == S_OK && !Menu.Buttons()->Timer);
    SendMessageW(Menu.Bar(), WM_TIMER, Timer, 0);
    HOST_CHECK(!HostPopups);
    Hover(Menu, 0);
    HOST_CHECK(Menu.Band->_KillPopupTimers() == S_OK && !Menu.Buttons()->Timer);
    HOST_CHECK(Menu.Band->_KillPopupTimers() == S_FALSE);
    /* While another menu has the mouse, this one does not follow it. A click does nothing */
    Menu.Band->_DisableMouseTrack(TRUE);
    Hover(Menu, 1);
    HOST_CHECK(!Menu.Buttons()->Timer && !IsTracked(Menu, 1));
    HOST_CHECK(Menu.Band->_MenuBarMouseUp(Menu.Bar(), 1, TRUE) == S_OK && !HostCallsOf(SMC_SFEXEC));
    Menu.Band->_DisableMouseTrack(FALSE);
    Hover(Menu, 2);
    HOST_CHECK(Menu.Buttons()->Timer && IsTracked(Menu, 2));
    Menu.Finish();
}

/* A folder that cannot be opened opens no menu */
static void TestNoFolder()
{
    for (UINT Case = 0; Case < 2; Case++)
    {
        HOST_BAND Menu;

        HostBind = Case ? S_OK : E_ACCESSDENIED;
        HostAttributes = Case ? E_ACCESSDENIED : S_OK;
        SetFolder(Menu);
        Menu.Open();
        Hover(Menu, 0);
        Wait(Menu);
        HOST_CHECK(!HostPopups && !HostPopupBand);
        Menu.Finish();
    }
}

/* The keys go from item to item, over lines and round the ends */
static void TestKeys()
{
    static const struct { UINT Key, Hot; } Steps[] =
    {
        { VK_DOWN, 0 }, { VK_DOWN, 1 }, { VK_DOWN, 3 }, { VK_DOWN, 4 }, { VK_DOWN, 0 }, { VK_UP, 4 }, { VK_UP, 3 }, { VK_UP, 1 },
    };
    HOST_BAND Menu;
    VARIANT *None = NULL;

    SetMenu(Menu);
    Menu.Open();
    for (UINT i = 0; i < _countof(Steps); i++)
    {
        HOST_CHECK(Menu.Band->_MenuItemSelect(Steps[i].Key) == S_OK);
        HOST_CHECK_MSG(Menu.Buttons()->Hot == (int)Steps[i].Hot && IsTracked(Menu, Steps[i].Hot), "step %u: %d", i, Menu.Buttons()->Hot);
        HOST_CHECK(!Menu.Buttons()->Timer);
    }
    /* The window around the menu asks for the first or for the last item */
    HOST_CHECK(Menu.Band->Exec(&CLSID_MenuBand, 5, 0, None, None) == S_OK && Menu.Buttons()->Hot == 0);
    HOST_CHECK(Menu.Band->Exec(&CLSID_MenuBand, 5, 2, None, None) == S_OK && Menu.Buttons()->Hot == 3);
    HOST_CHECK(Menu.Band->Exec(&CLSID_MenuBand, 5, -2, None, None) == S_OK && Menu.Buttons()->Hot == 4);
    HOST_CHECK(Menu.Band->Exec(&CLSID_MenuBand, 5, -1, None, None) == S_OK && Menu.Buttons()->Hot == -1);
    /* Closing the level takes the mark away */
    Menu.Band->_MenuItemSelect(VK_UP);
    HOST_CHECK(Menu.Band->OnSelect(MPOS_CANCELLEVEL) == S_OK && Menu.Buttons()->Hot == -1);
    HOST_CHECK(Menu.Band->_MenuItemSelect(VK_UP) == S_OK && Menu.Buttons()->Hot == 4);
    Menu.Finish();
}

/* The keys go on from the folder to the menu below it, and back */
static void TestKeysBoth()
{
    HOST_BAND Menu;
    UINT Folder, Entries;

    SetFolder(Menu);
    SetMenu(Menu, SMSET_BOTTOM);
    Menu.Open();
    Folder = HostWindow(GetParent(Menu.Bar(0)))->Class == HostPager ? 0 : 1;
    Entries = !Folder;
    for (UINT i = 0; i < 3; i++)
        HOST_CHECK(Menu.Band->_MenuItemSelect(VK_DOWN) == S_OK && Menu.Buttons(Folder)->Hot == (int)i);
    HOST_CHECK(Menu.Band->_MenuItemSelect(VK_DOWN) == S_OK && Menu.Buttons(Folder)->Hot == -1 && !Menu.Buttons(Entries)->Hot);
    HOST_CHECK(IsTracked(Menu, 0, Entries) && !IsTracked(Menu, 2, Folder));
    HOST_CHECK(Menu.Band->_MenuItemSelect(VK_UP) == S_OK && Menu.Buttons(Folder)->Hot == 2 && Menu.Buttons(Entries)->Hot == -1);
    Menu.Finish();

    /* The keys follow the places, whatever came first */
    HOST_BAND Other;

    SetFolder(Other);
    SetMenu(Other, SMSET_TOP);
    Other.Open();
    Folder = HostWindow(GetParent(Other.Bar(0)))->Class == HostPager ? 0 : 1;
    HOST_CHECK(Other.Band->_MenuItemSelect(VK_DOWN) == S_OK && Other.Buttons(!Folder)->Hot == 0 && Other.Buttons(Folder)->Hot == -1);
    HOST_CHECK(Other.Band->_MenuItemSelect(VK_UP) == S_OK && Other.Buttons(!Folder)->Hot == -1 && Other.Buttons(Folder)->Hot == 2);
    Other.Finish();
}

/* A menu in which nothing is marked, or that has nothing to mark: the keys start nothing and close nothing */
static void TestNothingMarked()
{
    static const DWORD Types[] = { MPOS_EXECUTE, VK_UP, VK_DOWN };

    HostHasParent = TRUE;
    for (UINT i = 0; i < _countof(Types); i++)
    {
        HOST_BAND Menu;

        Menu.Open();
        HOST_CHECK_MSG(Menu.Band->_MenuItemSelect(Types[i]) == S_FALSE, "type %u", Types[i]);
        HOST_CHECK(!HostParentSelects);
        Menu.Finish();
    }

    HOST_BAND Menu;

    SetMenu(Menu);
    Menu.Open();
    HostParentSelects = 0;
    HOST_CHECK(Menu.Band->_MenuItemSelect(MPOS_EXECUTE) == S_FALSE);
    HOST_CHECK(!HostParentSelects && !HostCallsOf(SMC_EXEC) && Menu.Buttons()->Hot == -1);
    Menu.Finish();
}

/* The Enter key opens the menu of an entry that has one, and starts any other */
static void TestEnter()
{
    HOST_BAND Menu;
    UINT Id = 0;

    HostHasParent = TRUE;
    SetFolder(Menu);
    Menu.Open();
    HostParentSelects = 0;
    Menu.Band->_MenuItemSelect(VK_DOWN);
    HostParentSelects = 0;
    HOST_CHECK(Menu.Band->_MenuItemSelect(MPOS_EXECUTE) == S_OK && HostPopups == 1 && HostPopupFlags == (MPPF_RIGHT | MPPF_INITIALSELECT));
    HOST_CHECK(!HostCallsOf(SMC_SFEXEC) && (!HostParentSelects || HostParentSelect == MPOS_CHILDTRACKING));
    Menu.Band->_MenuItemSelect(VK_DOWN);
    HOST_CHECK(Menu.Band->_MenuItemSelect(MPOS_EXECUTE) == S_OK && HostCallsOf(SMC_SFEXEC, NULL, &Id) == 1 && Id == 2);
    HOST_CHECK(HostParentSelect == MPOS_EXECUTE);
    Menu.Finish();
}

/* The window that owns what the menu opens is known as long as the menu has a site */
static void TestTopLevel()
{
    HWND Window = NULL;
    HOST_BAND Menu;

    SetMenu(Menu);
    Menu.Open();
    HOST_CHECK(Menu.Band->UIActivateIO(TRUE, NULL) == S_FALSE);
    HOST_CHECK(Menu.Band->_GetTopLevelWindow(&Window) == S_OK && Window == Menu.Site->Window);
    HOST_CHECK(Menu.Band->UIActivateIO(FALSE, NULL) == S_FALSE);
    HOST_CHECK(Menu.Band->_GetTopLevelWindow(&Window) == S_OK && Window == Menu.Site->Window);
    Menu.Finish();
}

/* No window for the menu of an entry: the entry does not stay marked as open, and the next try works */
static void TestNoBar()
{
    VARIANT *None = NULL;
    HOST_BAND Menu;

    SetFolder(Menu);
    Menu.Open();
    HostBarResult = E_OUTOFMEMORY;
    Hover(Menu, 0);
    Wait(Menu);
    HOST_CHECK(!HostPopups && !IsChecked(Menu, 0) && Menu.Band->_HasSubMenu() == S_FALSE);
    HostBarResult = S_OK;
    Menu.Band->_MenuItemSelect(VK_RIGHT);
    HOST_CHECK(HostPopups == 1 && IsChecked(Menu, 0) && Menu.Band->_HasSubMenu() == S_OK);
    HOST_CHECK(Menu.Band->Exec(&CLSID_MenuBand, 19, 0, None, None) == S_OK);
    Menu.Band->_ChangePopupItem(NULL, -1);
    HOST_CHECK(Menu.Band->Exec(&CLSID_MenuBand, 19, 0, None, None) == S_FALSE);
    Menu.Finish();
}

/* The items of a folder and the entries of a menu can have the same numbers */
static void TestSameNumbers()
{
    HOST_MENU *Entries = HostNewMenu();
    HOST_BAND Menu;
    UINT Folder;

    HostAddItem(Entries, 3, L"Three");
    HostAddItem(Entries, 1, L"One");
    SetFolder(Menu);
    Menu.Band->SetMenu((HMENU)Entries, NULL, SMSET_BOTTOM);
    Menu.Open();
    Folder = HostWindow(GetParent(Menu.Bar(0)))->Class == HostPager ? 0 : 1;
    for (UINT i = 0; i < 3; i++)
        Menu.Band->_MenuItemSelect(VK_DOWN);
    HOST_CHECK(Menu.Band->_MenuItemSelect(VK_DOWN) == S_OK && Menu.Buttons(Folder)->Hot == -1 && !Menu.Buttons(!Folder)->Hot);
    /* The menu of the first item is open. The entry with the same number is not under the mouse */
    Hover(Menu, 0, FALSE, Folder);
    Wait(Menu, Folder);
    HOST_CHECK(HostPopups == 1);
    Hover(Menu, 0, FALSE, !Folder);
    HOST_CHECK(IsTracked(Menu, 0, !Folder) && !IsTracked(Menu, 1, !Folder));
    Menu.Finish();
}

/* An empty folder has nothing to select */
static void TestKeysEmpty()
{
    HOST_BAND Menu;

    HostCurrent = &Menu;
    Menu.SetFolder(1);
    Menu.Open();
    HOST_CHECK(Menu.Band->_MenuItemSelect(VK_DOWN) == S_FALSE && Menu.Buttons()->Hot == -1);
    HOST_CHECK(Menu.Band->_MenuItemSelect(VK_UP) == S_FALSE && Menu.Buttons()->Hot == -1);
    Menu.Finish();
}

/* The right key opens the menu of an item, with its first item selected */
static void TestKeyOpens()
{
    HOST_BAND Menu;

    HostHasParent = TRUE;
    SetFolder(Menu);
    Menu.Open();
    Menu.Band->_MenuItemSelect(VK_DOWN);
    HOST_CHECK(Menu.Band->_MenuItemSelect(VK_RIGHT) == S_FALSE);
    HOST_CHECK(HostPopups == 1 && HostPopupFlags == (MPPF_RIGHT | MPPF_INITIALSELECT));
    HostParentSelects = 0;
    Menu.Band->_MenuItemSelect(VK_DOWN);
    HOST_CHECK(Menu.Band->_MenuItemSelect(VK_RIGHT) == S_OK && HostPopups == 1);
    HOST_CHECK(HostParentSelect == MPOS_SELECTRIGHT);
    Menu.Finish();
}

/* A click on an item starts it when the menu is gone, one on a folder opens its menu */
static void TestClick()
{
    HOST_BAND Menu;
    NMTOOLBARW Header = {};
    HRESULT hr;
    UINT Item = 0;

    HostHasParent = TRUE;
    SetFolder(Menu);
    Menu.Open();
    Hover(Menu, 1);
    HostParentSelects = 0;
    HOST_CHECK(Menu.Band->_MenuBarMouseDown(Menu.Bar(), 1, TRUE) == S_OK && !HostCallsOf(SMC_SFEXEC));
    HOST_CHECK(Menu.Band->_MenuBarMouseUp(Menu.Bar(), 1, TRUE) == S_OK);
    HOST_CHECK(HostCallsOf(SMC_SFEXEC, NULL, &Item) == 1 && Item == 2);
    HOST_CHECK(HostParentSelects == 1 && HostParentSelect == MPOS_EXECUTE && !Menu.Buttons()->Timer);
    Hover(Menu, 0);
    HOST_CHECK(Menu.Band->_MenuBarMouseUp(Menu.Bar(), 0, TRUE) == S_OK && HostPopups == 1 && HostPopupFlags == MPPF_RIGHT);
    HOST_CHECK(HostCallsOf(SMC_SFEXEC) == 1);
    /* The arrow of a button does the same */
    Header.iItem = 3;
    Menu.Notify(Menu.Bar(), &Header.hdr, TBN_DROPDOWN, &hr);
    HOST_CHECK(hr == S_FALSE && HostPopups == 2);
    Header.iItem = 2;
    Hover(Menu, 1);
    Menu.Notify(Menu.Bar(), &Header.hdr, TBN_DROPDOWN, &hr);
    HOST_CHECK(hr == S_OK && HostCallsOf(SMC_SFEXEC) == 2);
    Menu.Finish();
}

/* The item under the click is the one that starts, whatever was marked before */
static void TestClickUnmarked()
{
    HOST_BAND Menu;
    UINT Id = 0;

    SetMenu(Menu);
    Menu.Open();
    HOST_CHECK(Menu.Band->_MenuBarMouseUp(Menu.Bar(), 4, TRUE) == S_OK && HostCallsOf(SMC_EXEC, &Id) == 1 && Id == 14);
    Hover(Menu, 4);
    HOST_CHECK(Menu.Band->_MenuBarMouseUp(Menu.Bar(), 0, TRUE) == S_OK && HostCallsOf(SMC_EXEC, &Id) == 2 && Id == 11);
    Menu.Finish();
}

/* The menu closes before the item starts, and its buttons are gone by then */
static void TestClickCloses()
{
    HOST_BAND Menu;
    UINT Item = 0;

    HostHasParent = TRUE;
    SetFolder(Menu);
    Menu.Open();
    HostClosing = Menu.Band;
    Hover(Menu, 1);
    HOST_CHECK(Menu.Band->_MenuBarMouseUp(Menu.Bar(), 1, TRUE) == S_OK);
    HOST_CHECK(HostCallsOf(SMC_SFEXEC, NULL, &Item) == 1 && Item == 2);
    HOST_CHECK(!HostAliveWindows(HostButtons));
    Menu.Finish();
}

/* An entry of a menu goes to the owner by its number */
static void TestClickMenu()
{
    HOST_BAND Menu;
    UINT Id = 0;

    SetMenu(Menu);
    Menu.Open();
    Hover(Menu, 4);
    HOST_CHECK(Menu.Band->_MenuBarMouseUp(Menu.Bar(), 4, TRUE) == S_OK && HostCallsOf(SMC_EXEC, &Id) == 1 && Id == 14);
    Menu.Finish();
}

/* No button, a line and the text of an empty folder are nothing to click */
static void TestClickNothing()
{
    static const int Places[] = { -1, -3, 5, 100, 2 };

    for (UINT Flags = 0; Flags < 2; Flags++)
    {
        HOST_BAND Menu(Flags ? SMINIT_VERTICAL : MENU_BAR);

        SetMenu(Menu);
        Menu.Open();
        for (UINT i = 0; i < _countof(Places); i++)
        {
            HostCallCount = 0;
            Hover(Menu, 0);
            Menu.Band->_MenuBarMouseDown(Menu.Bar(), Places[i], TRUE);
            Menu.Band->_MenuBarMouseUp(Menu.Bar(), Places[i], TRUE);
            Menu.Band->_MenuBarMouseUp(Menu.Bar(), Places[i], FALSE);
            HOST_CHECK_MSG(!HostCallsOf(SMC_EXEC) && !HostCallsOf(SMC_GETOBJECT) && !HostPopups && !HostTracks, "flags %u, place %d", Flags, Places[i]);
        }
        Menu.Finish();
    }

    HOST_BAND Empty;

    HostEntryCount = HostCallCount = HostTracks = 0;
    HostCurrent = &Empty;
    Empty.SetFolder(1);
    Empty.Open();
    Empty.Band->_MenuBarMouseUp(Empty.Bar(), 0, TRUE);
    Empty.Band->_MenuBarMouseUp(Empty.Bar(), 0, FALSE);
    HOST_CHECK(!HostCallsOf(SMC_SFEXEC) && !HostTracks);
    Empty.Finish();
}

/* The right button asks for the context menu of an item */
static UINT HostAnswersTracked;

static void AskWhileTracked()
{
    VARIANT *None = NULL;

    if (HostCurrent->Band->Exec(&CLSID_MenuBand, 19, 0, None, None) == S_OK)
        HostAnswersTracked++;
}

static void TestContextMenu()
{
    VARIANT *None = NULL;

    HostHasParent = TRUE;
    HostPosition = MAKELONG(-5, 30);
    for (UINT Case = 0; Case < 2; Case++)
    {
        HOST_BAND Menu;

        HostTracks = HostInvoked = HostParentSelects = HostAnswersTracked = 0;
        HostWhileTracked = AskWhileTracked;
        if (Case)
            SetMenu(Menu);
        else
            SetFolder(Menu);
        Menu.Open();
        Hover(Menu, 1);
        HOST_CHECK(Menu.Band->_MenuBarMouseDown(Menu.Bar(), 1, FALSE) == S_OK && !HostTracks);
        HostChoice = 0;
        HOST_CHECK(Menu.Band->_MenuBarMouseUp(Menu.Bar(), 1, FALSE) == S_OK && HostTracks == 1 && !HostInvoked);
        HOST_CHECK(HostAnswersTracked == 1 && Menu.Band->Exec(&CLSID_MenuBand, 19, 0, None, None) == S_FALSE);
        HOST_CHECK(HostTrackPoint.x == -5 && HostTrackPoint.y == 30 && !Menu.Buttons()->Timer);
        HostChoice = 105;
        Menu.Band->_MenuBarMouseUp(Menu.Bar(), 1, FALSE);
        HOST_CHECK(HostTracks == 2 && HostInvoked == 6 && HostParentSelect == MPOS_FULLCANCEL);
        /* No context menu, nothing to show */
        HostContextResult = HostObjectResult = E_NOINTERFACE;
        Menu.Band->_MenuBarMouseUp(Menu.Bar(), 1, FALSE);
        HOST_CHECK(HostTracks == 2);
        HostContextResult = HostObjectResult = S_OK;
        /* An open menu is closed first */
        if (!Case)
        {
            HostSelects = 0;
            Hover(Menu, 0);
            Wait(Menu);
            Menu.Band->_MenuBarMouseUp(Menu.Bar(), 1, FALSE);
            HOST_CHECK(HostTracks == 3 && HostSelects == 1);
        }
        HostWhileTracked = NULL;
        Menu.Finish();
    }
}

/* The owner gives the menu of an entry, or lets the system show the one that is there */
static void TestMenuOpens()
{
    HOST_BAND Child;
    HOST_BAND Menu;
    HMENU Entries = NULL;

    Menu.Owner->Child = static_cast<IShellMenu2 *>(Child.Band);
    SetMenu(Menu);
    Menu.Open();
    Hover(Menu, 1);
    Wait(Menu);
    HOST_CHECK(HostPopups == 1 && HostPopupPoint.x == 1097 && HostPopupPoint.y == 517 && IsChecked(Menu, 1));
    HostPopupBand.Release();
    Menu.Owner->Child.Release();
    Menu.Finish();
    HostCurrent = &Child;
    Child.Finish();

    HOST_BAND System;

    HostItemFlags = SMIF_TRACKPOPUP;
    SetMenu(System);
    System.Open();
    System.Band->GetMenu(&Entries, NULL, NULL);
    Hover(System, 1);
    Wait(System);
    HOST_CHECK(HostTracks == 1 && HostTrackedMenu == GetSubMenu(Entries, 1) && HostTrackPoint.x == 1100 && HostTrackPoint.y == 520);
    HOST_CHECK(HostTrackExclude.left == 1000 && HostTrackExclude.top == 520 && HostTrackExclude.right == 1100 && HostTrackExclude.bottom == 540);
    HOST_CHECK(!IsChecked(System, 1) && System.Band->_HasSubMenu() == S_FALSE);
    System.Finish();
}

/* An owner that has no menu for an entry leaves it at the entries that are there. They stay with the menu above */
static void TestNoSubMenu()
{
    static const struct { HRESULT Answer; UINT Ancestor, Expected; } Cases[] =
    {
        { S_OK, 8, 8 }, { E_NOTIMPL, 8, 8 }, { S_OK, ANCESTORDEFAULT, 12 },
    };

    for (UINT i = 0; i < _countof(Cases); i++)
    {
        CComPtr<IShellMenuCallback> Owner;
        CComPtr<IShellMenu> Child;
        HMENU Entries = NULL, Below = NULL;
        UINT Id = 0, Ancestor = 0;
        DWORD Flags = 0;
        HWND Window = NULL;
        HOST_BAND Menu(SMINIT_VERTICAL, Cases[i].Ancestor);

        HostPopups = HostCallCount = 0;
        HostObjectResult = Cases[i].Answer;
        SetMenu(Menu);
        Menu.Open();
        Hover(Menu, 1);
        Wait(Menu);
        HOST_CHECK_MSG(HostPopups == 1 && HostPopupBand && IsChecked(Menu, 1), "case %u: %u menus", i, HostPopups);
        HOST_CHECK(Menu.Band->_MenuBarMouseUp(Menu.Bar(), 1, TRUE) == S_OK && !HostCallsOf(SMC_EXEC) && HostPopups == 1);
        if (HostPopupBand && HostPopupBand->QueryInterface(IID_PPV_ARG(IShellMenu, &Child)) == S_OK)
        {
            HOST_CHECK(Child->GetMenuInfo(&Owner, &Id, &Ancestor, &Flags) == S_OK && Owner == Menu.Owner);
            HOST_CHECK_MSG(Id == 12 && Ancestor == Cases[i].Expected && Flags == SMINIT_VERTICAL, "case %u: %u, %u, %x", i, Id, Ancestor, Flags);
            Menu.Band->GetMenu(&Entries, NULL, NULL);
            HOST_CHECK(Child->GetMenu(&Below, &Window, &Flags) == S_OK && Below == GetSubMenu(Entries, 1) && Window == (HWND)0x50);
            HOST_CHECK_MSG(Flags == (SMSET_TOP | SMSET_DONTOWN), "case %u: %x", i, Flags);
            Owner.Release();
            Child.Release();
            HostPopupBand.Release();
            Menu.Band->_ForgetSubMenu();
            HOST_CHECK_MSG(HostMenus == 3, "case %u: %u menus", i, HostMenus);
        }
        Menu.Finish();
    }
}

/* An entry without a button does not move the menus of those after it */
static void TestAfterPicture()
{
    HOST_MENU *Entries = HostNewMenu();
    HMENU Handle = (HMENU)Entries;
    HOST_BAND Menu;

    HostAddItem(Entries, 10, L"Picture", NULL, MFT_BITMAP);
    HostAddItem(Entries, 11, L"First");
    HostAddItem(Entries, 12, L"More", HostAddItem(HostNewMenu(), 21, L"x"));
    HostItemFlags = SMIF_TRACKPOPUP;
    HostCurrent = &Menu;
    Menu.Band->SetMenu(Handle, NULL, 0);
    Menu.Open();
    Hover(Menu, 0);
    Wait(Menu);
    HOST_CHECK(!HostTracks);
    Hover(Menu, 1);
    Wait(Menu);
    HOST_CHECK(HostTracks == 1 && HostTrackedMenu == GetSubMenu(Handle, 2) && HostTrackPoint.y == 520);
    Menu.Finish();
}

/* A menu bar opens a menu on a press, and follows the mouse from then on */
static void TestMenuBar()
{
    NMTOOLBARW Header = {};
    HOST_BAND Child;
    HOST_BAND Menu(MENU_BAR);
    HRESULT hr;
    UINT Id = 0;

    Menu.Owner->Child = static_cast<IShellMenu2 *>(Child.Band);
    SetMenu(Menu);
    Menu.Open();
    Hover(Menu, 1);
    HOST_CHECK(!Menu.Buttons()->Timer && !HostPopups);
    HOST_CHECK(Menu.Band->_MenuBarMouseDown(Menu.Bar(), 1, TRUE) == S_OK && HostPopups == 1 && HostPopupFlags == MPPF_RIGHT);
    HOST_CHECK(HostPopupPoint.x == 1100 && HostPopupPoint.y == 520 && HostPopupExclude.left == 1100 && HostPopupExclude.bottom == 520);
    HOST_CHECK(IsChecked(Menu, 1));
    /* A second press on it does nothing, and neither does the arrow */
    HOST_CHECK(Menu.Band->_MenuBarMouseDown(Menu.Bar(), 1, TRUE) == S_OK && HostPopups == 1);
    Header.iItem = 12;
    Menu.Notify(Menu.Bar(), &Header.hdr, TBN_DROPDOWN, &hr);
    HOST_CHECK(hr == S_FALSE && HostPopups == 1);
    Hover(Menu, 3, TRUE);
    HOST_CHECK(HostPopups == 2 && HostSelects == 1 && HostPopupPoint.x == 1300 && IsChecked(Menu, 3));
    /* The press that closes a menu does not open it again */
    Menu.Band->_ForgetSubMenu();
    Menu.Band->_ChangePopupItem(NULL, -1);
    HOST_CHECK(!IsChecked(Menu, 3));
    Menu.Band->_BeforeCancelPopup();
    HOST_CHECK(Menu.Band->_MenuBarMouseDown(Menu.Bar(), 1, TRUE) == S_OK && HostPopups == 2);
    HOST_CHECK(Menu.Band->_MenuBarMouseDown(Menu.Bar(), 1, TRUE) == S_OK && HostPopups == 3);
    Menu.Band->_ForgetSubMenu();
    Menu.Band->_ChangePopupItem(NULL, -1);
    /* Letting go starts nothing. A press on an entry without a menu does */
    Hover(Menu, 0);
    HOST_CHECK(Menu.Band->_MenuBarMouseUp(Menu.Bar(), 0, TRUE) == S_OK && !HostCallsOf(SMC_EXEC));
    HOST_CHECK(Menu.Band->_MenuBarMouseDown(Menu.Bar(), 0, TRUE) == S_OK && HostCallsOf(SMC_EXEC, &Id) == 1 && Id == 11);
    HostPopupBand.Release();
    Menu.Owner->Child.Release();
    Menu.Finish();
    HostCurrent = &Child;
    Child.Finish();
}

/* The system's own menu in a menu bar stands below its button. The keys leave it for the next one */
static void TestSystemMenuBar()
{
    HOST_BAND Menu(MENU_BAR);

    HostItemFlags = SMIF_TRACKPOPUP;
    SetMenu(Menu);
    Menu.Open();
    Hover(Menu, 1);
    HOST_CHECK(Menu.Band->_MenuBarMouseDown(Menu.Bar(), 1, TRUE) == S_OK && HostTracks == 1);
    HOST_CHECK(HostTrackPoint.x == 1100 && HostTrackPoint.y == 520 && !IsChecked(Menu, 1));
    /* It is over when the call comes back */
    Hover(Menu, 3);
    HOST_CHECK(HostTracks == 1);
    HOST_CHECK(Hover(Menu, 1, TRUE) == S_OK && HostTracks == 2);
    Menu.Finish();
}

/* The left and right keys go along the menu bar. From an open menu they do so by a message */
static void TestMenuBarKeys()
{
    HOST_BAND Child;
    HOST_BAND Menu(MENU_BAR);

    Menu.Owner->Child = static_cast<IShellMenu2 *>(Child.Band);
    SetMenu(Menu);
    Menu.Open();
    HOST_CHECK(Menu.Band->_MenuItemSelect(VK_RIGHT) == S_OK && Menu.Buttons()->Hot == 0);
    HOST_CHECK(Menu.Band->_MenuItemSelect(VK_RIGHT) == S_OK && Menu.Buttons()->Hot == 1);
    HOST_CHECK(Menu.Band->_MenuBarMouseDown(Menu.Bar(), 1, TRUE) == S_OK && HostPopups == 1);
    HOST_CHECK(Menu.Band->_MenuItemSelect(VK_RIGHT) == S_OK && HostPostCount == 1 && HostCancels == 1 && IsTracked(Menu, 1));
    HOST_CHECK(HostPosts[0].Window == Menu.Bar() && HostPosts[0].Message == CHANGE_TRACKED && HostPosts[0].wParam == 3 &&
               HostPosts[0].lParam == MAKELPARAM(TRUE, FALSE));
    HostPump();
    HOST_CHECK(IsTracked(Menu, 3) && HostPopups == 2);
    HostPopupBand.Release();
    Menu.Owner->Child.Release();
    Menu.Finish();
    HostCurrent = &Child;
    Child.Finish();
}

/* What the band says to the messages of its button bars */
static void TestMessages()
{
    static const struct { UINT Code; HRESULT Answer; } Codes[] =
    {
        { (UINT)TBN_HOTITEMCHANGE, S_OK }, { (UINT)RBN_CHILDSIZE, S_OK }, { (UINT)TTN_GETDISPINFO, S_OK }, { (UINT)NM_RELEASEDCAPTURE, S_FALSE },
        { (UINT)NM_CLICK, S_FALSE }, { (UINT)NM_RDOWN, S_FALSE }, { (UINT)NM_LDOWN, S_FALSE }, { (UINT)TBN_GETDISPINFO, S_FALSE },
        { (UINT)TBN_BEGINDRAG, S_FALSE }, { (UINT)TBN_ENDDRAG, S_FALSE }, { (UINT)NM_TOOLTIPSCREATED, S_FALSE }, { (UINT)TBN_DRAGOUT, S_FALSE },
        { (UINT)NM_SETFOCUS, S_OK }, { (UINT)TBN_GETINFOTIP, E_NOTIMPL },
    };
    NMTBGETINFOTIPW Tip = {};
    WCHAR Text[4] = L"";
    LRESULT Answer = 5;
    HOST_BAND Menu;
    HRESULT hr;

    SetFolder(Menu);
    Menu.Open();
    Tip.iItem = 1;
    Tip.pszText = Text;
    Tip.cchTextMax = _countof(Text);
    for (UINT i = 0; i < _countof(Codes); i++)
    {
        Answer = Menu.Notify(Menu.Bar(), &Tip.hdr, Codes[i].Code, &hr);
        HOST_CHECK_MSG(!Answer && hr == Codes[i].Answer, "code %d: %x", (int)Codes[i].Code, hr);
    }
    HOST_CHECK(Menu.Band->OnWinEvent(Menu.Bar(), WM_COMMAND, 0, 0, &Answer) == S_OK && !Answer);
    HOST_CHECK(Menu.Band->OnWinEvent(Menu.Bar(), WM_PAINT, 0, 0, NULL) == S_FALSE);
    HOST_CHECK(Menu.Band->OnWinEvent(Menu.Site->Window, WM_COMMAND, 0, 0, &Answer) == S_FALSE);
    Menu.Finish();
}

int main()
{
    HOST_RUN(TestHover);
    HOST_RUN(TestThemed);
    HOST_RUN(TestLeft);
    HOST_RUN(TestNoFolder);
    HOST_RUN(TestKeys);
    HOST_RUN(TestKeysBoth);
    HOST_RUN(TestNothingMarked);
    HOST_RUN(TestEnter);
    HOST_RUN(TestTopLevel);
    HOST_RUN(TestNoBar);
    HOST_RUN(TestSameNumbers);
    HOST_RUN(TestKeysEmpty);
    HOST_RUN(TestKeyOpens);
    HOST_RUN(TestClick);
    HOST_RUN(TestClickUnmarked);
    HOST_RUN(TestClickCloses);
    HOST_RUN(TestClickMenu);
    HOST_RUN(TestClickNothing);
    HOST_RUN(TestContextMenu);
    HOST_RUN(TestMenuOpens);
    HOST_RUN(TestNoSubMenu);
    HOST_RUN(TestAfterPicture);
    HOST_RUN(TestMenuBar);
    HOST_RUN(TestSystemMenuBar);
    HOST_RUN(TestMenuBarKeys);
    HOST_RUN(TestMessages);
    return HOST_CHECK_DONE();
}
