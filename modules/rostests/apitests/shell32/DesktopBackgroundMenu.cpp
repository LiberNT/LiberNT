/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the background context menu of the desktop view
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "shelltest.h"
#include <shlguid.h>
#include <shellutils.h>

class CDesktopMenuBrowser : public IShellBrowser
{
public:
    HWND m_hwnd;

    CDesktopMenuBrowser() : m_hwnd(NULL)
    {
        WNDCLASSW wc = {};
        wc.lpfnWndProc = DefWindowProcW;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.lpszClassName = L"DesktopMenuBrowser";
        RegisterClassW(&wc);
        m_hwnd = CreateWindowExW(0, wc.lpszClassName, L"DesktopMenu", WS_OVERLAPPEDWINDOW, 0, 0, 400, 300, NULL, NULL,
                                 wc.hInstance, NULL);
    }

    ~CDesktopMenuBrowser()
    {
        if (m_hwnd)
            DestroyWindow(m_hwnd);
    }

    STDMETHOD(QueryInterface)(REFIID riid, void **ppv) override
    {
        if (riid == IID_IShellBrowser || riid == IID_IOleWindow || riid == IID_IUnknown)
        {
            *ppv = static_cast<IShellBrowser *>(this);
            return S_OK;
        }
        *ppv = NULL;
        return E_NOINTERFACE;
    }
    STDMETHOD_(ULONG, AddRef)() override { return 2; }
    STDMETHOD_(ULONG, Release)() override { return 1; }
    STDMETHOD(GetWindow)(HWND *phwnd) override { *phwnd = m_hwnd; return S_OK; }
    STDMETHOD(ContextSensitiveHelp)(BOOL fEnterMode) override { return E_NOTIMPL; }
    STDMETHOD(InsertMenusSB)(HMENU hmenuShared, LPOLEMENUGROUPWIDTHS lpMenuWidths) override { return S_OK; }
    STDMETHOD(SetMenuSB)(HMENU hmenuShared, HOLEMENU holemenuRes, HWND hwndActiveObject) override { return S_OK; }
    STDMETHOD(RemoveMenusSB)(HMENU hmenuShared) override { return S_OK; }
    STDMETHOD(SetStatusTextSB)(LPCWSTR pszStatusText) override { return S_OK; }
    STDMETHOD(EnableModelessSB)(BOOL fEnable) override { return S_OK; }
    STDMETHOD(TranslateAcceleratorSB)(MSG *pmsg, WORD wID) override { return S_FALSE; }
    STDMETHOD(BrowseObject)(PCUIDLIST_RELATIVE pidl, UINT wFlags) override { return E_NOTIMPL; }
    STDMETHOD(GetViewStateStream)(DWORD grfMode, IStream **ppStrm) override { *ppStrm = NULL; return E_NOTIMPL; }
    STDMETHOD(GetControlWindow)(UINT id, HWND *phwnd) override { *phwnd = NULL; return E_NOTIMPL; }
    STDMETHOD(SendControlMsg)(UINT id, UINT uMsg, WPARAM wParam, LPARAM lParam, LRESULT *pret) override
    {
        if (pret)
            *pret = 0;
        return E_NOTIMPL;
    }
    STDMETHOD(QueryActiveShellView)(IShellView **ppshv) override { *ppshv = NULL; return E_NOTIMPL; }
    STDMETHOD(OnViewWindowActive)(IShellView *pshv) override { return S_OK; }
    STDMETHOD(SetToolbarItems)(LPTBBUTTONSB lpButtons, UINT nButtons, UINT uFlags) override { return S_OK; }
};

struct MENU_ENTRY
{
    WCHAR Verb[64];
    WCHAR Text[64];
    UINT Id;
    BOOL Separator;
    BOOL Checked;
    BOOL Grayed;
    HMENU SubMenu;
    HBITMAP Bitmap;
};

static UINT ReadMenu(IContextMenu *pcm, HMENU hMenu, MENU_ENTRY *pEntries, UINT cMax)
{
    UINT count = 0;

    for (int i = 0; i < GetMenuItemCount(hMenu) && count < cMax; i++)
    {
        MENUITEMINFOW mii = { sizeof(mii) };
        MENU_ENTRY *pEntry = &pEntries[count];

        mii.fMask = MIIM_FTYPE | MIIM_STATE | MIIM_ID | MIIM_SUBMENU | MIIM_BITMAP;
        if (!GetMenuItemInfoW(hMenu, i, TRUE, &mii))
            continue;
        ZeroMemory(pEntry, sizeof(*pEntry));
        pEntry->Id = mii.wID;
        pEntry->Separator = (mii.fType & MFT_SEPARATOR) != 0;
        pEntry->Checked = (mii.fState & MFS_CHECKED) != 0;
        pEntry->Grayed = (mii.fState & MFS_GRAYED) != 0;
        pEntry->SubMenu = mii.hSubMenu;
        pEntry->Bitmap = mii.hbmpItem;
        if (!pEntry->Separator)
            GetMenuStringW(hMenu, i, pEntry->Text, _countof(pEntry->Text), MF_BYPOSITION);
        if (!pEntry->Separator && mii.wID >= 1 && mii.wID < 0x7FFF &&
            FAILED(pcm->GetCommandString(mii.wID - 1, GCS_VERBW, NULL, (LPSTR)pEntry->Verb, _countof(pEntry->Verb))))
            pEntry->Verb[0] = 0;
        count++;
    }
    return count;
}

static void CheckVerbs(const MENU_ENTRY *pEntries, UINT count, const PCWSTR *pExpected, UINT cExpected, PCSTR pszWhere)
{
    ok(count >= cExpected, "%s has %u items, fewer than the %u of Windows 11\n", pszWhere, count, cExpected);
    for (UINT i = 0; i < cExpected && i < count; i++)
    {
        if (!pExpected[i])
            ok(pEntries[i].Separator, "%s item %u is '%ls' instead of a separator\n", pszWhere, i, pEntries[i].Verb);
        else
            ok(!pEntries[i].Separator && !lstrcmpW(pEntries[i].Verb, pExpected[i]),
               "%s item %u has the verb '%ls' instead of '%ls'\n", pszWhere, i, pEntries[i].Verb, pExpected[i]);
    }
}

static BOOL IsDesktopBackgroundVerb(PCWSTR pszVerb)
{
    WCHAR szKey[128];
    HKEY hKey;

    if (!pszVerb[0])
        return FALSE;
    wsprintfW(szKey, L"DesktopBackground\\Shell\\%s", pszVerb);
    if (RegOpenKeyExW(HKEY_CLASSES_ROOT, szKey, 0, KEY_READ, &hKey) != ERROR_SUCCESS)
        return FALSE;
    RegCloseKey(hKey);
    return TRUE;
}

static BOOL VisualStyleActive(void)
{
    typedef BOOL(WINAPI * PFN_ISAPPTHEMED)(void);
    HMODULE hUxTheme = LoadLibraryW(L"uxtheme.dll");
    PFN_ISAPPTHEMED pIsAppThemed = hUxTheme ? (PFN_ISAPPTHEMED)GetProcAddress(hUxTheme, "IsAppThemed") : NULL;

    return pIsAppThemed && pIsAppThemed();
}

static void CheckDesktopMenu(IContextMenu *pcm, HMENU hMenu)
{
    static const PCWSTR TopVerbs[] = { L"view", L"arrange", L"refresh", NULL, L"paste", NULL, L"New" };
    static const PCWSTR ViewVerbs[] = { L"viewlogicaliconslarge", L"viewlogicaliconsmedium", L"viewlogicaliconssmall",
                                        NULL, L"arrangeauto", L"arrangeautogrid", NULL, L"showdesktopicons" };
    MENU_ENTRY Top[32], View[16], Sort[16];
    UINT cTop = ReadMenu(pcm, hMenu, Top, _countof(Top)), cView = 0, cSort = 0, cSizes = 0;

    CheckVerbs(Top, cTop, TopVerbs, _countof(TopVerbs), "The desktop menu");
    for (UINT i = 0; i < cTop; i++)
    {
        ok(lstrcmpiW(Top[i].Verb, L"properties") != 0, "The desktop menu has the Properties item %u\n", i);
        ok(lstrcmpW(Top[i].Verb, L"pastelink") != 0,
           "The desktop menu offers Paste shortcut with an empty clipboard\n");
    }
    for (UINT i = 8; i < cTop; i++)
    {
        ok(Top[i].Separator || IsDesktopBackgroundVerb(Top[i].Verb),
           "The desktop menu item %u '%ls' after New is not a DesktopBackground verb but '%ls'\n", i, Top[i].Text,
           Top[i].Verb);
        if (!lstrcmpiW(Top[i].Verb, L"Display") || !lstrcmpiW(Top[i].Verb, L"Personalize"))
            ok(VisualStyleActive() ? Top[i].Bitmap != NULL : Top[i].Bitmap == NULL,
               "The desktop menu item '%ls' has glyph %p with a visual style %s\n", Top[i].Text, Top[i].Bitmap,
               VisualStyleActive() ? "active" : "off");
    }
    if (cTop > 4)
        ok(Top[4].Grayed, "Paste is enabled with an empty clipboard\n");
    if (cTop > 7)
        ok(Top[7].Separator, "The item after New is '%ls' instead of a separator\n", Top[7].Verb);
    if (cTop > 0 && Top[0].SubMenu)
        cView = ReadMenu(pcm, Top[0].SubMenu, View, _countof(View));
    ok(cTop > 0 && Top[0].SubMenu, "The View item has no submenu\n");
    CheckVerbs(View, cView, ViewVerbs, _countof(ViewVerbs), "The View submenu");
    for (UINT i = 0; i < 3 && i < cView; i++)
        cSizes += View[i].Checked;
    ok(cSizes == 1, "%u of the three icon sizes are checked instead of one\n", cSizes);
    ok(cView > 7 && View[7].Checked, "Show desktop icons is not checked while the icons are shown\n");
    if (cTop > 1 && Top[1].SubMenu)
        cSort = ReadMenu(pcm, Top[1].SubMenu, Sort, _countof(Sort));
    ok(cSort == 4, "The Sort by submenu has %u items instead of Name, Size, Item type and Date modified\n", cSort);
    for (UINT i = 0; i < cSort; i++)
        ok(!Sort[i].Separator && Sort[i].SubMenu == NULL, "Sort by item %u is not a plain item\n", i);
}

static HMENU QueryMenu(IShellView *view, CComPtr<IContextMenu> &menu)
{
    HMENU hMenu;
    HRESULT hr;

    menu.Release();
    hr = view->GetItemObject(SVGIO_BACKGROUND, IID_PPV_ARG(IContextMenu, &menu));
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return NULL;
    hMenu = CreatePopupMenu();
    hr = menu->QueryContextMenu(hMenu, 0, 1, 0x7FFF, CMF_NORMAL);
    ok(SUCCEEDED(hr), "QueryContextMenu returned 0x%lx\n", hr);
    return hMenu;
}

static BOOL FindItem(IContextMenu *pcm, HMENU hMenu, PCWSTR pszVerb, MENU_ENTRY *pFound)
{
    MENU_ENTRY Entries[32];
    UINT count = ReadMenu(pcm, hMenu, Entries, _countof(Entries));

    for (UINT i = 0; i < count; i++)
    {
        if (!lstrcmpW(Entries[i].Verb, pszVerb))
        {
            *pFound = Entries[i];
            return TRUE;
        }
        if (Entries[i].SubMenu && FindItem(pcm, Entries[i].SubMenu, pszVerb, pFound))
            return TRUE;
    }
    return FALSE;
}

static HRESULT InvokeVerb(IShellView *view, HWND hwnd, PCWSTR pszVerb)
{
    CComPtr<IContextMenu> menu;
    HMENU hMenu = QueryMenu(view, menu);
    MENU_ENTRY Item;
    HRESULT hr = E_FAIL;

    if (hMenu && FindItem(menu, hMenu, pszVerb, &Item))
    {
        CMINVOKECOMMANDINFO ici = { sizeof(ici) };
        ici.hwnd = hwnd;
        ici.lpVerb = MAKEINTRESOURCEA(Item.Id - 1);
        ici.nShow = SW_SHOWNORMAL;
        hr = menu->InvokeCommand(&ici);
    }
    if (hMenu)
        DestroyMenu(hMenu);
    return hr;
}

static BOOL IsVerbChecked(IShellView *view, PCWSTR pszVerb)
{
    CComPtr<IContextMenu> menu;
    HMENU hMenu = QueryMenu(view, menu);
    MENU_ENTRY Item;
    BOOL bChecked = FALSE;

    if (hMenu && FindItem(menu, hMenu, pszVerb, &Item))
        bChecked = Item.Checked;
    if (hMenu)
        DestroyMenu(hMenu);
    return bChecked;
}

static void TestIconSizes(IShellView *view, HWND hwnd)
{
    static const struct { PCWSTR Verb; int Size; } Sizes[] =
    {
        { L"viewlogicaliconslarge", 96 }, { L"viewlogicaliconssmall", 32 }, { L"viewlogicaliconsmedium", 48 },
    };
    CComPtr<IFolderView2> fv;
    FOLDERVIEWMODE mode = FVM_AUTO;
    int size = 0;
    HRESULT hr;

    hr = view->QueryInterface(IID_PPV_ARG(IFolderView2, &fv));
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    hr = fv->GetViewModeAndIconSize(&mode, &size);
    trace("The desktop view starts in mode %d with %d px icons\n", mode, size);
    for (UINT i = 0; i < _countof(Sizes); i++)
    {
        hr = InvokeVerb(view, hwnd, Sizes[i].Verb);
        ok(SUCCEEDED(hr), "Invoking %ls returned 0x%lx\n", Sizes[i].Verb, hr);
        mode = FVM_AUTO;
        size = 0;
        fv->GetViewModeAndIconSize(&mode, &size);
        ok(mode == FVM_ICON && size == Sizes[i].Size, "%ls gives mode %d with %d px icons instead of %d px icons\n",
           Sizes[i].Verb, mode, size, Sizes[i].Size);
        ok(IsVerbChecked(view, Sizes[i].Verb), "%ls is not checked after it was chosen\n", Sizes[i].Verb);
    }
}

static void TestShowDesktopIcons(IShellView *view, HWND hwnd)
{
    CComPtr<IFolderView2> fv;
    SHELLSTATE ss = {};
    DWORD dwFlags = 0;
    HRESULT hr;

    if (FAILED(view->QueryInterface(IID_PPV_ARG(IFolderView2, &fv))))
        return;
    SHGetSetSettings(&ss, SSF_HIDEICONS, FALSE);
    ok(!ss.fHideIcons, "The desktop icons are hidden before the test\n");
    hr = InvokeVerb(view, hwnd, L"showdesktopicons");
    ok(SUCCEEDED(hr), "Invoking showdesktopicons returned 0x%lx\n", hr);
    SHGetSetSettings(&ss, SSF_HIDEICONS, FALSE);
    fv->GetCurrentFolderFlags(&dwFlags);
    ok(ss.fHideIcons, "Hiding the desktop icons did not change the setting\n");
    ok(dwFlags & FWF_NOICONS, "Hiding the desktop icons left the view flags 0x%lx without FWF_NOICONS\n", dwFlags);
    ok(!IsVerbChecked(view, L"showdesktopicons"), "Show desktop icons is still checked after hiding the icons\n");
    hr = InvokeVerb(view, hwnd, L"showdesktopicons");
    ok(SUCCEEDED(hr), "Invoking showdesktopicons again returned 0x%lx\n", hr);
    SHGetSetSettings(&ss, SSF_HIDEICONS, FALSE);
    dwFlags = 0;
    fv->GetCurrentFolderFlags(&dwFlags);
    ok(!ss.fHideIcons, "Showing the desktop icons again did not change the setting\n");
    ok(!(dwFlags & FWF_NOICONS), "Showing the desktop icons left FWF_NOICONS in the view flags 0x%lx\n", dwFlags);
    ok(IsVerbChecked(view, L"showdesktopicons"), "Show desktop icons is not checked after showing the icons\n");
    if (ss.fHideIcons)
    {
        ss.fHideIcons = FALSE;
        SHGetSetSettings(&ss, SSF_HIDEICONS, TRUE);
    }
}

static void TestPasteWithFile(IShellView *view)
{
    CComPtr<IShellFolder> parent;
    CComPtr<IDataObject> data;
    CComPtr<IContextMenu> menu;
    PIDLIST_ABSOLUTE pidl = NULL;
    PCUITEMID_CHILD child;
    WCHAR szPath[MAX_PATH];
    MENU_ENTRY Item;
    HMENU hMenu;
    HRESULT hr;

    GetModuleFileNameW(NULL, szPath, _countof(szPath));
    hr = SHParseDisplayName(szPath, NULL, &pidl, 0, NULL);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    hr = SHBindToParent(pidl, IID_PPV_ARG(IShellFolder, &parent), &child);
    if (SUCCEEDED(hr))
        hr = parent->GetUIObjectOf(NULL, 1, &child, IID_IDataObject, NULL, (void **)&data);
    if (SUCCEEDED(hr))
        hr = OleSetClipboard(data);
    ok_hex(hr, S_OK);
    ILFree(pidl);
    if (FAILED(hr))
        return;
    hMenu = QueryMenu(view, menu);
    if (hMenu)
    {
        ok(FindItem(menu, hMenu, L"paste", &Item) && !Item.Grayed, "Paste is not enabled with a file on the clipboard\n");
        ok(FindItem(menu, hMenu, L"pastelink", &Item) && !Item.Grayed,
           "Paste shortcut is not offered with a file on the clipboard\n");
        DestroyMenu(hMenu);
    }
    OleSetClipboard(NULL);
}

static void CheckFolderMenus(IShellFolder *desktop, CDesktopMenuBrowser &browser)
{
    CComPtr<IContextMenu> menu;
    CComPtr<IShellView> view;
    FOLDERSETTINGS fs = { FVM_ICON, 0 };
    RECT rc = { 0, 0, 400, 300 };
    HWND hwndView = NULL;
    MENU_ENTRY Entries[32], Item;
    UINT count;
    HMENU hMenu;

    if (SUCCEEDED(desktop->CreateViewObject(browser.m_hwnd, IID_PPV_ARG(IContextMenu, &menu))))
    {
        hMenu = CreatePopupMenu();
        menu->QueryContextMenu(hMenu, 0, 1, 0x7FFF, CMF_NORMAL);
        count = ReadMenu(menu, hMenu, Entries, _countof(Entries));
        for (UINT i = 0; i < count; i++)
        {
            ok(Entries[i].Separator || (Entries[i].Verb[0] && lstrcmpiW(Entries[i].Verb, L"properties") != 0),
               "The desktop folder background menu has item %u '%ls' with the verb '%ls'\n", i, Entries[i].Text,
               Entries[i].Verb);
        }
        ok(FindItem(menu, hMenu, L"New", &Item) && Item.SubMenu, "The desktop folder background menu has no New submenu\n");
        DestroyMenu(hMenu);
    }
    menu.Release();
    if (FAILED(desktop->CreateViewObject(browser.m_hwnd, IID_PPV_ARG(IShellView, &view))))
        return;
    if (SUCCEEDED(view->CreateViewWindow(NULL, &fs, &browser, &rc, &hwndView)))
    {
        hMenu = QueryMenu(view, menu);
        if (hMenu)
        {
            ok(FindItem(menu, hMenu, L"paste", &Item) && Item.Grayed,
               "The desktop folder view menu does not offer a grayed Paste with an empty clipboard\n");
            ok(!FindItem(menu, hMenu, L"pastelink", &Item),
               "The desktop folder view menu offers Paste shortcut with an empty clipboard\n");
            DestroyMenu(hMenu);
        }
        menu.Release();
        view->DestroyViewWindow();
    }
}

static void CheckNewInFolder(IShellFolder *desktop, HWND hwnd)
{
    CComHeapPtr<ITEMIDLIST> pidl;
    CComPtr<IShellFolder> folder;
    CComPtr<IContextMenu> menu;
    WCHAR szFolder[MAX_PATH];
    MENU_ENTRY Item;
    HMENU hMenu;
    HRESULT hr;

    GetTempPathW(_countof(szFolder), szFolder);
    hr = SHParseDisplayName(szFolder, NULL, &pidl, 0, NULL);
    if (SUCCEEDED(hr))
        hr = desktop->BindToObject(pidl, NULL, IID_PPV_ARG(IShellFolder, &folder));
    if (SUCCEEDED(hr))
        hr = folder->CreateViewObject(hwnd, IID_PPV_ARG(IContextMenu, &menu));
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    hMenu = CreatePopupMenu();
    hr = menu->QueryContextMenu(hMenu, 0, 1, 0x7FFF, CMF_NORMAL);
    ok(SUCCEEDED(hr), "QueryContextMenu returned 0x%lx\n", hr);
    ok(FindItem(menu, hMenu, L"New", &Item) && Item.SubMenu, "The background menu of a folder has no New submenu\n");
    DestroyMenu(hMenu);
}

START_TEST(DesktopBackgroundMenu)
{
    CComPtr<IShellFolder> desktop;
    CComPtr<IShellView> view;
    CComPtr<IContextMenu> menu;
    CDesktopMenuBrowser browser;
    FOLDERSETTINGS fs = { FVM_ICON, FWF_DESKTOP | FWF_NOCLIENTEDGE | FWF_NOSCROLL | FWF_TRANSPARENT };
    RECT rc = { 0, 0, 400, 300 };
    HWND hwndView = NULL;
    HMENU hMenu;
    HRESULT hr;

    hr = OleInitialize(NULL);
    if (OpenClipboard(NULL))
    {
        EmptyClipboard();
        CloseClipboard();
    }
    hr = SHGetDesktopFolder(&desktop);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    hr = desktop->CreateViewObject(browser.m_hwnd, IID_PPV_ARG(IShellView, &view));
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    hr = view->CreateViewWindow(NULL, &fs, &browser, &rc, &hwndView);
    ok_hex(hr, S_OK);
    hMenu = QueryMenu(view, menu);
    if (hMenu)
    {
        CheckDesktopMenu(menu, hMenu);
        DestroyMenu(hMenu);
    }
    menu.Release();
    TestIconSizes(view, browser.m_hwnd);
    TestShowDesktopIcons(view, browser.m_hwnd);
    TestPasteWithFile(view);
    if (hwndView)
        view->DestroyViewWindow();
    view.Release();
    CheckFolderMenus(desktop, browser);
    CheckNewInFolder(desktop, browser.m_hwnd);
    desktop.Release();
    OleUninitialize();
}

static const WCHAR NewTypeName[] = L"New menu test document";

static int CountNewType(PCWSTR folder)
{
    CComHeapPtr<ITEMIDLIST> pidl;
    CComPtr<IShellExtInit> init;
    CComPtr<IContextMenu3> menu;
    HRESULT hr = SHParseDisplayName(folder, NULL, &pidl, 0, NULL);
    if (SUCCEEDED(hr))
        hr = CoCreateInstance(CLSID_NewMenu, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IShellExtInit, &init));
    if (SUCCEEDED(hr))
        hr = init->Initialize(pidl, NULL, NULL);
    if (SUCCEEDED(hr))
        hr = init->QueryInterface(IID_PPV_ARG(IContextMenu3, &menu));
    if (FAILED(hr))
        return -1;

    HMENU root = CreatePopupMenu();
    if (!root)
        return -1;
    hr = menu->QueryContextMenu(root, 0, 1, 1000, CMF_EXPLORE);
    HMENU sub = GetSubMenu(root, 0);
    LRESULT result = 0;
    if (SUCCEEDED(hr) && sub)
        hr = menu->HandleMenuMsg2(WM_INITMENUPOPUP, (WPARAM)sub, 0, &result);

    int matches = -1;
    int count = GetMenuItemCount(sub);
    if (SUCCEEDED(hr) && count > 0)
    {
        matches = 0;
        for (int i = 0; i < count; ++i)
        {
            WCHAR text[MAX_PATH];
            if (GetMenuStringW(sub, i, text, _countof(text), MF_BYPOSITION) && !lstrcmpW(text, NewTypeName))
                ++matches;
        }
    }
    DestroyMenu(root);
    return matches;
}

static BOOL CheckNewTypeAbsent(void)
{
    WCHAR exe[MAX_PATH], command[] = L"shell32_apitest.exe NewMenuRegistration absent";
    STARTUPINFOW startup = { sizeof(startup) };
    PROCESS_INFORMATION process;
    DWORD code;
    DWORD length = GetModuleFileNameW(NULL, exe, _countof(exe));
    if (!length || length >= _countof(exe) ||
        !CreateProcessW(exe, command, NULL, NULL, FALSE, 0, NULL, NULL, &startup, &process))
        return FALSE;
    CloseHandle(process.hThread);
    BOOL success = WaitForSingleObject(process.hProcess, INFINITE) == WAIT_OBJECT_0 &&
                   GetExitCodeProcess(process.hProcess, &code) && code == 0;
    CloseHandle(process.hProcess);
    return success;
}

static HKEY CreateNewTypeKey(PCWSTR path)
{
    HKEY key;
    DWORD disposition;
    LONG error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, path, 0, NULL, 0, KEY_WRITE, NULL, &key, &disposition);
    if (error == ERROR_ACCESS_DENIED)
    {
        skip("Registering machine file types requires elevation\n");
        return NULL;
    }
    ok_long(error, ERROR_SUCCESS);
    if (error != ERROR_SUCCESS)
        return NULL;
    if (disposition == REG_CREATED_NEW_KEY)
        return key;
    RegCloseKey(key);
    skip("The key %ls already exists\n", path);
    return NULL;
}

START_TEST(NewMenuRegistration)
{
    static const WCHAR extension[] = L"Software\\Classes\\.lntnewmenu";
    static const WCHAR type[] = L"Software\\Classes\\NewMenuTest.Document";
    static const WCHAR progId[] = L"NewMenuTest.Document";
    static const WCHAR command[] = L"notepad.exe \"%1\"";
    WCHAR folder[MAX_PATH], model[MAX_PATH];
    char **argv;
    int argc = winetest_get_mainargs(&argv);
    DWORD length = GetTempPathW(_countof(folder), folder);
    ok(length && length < _countof(folder), "No temporary folder\n");
    if (!length || length >= _countof(folder))
        return;
    HRESULT hr = OleInitialize(NULL);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    if (argc > 2 && !strcmp(argv[2], "absent"))
    {
        int count = CountNewType(folder);
        OleUninitialize();
        ExitProcess(count == 0 ? 0 : 1);
    }

    ok(CheckNewTypeAbsent(), "Could not open the initial New menu without the test type\n");
    HKEY ext = CreateNewTypeKey(extension);
    if (ext)
    {
        HKEY cls = CreateNewTypeKey(type);
        if (cls)
        {
            BOOL created = GetTempFileNameW(folder, L"new", 0, model) != 0;
            ok(created, "Cannot create template, error %lu\n", GetLastError());
            if (created)
            {
                ok_long(RegSetValueExW(cls, NULL, 0, REG_SZ, (const BYTE *)NewTypeName, sizeof(NewTypeName)), ERROR_SUCCESS);
                ok_long(RegSetKeyValueW(cls, L"shell\\open\\command", NULL, REG_SZ, command, sizeof(command)), ERROR_SUCCESS);
                ok_long(RegSetValueExW(ext, NULL, 0, REG_SZ, (const BYTE *)progId, sizeof(progId)), ERROR_SUCCESS);
                ok_long(RegSetKeyValueW(ext, L"NewMenuTest.Document\\ShellNew", L"FileName", REG_SZ, model,
                                        (lstrlenW(model) + 1) * sizeof(WCHAR)), ERROR_SUCCESS);
                SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST | SHCNF_FLUSH, NULL, NULL);
                ok_int(CountNewType(folder), 1);
                ok(DeleteFileW(model), "Cannot remove template, error %lu\n", GetLastError());
            }
            RegCloseKey(cls);
            ok_long(RegDeleteTreeW(HKEY_LOCAL_MACHINE, type), ERROR_SUCCESS);
        }
        RegCloseKey(ext);
        ok_long(RegDeleteTreeW(HKEY_LOCAL_MACHINE, extension), ERROR_SUCCESS);
        SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST | SHCNF_FLUSH, NULL, NULL);
        ok(CheckNewTypeAbsent(), "The unregistered type is still in the New menu\n");
    }
    OleUninitialize();
}

static HRESULT InvokeBackgroundVerb(HKEY hKey, PCWSTR pszFolder, PCWSTR pszVerb, BOOL *pbFound)
{
    CComHeapPtr<ITEMIDLIST> pidlFolder;
    CComPtr<IShellFolder> folder;
    CComPtr<IContextMenu> menu;
    MENU_ENTRY Item;
    HMENU hMenu;
    HRESULT hr;

    *pbFound = FALSE;
    hr = SHParseDisplayName(pszFolder, NULL, &pidlFolder, 0, NULL);
    if (SUCCEEDED(hr))
        hr = SHBindToObject(NULL, pidlFolder, NULL, IID_PPV_ARG(IShellFolder, &folder));
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return hr;
    DEFCONTEXTMENU dcm = { NULL, NULL, pidlFolder, folder, 0, NULL, NULL, 1, &hKey };
    hr = SHCreateDefaultContextMenu(&dcm, IID_PPV_ARG(IContextMenu, &menu));
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return hr;
    hMenu = CreatePopupMenu();
    hr = menu->QueryContextMenu(hMenu, 0, 1, 0x7FFF, CMF_NORMAL);
    ok(SUCCEEDED(hr), "QueryContextMenu returned 0x%lx\n", hr);
    *pbFound = FindItem(menu, hMenu, pszVerb, &Item);
    hr = E_FAIL;
    if (*pbFound)
    {
        CMINVOKECOMMANDINFO ici = { sizeof(ici) };
        ici.fMask = CMIC_MASK_FLAG_NO_UI | CMIC_MASK_NOASYNC;
        ici.lpVerb = MAKEINTRESOURCEA(Item.Id - 1);
        ici.nShow = SW_HIDE;
        hr = menu->InvokeCommand(&ici);
    }
    DestroyMenu(hMenu);
    return hr;
}

START_TEST(BackgroundStaticVerb)
{
    static const WCHAR szClass[] = L"Software\\Classes\\LiberNTBackgroundVerbTest";
    WCHAR szModule[MAX_PATH], szHelper[MAX_PATH], szDir[MAX_PATH], szOut[MAX_PATH], szCommand[3 * MAX_PATH];
    HKEY hKey = NULL, hCommand;
    HANDLE hChange;
    BOOL bFound;
    HRESULT hr;

    hr = OleInitialize(NULL);
    GetModuleFileNameW(NULL, szModule, _countof(szModule));
    lstrcpynW(szHelper, szModule, _countof(szHelper));
    PathRemoveFileSpecW(szHelper);
    PathAppendW(szHelper, L"testdata\\folder_execute_helper.exe");
    ok(PathFileExistsW(szHelper), "The helper %ls does not exist\n", szHelper);
    GetTempPathW(_countof(szDir), szDir);
    PathAppendW(szDir, L"LiberNTBackgroundVerb");
    CreateDirectoryW(szDir, NULL);
    lstrcpynW(szOut, szDir, _countof(szOut));
    PathAppendW(szOut, L"capture.txt");
    DeleteFileW(szOut);

    RegCreateKeyExW(HKEY_CURRENT_USER, szClass, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &hKey, NULL);
    ok(hKey != NULL, "The test class key could not be created\n");
    if (!hKey)
        return;
    if (!RegCreateKeyExW(hKey, L"shell\\missing\\command", 0, NULL, 0, KEY_SET_VALUE, NULL, &hCommand, NULL))
    {
        static const WCHAR szMissing[] = L"\"C:\\LiberNTMissingVerb\\missing.exe\"";
        RegSetValueExW(hCommand, NULL, 0, REG_SZ, (const BYTE *)szMissing, sizeof(szMissing));
        RegCloseKey(hCommand);
    }
    wsprintfW(szCommand, L"\"%s\" --capture \"%s\" background", szHelper, szOut);
    if (!RegCreateKeyExW(hKey, L"shell\\capture\\command", 0, NULL, 0, KEY_SET_VALUE, NULL, &hCommand, NULL))
    {
        RegSetValueExW(hCommand, NULL, 0, REG_SZ, (const BYTE *)szCommand, (lstrlenW(szCommand) + 1) * sizeof(WCHAR));
        RegCloseKey(hCommand);
    }

    hr = InvokeBackgroundVerb(hKey, szDir, L"missing", &bFound);
    ok(bFound, "The background menu has no 'missing' verb\n");
    ok(FAILED(hr), "Running a background verb whose program is missing returned 0x%lx\n", hr);
    if (bFound && FAILED(hr))
    {
        hChange = FindFirstChangeNotificationW(szDir, FALSE, FILE_NOTIFY_CHANGE_FILE_NAME);
        ok(hChange != INVALID_HANDLE_VALUE, "The change notification could not be set: %lu\n", GetLastError());
        hr = InvokeBackgroundVerb(hKey, szDir, L"capture", &bFound);
        ok(bFound, "The background menu has no 'capture' verb\n");
        ok_hex(hr, S_OK);
        if (SUCCEEDED(hr) && hChange != INVALID_HANDLE_VALUE)
        {
            ok(WaitForSingleObject(hChange, 60000) == WAIT_OBJECT_0, "The background verb did not run its program\n");
            ok(PathFileExistsW(szOut), "The background verb did not create %ls\n", szOut);
        }
        if (hChange != INVALID_HANDLE_VALUE)
            FindCloseChangeNotification(hChange);
    }

    RegCloseKey(hKey);
    RegDeleteTreeW(HKEY_CURRENT_USER, szClass);
    OleUninitialize();
}
