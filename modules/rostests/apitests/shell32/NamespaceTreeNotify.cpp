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
        SHChangeNotifyDeregister(id);
    }
    if (host)
        DestroyWindow(host);
    RemoveDirectoryW(child);
    RemoveDirectoryW(folder);
    OleUninitialize();
}
