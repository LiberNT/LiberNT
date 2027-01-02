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

static BOOL IsButton(const HOST_BUTTON &Button, UINT Id, PCWSTR Text, INT Image, BYTE State, BYTE Style)
{
    const CMenuEntry *Entry = reinterpret_cast<const CMenuEntry *>(Button.Info.dwData);

    return Button.Info.idCommand == (INT)Id && !wcscmp(Button.Text, Text) && Button.Info.iBitmap == Image && Button.Info.fsState == State &&
           Button.Info.fsStyle == Style && Entry && Entry->Number() == Id && !wcscmp(Entry->Text(), Text);
}

/* A menu gives a button for each entry, a line for a separator and nothing for a picture */
static void TestMenu(DWORD Flags)
{
    const BYTE More = Flags & SMINIT_VERTICAL ? TBSTATE_WRAP : 0;
    const BYTE Style = BTNS_DROPDOWN | (Flags & SMINIT_VERTICAL ? 0 : BTNS_AUTOSIZE);
    const INT Line = Flags & SMINIT_VERTICAL ? 8 : 12;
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
    HOST_CHECK(IsButton(Bar->Buttons[0], 11, L"First", 111, TBSTATE_ENABLED | More, Style));
    HOST_CHECK(IsButton(Bar->Buttons[1], 12, L"More", 112, TBSTATE_ENABLED | More, Style));
    HOST_CHECK(IsButton(Bar->Buttons[2], 0, L"", Line, More, Style | BTNS_SEP));
    HOST_CHECK(IsButton(Bar->Buttons[3], 14, L"Last", 114, TBSTATE_ENABLED | More, Style));
    HOST_CHECK(HostCallsOf(SMC_GETINFO, &Id) == 4 && Id == 14);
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
            /* There is room for all, and then only for a part of the menu. Above, it begins at the edge of the window */
            const LONG Need = Pass ? 5 : 20;

            Room.bottom = Pass ? 15 : 100;
            HOST_CHECK(Menu.Band->OnPosRectChangeDB(&Room) == S_OK);
            Bar = Menu.Buttons(!First)->Rect;
            Pager = HostWindow(GetParent(Menu.Bar(First)))->Rect;
            HOST_CHECK_MSG(Bar.bottom - Bar.top == Need && Pager.bottom - Pager.top == Room.bottom - Room.top - Need,
                           "case %u.%u: %d to %d and %d to %d", i, Pass, Bar.top, Bar.bottom, Pager.top, Pager.bottom);
            HOST_CHECK_MSG(Bar.top == (FolderOnTop ? Room.bottom - 20 : 0) && Pager.top == (FolderOnTop ? Room.top : Room.top + Need),
                           "case %u.%u: %d to %d and %d to %d", i, Pass, Bar.top, Bar.bottom, Pager.top, Pager.bottom);
        }
        Menu.Finish();
    }
}

/* What stays from one Initialize to the next */
static void TestInitialize()
{
    CComPtr<IShellMenuCallback> Owner;
    CComObject<CShellMenuBand> *Band;
    DWORD Flags = 1;
    UINT Id = 1, Ancestor = 1;
    HOST_BAND Menu(SMINIT_TOPLEVEL, ANCESTORDEFAULT);

    CComObject<CShellMenuBand>::CreateInstance(&Band);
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

/* The owner gets its data back with each call, hears when the menu goes, and its answer goes out. A failure does not stop the menu */
static void TestTellOwner()
{
    static const HRESULT Answers[] = { S_FALSE, S_OK, E_NOTIMPL };

    for (UINT i = 0; i < _countof(Answers); i++)
    {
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
        HOST_CHECK_MSG(hr == Answers[i], "case %u: %x", i, hr);
        HOST_CHECK(HostCallsOf(SMC_INITMENU) == 1 && !HostCallsOf(SMC_EXITMENU) && HostCallsOf(SMC_GETINFO) == 1);
        HOST_CHECK(Menu.Buttons(0)->Count == 1 && Menu.Buttons(1)->Count == 1);
        HOST_CHECK(Menu.Band->ShowDW(5) == S_OK && HostCallsOf(SMC_INITMENU) == 1);
        HOST_CHECK(Menu.Band->InvalidateItem(NULL, SMINV_REFRESH) == S_FALSE);
        HOST_CHECK(HostCallsOf(SMC_REFRESH) == 1 && HostCallsOf(SMC_GETINFO) == 2);
        HOST_CHECK(Menu.Buttons(0)->Count == 1 && Menu.Buttons(1)->Count == 1);
        hr = Menu.Band->ShowDW(FALSE);
        HOST_CHECK_MSG(hr == Answers[i], "case %u: %x", i, hr);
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

/* An entry about which the menu says nothing is left out. An owner that fails gives no picture */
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
    HOST_CHECK(Failed.Buttons()->Count == 1 && IsButton(Failed.Buttons()->Buttons[0], 11, L"a", -1, TBSTATE_ENABLED | TBSTATE_WRAP, BTNS_DROPDOWN));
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
    HOST_CHECK(IsButton(Bar->Buttons[0], 0, L"apple", 52, TBSTATE_ENABLED | TBSTATE_WRAP, BTNS_DROPDOWN | BTNS_NOPREFIX));
    HOST_CHECK(IsButton(Bar->Buttons[1], 1, L"fig", 54, TBSTATE_ENABLED | TBSTATE_WRAP, BTNS_DROPDOWN | BTNS_NOPREFIX));
    HOST_CHECK(IsButton(Bar->Buttons[2], 2, L"pear", 51, TBSTATE_ENABLED | TBSTATE_WRAP, BTNS_DROPDOWN | BTNS_NOPREFIX));
    HOST_CHECK(HostItemOf(Bar->Buttons[0]) == 2 && HostItemOf(Bar->Buttons[1]) == 4 && HostItemOf(Bar->Buttons[2]) == 1);
    /* Each entry has its item and its text */
    HOST_CHECK_MSG(HostAllocated == 6 && !HostEnumerators, "%d items and texts, %d enumerators", HostAllocated, HostEnumerators);
    /* Another folder, other items */
    HostHidden = 0;
    HOST_CHECK(Menu.SetFolder(2) == S_OK);
    HOST_CHECK(HostAliveWindows(HostButtons) == 1 && HostAliveWindows(HostPager) == 1);
    HOST_CHECK(Menu.Buttons() && Menu.Buttons()->Count == 4);
    Menu.Finish();
}

/* Items that cannot be compared, or that are the same, keep their order */
static void TestUnsorted()
{
    static const HOST_ENTRY Entries[] = { { L"b", FALSE }, { L"a", FALSE }, { L"b", FALSE }, { L"a", FALSE } };
    static const UINT Orders[][4] = { { 2, 4, 1, 3 }, { 1, 2, 3, 4 } };

    SetEntries(Entries, _countof(Entries));
    for (UINT Case = 0; Case < 2; Case++)
    {
        HOST_BAND Menu;

        HostNoCompare = Case;
        HostCurrent = &Menu;
        Menu.SetFolder(1);
        Menu.Open();
        HOST_CHECK(Menu.Buttons()->Count == _countof(Entries));
        for (UINT i = 0; i < _countof(Entries); i++)
            HOST_CHECK_MSG(HostItemOf(Menu.Buttons()->Buttons[i]) == Orders[Case][i], "case %u: %u", Case, i);
        Menu.Finish();
    }
}

/* A folder without items gives one entry that says so */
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
        HOST_CHECK(Menu.Buttons()->Count == 1 && IsButton(Menu.Buttons()->Buttons[0], 0, L"(Empty)", -1, TBSTATE_ENABLED | TBSTATE_WRAP,
                                                            BTNS_DROPDOWN | BTNS_NOPREFIX));
        Menu.Finish();
    }
}

/* One answer of the owner leaves an item out, and all others keep it */
static void TestLeftOut()
{
    static const HOST_ENTRY Entries[] = { { L"a", FALSE }, { L"b", FALSE }, { L"Tools", TRUE } };
    static const struct { HRESULT Answer; UINT Count; } Cases[] = { { S_FALSE, 3 }, { S_OK, 2 }, { 2, 3 }, { E_NOTIMPL, 3 }, { E_FAIL, 3 } };

    SetEntries(Entries, _countof(Entries));
    HostHidden = 1 << 2;
    for (UINT i = 0; i < _countof(Cases); i++)
    {
        HOST_BAND Menu;

        HostHiddenAnswer = Cases[i].Answer;
        HostCurrent = &Menu;
        Menu.SetFolder(1);
        Menu.Open();
        HOST_CHECK_MSG(Menu.Buttons()->Count == Cases[i].Count, "case %u: %u", i, Menu.Buttons()->Count);
        Menu.Finish();
    }
}

/* What a folder cannot tell. The menu opens with what there is */
static void TestFolderFailures()
{
    static const HOST_ENTRY Entries[] = { { L"a", FALSE }, { L"b", FALSE }, { L"c", FALSE } };
    static const UINT Counts[] = { 0, 1, 0, 0 };

    SetEntries(Entries, _countof(Entries));
    for (UINT Case = 0; Case < _countof(Counts); Case++)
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
        HOST_CHECK_MSG(Menu.Buttons()->Count == Counts[Case], "case %u: %u buttons", Case, Menu.Buttons()->Count);
        HOST_CHECK_MSG(HostAllocated == 2 * (int)Counts[Case], "case %u: %d items and texts", Case, HostAllocated);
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
    HOST_CHECK(Menu.Band->GetShellFolder(&Flags, NULL, IID_PPV_ARGS(&Folder)) == E_FAIL);
    HOST_CHECK(Menu.SetFolder(6, NULL, SMSET_BOTTOM) == S_OK);
    Menu.Band->SetMenu((HMENU)HostAddItem(HostNewMenu(), 11, L"m"), NULL, 0);
    Menu.Open();
    HOST_CHECK(HostAliveWindows(HostButtons) == 2);
    HOST_CHECK(Menu.Band->GetShellFolder(&Flags, &Item, IID_PPV_ARGS(&Folder)) == S_OK && Folder && !Item);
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

/* What a system menu says about an entry, and what the owner makes of it */
static void TestStates()
{
    static const struct { UINT State; DWORD Added; HRESULT Answer; BYTE Button; BOOL Checked; INT Image; } Cases[] =
    {
        { MFS_ENABLED, 0, S_OK, TBSTATE_ENABLED, FALSE, 111 },
        { MFS_ENABLED, 0, S_FALSE, TBSTATE_ENABLED, FALSE, -1 },
        { MFS_GRAYED, 0, S_FALSE, 0, FALSE, -1 },
        { MF_DISABLED, 0, S_FALSE, 0, FALSE, -1 },
        { MFS_CHECKED, 0, S_FALSE, TBSTATE_ENABLED, TRUE, -1 },
        { MFS_ENABLED, SMIF_DISABLED, E_NOTIMPL, 0, FALSE, -1 },
        { MFS_ENABLED, SMIF_CHECKED | SMIF_HIDDEN, S_FALSE, TBSTATE_ENABLED | TBSTATE_HIDDEN, TRUE, -1 },
    };

    for (UINT i = 0; i < _countof(Cases); i++)
    {
        HOST_MENU *Entries = HostAddItem(HostNewMenu(), 11, L"a");
        const CMenuEntry *Entry;
        HOST_BAND Menu;

        HostCallCount = HostWindowCount = 0;
        Entries->Items[0].State = Cases[i].State;
        HostItemFlags = Cases[i].Added;
        HostInfoResult = Cases[i].Answer;
        HostCurrent = &Menu;
        Menu.Band->SetMenu((HMENU)Entries, NULL, 0);
        Menu.Open();
        HOST_CHECK_MSG(IsButton(Menu.Buttons()->Buttons[0], 11, L"a", Cases[i].Image, Cases[i].Button | TBSTATE_WRAP, BTNS_DROPDOWN), "case %u", i);
        Entry = reinterpret_cast<const CMenuEntry *>(Menu.Buttons()->Buttons[0].Info.dwData);
        HOST_CHECK_MSG(Entry->IsChecked() == Cases[i].Checked && Entry->CanChoose() == ((Cases[i].Button & TBSTATE_ENABLED) != 0), "case %u", i);
        Menu.Finish();
    }
}

/* The owner changes items whatever it answers, but cannot keep the user from choosing one */
static void TestItemFlags()
{
    static const HOST_ENTRY Entries[] = { { L"a", TRUE } };
    static const struct { DWORD Added, Removed; INT Image; HRESULT Answer; BYTE State; INT Shown; BOOL HasMenu; } Cases[] =
    {
        { 0, 0, -1, S_FALSE, TBSTATE_ENABLED, 51, TRUE }, { SMIF_DISABLED, 0, -1, S_OK, TBSTATE_ENABLED, 51, TRUE },
        { SMIF_HIDDEN, 0, -1, S_FALSE, TBSTATE_ENABLED | TBSTATE_HIDDEN, 51, TRUE }, { 0, SMIF_ICON, -1, S_OK, TBSTATE_ENABLED, -1, TRUE },
        { 0, SMIF_ICON, 8, S_OK, TBSTATE_ENABLED, -1, TRUE }, { 0, 0, 8, S_OK, TBSTATE_ENABLED, 8, TRUE },
        { 0, SMIF_SUBMENU, -1, S_FALSE, TBSTATE_ENABLED, 51, FALSE },
    };

    SetEntries(Entries, 1);
    for (UINT i = 0; i < _countof(Cases); i++)
    {
        HOST_BAND Menu;

        HostCallCount = HostWindowCount = 0;
        HostItemAdded = Cases[i].Added;
        HostItemRemoved = Cases[i].Removed;
        HostItemImage = Cases[i].Image;
        HostInfoResult = Cases[i].Answer;
        HostCurrent = &Menu;
        Menu.SetFolder(1);
        Menu.Open();
        HOST_CHECK_MSG(IsButton(Menu.Buttons()->Buttons[0], 0, L"a", Cases[i].Shown, Cases[i].State | TBSTATE_WRAP, BTNS_DROPDOWN | BTNS_NOPREFIX), "case %u", i);
        HOST_CHECK_MSG(reinterpret_cast<const CMenuEntry *>(Menu.Buttons()->Buttons[0].Info.dwData)->HasMenu() == Cases[i].HasMenu, "case %u", i);
        Menu.Finish();
    }
}

/* Each message in its order. What is about the whole folder names it as an item of the one around it, if that one is known */
static void TestTalk()
{
    static const HOST_ENTRY Entries[] = { { L"b", FALSE }, { L"a", TRUE } };
    const UINT None = ~0U, Nobody = ~0U;

    SetEntries(Entries, _countof(Entries));
    for (UINT Case = 0; Case < 2; Case++)
    {
        const UINT Around = Case ? 12 : 1, Place = Case ? 12 : 1, Self = Case ? None : 2;
        const DWORD Mask = SMDM_SHELLFOLDER;
        const HOST_CALL Start[] = { { SMC_CREATE, 0, None, None, None, 0 }, { SMC_GETSFOBJECT, 0, Self, Around, Place, Mask } };
        const HOST_CALL Shown[] =
        {
            { SMC_INITMENU, 0, None, 12, 12, 0 }, { 0x38, 0, None, 12, 12, 0 }, { 0x35, 0, Self, Around, Place, Mask }, { 0x13, 0, Self, Around, Place, Mask },
            { 0x10000000, Nobody, 1, 12, 12, Mask }, { 0x10000000, Nobody, 2, 12, 12, Mask }, { SMC_NEWITEM, Nobody, 1, 12, 12, Mask },
            { SMC_NEWITEM, Nobody, 2, 12, 12, Mask }, { 0x14, 0, Self, Around, Place, Mask }, { 0x13, 0, Self, Around, Place, Mask },
            { SMC_GETSFINFO, 0, 2, 12, 12, Mask }, { SMC_GETSFINFO, 1, 1, 12, 12, Mask }, { 0x14, 0, Self, Around, Place, Mask },
            { SMC_GETSFOBJECT, 0, Self, Around, Place, Mask }, { 0x18, 0, Self, Around, Place, Mask },
        };
        const HOST_CALL Marked = { SMC_SFSELECTITEM, 1, 1, 12, 12, Mask };
        const HOST_CALL Chosen[] =
        {
            { SMC_EXITMENU, 0, None, 12, 12, 0 }, { SMC_PROMOTE, 1, 1, 12, 12, Mask }, { SMC_SFEXEC, 1, 1, 12, 12, Mask },
        };
        const HOST_CALL End = { 0x2B, 0, None, 12, 12, 0 };

        HostCallCount = 0;
        HostNoParent = Case;
        HostHasParent = TRUE;
        {
            HOST_BAND Menu(SMINIT_VERTICAL | SMINIT_TOPLEVEL);

            HostCurrent = &Menu;
            Menu.SetFolder(12, NULL, SMSET_TOP, 12);
            HOST_CHECK(HostCallCount == _countof(Start));
            for (UINT i = 0; i < _countof(Start); i++)
                HOST_CHECK_MSG(HostIsCall(i, Start[i]), "case %u: start %u", Case, i);
            HostCallCount = 0;
            Menu.Open();
            HOST_CHECK_MSG(HostCallCount == _countof(Shown), "case %u: %u calls", Case, HostCallCount);
            for (UINT i = 0; i < _countof(Shown); i++)
                HOST_CHECK_MSG(HostIsCall(i, Shown[i]), "case %u: call %u is %x", Case, i, HostCalls[i].Message);
            HostCallCount = 0;
            HostClosing = Menu.Band;
            HOST_CHECK(Menu.Band->TakeKey(VK_UP) && HostCallCount == 1 && HostIsCall(0, Marked));
            HostCallCount = 0;
            HOST_CHECK(Menu.Band->TakeKey(VK_RETURN) && HostCallCount == _countof(Chosen));
            for (UINT i = 0; i < _countof(Chosen); i++)
                HOST_CHECK_MSG(HostIsCall(i, Chosen[i]), "case %u: chosen %u is %x", Case, i, HostCalls[i].Message);
            HostCallCount = 0;
            HostClosing = NULL;
            Menu.Finish();
            HOST_CHECK(HostCallCount == 1 && HostIsCall(0, End));
        }
    }
}

/* Only the answer that the owner has no use for an item makes it run from here */
static void TestRunItem()
{
    static const HOST_ENTRY Entries[] = { { L"a", FALSE }, { L"b", FALSE } };
    static const struct { HRESULT Answer; UINT Ran; } Cases[] = { { S_OK, 0 }, { S_FALSE, 2 }, { E_FAIL, 0 } };

    SetEntries(Entries, _countof(Entries));
    for (UINT i = 0; i < _countof(Cases); i++)
    {
        HOST_BAND Menu;

        HostRan = HostRanIn = 0;
        HostRunResult = Cases[i].Answer;
        HostCurrent = &Menu;
        Menu.SetFolder(5);
        Menu.Open();
        HOST_CHECK(Menu.Band->TakeKey(VK_UP) && Menu.Band->TakeKey(VK_RETURN));
        HOST_CHECK_MSG(HostRan == Cases[i].Ran && HostRanIn == (Cases[i].Ran ? 5u : 0u), "case %u: %u in %u", i, HostRan, HostRanIn);
        Menu.Finish();
    }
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
    HOST_RUN(TestLeftOut);
    HOST_RUN(TestFolderFailures);
    HOST_RUN(TestBoth);
    HOST_RUN(TestStates);
    HOST_RUN(TestItemFlags);
    HOST_RUN(TestTalk);
    HOST_RUN(TestRunItem);
    return HOST_CHECK_DONE();
}
