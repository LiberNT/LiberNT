/*
 * PROJECT:         ReactOS api tests
 * LICENSE:         GPL - See COPYING in the top level directory
 * PURPOSE:         Test for shell menu objects
 * PROGRAMMERS:     Giannis Adamopoulos
 */

#include "shelltest.h"

#include <shlwapi.h>
#include <versionhelpers.h>
#include <unknownbase.h>
#include <shlguid_undoc.h>
#include <uiautomationclient.h>

#define test_S_OK(hres, message) ok(hres == S_OK, "%s (0x%lx instead of S_OK)\n",message, hResult);
#define test_HRES(hres, hresExpected, message) ok(hres == hresExpected, "%s (0x%lx instead of 0x%lx)\n",message, hResult,hresExpected);

BOOL CheckWindowClass(HWND hwnd, PCWSTR className)
{
    ULONG size = (lstrlenW(className) + 1)* sizeof(WCHAR);
    PWCHAR buffer = (PWCHAR)malloc(size);
    if (GetClassNameW(hwnd, buffer, size ) == 0)
    {
        free(buffer);
        return FALSE;
    }
    int res = wcscmp(buffer, className);
    free(buffer);
    return res == 0;
}

class CDummyWindow : public CUnknownBase<IOleWindow>
{
protected:
    HWND m_hwnd;

    const QITAB* GetQITab()
    {
        static const QITAB tab[] = {{ &IID_IOleWindow, OFFSETOFCLASS(IOleWindow, CDummyWindow) }, {0}};
        return tab;
    }

public:
    CDummyWindow(HWND hwnd)
        :CUnknownBase( true, 0 )
    {
        m_hwnd = hwnd;
    }

   HRESULT STDMETHODCALLTYPE GetWindow(HWND *phwnd)
   {
       *phwnd = m_hwnd;
       return S_OK;
   }

   HRESULT STDMETHODCALLTYPE ContextSensitiveHelp(BOOL fEnterMode)
   {
       return S_OK;
   }
};

BOOL CreateCShellMenu(IShellMenu** shellMenu, IDockingWindow** dockingMenu, IObjectWithSite **menuWithSite)
{
    HRESULT hResult;
    hResult = CoCreateInstance(CLSID_MenuBand, NULL, CLSCTX_INPROC_SERVER, IID_IShellMenu, reinterpret_cast<void **>(shellMenu));
    test_S_OK(hResult, "Failed to instantiate CLSID_MenuBand");
    if (!shellMenu) return FALSE;

    hResult = (*shellMenu)->QueryInterface(IID_IDockingWindow, reinterpret_cast<void **>(dockingMenu));
    test_S_OK(hResult, "Failed to query IID_IDockingWindow");
    hResult = (*shellMenu)->QueryInterface(IID_IObjectWithSite, reinterpret_cast<void **>(menuWithSite));
    test_S_OK(hResult, "Failed to query IID_IObjectWithSite");
    if (!dockingMenu || !menuWithSite) return FALSE;
    return TRUE;
}


void test_CShellMenu_params()
{
    HRESULT hResult;
    IShellMenu* shellMenu;
    IDockingWindow* dockingMenu;
    IObjectWithSite* menuWithSite;

    IShellMenuCallback *psmc;
    UINT uId;
    UINT uIdAncestor;
    DWORD dwFlags;
    HWND hwndToolbar;
    HMENU hmenu;
    HWND hwndOwner;
    DWORD menuFlagss;
    IShellFolder *shellFolder;

    if (!CreateCShellMenu(&shellMenu, &dockingMenu, &menuWithSite))
    {
        skip("failed to create CShellMenuObject\n");
        return;
    }

    hResult = shellMenu->Initialize(NULL, 11, 22, 0xdeadbeef);
    test_S_OK(hResult, "Initialize failed");

    hResult = shellMenu->GetMenuInfo(&psmc, &uId, &uIdAncestor, &dwFlags);
    test_S_OK(hResult, "GetMenuInfo failed");
    ok (psmc == NULL, "wrong psmc\n");
    ok (uId == 11, "wrong uid\n");
    ok (uIdAncestor == 22, "wrong uIdAncestor\n");
    ok (dwFlags == 0xdeadbeef, "wrong dwFlags\n");

    hResult = shellMenu->Initialize(NULL, 0, ANCESTORDEFAULT, SMINIT_TOPLEVEL|SMINIT_VERTICAL);
    test_S_OK(hResult, "Initialize failed");

    hResult = dockingMenu->GetWindow(&hwndToolbar);
    test_HRES(hResult, E_FAIL, "GetWindow should fail");

    hResult = shellMenu->GetMenu(&hmenu, &hwndOwner, &menuFlagss);
    test_HRES(hResult, E_FAIL, "GetMenu should fail");

    hmenu = CreatePopupMenu();
    hResult = shellMenu->SetMenu(hmenu, NULL, 0);
    test_S_OK(hResult, "SetMenu failed");

    hwndToolbar = (HWND)UlongToPtr(0xdeadbeef);
    hResult = dockingMenu->GetWindow(&hwndToolbar);
    test_S_OK(hResult, "GetWindow failed");
    ok (hwndToolbar == NULL, "Expected NULL window\n");

    hResult = shellMenu->SetMenu(NULL, NULL, 0);
    test_S_OK(hResult, "SetMenu failed");

    hResult = shellMenu->GetMenu(&hmenu, &hwndOwner, &menuFlagss);
    test_S_OK(hResult, "GetMenu failed");
    ok (hmenu == NULL, "Got a menu\n");

    hResult = dockingMenu->GetWindow(&hwndToolbar);
    test_S_OK(hResult, "GetWindow failed");

    hResult = SHGetDesktopFolder(&shellFolder);
    test_S_OK(hResult, "SHGetDesktopFolder failed");

    hResult = shellMenu->SetShellFolder(shellFolder, NULL, 0, 0);
    test_S_OK(hResult, "SetShellFolder failed");

    hResult = shellMenu->SetShellFolder(NULL, NULL, 0, 0);
    test_HRES(hResult, E_INVALIDARG, "SetShellFolder should fail");

    hwndToolbar = (HWND)UlongToHandle(0xdeadbeef);
    hResult = dockingMenu->GetWindow(&hwndToolbar);
    test_S_OK(hResult, "GetWindow failed");
    ok (hwndToolbar == NULL, "Expected NULL window\n");

    hResult = dockingMenu->ShowDW(TRUE);
    test_HRES(hResult, S_FALSE, "ShowDW should fail");

    menuWithSite->Release();
    dockingMenu->Release();
    shellMenu->Release();
}

void test_CShellMenu()
{
    HRESULT hResult;
    IShellMenu* shellMenu;
    IDockingWindow* dockingMenu;
    IShellFolder *shellFolder;
    IObjectWithSite *menuWithSite;
    HWND hwndToolbar;

    HWND hWndParent = CreateWindowExW(0, L"EDIT", L"miau", 0, CW_USEDEFAULT, CW_USEDEFAULT,
        CW_USEDEFAULT, CW_USEDEFAULT, NULL, NULL, GetModuleHandle(NULL), NULL);
    CDummyWindow* dummyWindow = new CDummyWindow(hWndParent);

    if (!CreateCShellMenu(&shellMenu, &dockingMenu, &menuWithSite))
    {
        skip("failed to create CShellMenuObject\n");
        delete dummyWindow;
        return;
    }

    hResult = SHGetDesktopFolder(&shellFolder);
    test_S_OK(hResult, "SHGetDesktopFolder failed");

    hResult = shellMenu->Initialize(NULL, 0, ANCESTORDEFAULT, SMINIT_TOPLEVEL|SMINIT_VERTICAL);
    test_S_OK(hResult, "Initialize failed");

    hResult = shellMenu->SetShellFolder(shellFolder, NULL, NULL, 0);
    test_S_OK(hResult, "SetShellFolder failed");

    hResult = menuWithSite->SetSite(dummyWindow);
    test_S_OK(hResult, "SetSite failed");

    hResult = dockingMenu->GetWindow(&hwndToolbar);
    test_S_OK(hResult, "GetWindow failed");
    ok(hwndToolbar != NULL, "GetWindow should return a window\n");

    HWND hwndRealParent = GetParent(hwndToolbar);
    ok(GetParent(hwndRealParent) == hWndParent, "Wrong parent\n");
    ok(CheckWindowClass(hwndToolbar, L"ToolbarWindow32"), "Wrong class\n");
    ok(CheckWindowClass(hwndRealParent, L"SysPager"), "Wrong class\n");

    menuWithSite->Release();
    dockingMenu->Release();
    shellMenu->Release();
    ok(!IsWindow(hwndToolbar), "The toolbar window should not exist\n");

    DestroyWindow(hWndParent);
}

/* The folowing struct holds info about the order callbacks are called */
/* By passing different arrays of results to CMenuCallback, we can test different sequences of callbacks */
   struct _test_info{
       int iTest;
       UINT uMsg;};

class CMenuCallback : public CUnknownBase<IShellMenuCallback>
{
protected:
    int m_iTest;
    int m_iCallback;
    struct _test_info *m_results;
    int m_testsCount;

    const QITAB* GetQITab()
    {
        static const QITAB tab[] = {{ &IID_IShellMenuCallback, OFFSETOFCLASS(IShellMenuCallback, CMenuCallback) }, {0}};
        return tab;
    }

public:
    CMenuCallback(struct _test_info *testResults, int testsCount)
        :CUnknownBase( true, 0 )
    {
        m_iTest = 0;
        m_iCallback = 0;
        m_results = testResults;
        m_testsCount = testsCount;
    }

    void SetTest(int i)
    {
        m_iTest = i;
    }

    HRESULT STDMETHODCALLTYPE CallbackSM(LPSMDATA psmd, UINT uMsg, WPARAM wParam, LPARAM lParam)
    {
        /*trace ("callback type %d\n", uMsg);*/

        /*
         * it seems callback 0x10000000 is called for every item added so
         * we will ignore callbacks of this type
         * Note: this callback is invoked by shell32.dll!CMenuSFToolbar::_FilterPidl
         */
        if (psmd && uMsg == 0x10000000)
            ok(psmd->dwMask == SMDM_SHELLFOLDER, "dwMask is %lx for a shell folder item\n", psmd->dwMask);
        if (psmd && uMsg == SMC_GETINFO)
            ok(psmd->dwMask == SMDM_HMENU, "dwMask is %lx for a menu item\n", psmd->dwMask);

        if (uMsg == 0x10000000 && m_results[m_iCallback-1].uMsg == 0x13)
        {
            return S_OK;
        }

        m_iCallback++;
        if (m_iCallback > m_testsCount)
        {
            ok(FALSE, "Got more callbacks than expected! (%d not %d). uMsg: %d\n", m_iCallback, m_testsCount, uMsg);
            return S_OK;
        }

        struct _test_info *result = &m_results[m_iCallback-1];

        if (!g_bVista || uMsg != 0x38) // Vista bug
            ok(psmd != NULL, "Got NULL psmd\n");
        ok(m_iTest == result->iTest, "Wrong test number (%d not %d)\n", m_iTest, result->iTest);
        ok(result->uMsg == uMsg, "%d: Got wrong uMsg (%d instead of %d)\n", m_iCallback, uMsg, result->uMsg);

        if (uMsg == SMC_CREATE)
        {
            ok(psmd->dwFlags == 0, "wrong dwFlags\n");
            ok(psmd->dwMask == 0, "wrong dwMask\n");
            ok(psmd->hmenu == 0, "wrong hmenu\n");
            ok(psmd->hwnd == 0, "wrong hwnd\n");
            ok(psmd->punk != NULL, "punk is null\n");
        }

        if (uMsg == SMC_GETSFOBJECT)
        {
            ok(psmd->psf != 0, "wrong dwFlags\n");
        }

        return S_FALSE;
    }
};

void test_CShellMenu_callbacks(IShellFolder *shellFolder, HMENU hmenu)
{
    HRESULT hResult;
    IShellMenu* shellMenu;
    IDockingWindow* dockingMenu;
    IObjectWithSite *menuWithSite;
    CMenuCallback *callback;

    HWND hWndParent = CreateWindowExW(0, L"EDIT", L"miau", 0, CW_USEDEFAULT, CW_USEDEFAULT,
        CW_USEDEFAULT, CW_USEDEFAULT, NULL, NULL, GetModuleHandle(NULL), NULL);
    CDummyWindow* dummyWindow = new CDummyWindow(hWndParent);
    ShowWindow(hWndParent, SW_SHOW);

    if (!CreateCShellMenu(&shellMenu, &dockingMenu, &menuWithSite))
    {
        skip("failed to create CShellMenuObject\n");
        delete dummyWindow;
        return;
    }

    if (GetNTVersion() <= _WIN32_WINNT_WS03)
    {
        static struct _test_info cbtest_info[] =  { {1, SMC_CREATE},
                                             {2, SMC_GETSFOBJECT},
                                             {3, SMC_SFEXEC_MIDDLE},
                                             {4, SMC_INITMENU},
                                             {4, 0x35},
                                             {4, 0x13},
                                             {4, 0x14},
                                             {4, 0x13},
                                             {4, 0x14},
                                             {4, SMC_GETSFOBJECT},
                                             {4, 0x18},
                                             {4, SMC_GETINFO},
                                             {4, SMC_GETINFO},
                                             {4, SMC_GETINFO},
                                             {4, SMC_GETINFO},
                                             {4, SMC_GETINFO},
                                             {4, SMC_GETINFO} };

        callback = new CMenuCallback(cbtest_info, _countof(cbtest_info));
    }

    else
    {
        static struct _test_info cbtest_info[] =  { {1, SMC_CREATE},
                                             {2, SMC_GETSFOBJECT},
                                             {3, SMC_SFEXEC_MIDDLE},
                                             {4, SMC_INITMENU},
                                             {4, 0x38},
                                             {4, 0x35},
                                             {4, 0x13},
                                             {4, 0x14},
                                             {4, 0x13},
                                             {4, 0x14},
                                             {4, SMC_GETSFOBJECT},
                                             {4, 0x18},
                                             {4, SMC_GETINFO},
                                             {4, SMC_GETINFO},
                                             {4, SMC_GETINFO},
                                             {4, SMC_GETINFO},
                                             {4, SMC_GETINFO} };

        callback = new CMenuCallback(cbtest_info, _countof(cbtest_info));
    }

    callback->SetTest(1);
    hResult = shellMenu->Initialize(callback, 0,ANCESTORDEFAULT, SMINIT_TOPLEVEL|SMINIT_VERTICAL);
    test_S_OK(hResult, "Initialize failed");

    callback->SetTest(2);
    hResult = shellMenu->SetShellFolder(shellFolder, NULL, NULL, 0);
    test_S_OK(hResult, "SetShellFolder failed");

    callback->SetTest(3);
    hResult = shellMenu->SetMenu(hmenu, hWndParent, SMSET_TOP);
    test_S_OK(hResult, "SetMenu failed");

    hResult = menuWithSite->SetSite(dummyWindow);
    test_S_OK(hResult, "SetSite failed");

    callback->SetTest(4);
    hResult = dockingMenu->ShowDW(TRUE);
    test_HRES(hResult, S_FALSE, "ShowDW failed");
}

void test_CShellMenu_with_DeskBar(IShellFolder *shellFolder, HMENU hmenu)
{
    HRESULT hResult;
    IShellMenu* shellMenu;
    IDockingWindow* dockingMenu;
    IObjectWithSite *menuWithSite;
    IMenuPopup* menuPopup;
    IBandSite* bandSite;

    /* Create the tree objects and query the nescesary interfaces */
    BOOL bCreated = CreateCShellMenu(&shellMenu, &dockingMenu, &menuWithSite);
    hResult = CoCreateInstance(CLSID_MenuDeskBar, NULL, CLSCTX_INPROC_SERVER, IID_IMenuPopup, reinterpret_cast<void **>(&menuPopup));
    test_S_OK(hResult, "Failed to instantiate CLSID_MenuDeskBar");
    hResult = CoCreateInstance(CLSID_MenuBandSite, NULL, CLSCTX_INPROC_SERVER, IID_IBandSite, reinterpret_cast<void **>(&bandSite));
    test_S_OK(hResult, "Failed to instantiate CLSID_MenuBandSite");
    if (!bCreated || !menuPopup || !bandSite)
    {
        skip("failed to create MenuBandSite object\n");
        return;
    }

    /* Create the popup menu */
    hResult = shellMenu->Initialize(NULL, 0, ANCESTORDEFAULT, SMINIT_TOPLEVEL|SMINIT_VERTICAL);
    test_S_OK(hResult, "Initialize failed");
    hResult = shellMenu->SetMenu( hmenu, NULL, SMSET_TOP);
    test_S_OK(hResult, "SetMenu failed");
    hResult = menuPopup->SetClient(bandSite);
    test_S_OK(hResult, "SetClient failed");
    hResult = bandSite->AddBand(shellMenu);
    test_S_OK(hResult, "AddBand failed");

    /* Show the popum menu */
    POINTL p = {10,10};
    hResult = menuPopup->Popup(&p, NULL, 0);
    test_HRES(hResult, S_FALSE, "Popup failed");

    HWND hWndToolbar, hWndToplevel;

    /* Ensure that the created windows are correct */
    hResult = dockingMenu->GetWindow(&hWndToolbar);
    test_S_OK(hResult, "GetWindow failed");
    ok(hWndToolbar != NULL, "GetWindow should return a window\n");

    hResult = menuPopup->GetWindow(&hWndToplevel);
    test_S_OK(hResult, "GetWindow failed");
    ok(hWndToolbar != NULL, "GetWindow should return a window\n");

    HWND hwndRealParent = GetParent(hWndToolbar);
    ok(GetParent(hwndRealParent) == hWndToplevel, "Wrong parent\n");
    ok(CheckWindowClass(hWndToolbar, L"ToolbarWindow32"), "Wrong class\n");
    ok(CheckWindowClass(hwndRealParent, L"MenuSite"), "Wrong class\n");
    ok(CheckWindowClass(hWndToplevel, L"BaseBar"), "Wrong class\n");

    ok(GetAncestor (hWndToplevel, GA_PARENT) == GetDesktopWindow(), "Expected the BaseBar window to be top level\n");
}

static void TestDesktopNetworkFind()
{
    CComHeapPtr<ITEMIDLIST> network;
    HRESULT hr = SHGetSpecialFolderLocation(NULL, CSIDL_NETWORK, &network);
    ok(hr == S_OK && network, "Getting the desktop Network item returned %#lx\n", hr);
    if (hr != S_OK || !network)
        return;

    CComPtr<IShellFolder> desktop;
    hr = SHGetDesktopFolder(&desktop);
    ok(hr == S_OK && desktop, "SHGetDesktopFolder returned %#lx\n", hr);
    if (hr != S_OK || !desktop)
        return;

    CComPtr<IContextMenu> context;
    PCUITEMID_CHILD item = ILFindLastID(network);
    hr = desktop->GetUIObjectOf(NULL, 1, &item, IID_IContextMenu, NULL, reinterpret_cast<void **>(&context));
    ok(hr == S_OK && context, "Getting the Network context menu returned %#lx\n", hr);
    if (hr != S_OK || !context)
        return;

    HMENU menu = CreatePopupMenu();
    ok(menu != NULL, "Expected a popup menu\n");
    if (!menu)
        return;

    hr = context->QueryContextMenu(menu, 0, 1, 0x7fff, CMF_NORMAL);
    ok(SUCCEEDED(hr), "QueryContextMenu returned %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        UINT open = 0, find = 0;
        const int count = GetMenuItemCount(menu);
        for (int i = 0; i < count; ++i)
        {
            WCHAR label[128];
            if (!GetMenuStringW(menu, i, label, _countof(label), MF_BYPOSITION))
                continue;

            WCHAR *out = label;
            for (const WCHAR *in = label; *in && *in != L'\t'; ++in)
                if (*in != L'&')
                    *out++ = *in;
            *out = 0;
            if (!lstrcmpiW(label, L"Open"))
                ++open;
            if (!lstrcmpiW(label, L"Find") || !lstrcmpiW(label, L"Search"))
                ++find;
        }
        ok(open == 1, "Expected one Open entry, found %u\n", open);
        ok(find == 0, "Expected no Find or Search entry, found %u\n", find);
    }
    DestroyMenu(menu);
}

class CEmptyList : public CUnknownBase<IEnumIDList>
{
protected:
    const QITAB* GetQITab() override
    {
        static const QITAB tab[] = {{ &IID_IEnumIDList, OFFSETOFCLASS(IEnumIDList, CEmptyList) }, {0}};
        return tab;
    }

public:
    CEmptyList() : CUnknownBase(false, 1)
    {
    }

    STDMETHOD(Next)(ULONG, PITEMID_CHILD *, ULONG *fetched) override
    {
        if (fetched)
            *fetched = 0;
        return S_FALSE;
    }

    STDMETHOD(Skip)(ULONG) override
    {
        return S_FALSE;
    }

    STDMETHOD(Reset)() override
    {
        return S_OK;
    }

    STDMETHOD(Clone)(IEnumIDList **) override
    {
        return E_NOTIMPL;
    }
};

class CEmptyFolder : public CUnknownBase<IShellFolder>
{
protected:
    const QITAB* GetQITab() override
    {
        static const QITAB tab[] = {{ &IID_IShellFolder, OFFSETOFCLASS(IShellFolder, CEmptyFolder) }, {0}};
        return tab;
    }

public:
    UINT m_nullItems = 0;
    CEmptyList m_list;

    CEmptyFolder() : CUnknownBase(false, 1)
    {
    }

    HRESULT CountNullItems(UINT count, PCUITEMID_CHILD_ARRAY items)
    {
        for (UINT i = 0; i < count; i++)
            m_nullItems += !items[i];
        return E_INVALIDARG;
    }

    STDMETHOD(ParseDisplayName)(HWND, LPBC, LPWSTR, ULONG *, PIDLIST_RELATIVE *, ULONG *) override
    {
        return E_NOTIMPL;
    }

    STDMETHOD(EnumObjects)(HWND, SHCONTF, IEnumIDList **list) override
    {
        m_list.AddRef();
        *list = &m_list;
        return S_OK;
    }

    STDMETHOD(BindToObject)(PCUIDLIST_RELATIVE, LPBC, REFIID, void **) override
    {
        return E_NOTIMPL;
    }

    STDMETHOD(BindToStorage)(PCUIDLIST_RELATIVE, LPBC, REFIID, void **) override
    {
        return E_NOTIMPL;
    }

    STDMETHOD(CompareIDs)(LPARAM, PCUIDLIST_RELATIVE, PCUIDLIST_RELATIVE) override
    {
        return E_NOTIMPL;
    }

    STDMETHOD(CreateViewObject)(HWND, REFIID, void **) override
    {
        return E_NOTIMPL;
    }

    STDMETHOD(GetAttributesOf)(UINT count, PCUITEMID_CHILD_ARRAY items, SFGAOF *) override
    {
        return CountNullItems(count, items);
    }

    STDMETHOD(GetUIObjectOf)(HWND, UINT count, PCUITEMID_CHILD_ARRAY items, REFIID, UINT *, void **) override
    {
        return CountNullItems(count, items);
    }

    STDMETHOD(GetDisplayNameOf)(PCUITEMID_CHILD, SHGDNF, STRRET *) override
    {
        return E_NOTIMPL;
    }

    STDMETHOD(SetNameOf)(HWND, PCUITEMID_CHILD, LPCWSTR, SHGDNF, PITEMID_CHILD *) override
    {
        return E_NOTIMPL;
    }
};

static void TestEmptyLine(HWND toolbar, const CEmptyFolder &folder)
{
    const UINT changeTrackedItem = WM_APP + 42, hotTrackTimer = 1;
    WCHAR text[128] = L"";
    TBBUTTON button = { 0 };
    int count = (int)SendMessageW(toolbar, TB_BUTTONCOUNT, 0, 0);

    ok(folder.m_nullItems == 0, "Filling the menu asked the folder about %u items that do not exist\n",
       folder.m_nullItems);
    if (!IsReactOS())
    {
        ok(count == 0, "The empty menu has %d lines\n", count);
        return;
    }

    ok(count == 1, "The empty menu has %d lines\n", count);
    if (count != 1 || !SendMessageW(toolbar, TB_GETBUTTON, 0, (LPARAM)&button))
    {
        ok(count != 1, "The line of the empty menu could not be read\n");
        return;
    }
    ok((button.fsState & TBSTATE_ENABLED) != 0, "The empty line is disabled, state %#x\n", button.fsState);
    count = (int)SendMessageW(toolbar, TB_GETBUTTONTEXTW, button.idCommand, 0);
    ok(count > 0 && count < (int)_countof(text), "The text of the empty line has %d characters\n", count);
    if (count > 0 && count < (int)_countof(text))
    {
        SendMessageW(toolbar, TB_GETBUTTONTEXTW, button.idCommand, (LPARAM)text);
        trace("The empty line is %s\n", wine_dbgstr_w(text));
    }

    /* LiberNT's own messages for a pointer that rests on the line */
    SendMessageW(toolbar, changeTrackedItem, 0, MAKELPARAM(FALSE, TRUE));
    SendMessageW(toolbar, WM_TIMER, hotTrackTimer, 0);
    ok(folder.m_nullItems == 0, "Resting on the empty line asked the folder about %u items that do not exist\n",
       folder.m_nullItems);
}

/* The "(Empty)" line of a menu without items stands for no item of the folder */
START_TEST(MenuBandEmptyFolder)
{
    HRESULT initialization = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    HWND parent = CreateWindowExW(0, L"EDIT", NULL, WS_POPUP, 0, 0, 200, 200, NULL, NULL, GetModuleHandleW(NULL), NULL);
    CEmptyFolder folder;
    CDummyWindow *site = NULL;
    IShellMenu *menu = NULL;
    IDockingWindow *window = NULL;
    IObjectWithSite *withSite = NULL;
    HWND toolbar = NULL;
    BOOL shown = FALSE;
    HRESULT hr;

    ok(SUCCEEDED(initialization), "CoInitializeEx returned 0x%lx\n", initialization);
    ok(parent != NULL, "No parent window: %lu\n", GetLastError());
    if (FAILED(initialization) || !parent)
        goto cleanup;
    site = new CDummyWindow(parent);
    site->AddRef();

    hr = CoCreateInstance(CLSID_MenuBand, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&menu));
    ok_hr(hr, S_OK);
    if (hr != S_OK)
        goto cleanup;
    hr = menu->QueryInterface(IID_PPV_ARGS(&window));
    ok_hr(hr, S_OK);
    if (hr != S_OK)
        goto cleanup;
    hr = menu->QueryInterface(IID_PPV_ARGS(&withSite));
    ok_hr(hr, S_OK);
    if (hr != S_OK)
        goto cleanup;

    hr = menu->Initialize(NULL, 0, ANCESTORDEFAULT, SMINIT_TOPLEVEL | SMINIT_VERTICAL);
    ok_hr(hr, S_OK);
    if (hr != S_OK)
        goto cleanup;
    hr = menu->SetShellFolder(&folder, NULL, NULL, 0);
    ok_hr(hr, S_OK);
    if (hr != S_OK)
        goto cleanup;
    hr = withSite->SetSite(site);
    ok_hr(hr, S_OK);
    if (hr != S_OK)
        goto cleanup;
    hr = window->ShowDW(TRUE);
    ok_hr(hr, S_FALSE);
    shown = SUCCEEDED(hr);
    if (!shown)
        goto cleanup;
    hr = window->GetWindow(&toolbar);
    ok_hr(hr, S_OK);
    ok(toolbar != NULL, "The menu has no window\n");
    if (hr != S_OK || !toolbar)
        goto cleanup;

    if (CheckWindowClass(toolbar, TOOLBARCLASSNAMEW))
        TestEmptyLine(toolbar, folder);
    else
        win_skip("The menu is not a toolbar\n");

cleanup:
    if (shown)
        window->CloseDW(0);
    if (withSite)
    {
        withSite->SetSite(NULL);
        withSite->Release();
    }
    if (window)
        window->Release();
    if (menu)
        menu->Release();
    if (site)
        site->Release();
    if (parent)
        DestroyWindow(parent);
    if (SUCCEEDED(initialization))
        CoUninitialize();
}

START_TEST(DesktopNetworkFind)
{
    if (PRIMARYLANGID(GetUserDefaultUILanguage()) != LANG_ENGLISH)
    {
        skip("The Network menu labels are checked on an English desktop\n");
        return;
    }
    const HRESULT hr = OleInitialize(NULL);
    ok(SUCCEEDED(hr), "OleInitialize returned %#lx\n", hr);
    if (FAILED(hr))
        return;
    TestDesktopNetworkFind();
    OleUninitialize();
}

START_TEST(menu)
{
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    IShellFolder *shellFolder;
    HRESULT hResult;
    hResult = SHGetDesktopFolder(&shellFolder);
    test_S_OK(hResult, "SHGetDesktopFolder failed");

    HMENU hSubMenu = CreatePopupMenu();
    AppendMenuW(hSubMenu, 0,0, L"Submenu item1");
    AppendMenuW(hSubMenu, 0,0, L"Submenu item2");
    HMENU hmenu = CreatePopupMenu();
    AppendMenuW(hmenu, 0,0, L"test");
    AppendMenuW(hmenu, 0,1, L"test1");
    MENUITEMINFOW iteminfo = {0};
    iteminfo.cbSize = sizeof(iteminfo);
    iteminfo.hSubMenu = hSubMenu;
    iteminfo.fMask = MIIM_STRING | MIIM_SUBMENU;
    iteminfo.dwTypeData = const_cast<LPWSTR>(L"submenu");
    iteminfo.cch = 7;
    InsertMenuItemW(hmenu, 0, TRUE, &iteminfo);

    test_CShellMenu_params();
    test_CShellMenu();
    test_CShellMenu_callbacks(shellFolder, hmenu);
    test_CShellMenu_with_DeskBar(shellFolder, hmenu);
}

START_TEST(ShellMergeMenusBitmap)
{
    HMENU source = CreatePopupMenu(), target = CreatePopupMenu();
    HBITMAP bitmap = CreateBitmap(16, 16, 1, 32, NULL);
    MENUITEMINFOW item = { sizeof(item) };
    WCHAR text[32] = L"";

    ok(source && target && bitmap, "Setup failed\n");
    item.fMask = MIIM_ID | MIIM_STRING | MIIM_BITMAP;
    item.wID = 1;
    item.dwTypeData = const_cast<LPWSTR>(L"Item");
    item.hbmpItem = bitmap;
    ok(InsertMenuItemW(source, 0, TRUE, &item), "InsertMenuItemW failed\n");
    Shell_MergeMenus(target, source, 0, 100, 0x7FFF, 0);
    ok_int(GetMenuItemCount(target), 1);

    ZeroMemory(&item, sizeof(item));
    item.cbSize = sizeof(item);
    item.fMask = MIIM_ID | MIIM_STRING | MIIM_BITMAP;
    item.dwTypeData = text;
    item.cch = _countof(text);
    ok(GetMenuItemInfoW(target, 0, TRUE, &item), "GetMenuItemInfoW failed\n");
    ok_int(item.wID, 101);
    ok_wstr(text, L"Item");
    ok_ptr(item.hbmpItem, bitmap);

    DestroyMenu(source);
    DestroyMenu(target);
    DeleteObject(bitmap);
}

START_TEST(StaticVerbIcon)
{
    static const WCHAR verbKey[] = L".lntverbicon\\shell\\lntverbicon";
    WCHAR icon[MAX_PATH + 8], path[MAX_PATH];
    HKEY key;
    HRESULT init = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    if (RegCreateKeyExW(HKEY_CLASSES_ROOT, L".lntverbicon\\shell\\lntverbicon\\command", 0, NULL, 0, KEY_WRITE, NULL,
                        &key, NULL) != ERROR_SUCCESS)
    {
        skip("Cannot register the test class\n");
        return;
    }
    RegSetValueExW(key, NULL, 0, REG_SZ, (const BYTE *)L"cmd.exe /c rem", sizeof(L"cmd.exe /c rem"));
    RegCloseKey(key);
    GetSystemDirectoryW(icon, MAX_PATH);
    lstrcatW(icon, L"\\shell32.dll,0");
    ok_long(RegSetKeyValueW(HKEY_CLASSES_ROOT, verbKey, L"Icon", REG_SZ, icon, (lstrlenW(icon) + 1) * sizeof(WCHAR)),
            ERROR_SUCCESS);

    GetTempPathW(_countof(path), path);
    lstrcatW(path, L"verbicon.lntverbicon");
    HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(file != INVALID_HANDLE_VALUE, "CreateFileW failed\n");
    CloseHandle(file);

    {
        CComHeapPtr<ITEMIDLIST_ABSOLUTE> pidl;
        CComPtr<IShellFolder> folder;
        CComPtr<IContextMenu> contextMenu;
        PCUITEMID_CHILD child = NULL;
        HMENU menu = CreatePopupMenu();
        BOOL found = FALSE;

        ok_hr(SHParseDisplayName(path, NULL, &pidl, 0, NULL), S_OK);
        ok_hr(SHBindToParent(pidl, IID_IShellFolder, (void **)&folder, &child), S_OK);
        if (folder)
            ok_hr(folder->GetUIObjectOf(NULL, 1, &child, IID_IContextMenu, NULL, (void **)&contextMenu), S_OK);
        if (contextMenu)
        {
            HRESULT hr = contextMenu->QueryContextMenu(menu, 0, 1, 0x7FFF, CMF_NORMAL);
            ok(SUCCEEDED(hr), "QueryContextMenu returned 0x%lx\n", hr);
            for (int i = 0; i < GetMenuItemCount(menu); i++)
            {
                MENUITEMINFOW item = { sizeof(item), MIIM_ID | MIIM_FTYPE | MIIM_BITMAP };
                WCHAR verb[64] = L"";

                if (!GetMenuItemInfoW(menu, i, TRUE, &item) || (item.fType & MFT_SEPARATOR) || item.wID < 1 ||
                    FAILED(contextMenu->GetCommandString(item.wID - 1, GCS_VERBW, NULL, (LPSTR)verb, _countof(verb))) ||
                    lstrcmpiW(verb, L"lntverbicon"))
                {
                    continue;
                }
                found = TRUE;
                ok(item.hbmpItem != NULL, "The verb with an Icon value has no bitmap\n");
            }
        }
        ok(found, "The test verb is not in the menu\n");
        DestroyMenu(menu);
    }

    DeleteFileW(path);
    SHDeleteKeyW(HKEY_CLASSES_ROOT, L".lntverbicon");
    if (SUCCEEDED(init))
        CoUninitialize();
}

struct StartButtonMenuObservation
{
    DWORD shellProcess;
    BOOL recognized;
    UINT exploreAllUsers;
};

static void StripMenuMnemonic(WCHAR *caption)
{
    WCHAR *out = caption;
    for (const WCHAR *in = caption; *in && *in != L'\t'; ++in)
        if (*in != L'&')
            *out++ = *in;
    *out = 0;
}

static BOOL CALLBACK ReadStartButtonMenu(HWND window, LPARAM parameter)
{
    StartButtonMenuObservation *observation = reinterpret_cast<StartButtonMenuObservation *>(parameter);
    DWORD process = 0;
    GetWindowThreadProcessId(window, &process);
    WCHAR className[16];
    if (process != observation->shellProcess || !IsWindowVisible(window) ||
        !GetClassNameW(window, className, _countof(className)) || lstrcmpW(className, L"#32768"))
        return TRUE;

    DWORD_PTR result = 0;
    if (!SendMessageTimeoutW(window, MN_GETHMENU, 0, 0, SMTO_ABORTIFHUNG, 250, &result) || !result)
        return TRUE;

    HMENU menu = reinterpret_cast<HMENU>(result);
    BOOL hasFileExplorer = FALSE, hasOpenAllUsers = FALSE, hasRun = FALSE;
    UINT exploreAllUsers = 0;
    int count = GetMenuItemCount(menu);
    for (int i = 0; i < count; ++i)
    {
        WCHAR caption[128];
        if (!GetMenuStringW(menu, i, caption, _countof(caption), MF_BYPOSITION))
            continue;
        StripMenuMnemonic(caption);
        hasFileExplorer |= !lstrcmpiW(caption, L"File Explorer");
        hasOpenAllUsers |= !lstrcmpiW(caption, L"Open All Users");
        hasRun |= !lstrcmpiW(caption, L"Run");
        if (!lstrcmpiW(caption, L"Explore All Users"))
            ++exploreAllUsers;
    }

    if (!(hasOpenAllUsers || (hasFileExplorer && hasRun)))
        return TRUE;
    observation->recognized = TRUE;
    observation->exploreAllUsers = exploreAllUsers;
    return FALSE;
}


static BOOL ContainsAutomationName(IUIAutomation *automation, IUIAutomationElement *menu, PCWSTR name)
{
    VARIANT value = {};
    V_VT(&value) = VT_BSTR;
    V_BSTR(&value) = SysAllocString(name);
    if (!V_BSTR(&value))
        return FALSE;
    CComPtr<IUIAutomationCondition> named;
    HRESULT result = automation->CreatePropertyCondition(UIA_NamePropertyId, value, &named);
    VariantClear(&value);
    if (FAILED(result))
        return FALSE;

    CComPtr<IUIAutomationElement> match;
    return SUCCEEDED(menu->FindFirst(TreeScope_Descendants, named, &match)) && match;
}

static BOOL ReadFocusedStartMenu(IUIAutomation *automation, StartButtonMenuObservation *observation)
{
    CComPtr<IUIAutomationElement> element;
    CComPtr<IUIAutomationTreeWalker> walker;
    if (FAILED(automation->GetFocusedElement(&element)) ||
        FAILED(automation->get_ControlViewWalker(&walker)) || !walker)
        return FALSE;

    for (UINT depth = 0; element && depth < 4; ++depth)
    {
        int type;
        if (SUCCEEDED(element->get_CurrentControlType(&type)) && type == UIA_MenuControlTypeId &&
            ContainsAutomationName(automation, element, L"File Explorer") &&
            ContainsAutomationName(automation, element, L"Run"))
        {
            observation->recognized = TRUE;
            observation->exploreAllUsers = ContainsAutomationName(automation, element, L"Explore All Users");
            return TRUE;
        }
        CComPtr<IUIAutomationElement> parent;
        walker->GetParentElement(element, &parent);
        element = parent;
    }
    return FALSE;
}

START_TEST(StartButtonExplorerMenu)
{
    if (!winetest_interactive || PRIMARYLANGID(GetUserDefaultUILanguage()) != LANG_ENGLISH)
    {
        skip("Run on an isolated English desktop with the Start button context menu available\n");
        return;
    }

    StartButtonMenuObservation observation = {};
    HWND shell = GetShellWindow();
    if (shell)
        GetWindowThreadProcessId(shell, &observation.shellProcess);
    ok(observation.shellProcess != 0, "Expected a desktop shell process\n");
    if (!observation.shellProcess)
        return;

    trace("Open the Start button's context menu. Leave it visible until this test finishes.\n");
    fflush(stdout);
    HRESULT initialization = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    CComPtr<IUIAutomation> automation;
    if (SUCCEEDED(initialization))
        CoCreateInstance(__uuidof(CUIAutomation), NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&automation));
    ULONGLONG started = GetTickCount64();
    do
    {
        EnumWindows(ReadStartButtonMenu, reinterpret_cast<LPARAM>(&observation));
        if (observation.recognized || (automation && ReadFocusedStartMenu(automation, &observation)))
            break;
        Sleep(60);
    } while (GetTickCount64() - started < 120000);

    automation.Release();
    if (SUCCEEDED(initialization))
        CoUninitialize();

    ok(observation.recognized, "Did not observe the shell's Start button context menu\n");
    if (observation.recognized)
        ok(observation.exploreAllUsers == 0, "Explore All Users appears %u time(s)\n", observation.exploreAllUsers);
}
