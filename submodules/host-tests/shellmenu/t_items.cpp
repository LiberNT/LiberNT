/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The buttons that a menu and a folder give
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "menuworld.h"

static void SetEntries(const HOST_ENTRY *Entries, UINT Count)
{
    HostEntryCount = Count;
    for (UINT i = 0; i < Count; i++)
        HostEntries[i] = Entries[i];
}

static BOOL IsButton(const HOST_BUTTON &Button, int Id, PCWSTR Text, int Image, BYTE State, BYTE Style)
{
    return Button.Info.idCommand == Id && !wcscmp(Button.Text, Text) && Button.Info.iBitmap == Image && Button.Info.fsState == State &&
           Button.Info.fsStyle == Style;
}

/* A menu gives a button for each entry, a line for a separator and nothing for a picture */
static void TestMenu(DWORD Flags)
{
    const BYTE More = Flags & SMINIT_VERTICAL ? TBSTATE_WRAP : 0;
    const BYTE Plain = BTNS_CHECKGROUP | (Flags & SMINIT_VERTICAL ? 0 : BTNS_AUTOSIZE);
    const BYTE Parent = Plain | (Flags & SMINIT_VERTICAL ? BTNS_DROPDOWN : 0);
    HOST_MENU *Entries = HostNewMenu();
    HOST_BAND Menu(Flags);
    HOST_WINDOW *Bar;
    UINT Id;

    HostAddItem(Entries, 11, L"First");
    HostAddItem(Entries, 12, L"More", HostAddItem(HostNewMenu(), 21, L"Child"));
    HostAddItem(Entries, 0, L"", NULL, MFT_SEPARATOR);
    HostAddItem(Entries, 13, L"Picture", NULL, MFT_BITMAP);
    HostAddItem(Entries, 14, L"Last");
    HostCurrent = &Menu;
    HOST_CHECK(Menu.Band->SetMenu((HMENU)Entries, NULL, SMSET_BOTTOM) == S_OK);
    Menu.Open();
    Bar = Menu.Buttons();
    HOST_CHECK(Bar->Count == 4 && HostAliveWindows(HostButtons) == 1 && !HostAliveWindows(HostPager));
    HOST_CHECK(IsButton(Bar->Buttons[0], 11, L"First", 111, TBSTATE_ENABLED | More, Plain));
    HOST_CHECK(IsButton(Bar->Buttons[1], 12, L"More", 112, TBSTATE_ENABLED | More, Parent));
    HOST_CHECK(IsButton(Bar->Buttons[2], 0, L"", 0, TBSTATE_ENABLED | More, BTNS_SEP));
    HOST_CHECK(IsButton(Bar->Buttons[3], 14, L"Last", 114, TBSTATE_ENABLED, Plain));
    HOST_CHECK(!Bar->Buttons[2].Info.dwData);
    HOST_CHECK(HostCallsOf(SMC_GETINFO, &Id) == 3 && Id == 14);
    HOST_CHECK(!HostBlocks);
    Menu.Finish();
}
static void TestVerticalMenu() { TestMenu(SMINIT_VERTICAL); }
static void TestMenuBar() { TestMenu(SMINIT_TOPLEVEL); }

/* Another menu takes the place of the first */
static void TestNewMenu()
{
    HMENU Handle = NULL;
    HWND Owner = NULL;
    DWORD Flags = 0;
    HOST_BAND Menu;

    HostCurrent = &Menu;
    HOST_CHECK(Menu.Band->GetMenu(&Handle, &Owner, &Flags) == E_FAIL);
    HOST_CHECK(Menu.Band->SetMenu((HMENU)HostAddItem(HostAddItem(HostNewMenu(), 11, L"a"), 12, L"b"), (HWND)0x50, 1) == S_OK);
    Menu.Open();
    HOST_CHECK(Menu.Buttons()->Count == 2);
    HMENU Next = (HMENU)HostAddItem(HostNewMenu(), 13, L"c");
    HOST_CHECK(Menu.Band->SetMenu(Next, (HWND)0x51, 2) == S_OK);
    HOST_CHECK(Menu.Buttons()->Count == 1 && !wcscmp(Menu.Buttons()->Buttons[0].Text, L"c"));
    HOST_CHECK(Menu.Band->GetMenu(&Handle, &Owner, &Flags) == S_OK && Handle == Next && Owner == (HWND)0x51 && Flags == 2);
    HOST_CHECK(Menu.Band->GetMenu(NULL, NULL, NULL) == S_OK);
    Menu.Finish();
}

/* An entry about which the menu says nothing is left out. An owner that fails ends the menu there */
static void TestLostEntries()
{
    HOST_BAND Menu;
    HOST_BAND Failed;

    HostCurrent = &Menu;
    HostLostItem = 1;
    Menu.Band->SetMenu((HMENU)HostAddItem(HostAddItem(HostAddItem(HostNewMenu(), 11, L"a"), 12, L"b"), 13, L"c"), NULL, 0);
    Menu.Open();
    HOST_CHECK(Menu.Buttons()->Count == 2 && !wcscmp(Menu.Buttons()->Buttons[1].Text, L"c"));
    Menu.Finish();

    HostCurrent = &Failed;
    HostLostItem = ~0U;
    HostInfoResult = E_FAIL;
    Failed.Band->SetMenu((HMENU)HostAddItem(HostNewMenu(), 11, L"a"), NULL, 0);
    Failed.Site.Attach(new HostSite);
    HOST_CHECK(Failed.Band->SetSite(Failed.Site) == S_OK);
    HOST_CHECK(Failed.Band->ShowDW(TRUE) == E_FAIL);
    HOST_CHECK(!Failed.Buttons()->Count);
    Failed.Finish();
}

/* The items of a folder come in the order of the folder, without those that the owner hides */
static void TestFolder()
{
    static const HOST_ENTRY Entries[] = { { L"pear", FALSE }, { L"apple", TRUE }, { L"hidden", FALSE }, { L"fig", FALSE } };
    HOST_BAND Menu;
    HOST_WINDOW *Bar;

    SetEntries(Entries, _countof(Entries));
    HostHidden = 1 << 3;
    HostCurrent = &Menu;
    HOST_CHECK(Menu.SetFolder(1) == S_OK);
    Menu.Open();
    Bar = Menu.Buttons();
    HOST_CHECK(Bar->Count == 3 && HostAliveWindows(HostPager) == 1);
    HOST_CHECK(IsButton(Bar->Buttons[0], 1, L"apple", 52, TBSTATE_ENABLED | TBSTATE_WRAP, BTNS_CHECKGROUP | BTNS_DROPDOWN));
    HOST_CHECK(IsButton(Bar->Buttons[1], 2, L"fig", 54, TBSTATE_ENABLED | TBSTATE_WRAP, BTNS_CHECKGROUP));
    HOST_CHECK(IsButton(Bar->Buttons[2], 3, L"pear", 51, TBSTATE_ENABLED, BTNS_CHECKGROUP));
    HOST_CHECK(HostNumberOf(Bar->Buttons[0].Info.dwData) == 2 && HostNumberOf(Bar->Buttons[2].Info.dwData) == 1);
    HOST_CHECK_MSG(HostAllocated == 3 && !HostLists && !HostEnumerators, "%d items, %u lists, %d enumerators", HostAllocated, HostLists,
                   HostEnumerators);
    /* Another folder, other items */
    HostHidden = 0;
    HOST_CHECK(Menu.SetFolder(2) == S_OK);
    HOST_CHECK(HostAliveWindows(HostButtons) == 1 && HostAliveWindows(HostPager) == 1);
    HOST_CHECK(Menu.Buttons() && Menu.Buttons()->Count == 4);
    Menu.Finish();
}

/* Items that cannot be compared keep their order */
static void TestUnsorted()
{
    static const HOST_ENTRY Entries[] = { { L"b", FALSE }, { L"a", FALSE } };
    HOST_BAND Menu;

    SetEntries(Entries, _countof(Entries));
    HostNoCompare = TRUE;
    HostCurrent = &Menu;
    Menu.SetFolder(1);
    Menu.Open();
    HOST_CHECK(Menu.Buttons()->Count == 2 && !wcscmp(Menu.Buttons()->Buttons[0].Text, L"b"));
    Menu.Finish();
}

/* A folder without items gives one line that says so, and that nobody can choose */
static void TestEmpty()
{
    static const HOST_ENTRY Entries[] = { { L"hidden", FALSE } };

    for (UINT Case = 0; Case < 3; Case++)
    {
        HOST_BAND Menu;

        HostEntryCount = 0;
        if (Case == 1)
        {
            SetEntries(Entries, 1);
            HostHidden = 1 << 1;
        }
        /* A folder may give no list at all */
        HostEnumResult = Case == 2 ? S_FALSE : S_OK;
        HostCurrent = &Menu;
        Menu.SetFolder(1);
        Menu.Open();
        HOST_CHECK(Menu.Buttons()->Count == 1 && IsButton(Menu.Buttons()->Buttons[0], 0, L"(Empty)", -1, 0, 0));
        HOST_CHECK(!Menu.Buttons()->Buttons[0].Info.dwData);
        Menu.Finish();
    }
}

/* The administrative tools are only left out in the programs folder, and only if the user wants that */
static void TestAdminTools()
{
    static const HOST_ENTRY Entries[] = { { L"a", FALSE }, { L"b", FALSE }, { L"Tools", TRUE } };
    static const struct { BOOL Shown; UINT Programs, Item, Count; } Cases[] =
    {
        { TRUE, 5, 5, 3 }, { FALSE, 5, 5, 2 }, { FALSE, 5, 4, 3 }, { FALSE, 5, 0, 3 },
    };

    SetEntries(Entries, _countof(Entries));
    for (UINT i = 0; i < _countof(Cases); i++)
    {
        HOST_BAND Menu;
        HOST_WINDOW *Bar;

        HostAdminTools = Cases[i].Shown;
        HostPrograms = Cases[i].Programs;
        HostCurrent = &Menu;
        Menu.SetFolder(1, NULL, SMSET_TOP, Cases[i].Item);
        Menu.Open();
        Bar = Menu.Buttons();
        HOST_CHECK_MSG(Bar->Count == Cases[i].Count, "case %u: %u", i, Bar->Count);
        /* The last button that is shown ends the menu */
        HOST_CHECK_MSG(Bar->Buttons[Bar->Count - 1].Info.fsState == TBSTATE_ENABLED, "case %u: %x", i, Bar->Buttons[Bar->Count - 1].Info.fsState);
        Menu.Finish();
    }
}

/* What a folder cannot tell */
static void TestFolderFailures()
{
    static const HOST_ENTRY Entries[] = { { L"a", FALSE }, { L"b", FALSE }, { L"c", FALSE } };

    SetEntries(Entries, _countof(Entries));
    for (UINT Case = 0; Case < 4; Case++)
    {
        HOST_BAND Menu;

        HostEnumResult = Case == 0 ? E_ACCESSDENIED : S_OK;
        HostNoName = Case == 1 ? 2 : 0;
        HostNoText = Case == 2;
        HostFullBar = Case == 3;
        HostCurrent = &Menu;
        Menu.SetFolder(1);
        Menu.Site.Attach(new HostSite);
        HOST_CHECK(Menu.Band->SetSite(Menu.Site) == S_OK);
        HOST_CHECK_MSG(FAILED(Menu.Band->ShowDW(TRUE)), "case %u", Case);
        HOST_CHECK_MSG(HostAllocated == (int)Menu.Buttons()->Count, "case %u: %d items", Case, HostAllocated);
        Menu.Finish();
    }
}

/* A folder and a menu in one band */
static void TestBoth()
{
    static const HOST_ENTRY Entries[] = { { L"a", FALSE } };
    CComPtr<IShellFolder> Folder;
    LPITEMIDLIST Item = (LPITEMIDLIST)1;
    DWORD Flags = 0;
    HOST_BAND Menu;

    SetEntries(Entries, 1);
    HostCurrent = &Menu;
    HOST_CHECK(Menu.Band->GetShellFolder(&Flags, NULL, IID_PPV_ARG(IShellFolder, &Folder)) == E_FAIL);
    HOST_CHECK(Menu.SetFolder(6, NULL, SMSET_BOTTOM) == S_OK);
    Menu.Band->SetMenu((HMENU)HostAddItem(HostNewMenu(), 11, L"m"), NULL, 0);
    Menu.Open();
    HOST_CHECK(HostAliveWindows(HostButtons) == 2);
    HOST_CHECK(Menu.Band->GetShellFolder(&Flags, &Item, IID_PPV_ARG(IShellFolder, &Folder)) == S_OK && Folder && !Item);
    HOST_CHECK(Flags == SMSET_BOTTOM && static_cast<HostFolder *>(Folder.p)->Number == 6);
    Folder.Release();
    /* Only the flags are asked for */
    Flags = 0;
    HOST_CHECK(Menu.Band->GetShellFolder(&Flags, NULL, IID_NULL, NULL) == S_OK && Flags == SMSET_BOTTOM);
    HOST_CHECK(Menu.Band->GetShellFolder(NULL, NULL, IID_IStream, (void **)&Folder) == E_NOINTERFACE);
    HOST_CHECK(Menu.Band->IsWindowOwner(Menu.Bar(0)) == S_OK && Menu.Band->IsWindowOwner(Menu.Bar(1)) == S_OK);
    HOST_CHECK(Menu.Band->IsWindowOwner(GetParent(Menu.Bar(0))) == (HostWindow(GetParent(Menu.Bar(0)))->Class == HostPager ? S_OK : S_FALSE));
    HOST_CHECK(Menu.Band->IsWindowOwner(Menu.Site->Window) == S_FALSE);
    Menu.Finish();
}

int main()
{
    HOST_RUN(TestVerticalMenu);
    HOST_RUN(TestMenuBar);
    HOST_RUN(TestNewMenu);
    HOST_RUN(TestLostEntries);
    HOST_RUN(TestFolder);
    HOST_RUN(TestUnsorted);
    HOST_RUN(TestEmpty);
    HOST_RUN(TestAdminTools);
    HOST_RUN(TestFolderFailures);
    HOST_RUN(TestBoth);
    return HOST_CHECK_DONE();
}
