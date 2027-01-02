/*
 * PROJECT:         ReactOS api tests
 * LICENSE:         LGPLv2.1+ - See COPYING.LIB in the top level directory
 * PURPOSE:         Test for CShellDesktop
 * PROGRAMMER:      Thomas Faber <thomas.faber@reactos.org>
 *                  Mark Jansen
 */

#include "shelltest.h"

#include <ndk/rtlfuncs.h>
#include <stdio.h>
#include <shellutils.h>
#include <shlguid_undoc.h>

// We would normally use S_LESSTHAN and S_GREATERTHAN, but w2k3 returns numbers like 3 and -3...
// So instead we check on the sign bit (compare result is the low word of the hresult).
#define SHORT_SIGN_BIT  0x8000

static
VOID
compare_imp(IShellFolder* psf, LPCITEMIDLIST pidl1, LPCITEMIDLIST pidl2, HRESULT expected)
{
    HRESULT hr;
    _SEH2_TRY
    {
        hr = psf->CompareIDs(0, pidl1, pidl2);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        winetest_ok(0, "Exception %x!\n", (unsigned int)_SEH2_GetExceptionCode());
        hr = HRESULT_FROM_WIN32(RtlNtStatusToDosError(_SEH2_GetExceptionCode()));
    }
    _SEH2_END;
    if (expected == S_LESSTHAN)
        winetest_ok(SUCCEEDED(hr) && (hr & SHORT_SIGN_BIT), "hr = %lx\n", hr);
    else if (expected == S_EQUAL)
        winetest_ok(hr == S_EQUAL, "hr = %lx\n", hr);
    else if (expected == S_GREATERTHAN)
        winetest_ok(SUCCEEDED(hr) && !(hr & SHORT_SIGN_BIT), "hr = %lx\n", hr);
    else
        winetest_ok(hr == expected, "hr = %lx\n", hr);
}

// make the winetest_ok look like it came from the line where the compare function was called, and not from inside the compare_imp function :)
#define compare         (winetest_set_location(__FILE__, __LINE__), 0) ? (void)0 : compare_imp

static
VOID
TestCompareIDList(IShellFolder* psf)
{
    compare(psf, NULL, NULL, E_INVALIDARG);

    CComHeapPtr<ITEMIDLIST> desktop;
    HRESULT hr = SHGetFolderLocation(NULL, CSIDL_DESKTOP, NULL, NULL, &desktop);
    ok(hr == S_OK, "hr = %lx\n", hr);
    compare(psf, desktop, NULL, E_INVALIDARG);
    compare(psf, NULL, desktop, E_INVALIDARG);
    compare(psf, desktop, desktop, S_EQUAL);

    // First check the ordering of some special folders against eachother
    CComHeapPtr<ITEMIDLIST> internet;
    hr = SHGetFolderLocation(NULL, CSIDL_INTERNET, NULL, NULL, &internet);
    ok(hr == S_OK, "hr = %lx\n", hr);
    compare(psf, internet, desktop, S_LESSTHAN);
    compare(psf, desktop, internet, S_GREATERTHAN);

    CComHeapPtr<ITEMIDLIST> programs;
    hr = SHGetFolderLocation(NULL, CSIDL_PROGRAMS, NULL, NULL, &programs);
    ok(hr == S_OK, "hr = %lx\n", hr);
    compare(psf, programs, desktop, S_LESSTHAN);
    compare(psf, desktop, programs, S_GREATERTHAN);
    compare(psf, internet, programs, S_GREATERTHAN);
    compare(psf, programs, internet, S_LESSTHAN);

    // Verify that an idlist retrieved from GetCurFolder is equal to the original one.
    CComPtr<IPersistFolder2> persist;
    hr = psf->QueryInterface(IID_PPV_ARG(IPersistFolder2, &persist));
    ok(hr == S_OK, "hr = %lx\n", hr);
    if (hr == S_OK)
    {
        CComHeapPtr<ITEMIDLIST> cur;
        hr = persist->GetCurFolder(&cur);
        ok(hr == S_OK, "hr = %lx\n", hr);
        compare(psf, cur, desktop, S_EQUAL);
        compare(psf, desktop, cur, S_EQUAL);
    }

    // Compare special folders against full paths
    CComHeapPtr<ITEMIDLIST> dir1, dir2;
    PathToIDList(L"A:\\AAA.AAA", &dir1);
    PathToIDList(L"A:\\ZZZ.ZZZ", &dir2);

    compare(psf, dir1, desktop, S_LESSTHAN);
    compare(psf, desktop, dir1, S_GREATERTHAN);
    compare(psf, dir1, programs, S_LESSTHAN);
    compare(psf, programs, dir1, S_GREATERTHAN);
    compare(psf, dir1, dir1, S_EQUAL);

    compare(psf, dir2, desktop, S_LESSTHAN);
    compare(psf, desktop, dir2, S_GREATERTHAN);
    compare(psf, dir2, programs, S_LESSTHAN);
    compare(psf, programs, dir2, S_GREATERTHAN);
    compare(psf, dir2, dir2, S_EQUAL);

    CComHeapPtr<ITEMIDLIST> dir3, dir4;
    PathToIDList(L"Z:\\AAA.AAA", &dir3);
    PathToIDList(L"Z:\\ZZZ.ZZZ", &dir4);

    compare(psf, dir3, desktop, S_LESSTHAN);
    compare(psf, desktop, dir3, S_GREATERTHAN);
    if (!g_bVista) // Only Vista fails on a default install
    {
        compare(psf, dir3, programs, S_GREATERTHAN);
        compare(psf, programs, dir3, S_LESSTHAN);
    }
    compare(psf, dir3, dir3, S_EQUAL);

    compare(psf, dir4, desktop, S_LESSTHAN);
    compare(psf, desktop, dir4, S_GREATERTHAN);
    if (!g_bVista) // Only Vista fails on a default install
    {
        compare(psf, dir4, programs, S_GREATERTHAN);
        compare(psf, programs, dir4, S_LESSTHAN);
    }
    compare(psf, dir4, dir4, S_EQUAL);

    // Now compare the paths against eachother.
    compare(psf, dir1, dir2, S_LESSTHAN);
    compare(psf, dir2, dir1, S_GREATERTHAN);
    if (!g_bVista) // Only Vista fails on a default install
    {
        compare(psf, dir2, dir3, S_LESSTHAN);
        compare(psf, dir3, dir2, S_GREATERTHAN);
    }
    compare(psf, dir3, dir4, S_LESSTHAN);
    compare(psf, dir4, dir3, S_GREATERTHAN);

    // Check that comparing desktop pidl with another one with another IShellFolder fails
    CComPtr<IShellFolder> psf2;
    hr = psf->BindToObject(programs, NULL, IID_IShellFolder, reinterpret_cast<void**>(&psf2));
    ok(hr == S_OK, "Impossible to bind to Programs pidl");
    if (hr == S_OK)
    {
        // Compare desktop pidl in programs scope should fail since it's relative pidl
        compare(psf2, desktop, programs, E_INVALIDARG);
        compare(psf2, programs, desktop, E_INVALIDARG);
        // For the same reasons, filesystem paths can't be compared with special shell
        // folders that don't have CFSFolder in children
        compare(psf2, dir1, dir2, E_INVALIDARG);
        compare(psf2, dir2, dir1, E_INVALIDARG);
    }
}

static
VOID
TestDesktopFolder(
    _In_ IShellFolder2 *psf2)
{
    HRESULT hr;
    CComPtr<IDropTarget> pdt;
    CComPtr<IDropTarget> pdt_2;
    CComPtr<IContextMenu> pcm;
    CComPtr<IContextMenu> pcm_2;
    CComPtr<IShellView> psv;
    CComPtr<IShellView> psv_2;

    hr = psf2->CreateViewObject(NULL, IID_PPV_ARG(IDropTarget, &pdt));
    ok(hr == S_OK, "hr = %lx\n", hr);

    hr = psf2->CreateViewObject(NULL, IID_PPV_ARG(IDropTarget, &pdt_2));
    ok(hr == S_OK, "hr = %lx\n", hr);
    ok(pdt != pdt_2, "Expected %p != %p\n", static_cast<PVOID>(pdt), static_cast<PVOID>(pdt_2));

    hr = psf2->CreateViewObject(NULL, IID_PPV_ARG(IContextMenu, &pcm));
    ok(hr == S_OK, "hr = %lx\n", hr);

    hr = psf2->CreateViewObject(NULL, IID_PPV_ARG(IContextMenu, &pcm_2));
    ok(hr == S_OK, "hr = %lx\n", hr);
    ok(pcm != pcm_2, "Expected %p != %p\n", static_cast<PVOID>(pcm), static_cast<PVOID>(pcm_2));

    hr = psf2->CreateViewObject(NULL, IID_PPV_ARG(IShellView, &psv));
    ok(hr == S_OK, "hr = %lx\n", hr);

    hr = psf2->CreateViewObject(NULL, IID_PPV_ARG(IShellView, &psv_2));
    ok(hr == S_OK, "hr = %lx\n", hr);
    ok(psv != psv_2, "Expected %p != %p\n", static_cast<PVOID>(psv), static_cast<PVOID>(psv_2));

    STRRET strret;
    hr = psf2->GetDisplayNameOf(NULL, 0, &strret);
    ok(hr == S_OK, "hr = %lx\n", hr);
}

VOID TestInitialize(_In_ IShellFolder *psf)
{
    CComPtr<IPersistFolder2> ppf2;
    HRESULT hr = psf->QueryInterface(IID_PPV_ARG(IPersistFolder2, &ppf2));
    ok(hr == S_OK, "hr = %lx\n", hr);

    /* Create a tiny pidl with no contents */
    LPITEMIDLIST testpidl = (LPITEMIDLIST)SHAlloc(3 * sizeof(WORD));
    testpidl->mkid.cb = 2 * sizeof(WORD);
    *(WORD*)((char*)testpidl + (int)(2 * sizeof(WORD))) = 0;

    hr = ppf2->Initialize(testpidl);
    ok(hr == E_INVALIDARG, "hr = %lx\n", hr);

    //crashes in xp, works on win10
    //hr = ppf2->Initialize(NULL);
    //ok(hr == S_OK, "hr = %lx\n", hr);
    //hr = ppf2->Initialize((LPCITEMIDLIST)0xdeaddead);
    //ok(hr == S_OK, "hr = %lx\n", hr);
    //hr = ppf2->GetCurFolder(NULL);
    //ok(hr == E_INVALIDARG, "hr = %lx\n", hr);

    CComHeapPtr<ITEMIDLIST> pidl;
    hr = ppf2->GetCurFolder(&pidl);
    ok(hr == S_OK, "hr = %lx\n", hr);
    ok(pidl->mkid.cb == 0, "expected empty pidl got cb = %x\n", pidl->mkid.cb);
}

struct DesktopLinkEntry
{
    DesktopLinkEntry *next;
    WCHAR name[MAX_PATH];
};

class DesktopLinkSnapshot
{
    DesktopLinkEntry *first = NULL;

public:
    DesktopLinkSnapshot() = default;
    DesktopLinkSnapshot(const DesktopLinkSnapshot &) = delete;
    DesktopLinkSnapshot &operator=(const DesktopLinkSnapshot &) = delete;

    ~DesktopLinkSnapshot()
    {
        while (first)
        {
            DesktopLinkEntry *entry = first;
            first = entry->next;
            CoTaskMemFree(entry);
        }
    }

    BOOL Add(PCWSTR name)
    {
        DesktopLinkEntry *entry = static_cast<DesktopLinkEntry *>(CoTaskMemAlloc(sizeof(DesktopLinkEntry)));
        if (!entry)
            return FALSE;
        lstrcpynW(entry->name, name, _countof(entry->name));
        entry->next = first;
        first = entry;
        return TRUE;
    }

    BOOL Contains(PCWSTR name) const
    {
        for (const DesktopLinkEntry *entry = first; entry; entry = entry->next)
            if (!lstrcmpiW(entry->name, name))
                return TRUE;
        return FALSE;
    }

    const DesktopLinkEntry *Items() const { return first; }
};

static BOOL SnapshotDesktopLinks(PCWSTR desktopPath, DesktopLinkSnapshot &names)
{
    WCHAR pattern[MAX_PATH];
    if (!PathCombineW(pattern, desktopPath, L"*.lnk"))
        return FALSE;

    WIN32_FIND_DATAW data;
    HANDLE find = FindFirstFileW(pattern, &data);
    if (find == INVALID_HANDLE_VALUE)
        return GetLastError() == ERROR_FILE_NOT_FOUND;

    do
    {
        if (!(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !names.Add(data.cFileName))
        {
            FindClose(find);
            return FALSE;
        }
    } while (FindNextFileW(find, &data));

    DWORD error = GetLastError();
    FindClose(find);
    return error == ERROR_NO_MORE_FILES;
}

static BOOL IsLinkTo(IShellFolder *desktop, PCIDLIST_ABSOLUTE expected, PCWSTR path)
{
    CComPtr<IShellLinkW> link;
    HRESULT hr = CoCreateInstance(CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IShellLinkW, &link));
    if (FAILED(hr))
        return FALSE;

    CComPtr<IPersistFile> file;
    hr = link->QueryInterface(IID_PPV_ARG(IPersistFile, &file));
    if (FAILED(hr) || !file || FAILED(file->Load(path, STGM_READ)))
        return FALSE;

    CComHeapPtr<ITEMIDLIST> target;
    hr = link->GetIDList(&target);
    return SUCCEEDED(hr) && target && desktop->CompareIDs(SHCIDS_CANONICALONLY, expected, target) == S_OK;
}

static UINT FindDesktopLinkVerb(IContextMenu *menu, HMENU popup, UINT first, UINT count)
{
    int items = GetMenuItemCount(popup);
    for (int index = 0; index < items; ++index)
    {
        UINT id = GetMenuItemID(popup, index);
        if (id < first || id - first >= count || (GetMenuState(popup, index, MF_BYPOSITION) & (MF_DISABLED | MF_GRAYED)))
            continue;

        WCHAR verb[64] = L"";
        HRESULT hr = menu->GetCommandString(id - first, GCS_VERBW, NULL,
                                             reinterpret_cast<LPSTR>(verb), _countof(verb));
        if (SUCCEEDED(hr) && !lstrcmpiW(verb, L"link"))
            return id - first;
    }
    return UINT_MAX;
}

static void WaitForDesktopLink()
{
    ULONGLONG end = GetTickCount64() + 4000;
    ULONGLONG now;
    while ((now = GetTickCount64()) < end)
    {
        if (MsgWaitForMultipleObjects(0, NULL, FALSE, static_cast<DWORD>(end - now), QS_ALLINPUT) == WAIT_FAILED)
            break;

        MSG message;
        while (GetTickCount64() < end && PeekMessageW(&message, NULL, 0, 0, PM_REMOVE))
        {
            if (message.message == WM_QUIT)
            {
                PostQuitMessage(static_cast<int>(message.wParam));
                return;
            }
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
}

static void TestDesktopLink(IShellFolder *desktop)
{
    WCHAR desktopPath[MAX_PATH];
    HRESULT hr = SHGetFolderPathW(NULL, CSIDL_DESKTOPDIRECTORY, NULL, SHGFP_TYPE_CURRENT, desktopPath);
    ok(hr == S_OK, "SHGetFolderPathW returned %#lx\n", hr);
    if (hr != S_OK)
        return;

    DesktopLinkSnapshot before;
    BOOL snapshot = SnapshotDesktopLinks(desktopPath, before);
    ok(snapshot, "Could not enumerate desktop links before invoking the command\n");
    if (!snapshot)
        return;

    CComHeapPtr<ITEMIDLIST> computer;
    hr = SHGetSpecialFolderLocation(NULL, CSIDL_DRIVES, &computer);
    ok(hr == S_OK && computer, "CSIDL_DRIVES returned %#lx\n", hr);
    if (FAILED(hr) || !computer)
        return;

    PCUITEMID_CHILD child = computer;
    CComPtr<IContextMenu> menu;
    hr = desktop->GetUIObjectOf(GetConsoleWindow(), 1, &child, IID_IContextMenu, NULL, reinterpret_cast<void **>(&menu));
    ok(SUCCEEDED(hr) && menu, "GetUIObjectOf returned %#lx\n", hr);
    if (FAILED(hr) || !menu)
        return;

    HMENU popup = CreatePopupMenu();
    ok(popup != NULL, "CreatePopupMenu failed: %lu\n", GetLastError());
    if (!popup)
        return;

    const UINT first = 1;
    hr = menu->QueryContextMenu(popup, 0, first, 0x7fff, CMF_NORMAL);
    ok(SUCCEEDED(hr), "QueryContextMenu returned %#lx\n", hr);
    UINT command = SUCCEEDED(hr) ? FindDesktopLinkVerb(menu, popup, first, HRESULT_CODE(hr)) : UINT_MAX;
    DestroyMenu(popup);
    ok(command != UINT_MAX, "No Create shortcut command for This PC\n");
    if (command == UINT_MAX)
        return;

    CMINVOKECOMMANDINFO invoke = { sizeof(invoke) };
    invoke.hwnd = GetConsoleWindow();
    invoke.lpVerb = MAKEINTRESOURCEA(command);
    invoke.nShow = SW_SHOWNORMAL;
    trace("Invoking Create shortcut for This PC (offset %u)\n", command);
    fflush(stdout);
    hr = menu->InvokeCommand(&invoke);
    ok(SUCCEEDED(hr), "InvokeCommand returned %#lx\n", hr);

    if (SUCCEEDED(hr))
        WaitForDesktopLink();

    DesktopLinkSnapshot after;
    snapshot = SnapshotDesktopLinks(desktopPath, after);
    ok(snapshot, "Could not enumerate desktop links after invoking the command\n");
    if (!snapshot)
        return;

    UINT matchingLinks = 0;
    for (const DesktopLinkEntry *entry = after.Items(); entry; entry = entry->next)
    {
        if (before.Contains(entry->name))
            continue;

        WCHAR path[MAX_PATH];
        if (!PathCombineW(path, desktopPath, entry->name))
            continue;

        BOOL matches = IsLinkTo(desktop, computer, path);
        trace("New desktop link %ls, matches=%u\n", entry->name, matches);
        if (matches)
        {
            ++matchingLinks;
            ok(DeleteFileW(path), "Could not remove test link: %lu\n", GetLastError());
        }
    }
    ok(matchingLinks == 1, "Expected one new link to This PC, found %u\n", matchingLinks);
}

START_TEST(DesktopLink)
{
    if (!winetest_interactive)
    {
        skip("Run on an isolated interactive desktop to confirm shortcut creation\n");
        return;
    }

    HRESULT hr = OleInitialize(NULL);
    ok(SUCCEEDED(hr), "OleInitialize returned %#lx\n", hr);
    if (FAILED(hr))
        return;

    {
        CComPtr<IShellFolder> desktop;
        hr = SHGetDesktopFolder(&desktop);
        ok(SUCCEEDED(hr) && desktop, "SHGetDesktopFolder returned %#lx\n", hr);
        if (SUCCEEDED(hr) && desktop)
            TestDesktopLink(desktop);
    }

    OleUninitialize();
}

static void CountPropertiesVerbs(IContextMenu *menu, HMENU popup, PCWSTR name,
                                 UINT *properties, UINT *resolved, UINT *unresolved)
{
    int count = GetMenuItemCount(popup);
    if (count < 0)
    {
        ++*unresolved;
        return;
    }

    for (int i = 0; i < count; ++i)
    {
        WCHAR caption[256] = L"";
        MENUITEMINFOW item = { sizeof(item) };
        item.fMask = MIIM_FTYPE | MIIM_ID | MIIM_SUBMENU | MIIM_STATE | MIIM_STRING;
        item.dwTypeData = caption;
        item.cch = _countof(caption);
        if (!GetMenuItemInfoW(popup, i, TRUE, &item))
        {
            ++*unresolved;
            continue;
        }
        if (item.hSubMenu)
            CountPropertiesVerbs(menu, item.hSubMenu, name, properties, resolved, unresolved);
        if (item.fType & MFT_SEPARATOR)
            continue;
        if (item.hSubMenu && (item.wID < 1 || item.wID > 0x7fff))
            continue;
        if (item.wID < 1 || item.wID > 0x7fff)
        {
            ++*unresolved;
            continue;
        }

        WCHAR verb[256] = L"";
        HRESULT hr = menu->GetCommandString(item.wID - 1, GCS_VERBW, NULL,
                                             reinterpret_cast<LPSTR>(verb), _countof(verb));
        if (FAILED(hr) || !verb[0])
        {
            ++*unresolved;
            trace("%ls: command ID %u verb unavailable, hr 0x%lx\n", name, item.wID, hr);
        }
        else
        {
            ++*resolved;
            if (!_wcsicmp(verb, L"properties"))
                ++*properties;
        }
    }
}

static void TestDesktopProperties(IShellFolder *desktop, PCWSTR parsingName,
                                  PCWSTR name, UINT expected)
{
    CComHeapPtr<ITEMIDLIST> child;
    WCHAR buffer[MAX_PATH];
    lstrcpynW(buffer, parsingName, _countof(buffer));
    HRESULT hr = desktop->ParseDisplayName(NULL, NULL, buffer, NULL, &child, NULL);
    ok(SUCCEEDED(hr), "%ls: ParseDisplayName hr 0x%lx\n", name, hr);
    if (FAILED(hr))
        return;
    BOOL simple = child && child->mkid.cb && ILGetNext(child)->mkid.cb == 0;
    ok(simple, "%ls: expected a single desktop child\n", name);
    if (!simple)
        return;

    PCUITEMID_CHILD pidl = child;
    CComPtr<IContextMenu> menu;
    hr = desktop->GetUIObjectOf(NULL, 1, &pidl, IID_IContextMenu, NULL,
                                 reinterpret_cast<void **>(&menu));
    ok(SUCCEEDED(hr) && menu, "%ls: GetUIObjectOf hr 0x%lx, menu %p\n", name, hr, menu.p);
    if (FAILED(hr) || !menu)
        return;
    HMENU popup = CreatePopupMenu();
    ok(popup != NULL, "%ls: CreatePopupMenu failed: %lu\n", name, GetLastError());
    if (!popup)
        return;
    hr = menu->QueryContextMenu(popup, 0, 1, 0x7fff, CMF_NORMAL);
    ok(SUCCEEDED(hr), "%ls: QueryContextMenu hr 0x%lx\n", name, hr);
    if (SUCCEEDED(hr))
    {
        UINT properties = 0, resolved = 0, unresolved = 0;
        CountPropertiesVerbs(menu, popup, name, &properties, &resolved, &unresolved);
        trace("%ls: properties=%u resolved=%u unresolved=%u\n", name, properties, resolved, unresolved);
        ok(resolved > 0, "%ls: no canonical verbs resolved\n", name);
        ok(properties == expected, "%ls: expected %u Properties verbs, got %u\n", name, expected, properties);
    }
    DestroyMenu(popup);
}

START_TEST(DesktopProperties)
{
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(SUCCEEDED(hr), "CoInitializeEx returned 0x%lx\n", hr);
    if (FAILED(hr))
        return;

    {
        CComPtr<IShellFolder> desktop;
        hr = SHGetDesktopFolder(&desktop);
        ok(SUCCEEDED(hr) && desktop, "SHGetDesktopFolder returned 0x%lx, desktop %p\n", hr, desktop.p);
        if (SUCCEEDED(hr) && desktop)
        {
            TestDesktopProperties(desktop, L"::{59031A47-3F72-44A7-89C5-5595FE6B30EE}", L"UsersFiles", 0);
            TestDesktopProperties(desktop, L"::{5399E694-6CE5-4D6C-8FCE-1D8870FDCBA0}", L"Control Panel", 0);
            TestDesktopProperties(desktop, L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}", L"Computer", 1);
        }
    }

    CoUninitialize();
}

static void TestDesktopDropTarget(IShellFolder *Desktop)
{
    CComPtr<IDropTarget> Target;
    CComPtr<IShellItem> Item;
    ITEMIDLIST Empty = { { 0 } };
    PCUITEMID_CHILD Child = &Empty;
    HRESULT hr;

    hr = Desktop->CreateViewObject(NULL, IID_PPV_ARG(IDropTarget, &Target));
    ok(hr == S_OK && Target, "CreateViewObject(IDropTarget) returned 0x%lx\n", hr);
    Target.Release();

    hr = Desktop->GetUIObjectOf(NULL, 1, &Child, IID_IDropTarget, NULL, reinterpret_cast<void **>(&Target));
    ok(hr == S_OK && Target, "GetUIObjectOf(self, IDropTarget) returned 0x%lx\n", hr);
    Target.Release();

    hr = SHGetKnownFolderItem(FOLDERID_Desktop, KF_FLAG_DEFAULT, NULL, IID_PPV_ARG(IShellItem, &Item));
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    hr = Item->BindToHandler(NULL, BHID_SFUIObject, IID_PPV_ARG(IDropTarget, &Target));
    ok(hr == S_OK && Target, "BindToHandler(BHID_SFUIObject, IDropTarget) returned 0x%lx\n", hr);
}

START_TEST(CShellDesktop)
{
    HRESULT hr;
    CComPtr<IShellFolder2> psf2;
    CComPtr<IShellFolder2> psf2_2;
    CComPtr<IShellFolder> psf;

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    hr = CoCreateInstance(CLSID_ShellDesktop,
                          NULL,
                          CLSCTX_INPROC_SERVER,
                          IID_PPV_ARG(IShellFolder2, &psf2));
    ok(hr == S_OK, "hr = %lx\n", hr);
    if (FAILED(hr))
    {
        skip("Could not instantiate CShellDesktop\n");
        return;
    }

    /* second create should give us a pointer to the same object */
    hr = CoCreateInstance(CLSID_ShellDesktop,
                          NULL,
                          CLSCTX_INPROC_SERVER,
                          IID_PPV_ARG(IShellFolder2, &psf2_2));
    ok(hr == S_OK, "hr = %lx\n", hr);
    ok(psf2 == psf2_2, "Expected %p == %p\n", static_cast<PVOID>(psf2), static_cast<PVOID>(psf2_2));

    /* SHGetDesktopFolder should also give us the same pointer */
    hr = SHGetDesktopFolder(&psf);
    ok(hr == S_OK, "hr = %lx\n", hr);
    ok(psf == static_cast<IShellFolder *>(psf2), "Expected %p == %p\n", static_cast<PVOID>(psf), static_cast<PVOID>(psf2));

    TestDesktopFolder(psf2);
    TestCompareIDList(psf);
    TestInitialize(psf);
    TestDesktopDropTarget(psf);
}

static void TestDesktopNamespaceMenu(IShellFolder *Desktop, PCWSTR Path, UINT Kind)
{
    CComHeapPtr<ITEMIDLIST> Child;
    WCHAR ParsingName[MAX_PATH];
    lstrcpynW(ParsingName, Path, _countof(ParsingName));
    HRESULT Result = Desktop->ParseDisplayName(NULL, NULL, ParsingName, NULL, &Child, NULL);
    ok(SUCCEEDED(Result) && Child && Child->mkid.cb && !ILGetNext(Child)->mkid.cb,
       "desktop namespace child %u, result %#lx\n", Kind, Result);
    if (FAILED(Result) || !Child || !Child->mkid.cb || ILGetNext(Child)->mkid.cb)
        return;

    CComPtr<IContextMenu> Menu;
    PCUITEMID_CHILD Pidl = Child;
    Result = Desktop->GetUIObjectOf(NULL, 1, &Pidl, IID_IContextMenu, NULL, reinterpret_cast<void **>(&Menu));
    ok(SUCCEEDED(Result) && Menu, "desktop context menu %u, result %#lx\n", Kind, Result);
    if (FAILED(Result) || !Menu)
        return;

    HMENU Popup = CreatePopupMenu();
    ok(Popup != NULL, "could not allocate menu %u\n", Kind);
    if (!Popup)
        return;

    const UINT First = 1, Last = 0x7fff;
    Result = Menu->QueryContextMenu(Popup, 0, First, Last, CMF_NORMAL);
    ok(SUCCEEDED(Result), "could not query menu %u, result %#lx\n", Kind, Result);

    UINT Open = 0, Explore = 0, Search = 0, Resolved = 0;
    const INT Count = GetMenuItemCount(Popup);
    for (INT Index = 0; Index < Count; ++Index)
    {
        WCHAR Caption[256] = {}, Text[256], Verb[256] = {};
        MENUITEMINFOW Entry = {sizeof(Entry)};
        Entry.fMask = MIIM_FTYPE | MIIM_ID | MIIM_STRING | MIIM_SUBMENU;
        Entry.dwTypeData = Caption;
        Entry.cch = _countof(Caption);
        if (!GetMenuItemInfoW(Popup, Index, TRUE, &Entry) || Entry.fType & MFT_SEPARATOR ||
            Entry.hSubMenu || Entry.wID < First || Entry.wID > Last)
            continue;

        WCHAR *Out = Text;
        for (const WCHAR *In = Caption; *In && Out < Text + _countof(Text) - 1; ++In)
            if (*In != L'&') *Out++ = *In;
        *Out = 0;
        Result = Menu->GetCommandString(Entry.wID - First, GCS_VERBW, NULL,
                                        reinterpret_cast<LPSTR>(Verb), _countof(Verb));
        Resolved += SUCCEEDED(Result) && Verb[0];
        Open += !_wcsicmp(Verb, L"open") || !_wcsicmp(Text, L"Open");
        Explore += !_wcsicmp(Verb, L"explore") || !_wcsicmp(Text, L"Explore") || !_wcsicmp(Text, L"Explorer");
        Search += !_wcsicmp(Verb, L"find") || !_wcsicmp(Verb, L"search") ||
                  !_wcsicmp(Text, L"Find") || !_wcsicmp(Text, L"Find...") ||
                  !_wcsicmp(Text, L"Search") || !_wcsicmp(Text, L"Search...");
    }
    ok(Resolved != 0, "no canonical verbs for desktop menu %u\n", Kind);
    ok(Open != 0, "default Open is missing for desktop menu %u\n", Kind);
    ok(Explore == 0, "desktop menu %u includes Explore\n", Kind);
    ok(Search == 0, "desktop menu %u includes Search\n", Kind);
    DestroyMenu(Popup);
}

START_TEST(DesktopNamespaceMenu)
{
    static const PCWSTR paths[] = {
        L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}",
        L"::{208D2C60-3AEA-1069-A2D7-08002B30309D}",
        L"::{59031A47-3F72-44A7-89C5-5595FE6B30EE}",
        L"::{5399E694-6CE5-4D6C-8FCE-1D8870FDCBA0}",
        L"::{645FF040-5081-101B-9F08-00AA002F954E}"
    };
    HRESULT Result = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(SUCCEEDED(Result), "could not initialize COM: %#lx\n", Result);
    if (FAILED(Result))
        return;
    {
        CComPtr<IShellFolder> Desktop;
        Result = SHGetDesktopFolder(&Desktop);
        ok(SUCCEEDED(Result) && Desktop, "could not open desktop folder: %#lx\n", Result);
        if (SUCCEEDED(Result) && Desktop)
            for (UINT Index = 0; Index < _countof(paths); ++Index)
                TestDesktopNamespaceMenu(Desktop, paths[Index], Index);
    }
    CoUninitialize();
}

struct MENU_MNEMONIC
{
    LPCWSTR Caption;
    WCHAR Key;
};

static const MENU_MNEMONIC MenuMnemonics[] =
{
    {L"Rename", L'm'},
    {L"Properties", L'r'},
    {L"Create shortcut", L's'},
};

static void CheckMenuMnemonics(IShellFolder *folder, PCUITEMID_CHILD child, UINT expectedCount)
{
    CComPtr<IContextMenu> menu;
    HRESULT result = folder->GetUIObjectOf(NULL, 1, &child, IID_IContextMenu, NULL,
                                           reinterpret_cast<void **>(&menu));
    ok(SUCCEEDED(result) && menu, "Could not obtain context menu: %#lx\n", result);
    if (FAILED(result) || !menu)
        return;

    HMENU popup = CreatePopupMenu();
    ok(popup != NULL, "Could not create popup menu\n");
    if (!popup)
        return;

    result = menu->QueryContextMenu(popup, 0, 1, 0x7fff, CMF_CANRENAME);
    ok(SUCCEEDED(result), "QueryContextMenu failed: %#lx\n", result);
    if (SUCCEEDED(result))
    {
        UINT matches[_countof(MenuMnemonics)] = {};
        const INT count = GetMenuItemCount(popup);
        for (INT index = 0; index < count; ++index)
        {
            WCHAR caption[64];
            INT length = GetMenuStringW(popup, index, caption, _countof(caption), MF_BYPOSITION);
            if (!length)
                continue;

            WCHAR *marker = wcschr(caption, L'&');
            WCHAR mnemonic = marker ? marker[1] : 0;
            if (marker)
                memmove(marker, marker + 1, (caption + length - marker) * sizeof(*marker));

            for (UINT entry = 0; entry < expectedCount; ++entry)
            {
                const MENU_MNEMONIC &expected = MenuMnemonics[entry];
                if (!_wcsicmp(caption, expected.Caption))
                {
                    ++matches[entry];
                    ok(towlower(mnemonic) == expected.Key, "%ls has mnemonic %#x, expected %#x\n",
                       expected.Caption, mnemonic, expected.Key);
                }
            }
        }
        for (UINT entry = 0; entry < expectedCount; ++entry)
            ok(matches[entry] == 1, "Expected one %ls entry, got %u\n", MenuMnemonics[entry].Caption, matches[entry]);
    }
    DestroyMenu(popup);
}

static void TestFilesystemMenuMnemonics(UINT expectedCount, BOOL folder)
{
    if (GetUserDefaultUILanguage() != MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US))
    {
        skip("Menu text requires US English\n");
        return;
    }

    HRESULT result = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(SUCCEEDED(result), "Could not initialize COM: %#lx\n", result);
    if (FAILED(result))
        return;

    WCHAR directory[MAX_PATH], file[MAX_PATH];
    DWORD length = GetTempPathW(_countof(directory), directory);
    BOOL created = length && length < _countof(directory) && GetTempFileNameW(directory, L"ren", 0, file);
    if (created && folder)
        created = DeleteFileW(file) && CreateDirectoryW(file, NULL);
    ok(created, "Could not create the temporary menu item\n");
    if (created)
    {
        CComHeapPtr<ITEMIDLIST> absolute;
        result = SHParseDisplayName(file, NULL, &absolute, 0, NULL);
        ok(SUCCEEDED(result) && absolute, "Could not parse the temporary file path: %#lx\n", result);
        if (SUCCEEDED(result) && absolute)
        {
            CComPtr<IShellFolder> parent;
            PCUITEMID_CHILD child;
            result = SHBindToParent(absolute, IID_PPV_ARG(IShellFolder, &parent), &child);
            ok(SUCCEEDED(result) && parent, "Could not bind to the temporary folder: %#lx\n", result);
            if (SUCCEEDED(result) && parent)
                CheckMenuMnemonics(parent, child, expectedCount);
        }
        ok(folder ? RemoveDirectoryW(file) : DeleteFileW(file), "Could not remove the temporary item\n");
    }

    CoUninitialize();
}

static UINT deleteCallbackCalls;

static HRESULT CALLBACK RefuseDelete(IShellFolder *, HWND, IDataObject *, UINT message, WPARAM command, LPARAM)
{
    if (message == DFM_MERGECONTEXTMENU)
        return S_OK;
    if (message == DFM_INVOKECOMMAND && command == DFM_CMD_DELETE)
    {
        ++deleteCallbackCalls;
        return E_ACCESSDENIED;
    }
    return E_NOTIMPL;
}

static void CheckDeleteCallback(PCWSTR directory, PCWSTR file)
{
    CComHeapPtr<ITEMIDLIST> absolute, parent;
    CComPtr<IShellFolder> folder;
    CComPtr<IContextMenu> menu;
    PCUITEMID_CHILD child;
    HRESULT hr = SHParseDisplayName(file, NULL, &absolute, 0, NULL);
    ok_hex(hr, S_OK);
    if (FAILED(hr)) return;
    hr = SHBindToParent(absolute, IID_PPV_ARG(IShellFolder, &folder), &child);
    ok_hex(hr, S_OK);
    if (FAILED(hr)) return;
    hr = SHParseDisplayName(directory, NULL, &parent, 0, NULL);
    ok_hex(hr, S_OK);
    if (FAILED(hr)) return;
    hr = CDefFolderMenu_Create2(parent, NULL, 1, &child, folder, RefuseDelete, 0, NULL, &menu);
    ok_hex(hr, S_OK);
    if (FAILED(hr)) return;

    HMENU popup = CreatePopupMenu();
    ok(popup != NULL, "CreatePopupMenu failed\n");
    if (!popup) return;
    hr = menu->QueryContextMenu(popup, 0, 1, 0x7fff, CMF_NORMAL);
    ok(SUCCEEDED(hr), "QueryContextMenu returned %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        CMINVOKECOMMANDINFO command = { sizeof(command) };
        command.lpVerb = "delete";
        command.fMask = CMIC_MASK_FLAG_NO_UI;
        deleteCallbackCalls = 0;
        hr = menu->InvokeCommand(&command);
        ok_hex(hr, E_ACCESSDENIED);
        ok(deleteCallbackCalls == 1, "Delete callback called %u times\n", deleteCallbackCalls);
        ok(GetFileAttributesW(file) != INVALID_FILE_ATTRIBUTES, "Vetoed Delete removed the file\n");
    }
    DestroyMenu(popup);
}

START_TEST(DefaultDeleteCallback)
{
    HRESULT hr = OleInitialize(NULL);
    ok(SUCCEEDED(hr), "OleInitialize returned %#lx\n", hr);
    if (FAILED(hr)) return;

    WCHAR directory[MAX_PATH], file[MAX_PATH];
    DWORD length = GetTempPathW(_countof(directory), directory);
    BOOL created = length && length < _countof(directory) && GetTempFileNameW(directory, L"vto", 0, file);
    ok(created, "Could not create the temporary file\n");
    if (created)
    {
        CheckDeleteCallback(directory, file);
        if (!DeleteFileW(file))
            ok(GetLastError() == ERROR_FILE_NOT_FOUND, "Could not clean up the temporary file\n");
    }
    OleUninitialize();
}

static const PCWSTR HideDesktopIconKeys[] =
{
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\HideDesktopIcons\\ClassicStartMenu",
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\HideDesktopIcons\\NewStartPanel"
};

static LONG ReadDesktopHideValue(PCWSTR key, PCWSTR name, DWORD *value)
{
    DWORD size = sizeof(*value);
    LONG status = RegGetValueW(HKEY_CURRENT_USER, key, name, RRF_RT_REG_DWORD, NULL, value, &size);
    return status == ERROR_PATH_NOT_FOUND ? ERROR_FILE_NOT_FOUND : status;
}

static BOOL WaitForDesktopDeleteMarker()
{
    ULONGLONG start = GetTickCount64();
    BOOL released = FALSE;
    while (GetTickCount64() - start < 120000)
    {
        if (!(GetAsyncKeyState(VK_F8) & 0x8000))
            released = TRUE;
        else if (released)
            return TRUE;
        Sleep(25);
    }
    return FALSE;
}

static HRESULT BindDesktopNamespace(IShellFolder *desktop, PCWSTR parsingName, int namespaceCsidl)
{
    CComHeapPtr<ITEMIDLIST> pidl;
    HRESULT hr = namespaceCsidl < 0 ? SHParseDisplayName(parsingName, NULL, &pidl, 0, NULL) :
                                    SHGetSpecialFolderLocation(NULL, namespaceCsidl, &pidl);
    if (FAILED(hr))
        return hr;
    CComPtr<IShellFolder> folder;
    return desktop->BindToObject(pidl, NULL, IID_PPV_ARG(IShellFolder, &folder));
}

static void CheckDesktopIconDelete(IShellFolder *desktop, REFCLSID clsid, PCSTR name, int namespaceCsidl)
{
    WCHAR parsingName[41] = L"::";
    PWSTR valueName = parsingName + 2;
    int length = StringFromGUID2(clsid, valueName, _countof(parsingName) - 2);
    ok(length == 39, "StringFromGUID2 returned %d\n", length);
    if (length != 39)
        return;

    DWORD original[_countof(HideDesktopIconKeys)] = {};
    LONG originalStatus[_countof(HideDesktopIconKeys)];
    for (UINT i = 0; i < _countof(HideDesktopIconKeys); ++i)
    {
        originalStatus[i] = ReadDesktopHideValue(HideDesktopIconKeys[i], valueName, &original[i]);
        BOOL readable = originalStatus[i] == ERROR_SUCCESS || originalStatus[i] == ERROR_FILE_NOT_FOUND;
        ok(readable, "Reading the original desktop preference %u returned %ld\n", i, originalStatus[i]);
        if (!readable)
            return;
    }

    HRESULT hr = BindDesktopNamespace(desktop, parsingName, namespaceCsidl);
    ok(hr == S_OK, "Binding the %s namespace before Delete returned %#lx\n", name, hr);
    if (hr != S_OK)
        return;

    trace("On the desktop open the %s icon's classic context menu, choose Delete if present, then press F8.\n", name);
    fflush(stdout);
    BOOL marked = WaitForDesktopDeleteMarker();
    ok(marked, "Timed out waiting for the desktop action\n");

    UINT changed = 0, hiddenCount = 0;
    BOOL changedKeys[_countof(HideDesktopIconKeys)] = {};
    for (UINT i = 0; i < _countof(HideDesktopIconKeys); ++i)
    {
        DWORD hidden = 0;
        LONG status = ReadDesktopHideValue(HideDesktopIconKeys[i], valueName, &hidden);
        if (status == ERROR_SUCCESS && hidden == 1)
            ++hiddenCount;
        if (status == originalStatus[i] && (status != ERROR_SUCCESS || hidden == original[i]))
            continue;

        changedKeys[i] = TRUE;
        ++changed;
        ok(status == ERROR_SUCCESS && hidden == 1, "Changed hide preference %u is %lu (status %ld)\n", i, hidden, status);
        trace("Changed desktop preference %u (0 classic, 1 modern)\n", i);
    }

    if (marked)
    {
        ok(changed && hiddenCount == _countof(HideDesktopIconKeys),
           "Expected both desktop preferences to hide %s, got %u hidden and %u changed\n", name, hiddenCount, changed);
        hr = BindDesktopNamespace(desktop, parsingName, namespaceCsidl);
        ok(hr == S_OK, "Binding the %s namespace after Delete returned %#lx\n", name, hr);
    }

    for (UINT i = 0; i < _countof(HideDesktopIconKeys); ++i)
    {
        if (!changedKeys[i])
            continue;

        HKEY key;
        LONG restored = RegOpenKeyExW(HKEY_CURRENT_USER, HideDesktopIconKeys[i], 0, KEY_SET_VALUE, &key);
        if (restored == ERROR_SUCCESS)
        {
            if (originalStatus[i] == ERROR_SUCCESS)
                restored = RegSetValueExW(key, valueName, 0, REG_DWORD, reinterpret_cast<const BYTE *>(&original[i]), sizeof(original[i]));
            else
                restored = RegDeleteValueW(key, valueName);
            RegCloseKey(key);
        }
        ok(restored == ERROR_SUCCESS, "Restoring the desktop preference %u returned %ld\n", i, restored);
    }

    if (changed)
    {
        CComHeapPtr<ITEMIDLIST> desktopPidl;
        if (SUCCEEDED(SHGetSpecialFolderLocation(NULL, CSIDL_DESKTOP, &desktopPidl)))
            SHChangeNotify(SHCNE_UPDATEDIR, SHCNF_IDLIST, desktopPidl, NULL);
    }
}

static HRESULT GetNetworkDesktopClass(IShellFolder *desktop, CLSID &clsid)
{
    static const CLSID modernNetwork =
        {0xf02c1a0d, 0xbe21, 0x4350, {0x88, 0xb0, 0x73, 0x67, 0xfc, 0x96, 0xef, 0x3c}};
    CComPtr<IEnumIDList> entries;
    HRESULT hr = desktop->EnumObjects(NULL, SHCONTF_FOLDERS, &entries);
    if (hr != S_OK)
        return hr;

    BOOL found = FALSE;
    for (;;)
    {
        CComHeapPtr<ITEMIDLIST> item;
        hr = entries->Next(1, &item, NULL);
        if (hr != S_OK)
            break;

        STRRET str;
        WCHAR name[MAX_PATH];
        if (FAILED(desktop->GetDisplayNameOf(item, SHGDN_FORPARSING, &str)) ||
            FAILED(StrRetToBufW(&str, item, name, _countof(name))))
            continue;

        CLSID guid;
        PCWSTR value = wcsrchr(name, L'{');
        if (!value || FAILED(CLSIDFromString(value, &guid)) ||
            (!IsEqualCLSID(guid, CLSID_NetworkPlaces) && !IsEqualCLSID(guid, modernNetwork)))
            continue;

        if (found && !IsEqualCLSID(clsid, guid))
            return E_UNEXPECTED;
        clsid = guid;
        found = TRUE;
    }

    if (FAILED(hr))
        return hr;
    return found ? S_OK : HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
}

static void RunDesktopIconDelete(PCSTR name, REFCLSID defaultClass, BOOL resolveNetwork = FALSE, int namespaceCsidl = -1)
{
    if (!winetest_interactive)
    {
        skip("Run on an isolated interactive desktop with %s visible\n", name);
        return;
    }
    HRESULT hr = OleInitialize(NULL);
    ok(SUCCEEDED(hr), "OleInitialize returned %#lx\n", hr);
    if (FAILED(hr))
        return;
    {
        CComPtr<IShellFolder> desktop;
        hr = SHGetDesktopFolder(&desktop);
        ok(hr == S_OK && desktop, "SHGetDesktopFolder returned %#lx\n", hr);
        if (hr == S_OK && desktop)
        {
            CLSID clsid = defaultClass;
            if (resolveNetwork)
            {
                hr = GetNetworkDesktopClass(desktop, clsid);
                ok(hr == S_OK, "Finding the desktop Network class returned %#lx\n", hr);
            }
            if (hr == S_OK)
                CheckDesktopIconDelete(desktop, clsid, name, namespaceCsidl);
        }
    }
    OleUninitialize();
}

START_TEST(DesktopHideThisPC)
{
    RunDesktopIconDelete("This PC", CLSID_MyComputer);
}

START_TEST(DesktopHideNetwork)
{
    RunDesktopIconDelete("Network", CLSID_NetworkPlaces, TRUE);
}

START_TEST(DesktopHideUsersFiles)
{
    RunDesktopIconDelete("User's Files", CLSID_UsersFilesFolder);
}

START_TEST(DesktopHideControlPanel)
{
    static const CLSID CLSID_ControlPanelStartupPage =
        {0x5399e694, 0x6ce5, 0x4d6c, {0x8f, 0xce, 0x1d, 0x88, 0x70, 0xfd, 0xcb, 0xa0}};
    RunDesktopIconDelete("Control Panel", CLSID_ControlPanelStartupPage, FALSE, CSIDL_CONTROLS);
}

START_TEST(DesktopRenameMnemonic)
{
    TestFilesystemMenuMnemonics(1, FALSE);
}

START_TEST(FileContextMenuMnemonics)
{
    TestFilesystemMenuMnemonics(_countof(MenuMnemonics), FALSE);
}


static void TestDesktopItemMnemonics(IShellFolder *desktop, int csidl, PCWSTR name, BOOL needsProperties)
{
    CComHeapPtr<ITEMIDLIST> child;
    HRESULT result = SHGetFolderLocation(NULL, csidl, NULL, 0, &child);
    if (FAILED(result) || !child || !child->mkid.cb || ILGetNext(child)->mkid.cb)
    {
        skip("%ls: no desktop item (%#lx)\n", name, result);
        return;
    }

    CComPtr<IShellFolder> folder;
    result = desktop->BindToObject(child, NULL, IID_PPV_ARG(IShellFolder, &folder));
    ok(SUCCEEDED(result) && folder, "%ls: BindToObject returned %#lx\n", name, result);
    if (FAILED(result) || !folder)
        return;
    CComPtr<IShellView> view;
    result = folder->CreateViewObject(NULL, IID_PPV_ARG(IShellView, &view));
    ok(SUCCEEDED(result) && view, "%ls: CreateViewObject returned %#lx\n", name, result);
    if (FAILED(result) || !view)
        return;
    CComPtr<IContextMenu> menu;
    result = view->GetItemObject(SVGIO_BACKGROUND, IID_PPV_ARG(IContextMenu, &menu));
    ok(SUCCEEDED(result) && menu, "%ls: Could not obtain the background menu: %#lx\n", name, result);
    if (FAILED(result) || !menu)
        return;

    HMENU popup = CreatePopupMenu();
    ok(popup != NULL, "%ls: Could not create popup menu\n", name);
    if (!popup)
        return;

    result = menu->QueryContextMenu(popup, 0, 1, 0x7fff, CMF_NORMAL);
    ok(SUCCEEDED(result), "%ls: QueryContextMenu failed: %#lx\n", name, result);
    if (SUCCEEDED(result))
    {
        UINT matches[_countof(MenuMnemonics)] = {};
        const INT count = GetMenuItemCount(popup);
        for (INT index = 0; index < count; ++index)
        {
            WCHAR caption[64];
            INT length = GetMenuStringW(popup, index, caption, _countof(caption), MF_BYPOSITION);
            if (!length)
                continue;
            trace("%ls: item '%ls'\n", name, caption);

            WCHAR *marker = wcschr(caption, L'&');
            WCHAR mnemonic = marker ? marker[1] : 0;
            if (marker)
                memmove(marker, marker + 1, (caption + length - marker) * sizeof(*marker));

            for (UINT entry = 0; entry < _countof(MenuMnemonics); ++entry)
            {
                if (_wcsicmp(caption, MenuMnemonics[entry].Caption))
                    continue;
                ++matches[entry];
                ok(towlower(mnemonic) == MenuMnemonics[entry].Key, "%ls: %ls has mnemonic %#x, expected %#x\n",
                   name, MenuMnemonics[entry].Caption, mnemonic, MenuMnemonics[entry].Key);
            }
        }
        if (needsProperties)
            ok(matches[1] == 1, "%ls: Expected one Properties entry, got %u\n", name, matches[1]);
    }
    DestroyMenu(popup);
}

START_TEST(DirectoryContextMenuMnemonics)
{
    TestFilesystemMenuMnemonics(_countof(MenuMnemonics), TRUE);

    HRESULT result = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(SUCCEEDED(result), "CoInitializeEx returned %#lx\n", result);
    if (FAILED(result))
        return;
    {
        CComPtr<IShellFolder> desktop;
        result = SHGetDesktopFolder(&desktop);
        ok(SUCCEEDED(result) && desktop, "SHGetDesktopFolder returned %#lx\n", result);
        if (SUCCEEDED(result) && desktop)
        {
            TestDesktopItemMnemonics(desktop, CSIDL_BITBUCKET, L"Recycle Bin", TRUE);
            TestDesktopItemMnemonics(desktop, CSIDL_NETWORK, L"Network", FALSE);
        }
    }
    CoUninitialize();
}
