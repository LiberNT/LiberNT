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
static void TestMenuBar() { TestMenu(MENU_BAR); }

/* Another menu takes the place of the first. The window and the flags of the first call stay */
static void TestNewMenu()
{
    HMENU Handle = NULL;
    HWND Owner = NULL;
    DWORD Flags = 0;
    HOST_BAND Menu;

    HostCurrent = &Menu;
    HOST_CHECK(Menu.Band->GetMenu(&Handle, &Owner, &Flags) == E_FAIL);
    HOST_CHECK(Menu.Band->SetMenu((HMENU)HostAddItem(HostAddItem(HostNewMenu(), 11, L"a"), 12, L"b"), (HWND)0x50, SMSET_BOTTOM) == S_OK);
    Menu.Open();
    HOST_CHECK(Menu.Buttons()->Count == 2);
    HMENU Next = (HMENU)HostAddItem(HostNewMenu(), 13, L"c");
    HOST_CHECK(Menu.Band->SetMenu(Next, (HWND)0x51, SMSET_TOP) == S_OK);
    HOST_CHECK_MSG(HostMenus == 1, "%u menus", HostMenus);
    HOST_CHECK(Menu.Buttons()->Count == 1 && !wcscmp(Menu.Buttons()->Buttons[0].Text, L"c"));
    HOST_CHECK(Menu.Band->GetMenu(&Handle, &Owner, &Flags) == S_OK && Handle == Next && Owner == (HWND)0x50);
    HOST_CHECK_MSG(Flags == SMSET_BOTTOM, "flags %x", Flags);
    HOST_CHECK(Menu.Band->GetMenu(NULL, NULL, NULL) == S_OK);
    Menu.Finish();
}

/* The band destroys the entries that it shows, unless the first call says that they are not its own */
static void TestOwnEntries()
{
    static const struct { DWORD First, Second; UINT AfterSecond, AfterEnd; } Cases[] =
    {
        { SMSET_TOP, SMSET_TOP, 1, 0 },
        { SMSET_TOP | SMSET_DONTOWN, SMSET_TOP | SMSET_DONTOWN, 2, 2 },
        { SMSET_TOP | SMSET_DONTOWN, SMSET_TOP, 2, 2 },
        { SMSET_TOP, SMSET_TOP | SMSET_DONTOWN, 1, 0 },
    };

    for (UINT i = 0; i < _countof(Cases); i++)
    {
        HMENU First = (HMENU)HostAddItem(HostNewMenu(), 11, L"a"), Second = (HMENU)HostAddItem(HostNewMenu(), 12, L"b");
        HOST_BAND Menu;

        HostCurrent = &Menu;
        HOST_CHECK(Menu.Band->SetMenu(NULL, NULL, 0) == E_FAIL);
        HOST_CHECK(Menu.Band->SetMenu(First, NULL, Cases[i].First) == S_OK);
        HOST_CHECK(Menu.Band->SetMenu(First, NULL, Cases[i].First) == S_OK && HostMenus == 2);
        Menu.Open();
        HOST_CHECK(Menu.Band->SetMenu(Second, NULL, Cases[i].Second) == S_OK);
        HOST_CHECK_MSG(HostMenus == Cases[i].AfterSecond, "case %u: %u menus after the second", i, HostMenus);
        Menu.Band->CloseDW(0);
        HOST_CHECK_MSG(HostMenus == Cases[i].AfterSecond, "case %u: %u menus after the close", i, HostMenus);
        Menu.Band->Release();
        Menu.Band = NULL;
        Menu.Owner.Release();
        Menu.Site.Release();
        HOST_CHECK_MSG(HostMenus == Cases[i].AfterEnd, "case %u: %u menus at the end", i, HostMenus);
        if (HostMenus == 2)
        {
            DestroyMenu(First);
            DestroyMenu(Second);
        }
        HostMenus = 0;
    }
}

/* Who comes last gets the place that it asks for, and the other one what is left */
static void TestPlaces()
{
    static const struct { BOOL FolderFirst; DWORD First, Second; BOOL FirstOnTop; } Cases[] =
    {
        { TRUE, SMSET_TOP, SMSET_BOTTOM, TRUE }, { TRUE, SMSET_TOP, SMSET_TOP, FALSE }, { TRUE, SMSET_BOTTOM, SMSET_TOP, FALSE },
        { TRUE, SMSET_BOTTOM, SMSET_BOTTOM, TRUE }, { TRUE, 0, 0, FALSE }, { FALSE, SMSET_TOP, SMSET_BOTTOM, TRUE },
        { FALSE, SMSET_TOP, SMSET_TOP, FALSE }, { FALSE, SMSET_BOTTOM, SMSET_TOP, FALSE }, { FALSE, SMSET_BOTTOM, SMSET_BOTTOM, TRUE },
    };
    static const HOST_ENTRY Entries[] = { { L"a", FALSE }, { L"b", FALSE }, { L"c", FALSE } };

    SetEntries(Entries, _countof(Entries));
    for (UINT i = 0; i < _countof(Cases); i++)
    {
        const BOOL FolderOnTop = Cases[i].FirstOnTop == Cases[i].FolderFirst;
        HMENU Handle = (HMENU)HostAddItem(HostNewMenu(), 11, L"m");
        RECT Room = { 0, 10, 100, 100 };
        DWORD MenuFlags = 0, FolderFlags = 0;
        HWND Window = NULL;
        BOOL First;
        HOST_BAND Menu;
        RECT Bar, Pager;

        HostCallCount = HostWindowCount = 0;
        HostCurrent = &Menu;
        if (Cases[i].FolderFirst)
            Menu.SetFolder(1, NULL, Cases[i].First);
        Menu.Band->SetMenu(Handle, NULL, Cases[i].FolderFirst ? Cases[i].Second : Cases[i].First);
        if (!Cases[i].FolderFirst)
            Menu.SetFolder(1, NULL, Cases[i].Second);
        Menu.Band->GetMenu(NULL, NULL, &MenuFlags);
        Menu.Band->GetShellFolder(&FolderFlags, NULL, IID_NULL, NULL);
        HOST_CHECK_MSG(MenuFlags == (FolderOnTop ? SMSET_BOTTOM : SMSET_TOP), "case %u: flags %x of the menu", i, MenuFlags);
        HOST_CHECK_MSG(FolderFlags == (FolderOnTop ? SMSET_TOP : SMSET_BOTTOM), "case %u: flags %x of the folder", i, FolderFlags);
        /* A later folder does not move */
        Menu.SetFolder(2, NULL, FolderOnTop ? SMSET_BOTTOM : SMSET_TOP);
        Menu.Open();
        First = HostWindow(GetParent(Menu.Bar(0)))->Class != HostPager;
        HOST_CHECK(Menu.Band->GetWindow(&Window) == S_OK && Window == Menu.Bar(!First));
        for (UINT Pass = 0; Pass < 2; Pass++)
        {
            /* There is room for all, and then only for a part of the menu */
            const LONG Need = Pass ? 5 : 20;

            Room.bottom = Pass ? 15 : 100;
            HOST_CHECK(Menu.Band->OnPosRectChangeDB(&Room) == S_OK);
            Bar = Menu.Buttons(!First)->Rect;
            Pager = HostWindow(GetParent(Menu.Bar(First)))->Rect;
            HOST_CHECK_MSG(Bar.bottom - Bar.top == Need && Pager.bottom - Pager.top == Room.bottom - Room.top - Need,
                           "case %u.%u: %d to %d and %d to %d", i, Pass, Bar.top, Bar.bottom, Pager.top, Pager.bottom);
            HOST_CHECK_MSG(FolderOnTop ? Pager.top == Room.top && Bar.bottom == Room.bottom : Bar.top == Room.top && Pager.bottom == Room.bottom,
                           "case %u.%u: %d to %d and %d to %d", i, Pass, Bar.top, Bar.bottom, Pager.top, Pager.bottom);
        }
        Menu.Finish();
    }
}

/* What stays from one Initialize to the next */
static void TestInitialize()
{
    CComPtr<IShellMenuCallback> Owner;
    CComObject<CMenuBand> *Band;
    DWORD Flags = 1;
    UINT Id = 1, Ancestor = 1;
    HOST_BAND Menu(SMINIT_TOPLEVEL, ANCESTORDEFAULT);

    CComObject<CMenuBand>::CreateInstance(&Band);
    Band->AddRef();
    HOST_CHECK(Band->GetMenuInfo(NULL, NULL, NULL, NULL) == S_OK);
    HOST_CHECK(Band->GetMenuInfo(&Owner, &Id, &Ancestor, &Flags) == S_OK && !Owner && !Id && Ancestor == ANCESTORDEFAULT && !Flags);
    Band->Release();

    HOST_CHECK(Menu.Band->GetMenuInfo(NULL, &Id, &Ancestor, &Flags) == S_OK && Id == 7 && Ancestor == ANCESTORDEFAULT);
    HOST_CHECK_MSG(Flags == (SMINIT_TOPLEVEL | SMINIT_VERTICAL), "flags %x", Flags);
    HOST_CHECK(Menu.Band->Initialize(NULL, 9, 10, SMINIT_HORIZONTAL) == S_OK);
    HOST_CHECK(Menu.Band->Initialize(Menu.Owner, 11, ANCESTORDEFAULT, SMINIT_HORIZONTAL) == S_OK && HostCallsOf(SMC_CREATE) == 1);
    Menu.Band->GetMenuInfo(&Owner, &Id, &Ancestor, &Flags);
    HOST_CHECK(Owner == Menu.Owner && Id == 11 && Ancestor == 10 && Flags == SMINIT_HORIZONTAL);
    Owner.Release();
    Menu.Finish();
}

/* The owner gets its data back with each call, hears when the menu goes, and cannot stop it with a failure */
static void TestTellOwner()
{
    static const HRESULT Answers[] = { S_FALSE, S_OK, E_NOTIMPL };

    for (UINT i = 0; i < _countof(Answers); i++)
    {
        const HRESULT Expected = FAILED(Answers[i]) ? S_FALSE : Answers[i];
        HRESULT hr;
        HOST_BAND Menu;

        HostCallCount = HostStrangers = 0;
        HostMenuResult = Answers[i];
        HostCurrent = &Menu;
        Menu.SetFolder(1);
        Menu.Band->SetMenu((HMENU)HostAddItem(HostNewMenu(), 11, L"m"), NULL, SMSET_BOTTOM);
        Menu.Site.Attach(new HostSite);
        Menu.Band->SetSite(Menu.Site);
        HOST_CHECK(!HostCallsOf(SMC_INITMENU));
        hr = Menu.Band->ShowDW(TRUE);
        HOST_CHECK_MSG(hr == Expected, "case %u: %x", i, hr);
        HOST_CHECK(HostCallsOf(SMC_INITMENU) == 1 && !HostCallsOf(SMC_EXITMENU) && HostCallsOf(SMC_GETINFO) == 1);
        HOST_CHECK(Menu.Buttons(0)->Count == 1 && Menu.Buttons(1)->Count == 1);
        HOST_CHECK(Menu.Band->ShowDW(5) == S_OK && HostCallsOf(SMC_INITMENU) == 1);
        HOST_CHECK(Menu.Band->InvalidateItem(NULL, SMINV_REFRESH) == S_FALSE);
        HOST_CHECK(HostCallsOf(SMC_REFRESH) == 1 && HostCallsOf(SMC_GETINFO) == 2);
        HOST_CHECK(Menu.Buttons(0)->Count == 1 && Menu.Buttons(1)->Count == 1);
        hr = Menu.Band->ShowDW(FALSE);
        HOST_CHECK_MSG(hr == Expected, "case %u: %x", i, hr);
        HOST_CHECK(HostCallsOf(SMC_EXITMENU) == 1 && !Menu.Buttons(0)->Visible && !Menu.Buttons(1)->Visible);
        Menu.Finish();
        HOST_CHECK(HostCallsOf(SMC_EXITMENU) == 1);
        HOST_CHECK_MSG(!HostStrangers, "%u calls without the data of the owner", HostStrangers);
    }
}

/* What a menu without entries and folder says to each question */
static void TestAnswers()
{
    static const GUID Nobody = { 0x3d4e2c11, 0x9b1f, 0x4c55, { 0x8a, 0x10, 0x55, 0x22, 0x11, 0x88, 0x99, 0x77 } };
    DESKBANDINFO Info = { DBIM_TITLE | DBIM_MODEFLAGS };
    RECT Room = { 0, 0, 10, 10 };
    CComPtr<IUnknown> Object;
    VARIANT Answer, *None = NULL;
    HWND Window = (HWND)1;
    HOST_BAND Menu;
    HOST_BAND Bar(MENU_BAR);

    memset(&Answer, 0, sizeof(Answer));
    HOST_CHECK(Menu.Band->GetWindow(&Window) == E_FAIL && !Window);
    HOST_CHECK(Menu.Band->GetBandInfo(0, 0, &Info) == S_OK && Info.dwMask == DBIM_MODEFLAGS);
    HOST_CHECK(Menu.Band->OnPosRectChangeDB(&Room) == S_OK);
    HOST_CHECK(Menu.Band->IsDirty() == S_FALSE && Menu.Band->Load(NULL) == E_NOTIMPL && Menu.Band->Save(NULL, FALSE) == E_NOTIMPL);
    HOST_CHECK(Menu.Band->SetClient(NULL) == E_NOTIMPL && Menu.Band->Popup(NULL, NULL, 0) == E_NOTIMPL);
    HOST_CHECK(Menu.Band->Exec(NULL, 5, 0, None, None) == OLECMDERR_E_UNKNOWNGROUP);
    HOST_CHECK(Menu.Band->Exec(&Nobody, 5, 0, None, None) == OLECMDERR_E_UNKNOWNGROUP);
    HOST_CHECK(Menu.Band->Exec(&CLSID_MenuBand, 5, 0, None, None) == S_OK && Menu.Band->Exec(&CLSID_MenuBand, 5, -2, None, None) == S_OK);
    HOST_CHECK(Menu.Band->Exec(&CLSID_MenuBand, 19, 0, None, None) == S_FALSE);
    HOST_CHECK(Menu.Band->Exec(&CLSID_MenuBand, 11, 0, None, None) == S_OK);
    HOST_CHECK(Menu.Band->Exec(&CLSID_MenuBand, 11, 0, None, &Answer) == S_OK && V_VT(&Answer) == VT_BOOL && V_BOOL(&Answer) == VARIANT_TRUE);
    HOST_CHECK(Bar.Band->Exec(&CLSID_MenuBand, 11, 0, None, &Answer) == S_OK && V_BOOL(&Answer) == VARIANT_FALSE);
    HOST_CHECK(Menu.Band->QueryService(SID_SMenuBandBottomSelected, IID_IUnknown, (void **)&Object) == E_FAIL && !Object);
    HOST_CHECK(Menu.Band->QueryService(Nobody, IID_IUnknown, (void **)&Object) == E_NOTIMPL && !Object);
    HOST_CHECK(Menu.Band->QueryService(SID_SMenuBandParent, IID_IUnknown, (void **)&Object) == S_OK && Object);
    Object.Release();
    HOST_CHECK(Menu.Band->OnSelect(MPOS_FULLCANCEL) == S_OK && Menu.Band->InvalidateItem(NULL, 0) == S_FALSE);
    HOST_CHECK(HostCallsOf(SMC_REFRESH) == 1);
    HOST_CHECK(Menu.Band->GetSite(IID_IUnknown, (void **)&Object) == E_FAIL && !Object);
    /* A site without a window is a site all the same */
    Menu.Site.Attach(new HostSite);
    Menu.Site->Lost = TRUE;
    HOST_CHECK(Menu.Band->SetSite(Menu.Site) == S_OK && Menu.Band->GetSite(IID_IUnknown, (void **)&Object) == S_OK);
    Object.Release();
    HOST_CHECK(Menu.Band->ShowDW(TRUE) == S_FALSE);
    Menu.Finish();
    Bar.Finish();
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
    HOST_CHECK(Failed.Band->ShowDW(TRUE) == S_FALSE);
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

/* What a folder cannot tell. The menu opens with what there is */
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
        HOST_CHECK_MSG(Menu.Band->ShowDW(TRUE) == S_FALSE, "case %u", Case);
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
    HOST_RUN(TestOwnEntries);
    HOST_RUN(TestPlaces);
    HOST_RUN(TestInitialize);
    HOST_RUN(TestTellOwner);
    HOST_RUN(TestAnswers);
    HOST_RUN(TestLostEntries);
    HOST_RUN(TestFolder);
    HOST_RUN(TestUnsorted);
    HOST_RUN(TestEmpty);
    HOST_RUN(TestAdminTools);
    HOST_RUN(TestFolderFailures);
    HOST_RUN(TestBoth);
    return HOST_CHECK_DONE();
}
