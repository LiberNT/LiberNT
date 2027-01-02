/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test what the default context menu shows and runs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "defaultmenuworld.h"

static void HostOk(BOOL Good, int Line, const char *Format, ...)
{
    WCHAR Text[4000];
    va_list Arguments;

    va_start(Arguments, Format);
    if (!Good)
        _vsnwprintf(Text, _countof(Text), CStringW(Format), Arguments);
    va_end(Arguments);
    HOST_CHECK_MSG(Good, "line %d: %s", Line, Good ? "" : (PCSTR)CStringA(Text));
}

/* The test that runs on the target runs here as well */
#define _SHELLTEST_H_
#define ok(Good, ...) HostOk(Good, __LINE__, __VA_ARGS__)
#define ok_long(Value, Expected) HOST_CHECK((Value) == (Expected))
#define ok_hex(Value, Expected) HOST_CHECK((Value) == (Expected))
#define START_TEST(Name) static void Test##Name(void)
#include "modules/rostests/apitests/shell32/DefaultContextMenu.cpp"

/* The items of a folder with paths, whose data object keeps the numbers that it gets */
class HOST_DATA : public CTestData
{
public:
    DWORD Effect = 0;

    STDMETHODIMP GetData(FORMATETC *Format, STGMEDIUM *Medium) override
    {
        if (!Effect || HostFormats[Format->cfFormat - 0xC000] != CFSTR_PREFERREDDROPEFFECTW)
            return DV_E_FORMATETC;
        Medium->tymed = TYMED_HGLOBAL;
        Medium->hGlobal = GlobalAlloc(0, sizeof(Effect));
        *(DWORD *)Medium->hGlobal = Effect;
        return S_OK;
    }
    STDMETHODIMP QueryGetData(FORMATETC *Format) override { return HostFormats[Format->cfFormat - 0xC000] == CFSTR_SHELLIDLISTW ? S_OK : S_FALSE; }
    STDMETHODIMP SetData(FORMATETC *Format, STGMEDIUM *Medium, BOOL Release) override
    {
        if (HostFormats[Format->cfFormat - 0xC000] == CFSTR_PREFERREDDROPEFFECTW)
            Effect = *(DWORD *)Medium->hGlobal;
        else
            HostNote(L"point:%u", (UINT)*(DWORD *)Medium->hGlobal);
        if (Release)
            ReleaseStgMedium(Medium);
        return S_OK;
    }
};

class HOST_FOLDER : public CTestFolder
{
public:
    STDMETHODIMP CreateViewObject(HWND, REFIID, void **Object) override { *Object = static_cast<IDropTarget *>(new HOST_DROP(L"folder")); return S_OK; }
    STDMETHODIMP GetAttributesOf(UINT, PCUITEMID_CHILD_ARRAY, SFGAOF *) override { return S_OK; }
    STDMETHODIMP GetUIObjectOf(HWND, UINT, PCUITEMID_CHILD_ARRAY, REFIID Id, UINT *, void **Object) override
    {
        *Object = Id == IID_IDropTarget ? (void *)static_cast<IDropTarget *>(new HOST_DROP(L"item")) : static_cast<IDataObject *>(new HOST_DATA());
        return S_OK;
    }
};

/* The window of the menu: a view, its browser and the tree beside it */
class HOST_VIEW : public HOST_OBJECT<IShellView, &IID_IShellView>
{
public:
    UINT Flags = 0;

    STDMETHODIMP GetWindow(HWND *) override { return E_NOTIMPL; }
    STDMETHODIMP ContextSensitiveHelp(BOOL) override { return E_NOTIMPL; }
    STDMETHODIMP TranslateAccelerator(MSG *) override { return E_NOTIMPL; }
    STDMETHODIMP EnableModeless(BOOL) override { return E_NOTIMPL; }
    STDMETHODIMP UIActivate(UINT) override { return E_NOTIMPL; }
    STDMETHODIMP Refresh() override { return E_NOTIMPL; }
    STDMETHODIMP CreateViewWindow(IShellView *, LPCFOLDERSETTINGS, IShellBrowser *, RECT *, HWND *) override { return E_NOTIMPL; }
    STDMETHODIMP DestroyViewWindow() override { return E_NOTIMPL; }
    STDMETHODIMP GetCurrentInfo(LPFOLDERSETTINGS Settings) override { Settings->ViewMode = 0; Settings->fFlags = Flags; return S_OK; }
    STDMETHODIMP AddPropertySheetPages(DWORD, LPFNSVADDPROPSHEETPAGE, LPARAM) override { return E_NOTIMPL; }
    STDMETHODIMP SaveViewState() override { return E_NOTIMPL; }
    STDMETHODIMP SelectItem(PCUITEMID_CHILD Item, SVSIF Select) override { HostNote(L"select:%s/%x", (PCWSTR)HostPath(Item), (UINT)Select); return S_OK; }
    STDMETHODIMP GetItemObject(UINT, REFIID, void **) override { return E_NOTIMPL; }
};

class HOST_SITE : public HOST_OBJECT<IShellBrowser, &IID_IShellBrowser>, public IServiceProvider
{
public:
    HOST_VIEW *View = new HOST_VIEW();
    BOOL HasTree = FALSE, HasView = TRUE;

    ~HOST_SITE() { View->Release(); }
    STDMETHODIMP_(ULONG) AddRef() override { return HOST_OBJECT::AddRef(); }
    STDMETHODIMP_(ULONG) Release() override { return HOST_OBJECT::Release(); }
    STDMETHODIMP QueryInterface(REFIID Id, void **Object) override
    {
        if (Id != IID_IServiceProvider)
            return HOST_OBJECT::QueryInterface(Id, Object);
        *Object = static_cast<IServiceProvider *>(this);
        AddRef();
        return S_OK;
    }
    STDMETHODIMP QueryService(REFGUID Service, REFIID Id, void **Object) override
    {
        *Object = NULL;
        if (IsEqualGUID(Service, SID_SFolderView))
            return HasView ? View->QueryInterface(Id, Object) : E_FAIL;
        return IsEqualGUID(Service, SID_IShellBrowser) ? QueryInterface(Id, Object) : E_FAIL;
    }
    STDMETHODIMP GetWindow(HWND *) override { return E_NOTIMPL; }
    STDMETHODIMP ContextSensitiveHelp(BOOL) override { return E_NOTIMPL; }
    STDMETHODIMP InsertMenusSB(HMENU, LPOLEMENUGROUPWIDTHS) override { return E_NOTIMPL; }
    STDMETHODIMP SetMenuSB(HMENU, HOLEMENU, HWND) override { return E_NOTIMPL; }
    STDMETHODIMP RemoveMenusSB(HMENU) override { return E_NOTIMPL; }
    STDMETHODIMP SetStatusTextSB(LPCOLESTR) override { return E_NOTIMPL; }
    STDMETHODIMP EnableModelessSB(BOOL) override { return E_NOTIMPL; }
    STDMETHODIMP TranslateAcceleratorSB(MSG *, WORD) override { return E_NOTIMPL; }
    STDMETHODIMP BrowseObject(PCUIDLIST_RELATIVE List, UINT Flags) override { HostNote(L"browse:%s/%x", (PCWSTR)HostPath(List), Flags); return S_OK; }
    STDMETHODIMP GetViewStateStream(DWORD, IStream **) override { return E_NOTIMPL; }
    STDMETHODIMP GetControlWindow(UINT Id, HWND *Window) override { *Window = Id == FCW_TREE && HasTree ? (HWND)1 : NULL; return S_OK; }
    STDMETHODIMP SendControlMsg(UINT, UINT, WPARAM, LPARAM, LRESULT *) override { return E_NOTIMPL; }
    STDMETHODIMP QueryActiveShellView(IShellView **Object) override { return View->QueryInterface(IID_IShellView, (void **)Object); }
    STDMETHODIMP OnViewWindowActive(IShellView *) override { return E_NOTIMPL; }
    STDMETHODIMP SetToolbarItems(LPTBBUTTONSB, UINT, UINT) override { return E_NOTIMPL; }
};

#define OWNER ((HWND)0x200)

/* The menu of the items of a folder that has the first two class keys, and what it shows */
struct HOST_TEST
{
    CComPtr<IContextMenu> Menu;
    HMENU Shown = CreatePopupMenu();
    HOST_SITE *Site = NULL;

    HOST_TEST(PCWSTR Parent, UINT Count, PCWSTR First, PCWSTR Second = NULL, UINT Flags = 0, HOST_SITE *Window = NULL, const ITEMIDLIST *Item = NULL)
    {
        LPITEMIDLIST Folder = HostList(Parent), Items[] = { Item ? ILClone(Item) : HostList(First), Second ? HostList(Second) : NULL };
        CTestFolder *Object = new HOST_FOLDER();
        HKEY Keys[2] = {};
        UINT KeyCount = 0;

        for (UINT i = 0; i < _countof(Keys); i++)
        {
            if (!RegOpenKeyExW(HKEY_CLASSES_ROOT, i ? TEST_KEY L"2" : TEST_KEY L"1", 0, 0, &Keys[KeyCount]))
                KeyCount++;
        }
        const DEFCONTEXTMENU Definition = { OWNER, NULL, Folder, Object, Count, (PCUITEMID_CHILD_ARRAY)Items, NULL, KeyCount, Keys };
        HOST_CHECK(SHCreateDefaultContextMenu(&Definition, IID_IContextMenu, (void **)&Menu) == S_OK);
        Site = Window;
        if (Site)
            IUnknown_SetSite(Menu, static_cast<IShellBrowser *>(Site));
        HOST_CHECK(SUCCEEDED(Menu->QueryContextMenu(Shown, 0, 1, 0x6FFF, Flags)));
        for (UINT i = 0; i < KeyCount; i++)
            RegCloseKey(Keys[i]);
        Object->Release();
        ILFree(Folder);
        ILFree(Items[0]);
        ILFree(Items[1]);
        HostLog.Empty();
        HostWatch = TRUE;
    }
    ~HOST_TEST()
    {
        HostWatch = FALSE;
        Menu.Release();
        if (Site)
            Site->Release();
        DestroyMenu(Shown);
    }
    HRESULT Run(PCSTR Verb, UINT Mask = CMIC_MASK_FLAG_NO_UI, PCWSTR Directory = NULL)
    {
        CMINVOKECOMMANDINFOEX Info = { sizeof(Info) };

        Info.fMask = Mask;
        Info.hwnd = OWNER;
        Info.lpVerb = Verb;
        Info.lpDirectoryW = Directory;
        Info.ptInvoke.x = 9;
        return Menu->InvokeCommand((LPCMINVOKECOMMANDINFO)&Info);
    }
    void Check(PCSTR Verb, HRESULT Expected, PCWSTR Log, UINT Mask = CMIC_MASK_FLAG_NO_UI, PCWSTR Directory = NULL)
    {
        const HRESULT hr = Run(Verb, Mask, Directory);

        HOST_CHECK_MSG(hr == Expected, "%s returned %x", IS_INTRESOURCE(Verb) ? "a number" : Verb, (UINT)hr);
        HostCheckLog(Log, IS_INTRESOURCE(Verb) ? "a number" : Verb);
    }
    CStringW Texts()
    {
        CStringW Text;

        for (int i = 0; i < GetMenuItemCount(Shown); i++)
        {
            const HOST_ITEM *Item = HostMenu(Shown)->Items[i];

            Text += (Item->Type & MFT_SEPARATOR) ? CStringW(L"-") : Item->Text;
            Text += Item->State & MFS_DEFAULT ? L"* " : L" ";
        }
        return Text;
    }
};

static void CheckText(const CStringW &Found, PCWSTR Expected, int Line)
{
    HOST_CHECK_MSG(Found == Expected, "line %d: <%s> instead of <%s>", Line, (PCSTR)CStringA(Found), (PCSTR)CStringA(Expected));
}
#define CHECK_TEXT(Found, Expected) CheckText(Found, Expected, __LINE__)

/* No separator is at an end of the menu or beside another one, whatever the parts add */
static void TestSeparators(void)
{
    for (UINT i = 0; i < _countof(s_Cases); i++)
    {
        const MENU_CASE &Case = s_Cases[i];
        static const ITEMIDLIST Empty = {};
        LPITEMIDLIST Item = HostList(L"item");
        CTestFolder *Folder = new CTestFolder();
        CTestCallback *Callback = new CTestCallback();
        CComPtr<IContextMenu> Menu;
        HMENU Shown = CreatePopupMenu();
        PCUITEMID_CHILD Items[2] = { Item, Item };
        HKEY Keys[3];
        UINT KeyCount = 0;
        BOOL Last = TRUE;

        s_Style = Case.Style;
        MakeKeys(Case.Keys);
        for (WCHAR Key[] = TEST_KEY L"1"; Key[_countof(Key) - 2] <= L'3'; Key[_countof(Key) - 2]++)
        {
            if (!RegOpenKeyExW(HKEY_CLASSES_ROOT, Key, 0, 0, &Keys[KeyCount]))
                KeyCount++;
        }
        const DEFCONTEXTMENU Definition = { NULL, Callback, &Empty, Folder, Case.Style & NO_ITEMS ? 0u : 1u, Items, NULL, KeyCount, Keys };
        HOST_CHECK(SHCreateDefaultContextMenu(&Definition, IID_IContextMenu, (void **)&Menu) == S_OK);
        if (Case.Style & USED_MENU)
        {
            AppendMenuW(Shown, MF_STRING, 1, L"One");
            AppendMenuW(Shown, MF_STRING, 2, L"Two");
        }
        Menu->QueryContextMenu(Shown, Case.Style & USED_MENU ? 1 : 0, FIRST_ID, LAST_ID, Case.Flags);
        for (int j = 0; j < GetMenuItemCount(Shown); j++)
        {
            const BOOL Separator = HostIsSeparator(Shown, j);

            HOST_CHECK_MSG(!Separator || !Last, "case %u has a separator too many at %d", i, j);
            Last = Separator;
        }
        HOST_CHECK_MSG(!Last || !GetMenuItemCount(Shown), "case %u ends with a separator", i);
        HOST_CHECK(!(Case.Style & USED_MENU) || (HostMenu(Shown)->Items[0]->Id == 1 && HostMenu(Shown)->Items[HostMenu(Shown)->Count - 1]->Id == 2));
        Menu.Release();
        DestroyMenu(Shown);
        for (UINT j = 0; j < KeyCount; j++)
            RegCloseKey(Keys[j]);
        Folder->Release();
        Callback->Release();
        ILFree(Item);
        DropKeys();
    }
    s_Style = 0;
}

static void TestCommands(void)
{
    static const struct { DWORD Effect; PCWSTR Paste, Drop; } Pastes[] =
    {
        { 0, L"paste:item/0", L"drop:item/1/0/-1" }, { DROPEFFECT_COPY, L"paste:item/8", L"drop:item/1/8/-1" },
        { DROPEFFECT_COPY | DROPEFFECT_LINK, L"paste:item/8", L"drop:item/1/8/-1" }, { DROPEFFECT_MOVE, L"paste:item/4", L"drop:item/1/4/-1" },
        { DROPEFFECT_LINK, L"paste:item/12", L"drop:item/1/12/-1" },
    };

    HostClipboard.Release();
    {
        HOST_TEST Test(L"C:\\parent", 1, L"file.txt");

        CHECK_TEXT(Test.Texts(), L"Cu&t &Copy - Create &shortcut &Delete - P&roperties ");
        Test.Check("copy", S_OK, L"");
        HOST_CHECK(HostClipboard && static_cast<HOST_DATA *>(HostClipboard.p)->Effect == (DROPEFFECT_COPY | DROPEFFECT_LINK));
        Test.Check("CUT", S_OK, L"");
        HOST_CHECK(HostClipboard && static_cast<HOST_DATA *>(HostClipboard.p)->Effect == DROPEFFECT_MOVE);
        Test.Check("delete", S_OK, L"drop:recycler/1/0/-1");
        Test.Check("delete", S_OK, L"drop:recycler/1/4/-1", CMIC_MASK_SHIFT_DOWN | CMIC_MASK_CONTROL_DOWN);
        Test.Check("link", S_OK, L"drop:folder/1/12/-1");
        Test.Check("properties", S_OK, L"dialog:1");
        Test.Check("properties", S_OK, L"point:9 dialog:1", CMIC_MASK_PTINVOKE);
        Test.Check("rename", E_FAIL, L"");
        Test.Check("NewFolder", S_OK, L"create:C:\\parent\\New folder notify:8/C:\\parent\\New folder");
        Test.Check(MAKEINTRESOURCEA(FCIDM_SHVIEW_DELETE), S_OK, L"drop:recycler/1/0/-1");
        Test.Check(MAKEINTRESOURCEA(FCIDM_SHVIEW_NEWFOLDER), S_OK, L"create:C:\\parent\\New folder notify:8/C:\\parent\\New folder");
        Test.Check(MAKEINTRESOURCEA(IDM_DELETE), S_OK, L"drop:recycler/1/0/-1");
        Test.Check("nothing", E_INVALIDARG, L"");
        Test.Check(MAKEINTRESOURCEA(IDM_UNDO), E_INVALIDARG, L"");
    }
    {
        HOST_TEST Test(L"C:\\full", 0, L"");

        CHECK_TEXT(Test.Texts(), L"");
        Test.Check("newfolder", HRESULT_FROM_WIN32(ERROR_DISK_FULL), L"create:C:\\full\\New folder");
        Test.Check("copy", E_FAIL, L"");
        Test.Check("delete", E_FAIL, L"");
        Test.Check("link", E_FAIL, L"");
        Test.Check("rename", E_FAIL, L"");
    }
    for (UINT i = 0; i < _countof(Pastes); i++)
    {
        HOST_SITE *Site = new HOST_SITE();
        HOST_DATA *Data = new HOST_DATA();

        Data->Effect = Pastes[i].Effect;
        HostClipboard = Data;
        Data->Release();
        HOST_TEST Test(L"C:\\parent", 1, L"folder", NULL, CMF_CANRENAME, Site);

        CHECK_TEXT(Test.Texts(), L"Cu&t &Copy Paste - Create &shortcut &Delete Rena&me - P&roperties ");
        Test.Check("paste", S_OK, Pastes[i].Paste);
        Test.Check("paste", S_OK, Pastes[i].Drop, CMIC_MASK_NOASYNC);
        Test.Check("rename", S_OK, L"select:folder/1f");
        Test.Check("newfolder", S_OK, L"create:C:\\parent\\New folder notify:8/C:\\parent\\New folder select:New folder/1f");
        Site->HasView = FALSE;
        Test.Check("rename", S_OK, L"select:folder/1f");
        Test.Check(MAKEINTRESOURCEA(FCIDM_SHVIEW_INSERTLINK), S_OK, L"drop:item/1/12/-1");
    }
    {
        HOST_TEST Test(L"C:\\parent", 0, L"");

        Test.Check(MAKEINTRESOURCEA(FCIDM_SHVIEW_INSERT), S_OK, L"drop:folder/1/12/-1");
        Test.Check(MAKEINTRESOURCEA(FCIDM_SHVIEW_INSERTLINK), S_OK, L"drop:folder/1/12/-1");
        HostClipboard.Release();
        Test.Check(MAKEINTRESOURCEA(FCIDM_SHVIEW_INSERT), CLIPBRD_E_BAD_DATA, L"");
    }
    {
        HOST_TEST Test(L"PC", 1, L"D:");

        Test.Check("link", S_OK, L"link:PC\\D: save name:C:\\Desktop\\Disk (D) - Shortcut.lnk name:C:\\Desktop\\Disk (D) - Shortcut (2).lnk "
                   L"name:C:\\Desktop\\Disk (D) - Shortcut (3).lnk notify:2/C:\\Desktop\\Disk (D) - Shortcut (3).lnk");
    }
    {
        HOST_TEST Test(L"PC", 1, L"X:");

        Test.Check("link", HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED),
                   L"ask link:PC\\X: save name:C:\\Desktop\\Disk (X) - Shortcut.lnk erase:C:\\Desktop\\lnk1.tmp", 0);
    }
}

/* What a verb of a class gets to run */
static void TestVerbs(void)
{
    MakeKeys(VERB(L"1", L"open") VERB(L"1", L"explore") VERB(L"1", L"opennewwindow") L"1:shell\\explore@BrowserFlags=#4113;1:shell\\explore@ExplorerFlags=#34;"
             L"1:shell\\bad;1:shell\\open@Icon=C:\\icon.dll,-3;1:shell\\glyph@Icon=C:\\icon.dll,-3;1:shell\\none@Icon=C:\\none.dll,-3;"
             L"1:shell\\drop\\DropTarget@CLSID={00000001-0000-0000-0000-000000000000};1:shell\\run@SuppressionPolicy=#1;");
    {
        HOST_TEST Test(L"C:\\parent", 2, L"one.txt", L"two.txt");

        CHECK_TEXT(Test.Texts(), L"&Open* &bad &drop E&xplore &glyph &none - Cu&t &Copy - Create &shortcut &Delete - P&roperties ");
        HOST_CHECK(HostMenu(Test.Shown)->Items[0]->Bitmap && !HostMenu(Test.Shown)->Items[4]->Bitmap && !HostMenu(Test.Shown)->Items[5]->Bitmap);
        Test.Check("open", S_OK, L"run:open/C:\\parent\\one.txt/C:\\parent//C:\\parent\\one.txt/407 run:open/C:\\parent\\two.txt/C:\\parent//C:\\parent\\two.txt/407");
        Test.Check("open", S_OK, L"run:open/C:\\parent\\one.txt/C:\\other//C:\\parent\\one.txt/4407 run:open/C:\\parent\\two.txt/C:\\other//C:\\parent\\two.txt/4407",
                   CMIC_MASK_FLAG_NO_UI | CMIC_MASK_UNICODE, L"C:\\other");
        Test.Check("bad", HRESULT_FROM_WIN32(ERROR_NO_ASSOCIATION),
                   L"run:bad/C:\\parent\\one.txt/C:\\parent//C:\\parent\\one.txt/407 run:bad/C:\\parent\\two.txt/C:\\parent//C:\\parent\\two.txt/407");
        Test.Check("drop", S_OK, L"drop:verb/1/12/9", CMIC_MASK_SHIFT_DOWN | CMIC_MASK_CONTROL_DOWN | CMIC_MASK_PTINVOKE);
        Test.Check("bad", HRESULT_FROM_WIN32(ERROR_NO_ASSOCIATION),
                   L"run:bad/C:\\parent\\one.txt/C:\\parent//C:\\parent\\one.txt/7 run:bad/C:\\parent\\two.txt/C:\\parent//C:\\parent\\two.txt/7", 0);
    }
    {
        HOST_TEST Test(L"C:\\parent", 0, L"");

        CHECK_TEXT(Test.Texts(), L"&Open &bad &drop E&xplore &glyph &none ");
        Test.Check("open", S_OK, L"run:open/C:\\parent/C:\\parent//C:\\parent/407");
    }
    {
        HOST_TEST Test(L"virtual", 1, L"item", NULL, CMF_OPTIMIZEFORINVOKE);

        CHECK_TEXT(Test.Texts(), L"open* bad drop explore glyph none opennewwindow - Cu&t &Copy - Create &shortcut &Delete - P&roperties ");
        Test.Check("open", S_OK, L"run:open////virtual\\item/407");
    }
    {
        HOST_SITE *Site = new HOST_SITE();
        HOST_TEST Test(L"C:\\parent", 2, L"one", L"two", 0, Site);

        CHECK_TEXT(Test.Texts(), L"&Open* &bad &drop E&xplore &glyph &none Open in n&ew window - Cu&t &Copy - Create &shortcut &Delete - P&roperties ");
        Test.Check("explore", S_OK, L"browse:C:\\parent\\one/11 run:explore/C:\\parent\\two/C:\\parent//C:\\parent\\two/407");
        Site->HasTree = TRUE;
        Test.Check("explore", S_OK, L"browse:C:\\parent\\one/22 run:explore/C:\\parent\\two/C:\\parent//C:\\parent\\two/407");
        Test.Check("open", S_OK, L"run:open/C:\\parent\\one/C:\\parent//C:\\parent\\one/407 run:open/C:\\parent\\two/C:\\parent//C:\\parent\\two/407");
    }
    {
        HOST_SITE *Site = new HOST_SITE();

        Site->View->Flags = FWF_DESKTOP;
        HOST_TEST Test(L"C:\\parent", 1, L"one", NULL, 0, Site);

        CHECK_TEXT(Test.Texts(), L"&Open* &bad &drop E&xplore &glyph &none - Cu&t &Copy - Create &shortcut &Delete - P&roperties ");
        Test.Check("explore", S_OK, L"browse:C:\\parent\\one/11");
    }
    for (UINT i = 0; i < 3; i++)
    {
        static const CLSID *const Icons[] = { &CLSID_MyComputer, &CLSID_UsersFilesFolder, &CLSID_ShellDesktop };
        static const PCWSTR Texts[] =
        {
            L"&Open* &bad &drop &glyph &none - Cu&t &Copy - Create &shortcut &Delete - P&roperties ",
            L"&Open* &bad &drop &glyph &none - Cu&t &Copy - Create &shortcut &Delete ",
            L"&Open* &bad &drop E&xplore &glyph &none - Cu&t &Copy - Create &shortcut &Delete - P&roperties ",
        };
        BYTE Item[60] = {};

        ((SHITEMID *)Item)->cb = 40;
        ((PIDLDATA *)((SHITEMID *)Item)->abID)->type = PT_GUID;
        ((PIDLDATA *)((SHITEMID *)Item)->abID)->u.guid.guid = *Icons[i];
        HOST_TEST Test(L"", 1, L"", NULL, 0, NULL, (LPITEMIDLIST)Item);

        CHECK_TEXT(Test.Texts(), Texts[i]);
    }
    DropKeys();
}

/* A handler hears of the window it is in, and that it has left it. A verb with a text that is too long is not shown */
static void TestSites(void)
{
    WCHAR Long[1100];

    MakeKeys(HANDLER(L"1", HANDLER_A) VERB(L"1", L"long") VERB(L"1", L"one"));
    for (UINT i = 0; i < _countof(Long); i++)
        Long[i] = i + 1 < _countof(Long) ? L'x' : 0;
    RegSetKeyValueW(HKEY_CLASSES_ROOT, TEST_KEY L"1\\shell\\long", L"MUIVerb", REG_SZ, Long, sizeof(Long));
    s_Style = HAS_SITE;
    *s_Log = 0;
    {
        HOST_TEST Test(L"C:\\parent", 1, L"file", NULL, 0, new HOST_SITE());

        HOST_CHECK(Test.Texts().Find(L"&one") >= 0 && Test.Texts().Find(L"long") < 0 && Test.Texts().Find(L"xx") < 0);
        HOST_CHECK(wcsstr(s_Log, L" siteA(1)") && !wcsstr(s_Log, L" siteA(0)"));
        *s_Log = 0;
    }
    HOST_CHECK_MSG(!wcscmp(s_Log, L" siteA(0)"), "<%s>", (PCSTR)CStringA(s_Log));
    s_Style = 0;
    DropKeys();
}

/* The object can be given to a class as a handler: it takes the folder, the items and the key then */
static void TestInitialize(void)
{
    MakeKeys(VERB(L"1", L"one") VERB(L"2", L"two"));
    {
        HOST_TEST Test(L"C:\\parent", 1, L"file");
        LPITEMIDLIST Other = HostList(L"D:\\other");
        CComPtr<IShellExtInit> Init;
        HKEY Key;

        CHECK_TEXT(Test.Texts(), L"&one* &two - Cu&t &Copy - Create &shortcut &Delete - P&roperties ");
        Test.Menu->QueryInterface(IID_IShellExtInit, (void **)&Init);
        HOST_CHECK(Init->Initialize(Other, NULL, NULL) == S_OK);
        ILFree(Other);
        Test.Check("two", S_OK, L"run:two/D:\\other\\file/D:\\other//D:\\other\\file/407");
        RegOpenKeyExW(HKEY_CLASSES_ROOT, TEST_KEY L"1", 0, 0, &Key);
        for (UINT i = 2; i < 16; i++)
            HOST_CHECK(Init->Initialize(NULL, NULL, Key) == S_OK);
        HOST_CHECK(Init->Initialize(NULL, NULL, Key) == E_INVALIDARG);
        RegCloseKey(Key);
    }
    DropKeys();
}

/* The menus of the drop handlers, and what other files use */
static void TestHelpers(void)
{
    static const struct { UINT Style, Flags; PCWSTR Log; UINT Next; } Cases[] =
    {
        { 0, 0, L" initB(010) askB(0,0,0,0) initA(010) askA(0,1,0,0)", 2 },
        { MARKS_ITSELF, 0, L" initB(010) askB(0,0,0,0) initA(010) askA(1,1,0,0)", 2 },
        { 0, CMF_DEFAULTONLY, L" initB(010) askB(0,0,0,1)", 1 },
        { ADDS_TWO, 0, L" initB(010) askB(0,0,0,0) initA(010) askA(0,2,0,0)", 4 },
        { FAILS, 0, L" initB(010) askB(0,0,0,0) initB(012) askB(0,0,0,0) initA(010) askA(0,0,0,0) initA(012) askA(0,0,0,0)", 0 },
        { ADDS_NOTHING, 0, L" initB(010) askB(0,0,0,0) initB(012) askB(0,0,0,0) initA(010) askA(0,0,0,0) initA(012) askA(0,0,0,0)", 0 },
        { FAILS_INIT, 0, L" initB(010) initB(012) askB(0,0,0,0) initA(010) initA(012) askA(0,1,0,0)", 2 },
    };
    HDCIA Classes = (HDCIA)DSA_Create(sizeof(CLSID), 4);
    CTestData *Data = new CTestData();
    WCHAR Word[8];
    HKEY Keys[2];

    MakeKeys(L"1:;2:@Number=#2;");
    RegOpenKeyExW(HKEY_CLASSES_ROOT, TEST_KEY L"1", 0, 0, &Keys[0]);
    RegOpenKeyExW(HKEY_CLASSES_ROOT, TEST_KEY L"2", 0, 0, &Keys[1]);
    DSA_AppendItem((HDSA)Classes, (LPVOID)&s_Classes[0]);
    DSA_AppendItem((HDSA)Classes, (LPVOID)&s_Classes[1]);
    for (UINT i = 0; i < _countof(Cases); i++)
    {
        HDCMA Menus = DCMA_Create();
        HMENU Menu = CreatePopupMenu();
        QCMINFO Info = { Menu, 0, FIRST_ID, LAST_ID };
        CMINVOKECOMMANDINFO Run = { sizeof(Run) };

        s_Style = Cases[i].Style;
        s_Log[0] = 0;
        HOST_CHECK(DCMA_InsertMenuItems(Menus, Classes, NULL, Data, Keys, 2, &Info, Cases[i].Flags, NULL) == FIRST_ID + Cases[i].Next);
        CHECK_TEXT(s_Log, Cases[i].Log);
        s_Log[0] = 0;
        Run.lpVerb = MAKEINTRESOURCEA(1);
        HOST_CHECK(DCMA_InvokeCommand(Menus, &Run) == (Cases[i].Next > 1 ? S_OK : S_FALSE));
        CHECK_TEXT(s_Log, Cases[i].Next == 4 ? L" runB(1)" : Cases[i].Next == 2 ? L" runA(0)" : L"");
        s_Log[0] = 0;
        Run.lpVerb = "verb";
        HOST_CHECK(DCMA_InvokeCommand(Menus, &Run) == (Cases[i].Next ? S_OK : S_FALSE));
        CHECK_TEXT(s_Log, Cases[i].Next ? L" runB(verb)" : L"");
        DCMA_Destroy(Menus);
        DestroyMenu(Menu);
    }
    s_Style = 0;
    RegCloseKey(Keys[0]);
    RegCloseKey(Keys[1]);
    DropKeys();
    DSA_Destroy((HDSA)Classes);
    Data->Release();

    HOST_CHECK(SHELL32_EnumDefaultVerbList(L" ,one, two", 0, Word, _countof(Word)) == S_OK && !wcscmp(Word, L"one"));
    HOST_CHECK(SHELL32_EnumDefaultVerbList(L" ,one, two", 1, Word, _countof(Word)) == S_OK && !wcscmp(Word, L"two"));
    HOST_CHECK(SHELL32_EnumDefaultVerbList(L" ,one, two", 2, Word, _countof(Word)) == HRESULT_FROM_WIN32(ERROR_NO_MORE_ITEMS));
    HOST_CHECK(SHELL32_EnumDefaultVerbList(L"", 0, Word, _countof(Word)) == HRESULT_FROM_WIN32(ERROR_NO_MORE_ITEMS));
    HOST_CHECK(SHELL32_EnumDefaultVerbList(L"muchtoolong", 0, Word, _countof(Word)) == STRSAFE_E_INSUFFICIENT_BUFFER);
    HOST_CHECK(!strcmp(MapFcidmCmdToVerb(FCIDM_SHVIEW_DELETE), "delete") && !strcmp(MapFcidmCmdToVerb(FCIDM_SHVIEW_INSERT), "paste"));
    HOST_CHECK(!MapFcidmCmdToVerb(0) && !MapFcidmCmdToVerb(FCIDM_SHVIEW_REFRESH));
    HOST_CHECK(MapVerbToDfmCmd("Rename") == (UINT)DFM_CMD_RENAME && !MapVerbToDfmCmd("other"));

    HMENU Menu = CreatePopupMenu();
    HOST_CHECK(_InsertMenuItemW(Menu, 0, TRUE, 5, MFT_STRING, MAKEINTRESOURCEW(IDS_OPEN), MFS_DEFAULT));
    HOST_CHECK(_InsertMenuItemW(Menu, 0, TRUE, 0, MFT_SEPARATOR, NULL, MFS_ENABLED));
    HOST_CHECK(_InsertMenuItemW(Menu, 0, TRUE, 6, MFT_STRING, L"text", MFS_ENABLED));
    HOST_CHECK(!_InsertMenuItemW(Menu, 0, TRUE, 7, MFT_STRING, MAKEINTRESOURCEW(1), MFS_ENABLED));
    HOST_CHECK(GetMenuItemCount(Menu) == 3 && HostMenu(Menu)->Items[0]->Text == L"text" && HostIsSeparator(Menu, 1));
    HOST_CHECK(HostMenu(Menu)->Items[2]->Text == L"&Open" && GetMenuDefaultItem(Menu, FALSE, 0) == 5);
    DestroyMenu(Menu);
}

int main(void)
{
    static IClassFactory *const Factories[] = { &s_Factories[0], &s_Factories[1], &s_Factories[2] };
    DWORD Cookie;

    WCHAR Verbs[] = L";open;;print;";
    PWSTR Context = NULL;
    PWSTR Verb = wcstok_s(Verbs, L";", &Context);
    HOST_CHECK(Verb && !wcscmp(Verb, L"open"));
    Verb = wcstok_s(NULL, L";", &Context);
    HOST_CHECK(Verb && !wcscmp(Verb, L"print"));
    HOST_CHECK(!wcstok_s(NULL, L";", &Context));

    TestDefaultContextMenu();
    for (UINT i = 0; i < _countof(Factories); i++)
        CoRegisterClassObject(s_Classes[i], Factories[i], 0, 0, &Cookie);
    HostMakeKey(HOST_CLASSES L"\\CLSID\\" HANDLER_B L"\\shellex\\MayChangeDefaultMenu");
    TestSeparators();
    TestCommands();
    TestVerbs();
    TestSites();
    TestInitialize();
    TestHelpers();
    HostClipboard.Release();
    HOST_CHECK_MSG(!HostObjects && !HostMenus && !HostKeysOpen && !HostMemory, "%d objects, %d menus, %d keys and %d blocks are left", HostObjects,
                   HostMenus, HostKeysOpen, HostMemory);
    HostDropTree(L"HKLM");
    return HOST_CHECK_DONE();
}
