/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Mouse, keyboard and the menus that open from a menu
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "menuworld.h"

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

/* The middle of a button, or a place outside */
static LPARAM PlaceOf(HOST_BAND &Menu, int Index, UINT Bar = 0)
{
    const HOST_WINDOW *Window = Menu.Buttons(Bar);
    RECT Rect = { -40, -40, -20, -20 };

    if (Window && Index >= 0 && Index < (int)Window->Count)
        Rect = HostButtonRect(Window, Index);
    return MAKELPARAM((Rect.left + Rect.right) / 2, (Rect.top + Rect.bottom) / 2);
}
static void Hover(HOST_BAND &Menu, int Index, UINT Bar = 0)
{
    SendMessageW(Menu.Bar(Bar), WM_MOUSEMOVE, 0, PlaceOf(Menu, Index, Bar));
}
static void Press(HOST_BAND &Menu, int Index, BOOL Left = TRUE)
{
    SendMessageW(Menu.Bar(), Left ? WM_LBUTTONDOWN : WM_RBUTTONDOWN, 0, PlaceOf(Menu, Index));
}
static void Release(HOST_BAND &Menu, int Index, BOOL Left = TRUE)
{
    SendMessageW(Menu.Bar(), Left ? WM_LBUTTONUP : WM_RBUTTONUP, 0, PlaceOf(Menu, Index));
}
static void Click(HOST_BAND &Menu, int Index, BOOL Left = TRUE)
{
    Press(Menu, Index, Left);
    Release(Menu, Index, Left);
}
static BOOL IsMarked(HOST_BAND &Menu, int Index, UINT Bar = 0) { return Menu.Buttons(Bar)->Hot == Index; }
static void Wait(HOST_BAND &Menu, UINT Bar = 0)
{
    HOST_CHECK(Menu.Buttons(Bar)->Timer);
    SendMessageW(Menu.Bar(Bar), WM_TIMER, Menu.Buttons(Bar)->Timer, 0);
}

/* The mouse rests on a folder: its menu opens after a while */
static void TestHover()
{
    CComPtr<IShellMenuCallback> Owner;
    CComHeapPtr<ITEMIDLIST> Location;
    CComPtr<IShellFolder> Folder;
    CComPtr<IShellMenu> Child;
    UINT Id = 1, Ancestor = 1, Item = 0;
    DWORD Flags = 0;
    HOST_BAND Menu;

    SetFolder(Menu);
    HOST_CHECK(Menu.SetFolder(4, NULL, SMSET_TOP, 3) == S_OK);
    Menu.Open();
    HOST_CHECK(!IsMarked(Menu, 0));
    Hover(Menu, 0);
    HOST_CHECK(IsMarked(Menu, 0));
    SendMessageW(Menu.Bar(), WM_OPEN_ENTRY, 9, 0);
    HOST_CHECK(IsMarked(Menu, 0) && Menu.Buttons()->Delay == HostMenuDelay && !HostPopups);
    Hover(Menu, 0);
    HOST_CHECK(Menu.Buttons()->Timer && !HostPopups);
    Wait(Menu);
    HOST_CHECK(!Menu.Buttons()->Timer && HostPopups == 1 && HostPopupFlags == MPPF_RIGHT && Menu.Band->HasOpenMenu());
    HOST_CHECK_MSG(HostPopupPoint.x == 1300 && HostPopupPoint.y == 500, "%d, %d", (int)HostPopupPoint.x, (int)HostPopupPoint.y);
    HOST_CHECK(HostPopupExclude.left == 1000 && HostPopupExclude.top == 500 && HostPopupExclude.right == 1300 && HostPopupExclude.bottom == 520);
    /* The owner could have given a menu of its own. The one that opens shows the folder, and has its whole place */
    HOST_CHECK(HostCallsOf(SMC_GETSFOBJECT, NULL, &Item) == 6 && Item == 1);
    HOST_CHECK(HostPopupBand && HostPopupBand->QueryInterface(IID_PPV_ARGS(&Child)) == S_OK);
    HOST_CHECK(Child->GetMenuInfo(&Owner, &Id, &Ancestor, &Flags) == S_OK);
    HOST_CHECK_MSG(Owner == Menu.Owner && Id == ANCESTORDEFAULT && Ancestor == 8 && Flags == SMINIT_VERTICAL, "%x, %x, %x", Id, Ancestor, Flags);
    HOST_CHECK(Child->GetShellFolder(&Flags, &Location, IID_PPV_ARGS(&Folder)) == S_OK);
    HOST_CHECK(static_cast<HostFolder *>(Folder.p)->Number == 41 && Flags == SMSET_TOP && HostNumber(Location) == 31);
    Location.Free();
    Child.Release();
    Folder.Release();
    Owner.Release();
    /* The mouse stays on it, or comes back */
    Hover(Menu, 0);
    HOST_CHECK(!Menu.Buttons()->Timer);
    /* An item without a menu closes the open one */
    Hover(Menu, 1);
    HOST_CHECK(!HostSelects);
    Wait(Menu);
    HOST_CHECK(HostSelects == 1 && HostPopups == 1);
    /* Another folder closes it and opens its own */
    Hover(Menu, 2);
    Wait(Menu);
    HOST_CHECK(HostSelects == 2 && HostPopups == 2 && HostPopupPoint.y == 500 + 40);
    /* As long as it is open, the mark does not go */
    Hover(Menu, -1);
    HOST_CHECK(IsMarked(Menu, 2));
    Menu.Finish();
}

/* The owner gives the menu of an item in a folder */
static void TestOwnFolderMenu()
{
    HOST_BAND Child;
    HOST_BAND Menu;
    UINT Item = 0;

    Menu.Owner->Child = static_cast<IShellMenu2 *>(Child.Band);
    SetFolder(Menu);
    Menu.Open();
    Hover(Menu, 2);
    Wait(Menu);
    HOST_CHECK(HostPopups == 1 && HostPopupBand == static_cast<IShellMenu2 *>(Child.Band) && HostCallsOf(SMC_GETSFOBJECT, NULL, &Item) == 3 && Item == 3);
    HostPopupBand.Release();
    Menu.Owner->Child.Release();
    Menu.Finish();
    HostCurrent = &Child;
    Child.Finish();
}

/* The mark goes before the time is over. A menu bar hears from the system that the mouse has left */
static void TestLeft()
{
    HOST_BAND Menu;
    HOST_BAND Bar(MENU_BAR);
    UINT_PTR Timer;

    SetFolder(Menu);
    Menu.Open();
    Hover(Menu, 0);
    Timer = Menu.Buttons()->Timer;
    Hover(Menu, -1);
    HOST_CHECK(Menu.Buttons()->Timer && IsMarked(Menu, 0) && !HostLeaves);
    Menu.Band->LoseMark();
    HOST_CHECK(!Menu.Buttons()->Timer && IsMarked(Menu, -1));
    SendMessageW(Menu.Bar(), WM_TIMER, Timer, 0);
    HOST_CHECK(!HostPopups);
    Menu.Finish();

    SetMenu(Bar);
    Bar.Open();
    Hover(Bar, 1);
    HOST_CHECK(IsMarked(Bar, 1) && HostLeaves == 1);
    SendMessageW(Bar.Bar(), WM_MOUSELEAVE, 0, 0);
    HOST_CHECK(IsMarked(Bar, -1));
    /* No entry lies on the line */
    Hover(Bar, 1);
    Hover(Bar, 2);
    HOST_CHECK(IsMarked(Bar, -1) && !Bar.Buttons()->Timer);
    Bar.Finish();
}

/* A grey entry has no mark, does not run and opens nothing, but the mouse on it closes the menu of another one */
static void TestGrey()
{
    UINT Id = 0;

    HostOddFlags = SMIF_DISABLED;
    for (UINT i = 0; i < 2; i++)
    {
        HOST_BAND Menu;

        HostPopups = HostSelects = HostCallCount = 0;
        HostOddItem = i ? 14 : 13;
        SetMenu(Menu);
        Menu.Open();
        HOST_CHECK(!(Menu.Buttons()->Buttons[i + 3].Info.fsState & TBSTATE_ENABLED) && (Menu.Buttons()->Buttons[1].Info.fsState & TBSTATE_ENABLED));
        Hover(Menu, 1);
        Wait(Menu);
        HOST_CHECK(HostPopups == 1);
        Hover(Menu, i + 3);
        HOST_CHECK(IsMarked(Menu, -1) && !HostSelects);
        Wait(Menu);
        HOST_CHECK(HostSelects == 1 && HostPopups == 1);
        Click(Menu, i + 3);
        Menu.Band->TakeKey(VK_RETURN);
        HOST_CHECK(HostPopups == 1 && !HostCallsOf(SMC_EXEC, &Id));
        /* The keys begin at the start again, and go past it */
        Menu.Band->TakeKey(VK_DOWN);
        HOST_CHECK(IsMarked(Menu, 0));
        Menu.Band->TakeKey(VK_UP);
        HOST_CHECK_MSG(IsMarked(Menu, i ? 3 : 4), "%u: %d", i, Menu.Buttons()->Hot);
        Menu.Finish();
    }
}

/* The arrow keys go past a hidden entry. A letter does not */
static void TestHidden()
{
    HOST_BAND Menu;

    HostOddFlags = SMIF_HIDDEN;
    HostOddItem = 13;
    SetMenu(Menu);
    Menu.Open();
    HOST_CHECK((Menu.Buttons()->Buttons[3].Info.fsState & (TBSTATE_ENABLED | TBSTATE_HIDDEN)) == (TBSTATE_ENABLED | TBSTATE_HIDDEN));
    Menu.Band->TakeKey(VK_DOWN);
    Menu.Band->TakeKey(VK_DOWN);
    HOST_CHECK(IsMarked(Menu, 1));
    Menu.Band->TakeKey(VK_DOWN);
    HOST_CHECK(IsMarked(Menu, 4));
    Menu.Band->TakeKey(VK_UP);
    HOST_CHECK(IsMarked(Menu, 1));
    Menu.Finish();
}

/* The owner names the menu of an entry once. After a refresh it is asked again */
static void TestKeptMenu()
{
    SMDATA Data = { SMDM_HMENU };
    HOST_BAND Child;
    HOST_BAND Menu;
    UINT Id = 0;

    Menu.Owner->Child = static_cast<IShellMenu2 *>(Child.Band);
    SetMenu(Menu);
    Menu.Open();
    for (UINT i = 0; i < 3; i++)
    {
        Hover(Menu, 1);
        Wait(Menu);
        HOST_CHECK(HostPopups == i + 1 && HostCallsOf(SMC_GETOBJECT, &Id) == 1 && Id == 12);
        Hover(Menu, 0);
        Wait(Menu);
        Menu.Band->ForgetOpenMenu();
    }
    /* Only that entry */
    HostCallCount = 0;
    Data.uId = 12;
    HOST_CHECK(Menu.Band->InvalidateItem(&Data, 0) == S_FALSE && Menu.Band->InvalidateItem(&Data, SMINV_ID) == S_FALSE && !HostCallCount);
    Data.dwMask = SMDM_SHELLFOLDER;
    HOST_CHECK(Menu.Band->InvalidateItem(&Data, SMINV_REFRESH | SMINV_ID) == S_FALSE && !HostCallCount);
    Data.dwMask = SMDM_HMENU;
    Data.uId = 77;
    HOST_CHECK(Menu.Band->InvalidateItem(&Data, SMINV_REFRESH | SMINV_ID) == S_FALSE && !HostCallCount);
    Data.uId = 12;
    HostOddItem = 12;
    HostOddFlags = SMIF_DISABLED;
    Hover(Menu, 1);
    HOST_CHECK(IsMarked(Menu, 1) && HostCallsOf(0x0B, &Id) == 1 && Id == 12);
    HostCallCount = 0;
    HOST_CHECK(Menu.Band->InvalidateItem(&Data, SMINV_REFRESH | SMINV_ID) == S_OK);
    HOST_CHECK(HostCallsOf(SMC_GETINFO, &Id) == 1 && Id == 12 && HostCallCount == 1 && IsMarked(Menu, -1));
    HOST_CHECK(Menu.Buttons()->Count == 5 && Menu.Buttons()->Buttons[1].Info.idCommand == 12 && !wcscmp(Menu.Buttons()->Buttons[1].Text, L"More"));
    HOST_CHECK(!(Menu.Buttons()->Buttons[1].Info.fsState & TBSTATE_ENABLED) && (Menu.Buttons()->Buttons[1].Info.fsState & TBSTATE_WRAP));
    HostOddItem = 0;
    HOST_CHECK(Menu.Band->InvalidateItem(&Data, SMINV_REFRESH | SMINV_ID) == S_OK);
    Hover(Menu, 1);
    Wait(Menu);
    HOST_CHECK(HostPopups == 4 && HostCallsOf(SMC_GETOBJECT, &Id) == 1 && Id == 12);
    Menu.Band->ForgetOpenMenu();
    /* All entries, without a word to the owner */
    HostCallCount = 0;
    HOST_CHECK(Menu.Band->InvalidateItem(&Data, SMINV_REFRESH) == S_FALSE && HostCallsOf(SMC_GETINFO) == 5 && !HostCallsOf(SMC_REFRESH));
    Menu.Owner->Child.Release();
    HostPopupBand.Release();
    HostCurrent = &Child;
    Child.Band->CloseDW(0);
    Child.Band->Release();
    Child.Band = NULL;
    HostCurrent = &Menu;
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
        HOST_CHECK(Menu.Band->TakeKey(Steps[i].Key));
        HOST_CHECK_MSG(Menu.Buttons()->Hot == (int)Steps[i].Hot && IsMarked(Menu, Steps[i].Hot), "step %u: %d", i, Menu.Buttons()->Hot);
        HOST_CHECK(!Menu.Buttons()->Timer);
    }
    /* The window around the menu asks for the first or for the last item */
    HOST_CHECK(Menu.Band->Exec(&CLSID_MenuBand, 5, 0, None, None) == S_OK && Menu.Buttons()->Hot == 0);
    HOST_CHECK(Menu.Band->Exec(&CLSID_MenuBand, 5, 2, None, None) == S_OK && Menu.Buttons()->Hot == 3);
    HOST_CHECK(Menu.Band->Exec(&CLSID_MenuBand, 5, -2, None, None) == S_OK && Menu.Buttons()->Hot == 4);
    HOST_CHECK(Menu.Band->Exec(&CLSID_MenuBand, 5, -1, None, None) == S_OK && Menu.Buttons()->Hot == -1);
    /* Closing the level takes the mark away */
    Menu.Band->TakeKey(VK_UP);
    HOST_CHECK(Menu.Band->OnSelect(MPOS_CANCELLEVEL) == S_OK && Menu.Buttons()->Hot == -1);
    HOST_CHECK(Menu.Band->TakeKey(VK_UP) && Menu.Buttons()->Hot == 4);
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
        HOST_CHECK(Menu.Band->TakeKey(VK_DOWN) && Menu.Buttons(Folder)->Hot == (int)i);
    HOST_CHECK(Menu.Band->TakeKey(VK_DOWN) && Menu.Buttons(Folder)->Hot == -1 && !Menu.Buttons(Entries)->Hot);
    HOST_CHECK(IsMarked(Menu, 0, Entries) && !IsMarked(Menu, 2, Folder));
    HOST_CHECK(Menu.Band->TakeKey(VK_UP) && Menu.Buttons(Folder)->Hot == 2 && Menu.Buttons(Entries)->Hot == -1);
    Menu.Finish();

    /* The keys follow the places, whatever came first */
    HOST_BAND Other;

    SetFolder(Other);
    SetMenu(Other, SMSET_TOP);
    Other.Open();
    Folder = HostWindow(GetParent(Other.Bar(0)))->Class == HostPager ? 0 : 1;
    HOST_CHECK(Other.Band->TakeKey(VK_DOWN) && Other.Buttons(!Folder)->Hot == 0 && Other.Buttons(Folder)->Hot == -1);
    HOST_CHECK(Other.Band->TakeKey(VK_UP) && Other.Buttons(!Folder)->Hot == -1 && Other.Buttons(Folder)->Hot == 2);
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
        HOST_CHECK_MSG(!Menu.Band->TakeKey(Types[i]), "type %u", Types[i]);
        HOST_CHECK(!HostParentSelects);
        Menu.Finish();
    }

    HOST_BAND Menu;

    SetMenu(Menu);
    Menu.Open();
    HostParentSelects = 0;
    HOST_CHECK(!Menu.Band->TakeKey(VK_RETURN));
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
    Menu.Band->TakeKey(VK_DOWN);
    HostParentSelects = 0;
    HOST_CHECK(Menu.Band->TakeKey(VK_RETURN) && HostPopups == 1 && HostPopupFlags == (MPPF_RIGHT | MPPF_INITIALSELECT));
    HOST_CHECK(!HostCallsOf(SMC_SFEXEC) && (!HostParentSelects || HostParentSelect == MPOS_CHILDTRACKING));
    Menu.Band->TakeKey(VK_DOWN);
    HOST_CHECK(Menu.Band->TakeKey(VK_RETURN) && HostCallsOf(SMC_SFEXEC, NULL, &Id) == 1 && Id == 2);
    HOST_CHECK(HostParentSelect == MPOS_EXECUTE);
    Menu.Finish();
}

/* The window that owns what the menu opens is known as long as the menu has a site */
static void TestTopLevel()
{
    HOST_BAND Menu;

    SetFolder(Menu);
    Menu.Open();
    HOST_CHECK(Menu.Band->UIActivateIO(TRUE, NULL) == S_FALSE);
    HOST_CHECK(Menu.Band->OwnerWindow() == Menu.Site->Window);
    HOST_CHECK(Menu.Band->UIActivateIO(FALSE, NULL) == S_FALSE);
    HOST_CHECK(Menu.Band->OwnerWindow() == Menu.Site->Window);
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
    HOST_CHECK(!HostPopups && !Menu.Band->HasOpenMenu() && !Menu.Band->HasOpenMenu());
    HostBarResult = S_OK;
    Menu.Band->TakeKey(VK_RIGHT);
    HOST_CHECK(HostPopups == 1 && Menu.Band->HasOpenMenu() && Menu.Band->HasOpenMenu());
    HOST_CHECK(Menu.Band->Exec(&CLSID_MenuBand, 19, 0, None, None) == S_OK);
    Menu.Band->ForgetOpenMenu();
    HOST_CHECK(Menu.Band->Exec(&CLSID_MenuBand, 19, 0, None, None) == S_FALSE);
    Menu.Finish();
}

/* The items of a folder and the entries of a menu can have the same numbers */
static void TestSameNumbers()
{
    HOST_MENU *Entries = HostNewMenu();
    HOST_BAND Menu;
    UINT Folder;

    HostAddItem(Entries, 2, L"Two");
    HostAddItem(Entries, 0, L"None");
    SetFolder(Menu);
    Menu.Band->SetMenu((HMENU)Entries, NULL, SMSET_BOTTOM);
    Menu.Open();
    Folder = HostWindow(GetParent(Menu.Bar(0)))->Class == HostPager ? 0 : 1;
    for (UINT i = 0; i < 3; i++)
        Menu.Band->TakeKey(VK_DOWN);
    HOST_CHECK(Menu.Band->TakeKey(VK_DOWN) && Menu.Buttons(Folder)->Hot == -1 && !Menu.Buttons(!Folder)->Hot);
    /* The menu of the first item is open. The entry with the same number is not under the mouse */
    Hover(Menu, 0, Folder);
    Wait(Menu, Folder);
    HOST_CHECK(HostPopups == 1);
    Hover(Menu, 0, !Folder);
    HOST_CHECK(IsMarked(Menu, 0, !Folder) && !IsMarked(Menu, 1, !Folder));
    Menu.Finish();
}

/* The text of an empty folder can have the mark, but it starts nothing */
static void TestKeysEmpty()
{
    HOST_BAND Menu;

    HostHasParent = TRUE;
    HostCurrent = &Menu;
    Menu.SetFolder(1);
    Menu.Open();
    for (UINT i = 0; i < 2; i++)
        HOST_CHECK(Menu.Band->TakeKey(i ? VK_UP : VK_DOWN) && IsMarked(Menu, 0));
    HOST_CHECK(HostParentSelects == 1 && HostParentSelect == MPOS_CHILDTRACKING);
    HOST_CHECK(Menu.Band->TakeKey(VK_RETURN) && HostParentSelect == MPOS_EXECUTE && !HostCallsOf(SMC_SFEXEC) && !HostPopups);
    Menu.Finish();
}

/* The right key opens the menu of an item, with its first item selected */
static void TestKeyOpens()
{
    HOST_BAND Menu;

    HostHasParent = TRUE;
    SetFolder(Menu);
    Menu.Open();
    Menu.Band->TakeKey(VK_DOWN);
    HOST_CHECK(Menu.Band->TakeKey(VK_RIGHT));
    HOST_CHECK(HostPopups == 1 && HostPopupFlags == (MPPF_RIGHT | MPPF_INITIALSELECT));
    HostParentSelects = 0;
    Menu.Band->TakeKey(VK_DOWN);
    HOST_CHECK(Menu.Band->TakeKey(VK_RIGHT) && HostPopups == 1);
    HOST_CHECK(HostParentSelect == MPOS_SELECTRIGHT);
    Menu.Finish();
}

/* A click on an item starts it when the menu is gone, one on a folder opens its menu */
static void TestClick()
{
    HOST_BAND Menu;
    UINT Item = 0;

    HostHasParent = TRUE;
    SetFolder(Menu);
    Menu.Open();
    Hover(Menu, 1);
    HostParentSelects = 0;
    Press(Menu, 1);
    HOST_CHECK(!HostCallsOf(SMC_SFEXEC));
    Click(Menu, 1);
    HOST_CHECK(HostCallsOf(SMC_SFEXEC, NULL, &Item) == 1 && Item == 2);
    HOST_CHECK(HostParentSelects == 1 && HostParentSelect == MPOS_EXECUTE && !Menu.Buttons()->Timer);
    Hover(Menu, 0);
    Click(Menu, 0);
    HOST_CHECK(HostPopups == 1 && HostPopupFlags == MPPF_RIGHT);
    HOST_CHECK(HostCallsOf(SMC_SFEXEC) == 1);
    Menu.Finish();
}

/* The item under the click is the one that starts, whatever was marked before */
static void TestClickUnmarked()
{
    HOST_BAND Menu;
    UINT Id = 0;

    SetMenu(Menu);
    Menu.Open();
    Click(Menu, 4);
    HOST_CHECK(HostCallsOf(SMC_EXEC, &Id) == 1 && Id == 14);
    Hover(Menu, 4);
    Click(Menu, 0);
    HOST_CHECK(HostCallsOf(SMC_EXEC, &Id) == 2 && Id == 11);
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
    Click(Menu, 1);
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
    Click(Menu, 4);
    HOST_CHECK(HostCallsOf(SMC_EXEC, &Id) == 1 && Id == 14);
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
            Press(Menu, Places[i]);
            Click(Menu, Places[i]);
            Click(Menu, Places[i], FALSE);
            HOST_CHECK_MSG(!HostCallsOf(SMC_EXEC) && !HostCallsOf(SMC_GETOBJECT) && !HostPopups && !HostTracks, "flags %u, place %d", Flags, Places[i]);
        }
        Menu.Finish();
    }

    HOST_BAND Empty;

    HostEntryCount = HostCallCount = HostTracks = 0;
    HostCurrent = &Empty;
    Empty.SetFolder(1);
    Empty.Open();
    Click(Empty, 0);
    Click(Empty, 0, FALSE);
    HOST_CHECK(!HostCallsOf(SMC_SFEXEC) && !HostTracks);
    Empty.Finish();
}

/* The right button asks for the context menu of an entry. It hears what its own menus need, and the menu of the shell stays open */
static UINT HostAnswersTracked;

static void AskWhileTracked()
{
    static const UINT Messages[] = { WM_INITMENUPOPUP, WM_MEASUREITEM, WM_DRAWITEM, WM_MENUCHAR };
    const HWND Bar = HostCurrent->Bar();
    VARIANT *None = NULL;

    if (HostCurrent->Band->Exec(&CLSID_MenuBand, 19, 0, None, None) == S_OK)
        HostAnswersTracked++;
    for (UINT i = 0; i < _countof(Messages); i++)
        HOST_CHECK(SendMessageW(Bar, Messages[i], 0, 0) == 55 && HostForwarded == Messages[i]);
    HostForwarded = 0;
    HOST_CHECK(!SendMessageW(Bar, WM_PAINT, 0, 0) && !HostForwarded);
}

static void TestContextMenu()
{
    static const struct { INT Key; DWORD Mask; } Keys[] = { { 0, 0 }, { VK_SHIFT, CMIC_MASK_SHIFT_DOWN }, { VK_CONTROL, CMIC_MASK_CONTROL_DOWN } };
    VARIANT *None = NULL;

    HostHasParent = TRUE;
    HostSitePlace = { -200, 100 };
    for (UINT Case = 0; Case < 2; Case++)
    {
        HOST_BAND Menu;

        HostTracks = HostInvoked = HostAnswersTracked = 0;
        HostWhileTracked = AskWhileTracked;
        if (Case)
            SetMenu(Menu);
        else
            SetFolder(Menu);
        Menu.Open();
        Hover(Menu, 1);
        HostParentSelects = 0;
        Press(Menu, 1, FALSE);
        HOST_CHECK(!HostTracks);
        HostChoice = 0;
        Click(Menu, 1, FALSE);
        HOST_CHECK(HostTracks == 1 && !HostInvoked);
        HOST_CHECK(HostAnswersTracked == 1 && Menu.Band->Exec(&CLSID_MenuBand, 19, 0, None, None) == S_FALSE);
        HOST_CHECK(HostTrackPoint.x == -50 && HostTrackPoint.y == 130 && !Menu.Buttons()->Timer);
        HostChoice = 105;
        for (UINT i = 0; i < _countof(Keys); i++)
        {
            HostKeyDown = Keys[i].Key;
            Click(Menu, 1, FALSE);
            HOST_CHECK_MSG(HostTracks == i + 2 && HostInvoked == 104 && HostInvokeMask == Keys[i].Mask, "key %u: %u, %x", i, HostInvoked, HostInvokeMask);
        }
        HostKeyDown = 0;
        HOST_CHECK(!HostParentSelects && IsMarked(Menu, 1));
        /* No context menu, or one without commands: nothing to show */
        HostContextResult = HostObjectResult = E_NOINTERFACE;
        Click(Menu, 1, FALSE);
        HostContextResult = HostObjectResult = S_OK;
        HostQueryResult = E_FAIL;
        Click(Menu, 1, FALSE);
        HostQueryResult = S_OK;
        HOST_CHECK(HostTracks == 4);
        /* An open menu is closed first */
        if (!Case)
        {
            HostSelects = 0;
            Hover(Menu, 0);
            Wait(Menu);
            Click(Menu, 1, FALSE);
            HOST_CHECK(HostTracks == 5 && HostSelects == 1);
        }
        HostWhileTracked = NULL;
        Menu.Finish();
        HOST_CHECK(!HostForwarded);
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
    HOST_CHECK(HostPopups == 1 && HostPopupPoint.x == 1300 && HostPopupPoint.y == 520 && Menu.Band->HasOpenMenu());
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
    HOST_CHECK(HostTracks == 1 && HostTrackedMenu == GetSubMenu(Entries, 1) && HostTrackPoint.x == 1300 && HostTrackPoint.y == 520);
    HOST_CHECK(HostTrackExclude.left == 1000 && HostTrackExclude.top == 520 && HostTrackExclude.right == 1300 && HostTrackExclude.bottom == 540);
    HOST_CHECK(!System.Band->HasOpenMenu());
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
        HOST_CHECK_MSG(HostPopups == 1 && HostPopupBand && Menu.Band->HasOpenMenu(), "case %u: %u menus", i, HostPopups);
        Click(Menu, 1);
    HOST_CHECK(!HostCallsOf(SMC_EXEC) && HostPopups == 1);
        if (HostPopupBand && HostPopupBand->QueryInterface(IID_PPV_ARGS(&Child)) == S_OK)
        {
            HOST_CHECK(Child->GetMenuInfo(&Owner, &Id, &Ancestor, &Flags) == S_OK && Owner == Menu.Owner);
            HOST_CHECK_MSG(Id == 12 && Ancestor == Cases[i].Expected && Flags == SMINIT_VERTICAL, "case %u: %u, %u, %x", i, Id, Ancestor, Flags);
            Menu.Band->GetMenu(&Entries, NULL, NULL);
            HOST_CHECK(Child->GetMenu(&Below, &Window, &Flags) == S_OK && Below == GetSubMenu(Entries, 1) && Window == (HWND)0x50);
            HOST_CHECK_MSG(Flags == (SMSET_TOP | SMSET_DONTOWN), "case %u: %x", i, Flags);
            Owner.Release();
            Child.Release();
            HostPopupBand.Release();
            Menu.Band->ForgetOpenMenu();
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
    HOST_BAND Child;
    HOST_BAND Menu(MENU_BAR);
    UINT Id = 0;

    Menu.Owner->Child = static_cast<IShellMenu2 *>(Child.Band);
    SetMenu(Menu);
    Menu.Open();
    Hover(Menu, 1);
    HOST_CHECK(!Menu.Buttons()->Timer && !HostPopups);
    Press(Menu, 1);
    HOST_CHECK(HostPopups == 1 && HostPopupFlags == MPPF_BOTTOM);
    HOST_CHECK(HostPopupPoint.x == 1066 && HostPopupPoint.y == 520 && HostPopupExclude.left == 1066 && HostPopupExclude.bottom == 520);
    HOST_CHECK(Menu.Band->HasOpenMenu());
    /* A second press on it does nothing by itself */
    Press(Menu, 1);
    HOST_CHECK(HostPopups == 1);
    Hover(Menu, 3);
    HOST_CHECK(HostPopups == 2 && HostSelects == 1 && HostPopupPoint.x == 1144 && Menu.Band->HasOpenMenu());
    /* The press that closes a menu does not open it again */
    Menu.Band->ForgetOpenMenu();
    HOST_CHECK(!Menu.Band->HasOpenMenu());
    Menu.Band->ExpectClosingPress();
    Press(Menu, 1);
    HOST_CHECK(HostPopups == 2);
    Press(Menu, 1);
    HOST_CHECK(HostPopups == 3);
    Menu.Band->ForgetOpenMenu();
    Press(Menu, 1, FALSE);
    HOST_CHECK(HostPopups == 3);
    Release(Menu, 1);
    HOST_CHECK(HostPopups == 3 && !HostCallsOf(SMC_EXEC));
    /* An entry without a menu runs when the button comes up over it */
    Hover(Menu, 0);
    Release(Menu, 0);
    Press(Menu, 0);
    HOST_CHECK(!HostCallsOf(SMC_EXEC));
    Release(Menu, 1);
    HOST_CHECK(!HostCallsOf(SMC_EXEC));
    Press(Menu, 0);
    Release(Menu, 0);
    HOST_CHECK(HostCallsOf(SMC_EXEC, &Id) == 1 && Id == 11);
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
    Press(Menu, 1);
    HOST_CHECK(HostTracks == 1);
    HOST_CHECK(HostTrackPoint.x == 1066 && HostTrackPoint.y == 520 && !Menu.Band->HasOpenMenu());
    /* It is over when the call comes back */
    Hover(Menu, 3);
    HOST_CHECK(HostTracks == 1);
    SendMessageW(Menu.Bar(), WM_OPEN_ENTRY, 1, 0);
    HOST_CHECK(HostTracks == 2);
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
    HOST_CHECK(Menu.Band->TakeKey(VK_RIGHT) && Menu.Buttons()->Hot == 0);
    HOST_CHECK(Menu.Band->TakeKey(VK_RIGHT) && Menu.Buttons()->Hot == 1);
    Press(Menu, 1);
    HOST_CHECK(HostPopups == 1);
    HOST_CHECK(Menu.Band->TakeKey(VK_RIGHT) && HostPostCount == 1 && HostSelects == 1);
    HOST_CHECK(HostPosts[0].Window == Menu.Bar() && HostPosts[0].Message == WM_OPEN_ENTRY && HostPosts[0].wParam == 3);
    HostPump();
    HOST_CHECK(Menu.Band->HasOpenMenu() && HostPopups == 2);
    HostPopupBand.Release();
    Menu.Owner->Child.Release();
    Menu.Finish();
    HostCurrent = &Child;
    Child.Finish();
}

/* What the band says to the messages of its windows, and to those of others */
static void TestMessages()
{
    static const UINT Codes[] =
    {
        (UINT)TBN_HOTITEMCHANGE, (UINT)RBN_CHILDSIZE, (UINT)TTN_GETDISPINFO, (UINT)NM_RELEASEDCAPTURE, (UINT)NM_CLICK, (UINT)NM_RDOWN, (UINT)NM_LDOWN,
        (UINT)TBN_GETDISPINFO, (UINT)TBN_BEGINDRAG, (UINT)TBN_ENDDRAG, (UINT)NM_TOOLTIPSCREATED, (UINT)TBN_DRAGOUT, (UINT)NM_SETFOCUS, (UINT)TBN_DROPDOWN,
    };
    static const struct { UINT Message; HRESULT Own; BOOL Answers; } Messages[] =
    {
        { WM_COMMAND, S_FALSE, FALSE }, { WM_PAINT, S_FALSE, FALSE }, { WM_MENUCHAR, S_FALSE, FALSE }, { WM_DRAWITEM, S_FALSE, FALSE },
        { WM_NULL, S_FALSE, FALSE }, { WM_SETTINGCHANGE, S_OK, FALSE }, { WM_SYSCOLORCHANGE, S_OK, FALSE }, { WM_PALETTECHANGED, S_OK, FALSE },
        { WM_CONTEXTMENU, S_OK, TRUE },
    };
    NMTBGETINFOTIPW Tip = {};
    WCHAR Text[4] = L"";
    LRESULT Answer;
    HOST_BAND Menu;
    HRESULT hr;

    SetFolder(Menu);
    Menu.Open();
    Tip.iItem = 1;
    Tip.pszText = Text;
    Tip.cchTextMax = _countof(Text);
    for (UINT i = 0; i < _countof(Codes); i++)
    {
        Answer = Menu.Notify(Menu.Bar(), &Tip.hdr, Codes[i], &hr);
        HOST_CHECK_MSG(!Answer && hr == S_OK && !HostPopups, "code %d: %x", (int)Codes[i], hr);
    }
    HOST_CHECK(Menu.Notify(Menu.Bar(), &Tip.hdr, TBN_GETINFOTIPW, &hr) == TRUE && hr == S_OK && !Text[0]);
    for (UINT i = 0; i < _countof(Messages); i++)
    {
        for (UINT Own = 0; Own < 2; Own++)
        {
            Answer = 5;
            hr = Menu.Band->OnWinEvent(Own ? Menu.Bar() : Menu.Site->Window, Messages[i].Message, 0, 0, &Answer);
            HOST_CHECK_MSG(hr == (Own ? Messages[i].Own : S_OK) && Answer == (Own && Messages[i].Answers ? 0 : 5), "message %x.%u: %x, %d",
                           Messages[i].Message, Own, hr, (int)Answer);
        }
    }
    HOST_CHECK(Menu.Band->OnWinEvent(Menu.Bar(), WM_CONTEXTMENU, 0, 0, NULL) == S_OK);
    Menu.Finish();
}

int main()
{
    HOST_RUN(TestHover);
    HOST_RUN(TestOwnFolderMenu);
    HOST_RUN(TestLeft);
    HOST_RUN(TestGrey);
    HOST_RUN(TestHidden);
    HOST_RUN(TestKeptMenu);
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
