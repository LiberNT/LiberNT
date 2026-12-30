/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test how the expand button of a folder follows changes in the namespace tree control
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelltest.h"
#include <commctrl.h>
#include <shellutils.h>
#include <strsafe.h>

#define WM_LISTENER (WM_APP + 1)
#define MAX_ROUNDS  2000

static UINT s_Heard;

static LRESULT CALLBACK HostProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (msg == WM_LISTENER)
    {
        s_Heard++;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static BOOL CALLBACK FindTreeProc(HWND hwnd, LPARAM lParam)
{
    WCHAR name[64];

    if (!GetClassNameW(hwnd, name, _countof(name)) || lstrcmpiW(name, WC_TREEVIEWW))
        return TRUE;
    *(HWND *)lParam = hwnd;
    return FALSE;
}

/* Every round ends when the listener hears a notification that was sent after the tested one */
static BOOL NextRound(PCWSTR marker)
{
    UINT heard = s_Heard;
    MSG msg;

    SHChangeNotify(SHCNE_ATTRIBUTES, SHCNF_PATHW | SHCNF_FLUSH, marker, NULL);
    while (s_Heard == heard)
    {
        if (GetMessageW(&msg, NULL, 0, 0) <= 0)
            return FALSE;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return TRUE;
}

static BOOL HasButton(HWND tree)
{
    TVITEMW item = {};

    item.mask = TVIF_CHILDREN;
    item.hItem = TreeView_GetRoot(tree);
    return item.hItem && SendMessageW(tree, TVM_GETITEMW, 0, (LPARAM)&item) && item.cChildren;
}

static BOOL HasChild(HWND tree)
{
    HTREEITEM root = TreeView_GetRoot(tree);

    return root && TreeView_GetChild(tree, root);
}

static BOOL WaitFor(BOOL (*check)(HWND), HWND tree, BOOL wanted, PCWSTR marker)
{
    for (UINT i = 0; i < MAX_ROUNDS; i++)
    {
        if (!NextRound(marker))
            return FALSE;
        if (check(tree) == wanted)
        {
            trace("Seen after %u rounds\n", i + 1);
            return TRUE;
        }
    }
    return FALSE;
}

static const struct
{
    PCSTR Name;
    LONG Event;
    BOOL Filled;
    BOOL Expand;
} Cases[] =
{
    { "MKDIR in an expanded empty folder", SHCNE_MKDIR, FALSE, TRUE },
    { "UPDATEDIR of an expanded empty folder", SHCNE_UPDATEDIR, FALSE, TRUE },
    { "RENAMEFOLDER into an expanded empty folder", SHCNE_RENAMEFOLDER, FALSE, TRUE },
    { "MKDIR in a collapsed empty folder", SHCNE_MKDIR, FALSE, FALSE },
    { "RMDIR in a collapsed folder", SHCNE_RMDIR, TRUE, FALSE },
    { "UPDATEDIR of a collapsed folder", SHCNE_UPDATEDIR, TRUE, FALSE },
    { "RENAMEFOLDER out of a collapsed folder", SHCNE_RENAMEFOLDER, TRUE, FALSE },
};

static void Notify(LONG event, PCWSTR folder, PCWSTR from, PCWSTR to)
{
    if (event == SHCNE_UPDATEDIR)
        SHChangeNotify(event, SHCNF_PATHW | SHCNF_FLUSH, folder, NULL);
    else
        SHChangeNotify(event, SHCNF_PATHW | SHCNF_FLUSH, from, event == SHCNE_RENAMEFOLDER ? to : NULL);
}

static void TestButton(HWND host, PCWSTR folder, PCWSTR child, PCWSTR outside, UINT index)
{
    CComPtr<INameSpaceTreeControl> control;
    CComPtr<IShellItem> item;
    RECT rc = { 0, 0, 300, 200 };
    LONG event = Cases[index].Event;
    BOOL filled = Cases[index].Filled;
    HWND tree = NULL;
    BOOL moved;
    HRESULT hr;

    winetest_push_context("%s", Cases[index].Name);
    if (filled)
        ok(CreateDirectoryW(child, NULL), "The child could not be created: %lu\n", GetLastError());
    else if (event == SHCNE_RENAMEFOLDER)
        ok(CreateDirectoryW(outside, NULL), "The other folder could not be created: %lu\n", GetLastError());
    hr = SHCreateItemFromParsingName(folder, NULL, IID_PPV_ARG(IShellItem, &item));
    ok_hex(hr, S_OK);
    if (SUCCEEDED(hr))
        hr = CoCreateInstance(CLSID_NamespaceTreeControl, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(INameSpaceTreeControl, &control));
    ok_hex(hr, S_OK);
    if (SUCCEEDED(hr))
        hr = control->Initialize(host, &rc, NSTCS_HASEXPANDOS);
    ok_hex(hr, S_OK);
    if (SUCCEEDED(hr))
        hr = control->AppendRoot(item, SHCONTF_FOLDERS, NSTCRS_VISIBLE, NULL);
    ok_hex(hr, S_OK);
    EnumChildWindows(host, FindTreeProc, (LPARAM)&tree);
    ok(tree != NULL, "The control has no tree view\n");
    if (SUCCEEDED(hr) && tree)
    {
        if (Cases[index].Expand)
            ok_hex(control->SetItemState(item, NSTCIS_EXPANDED, NSTCIS_EXPANDED), S_OK);
        ok(WaitFor(HasButton, tree, filled, folder), "The folder has %s expand button at first\n", filled ? "no" : "an");
        if (event == SHCNE_RENAMEFOLDER)
            moved = filled ? MoveFileW(child, outside) : MoveFileW(outside, child);
        else
            moved = filled ? RemoveDirectoryW(child) : CreateDirectoryW(child, NULL);
        ok(moved, "The child could not be changed: %lu\n", GetLastError());
        Notify(event, folder, event == SHCNE_RENAMEFOLDER && !filled ? outside : child, filled ? outside : child);
        ok(WaitFor(HasButton, tree, !filled, folder), "The folder has %s expand button after the change\n", filled ? "an" : "no");
        if (!filled)
        {
            ok_hex(control->SetItemState(item, NSTCIS_EXPANDED, NSTCIS_EXPANDED), S_OK);
            ok(WaitFor(HasChild, tree, TRUE, folder), "The child is not listed\n");
        }
    }
    if (control)
        control->RemoveAllRoots();
    control.Release();
    while (HWND window = GetWindow(host, GW_CHILD))
        DestroyWindow(window);
    RemoveDirectoryW(child);
    RemoveDirectoryW(outside);
    winetest_pop_context();
}

enum REACTION { Nothing, RemoveRoots, RebuildRoots, DestroyTree, ReleaseTree, DestroyAndReleaseTree };

/* An item that changes the tree while the tree asks for its attributes */
class CReactingItem : public IShellItem
{
    LONG m_Refs;
    CComPtr<IShellItem> m_Item;

public:
    REACTION m_Reaction;
    HRESULT m_Failure;
    UINT m_Calls;
    INameSpaceTreeControl *m_Control;
    HWND m_Host;

    CReactingItem(IShellItem *Item, HWND Host) : m_Refs(1), m_Item(Item), m_Reaction(Nothing), m_Failure(S_OK),
        m_Calls(0), m_Control(NULL), m_Host(Host) { }
    virtual ~CReactingItem() { }

    STDMETHOD(QueryInterface)(REFIID riid, void **ppv) override
    {
        if (riid != IID_IUnknown && riid != IID_IShellItem)
            return m_Item->QueryInterface(riid, ppv);
        *ppv = static_cast<IShellItem *>(this);
        AddRef();
        return S_OK;
    }
    STDMETHOD_(ULONG, AddRef)() override
    {
        return InterlockedIncrement(&m_Refs);
    }
    STDMETHOD_(ULONG, Release)() override
    {
        ULONG Refs = InterlockedDecrement(&m_Refs);
        if (!Refs)
            delete this;
        return Refs;
    }
    STDMETHOD(BindToHandler)(IBindCtx *pbc, REFGUID bhid, REFIID riid, void **ppv) override
    {
        return m_Item->BindToHandler(pbc, bhid, riid, ppv);
    }
    STDMETHOD(GetParent)(IShellItem **ppsi) override
    {
        return m_Item->GetParent(ppsi);
    }
    STDMETHOD(GetDisplayName)(SIGDN sigdnName, LPWSTR *ppszName) override
    {
        return m_Item->GetDisplayName(sigdnName, ppszName);
    }
    STDMETHOD(Compare)(IShellItem *psi, SICHINTF hint, int *piOrder) override
    {
        return m_Item->Compare(psi, hint, piOrder);
    }
    STDMETHOD(GetAttributes)(SFGAOF sfgaoMask, SFGAOF *psfgaoAttribs) override
    {
        REACTION Reaction = m_Reaction;

        m_Reaction = Nothing;
        m_Calls++;
        if (FAILED(m_Failure))
            return m_Failure;
        if (Reaction == RemoveRoots || Reaction == RebuildRoots)
            m_Control->RemoveAllRoots();
        if (Reaction == RebuildRoots)
            m_Control->AppendRoot(this, SHCONTF_FOLDERS, NSTCRS_VISIBLE, NULL);
        if (Reaction == DestroyTree || Reaction == DestroyAndReleaseTree)
            DestroyWindow(GetWindow(m_Host, GW_CHILD));
        if (Reaction == ReleaseTree || Reaction == DestroyAndReleaseTree)
        {
            m_Control->Release();
            m_Control = NULL;
        }
        return m_Item->GetAttributes(sfgaoMask, psfgaoAttribs);
    }
};

static void TestReaction(HWND host, PCWSTR folder, PCWSTR child, REACTION reaction)
{
    WCHAR second[MAX_PATH];
    CComPtr<IShellItem> item;
    RECT rc = { 0, 0, 300, 200 };
    HRESULT hr;

    winetest_push_context("Reaction %d", reaction);
    StringCchPrintfW(second, _countof(second), L"%s2", child);
    hr = SHCreateItemFromParsingName(folder, NULL, IID_PPV_ARG(IShellItem, &item));
    ok_hex(hr, S_OK);
    CReactingItem *reacting = new CReactingItem(item, host);
    if (SUCCEEDED(hr))
        hr = CoCreateInstance(CLSID_NamespaceTreeControl, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(INameSpaceTreeControl, &reacting->m_Control));
    ok_hex(hr, S_OK);
    if (SUCCEEDED(hr))
        hr = reacting->m_Control->Initialize(host, &rc, NSTCS_HASEXPANDOS);
    ok_hex(hr, S_OK);
    if (SUCCEEDED(hr))
        hr = reacting->m_Control->AppendRoot(reacting, SHCONTF_FOLDERS, NSTCRS_VISIBLE, NULL);
    ok_hex(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        ok(NextRound(folder), "The listener is gone\n");
        reacting->m_Reaction = reaction;
        ok(CreateDirectoryW(child, NULL), "The child could not be created: %lu\n", GetLastError());
        Notify(SHCNE_MKDIR, folder, child, NULL);
        ok(NextRound(folder), "The listener is gone\n");
        reacting->m_Reaction = Nothing;
        if (reaction == Nothing)
        {
            UINT calls = reacting->m_Calls;

            ok(CreateDirectoryW(second, NULL), "The second child could not be created: %lu\n", GetLastError());
            Notify(SHCNE_MKDIR, folder, second, NULL);
            ok(NextRound(folder), "The listener is gone\n");
            ok(reacting->m_Calls == calls, "The tree asked %u times about a second child\n", reacting->m_Calls - calls);
            RemoveDirectoryW(second);
        }
    }
    if (reacting->m_Control)
    {
        reacting->m_Control->RemoveAllRoots();
        reacting->m_Control->Release();
    }
    while (HWND window = GetWindow(host, GW_CHILD))
        DestroyWindow(window);
    reacting->Release();
    RemoveDirectoryW(child);
    winetest_pop_context();
}

/* An item that cannot tell its attributes when the tree hears of a change */
static void TestFailure(HWND host, PCWSTR folder, PCWSTR child)
{
    CComPtr<IShellItem> item;
    RECT rc = { 0, 0, 300, 200 };
    HWND tree = NULL;
    HRESULT hr;

    ok(CreateDirectoryW(child, NULL), "The child could not be created: %lu\n", GetLastError());
    hr = SHCreateItemFromParsingName(folder, NULL, IID_PPV_ARG(IShellItem, &item));
    ok_hex(hr, S_OK);
    CReactingItem *reacting = new CReactingItem(item, host);
    if (SUCCEEDED(hr))
        hr = CoCreateInstance(CLSID_NamespaceTreeControl, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(INameSpaceTreeControl, &reacting->m_Control));
    ok_hex(hr, S_OK);
    if (SUCCEEDED(hr))
        hr = reacting->m_Control->Initialize(host, &rc, NSTCS_HASEXPANDOS);
    ok_hex(hr, S_OK);
    if (SUCCEEDED(hr))
        hr = reacting->m_Control->AppendRoot(reacting, SHCONTF_FOLDERS, NSTCRS_VISIBLE, NULL);
    ok_hex(hr, S_OK);
    EnumChildWindows(host, FindTreeProc, (LPARAM)&tree);
    ok(tree != NULL, "The control has no tree view\n");
    if (SUCCEEDED(hr) && tree)
    {
        ok(WaitFor(HasButton, tree, TRUE, folder), "The folder has no expand button at first\n");
        reacting->m_Failure = E_FAIL;
        Notify(SHCNE_UPDATEDIR, folder, NULL, NULL);
        ok(NextRound(folder), "The listener is gone\n");
        ok(HasButton(tree), "The folder lost its expand button\n");
        reacting->m_Failure = S_OK;
        ok(RemoveDirectoryW(child), "The child could not be removed: %lu\n", GetLastError());
        Notify(SHCNE_UPDATEDIR, folder, NULL, NULL);
        ok(WaitFor(HasButton, tree, FALSE, folder), "The folder keeps its expand button\n");
    }
    if (reacting->m_Control)
    {
        reacting->m_Control->RemoveAllRoots();
        reacting->m_Control->Release();
    }
    while (HWND window = GetWindow(host, GW_CHILD))
        DestroyWindow(window);
    reacting->Release();
    RemoveDirectoryW(child);
}

START_TEST(NamespaceTreeNotify)
{
    CComHeapPtr<ITEMIDLIST> pidl;
    WCHAR folder[MAX_PATH], child[MAX_PATH], outside[MAX_PATH];
    WNDCLASSW wc = {};
    SHChangeNotifyEntry entry;
    ULONG id = 0;
    HWND host;
    HRESULT hr;

    hr = OleInitialize(NULL);
    ok(SUCCEEDED(hr), "OleInitialize returned 0x%lx\n", hr);
    if (FAILED(hr))
        return;
    wc.lpfnWndProc = HostProc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"NamespaceTreeNotify";
    RegisterClassW(&wc);
    host = CreateWindowExW(0, wc.lpszClassName, L"Tree", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 400, 300, NULL, NULL, wc.hInstance, NULL);
    ok(host != NULL, "The host window could not be created: %lu\n", GetLastError());
    GetTempPathW(_countof(folder), folder);
    ok(GetLongPathNameW(folder, folder, _countof(folder)) != 0, "The temporary folder has no long name: %lu\n", GetLastError());
    StringCchCatW(folder, _countof(folder), L"LiberNTTreeNotify");
    StringCchPrintfW(child, _countof(child), L"%s\\Child", folder);
    StringCchPrintfW(outside, _countof(outside), L"%sOutside", folder);
    RemoveDirectoryW(outside);
    RemoveDirectoryW(child);
    RemoveDirectoryW(folder);
    ok(CreateDirectoryW(folder, NULL), "%ls could not be created: %lu\n", folder, GetLastError());
    hr = SHParseDisplayName(folder, NULL, &pidl, 0, NULL);
    ok_hex(hr, S_OK);
    if (host && SUCCEEDED(hr))
    {
        entry.pidl = pidl;
        entry.fRecursive = FALSE;
        id = SHChangeNotifyRegister(host, SHCNRF_ShellLevel, SHCNE_ATTRIBUTES, WM_LISTENER, 1, &entry);
        ok(id != 0, "The listener could not be registered\n");
    }
    if (id)
    {
        for (UINT i = 0; i < _countof(Cases); i++)
            TestButton(host, folder, child, outside, i);
        for (UINT i = Nothing; i <= DestroyAndReleaseTree; i++)
            TestReaction(host, folder, child, (REACTION)i);
        TestFailure(host, folder, child);
        SHChangeNotifyDeregister(id);
    }
    if (host)
        DestroyWindow(host);
    RemoveDirectoryW(child);
    RemoveDirectoryW(folder);
    OleUninitialize();
}
