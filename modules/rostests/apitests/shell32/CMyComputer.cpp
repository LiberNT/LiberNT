/*
 * PROJECT:         ReactOS api tests
 * LICENSE:         LGPLv2.1+ - See COPYING.LIB in the top level directory
 * PURPOSE:         Test for CMyComputer
 * PROGRAMMER:      Thomas Faber <thomas.faber@reactos.org>
 */

#include "shelltest.h"

#define NDEBUG
#include <debug.h>
#include <stdio.h>
#include <shellutils.h>

#define INVALID_POINTER ((PVOID)(ULONG_PTR)0xdeadbeefdeadbeefULL)

static
VOID
TestShellFolder(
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

    if (GetNTVersion() < _WIN32_WINNT_WIN10)
    {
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
    }
}

VOID TestInitialize(_In_ IShellFolder2 *psf2)
{
    CComPtr<IPersistFolder2> ppf2;
    HRESULT hr = psf2->QueryInterface(IID_PPV_ARG(IPersistFolder2, &ppf2));
    ok(hr == S_OK, "hr = %lx\n", hr);

    if (GetNTVersion() < _WIN32_WINNT_WIN10)
    {
        hr = ppf2->Initialize(NULL);
        ok(hr == S_OK, "hr = %lx\n", hr);

        hr = ppf2->Initialize((LPCITEMIDLIST)INVALID_POINTER);
        ok(hr == S_OK, "hr = %lx\n", hr);

        CComHeapPtr<ITEMIDLIST> pidl;
        hr = ppf2->GetCurFolder(&pidl);
        ok(hr == S_OK, "hr = %lx\n", hr);
        // 0 in early win10, 14 in xp; crashes on late win10
        ok(pidl->mkid.cb == 0x14, "expected empty pidl got cb = %x\n", pidl->mkid.cb);
    }
}

static VOID TestNoObjectFolders(_In_ IShellFolder2 *psf2)
{
    CComPtr<IEnumIDList> items;
    CComHeapPtr<ITEMID_CHILD> child;
    UINT count = 0;

    HRESULT hr = psf2->EnumObjects(NULL, SHCONTF_FOLDERS | SHCONTF_NONFOLDERS, &items);
    ok(hr == S_OK, "hr = %lx\n", hr);
    while (hr == S_OK && items->Next(1, &child, NULL) == S_OK)
    {
        WCHAR name[MAX_PATH] = L"";
        STRRET value;

        if (SUCCEEDED(psf2->GetDisplayNameOf(child, SHGDN_FORPARSING | SHGDN_INFOLDER, &value)))
            StrRetToBufW(&value, child, name, _countof(name));
        ok(!StrStrIW(name, L"{845B0FB2-66E0-416B-8F91-314E23F7C12D}") && !StrStrIW(name, L"{1C6D6E08-2332-4A7B-A94D-6432DB2B5AE6}"),
           "This PC lists %ls\n", name);
        count++;
        child.Free();
    }
    ok(count != 0, "This PC lists nothing\n");
}

START_TEST(CMyComputer)
{
    HRESULT hr;
    CComPtr<IShellFolder2> psf2;
    CComPtr<IShellFolder2> psf2_2;
    CComPtr<IShellFolder> psf;

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    hr = CoCreateInstance(CLSID_MyComputer,
                          NULL,
                          CLSCTX_INPROC_SERVER,
                          IID_PPV_ARG(IShellFolder2, &psf2));
    ok(hr == S_OK, "hr = %lx\n", hr);
    if (FAILED(hr))
    {
        skip("Could not instantiate CShellDesktop\n");
        return;
    }

    if (GetNTVersion() < _WIN32_WINNT_VISTA)
    {
        /* NT5.x returns a pointer to the same object but not NT6.x and newer. */
        hr = CoCreateInstance(CLSID_MyComputer,
                              NULL,
                              CLSCTX_INPROC_SERVER,
                              IID_PPV_ARG(IShellFolder2, &psf2_2));
        ok(hr == S_OK, "hr = %lx\n", hr);
        ok(psf2 == psf2_2, "Expected %p == %p\n", static_cast<PVOID>(psf2), static_cast<PVOID>(psf2_2));
    }

    TestShellFolder(psf2);
    TestInitialize(psf2);
    TestNoObjectFolders(psf2);
}

static BOOL CountDriveLinks(PCWSTR directory, IShellFolder *desktop, PCIDLIST_ABSOLUTE drive,
                            UINT *count, PWSTR singlePath)
{
    WCHAR pattern[MAX_PATH];
    *count = 0;
    singlePath[0] = 0;
    if (!PathCombineW(pattern, directory, L"*.lnk"))
        return FALSE;

    WIN32_FIND_DATAW data;
    HANDLE find = FindFirstFileW(pattern, &data);
    if (find == INVALID_HANDLE_VALUE)
        return GetLastError() == ERROR_FILE_NOT_FOUND;

    BOOL valid = TRUE;
    do
    {
        if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            continue;
        WCHAR path[MAX_PATH];
        CComPtr<IShellLinkW> link;
        CComPtr<IPersistFile> file;
        CComHeapPtr<ITEMIDLIST> target;
        HRESULT hr = PathCombineW(path, directory, data.cFileName) ?
            CoCreateInstance(CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IShellLinkW, &link)) : E_FAIL;
        if (SUCCEEDED(hr)) hr = link->QueryInterface(IID_PPV_ARG(IPersistFile, &file));
        if (SUCCEEDED(hr)) hr = file->Load(path, STGM_READ);
        if (SUCCEEDED(hr)) hr = link->GetIDList(&target);
        if (FAILED(hr) || !target)
        {
            trace("Could not inspect desktop link %ls, hr %#lx\n", data.cFileName, hr);
            valid = FALSE;
            break;
        }
        hr = desktop->CompareIDs(SHCIDS_CANONICALONLY, drive, target);
        if (FAILED(hr))
        {
            valid = FALSE;
            break;
        }
        if (hr == S_OK)
        {
            ++*count;
            lstrcpynW(singlePath, path, MAX_PATH);
        }
    } while (FindNextFileW(find, &data));
    if (valid && GetLastError() != ERROR_NO_MORE_FILES)
        valid = FALSE;
    FindClose(find);
    return valid;
}

static UINT FindDriveLinkVerb(IContextMenu *menu, HMENU popup, UINT count)
{
    int items = GetMenuItemCount(popup);
    for (int i = 0; i < items; ++i)
    {
        UINT id = GetMenuItemID(popup, i);
        if (id < 1 || id - 1 >= count ||
            (GetMenuState(popup, i, MF_BYPOSITION) & (MF_DISABLED | MF_GRAYED)))
            continue;
        WCHAR verb[64] = L"";
        HRESULT hr = menu->GetCommandString(id - 1, GCS_VERBW, NULL,
                                             reinterpret_cast<LPSTR>(verb), _countof(verb));
        if (SUCCEEDED(hr) && !lstrcmpiW(verb, L"link"))
            return id - 1;
    }
    return UINT_MAX;
}

static void WaitForDriveLink()
{
    ULONGLONG end = GetTickCount64() + 4000, now;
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

static void TestDriveDesktopShortcut(IShellFolder *desktop)
{
    WCHAR directory[MAX_PATH], drivePath[MAX_PATH], matchPath[MAX_PATH];
    HRESULT hr = SHGetFolderPathW(NULL, CSIDL_DESKTOPDIRECTORY, NULL, SHGFP_TYPE_CURRENT, directory);
    ok(hr == S_OK, "SHGetFolderPathW returned %#lx\n", hr);
    if (hr != S_OK) return;
    UINT length = GetWindowsDirectoryW(drivePath, _countof(drivePath));
    BOOL haveDrive = length && length < _countof(drivePath) && PathStripToRootW(drivePath);
    ok(haveDrive, "Could not obtain system drive path\n");
    if (!haveDrive) return;

    CComHeapPtr<ITEMIDLIST> drive;
    hr = SHParseDisplayName(drivePath, NULL, &drive, 0, NULL);
    ok(SUCCEEDED(hr) && drive, "SHParseDisplayName returned %#lx\n", hr);
    if (FAILED(hr) || !drive) return;

    UINT count;
    BOOL scanned = CountDriveLinks(directory, desktop, drive, &count, matchPath);
    ok(scanned, "Could not safely inspect desktop shortcuts\n");
    if (!scanned) return;
    if (count)
    {
        skip("Desktop already has %u shortcut(s) to %ls\n", count, drivePath);
        return;
    }

    PCUITEMID_CHILD child = NULL;
    CComPtr<IShellFolder> computer;
    hr = SHBindToParent(drive, IID_PPV_ARG(IShellFolder, &computer), &child);
    ok(SUCCEEDED(hr) && computer && child, "SHBindToParent returned %#lx\n", hr);
    if (FAILED(hr) || !computer || !child) return;
    CComPtr<IContextMenu> menu;
    hr = computer->GetUIObjectOf(GetConsoleWindow(), 1, &child, IID_NULL_PPV_ARG(IContextMenu, &menu));
    ok(SUCCEEDED(hr) && menu, "GetUIObjectOf returned %#lx\n", hr);
    if (FAILED(hr) || !menu) return;
    HMENU popup = CreatePopupMenu();
    ok(popup != NULL, "CreatePopupMenu failed: %lu\n", GetLastError());
    if (!popup) return;
    hr = menu->QueryContextMenu(popup, 0, 1, 0x7fff, CMF_NORMAL);
    ok(SUCCEEDED(hr), "QueryContextMenu returned %#lx\n", hr);
    UINT command = SUCCEEDED(hr) ? FindDriveLinkVerb(menu, popup, HRESULT_CODE(hr)) : UINT_MAX;
    DestroyMenu(popup);
    ok(command != UINT_MAX, "No visible Create shortcut command for system drive\n");
    if (command == UINT_MAX) return;

    CMINVOKECOMMANDINFO invoke = { sizeof(invoke) };
    invoke.hwnd = GetConsoleWindow();
    invoke.lpVerb = MAKEINTRESOURCEA(command);
    invoke.nShow = SW_SHOWNORMAL;
    for (UINT pass = 0; pass < 2; ++pass)
    {
        trace("Invoking Create shortcut for %ls: choose %s if prompted\n", drivePath, pass ? "Yes" : "No");
        fflush(stdout);
        hr = menu->InvokeCommand(&invoke);
        ok(SUCCEEDED(hr), "%s InvokeCommand returned %#lx\n", pass ? "Yes" : "No", hr);
        WaitForDriveLink();
        scanned = CountDriveLinks(directory, desktop, drive, &count, matchPath);
        ok(scanned, "%s: Could not inspect desktop shortcuts\n", pass ? "Yes" : "No");
        if (!scanned) return;
        ok(count == pass, "%s: expected %u matching shortcut(s), found %u\n", pass ? "Yes" : "No", pass, count);
        if (count == 1)
        {
            trace("Removing matching test shortcut %ls\n", matchPath);
            BOOL removed = DeleteFileW(matchPath);
            ok(removed, "Could not remove test shortcut: %lu\n", GetLastError());
            if (!removed) return;
        }
        else if (count)
        {
            trace("Multiple matching shortcuts; leaving them untouched\n");
            return;
        }
    }
}

START_TEST(DriveDesktopShortcut)
{
    if (!winetest_interactive)
    {
        skip("Run on an isolated interactive desktop; choose No then Yes when prompted\n");
        return;
    }
    HRESULT hr = OleInitialize(NULL);
    ok(SUCCEEDED(hr), "OleInitialize returned %#lx\n", hr);
    if (FAILED(hr)) return;
    {
        CComPtr<IShellFolder> desktop;
        hr = SHGetDesktopFolder(&desktop);
        ok(SUCCEEDED(hr) && desktop, "SHGetDesktopFolder returned %#lx\n", hr);
        if (SUCCEEDED(hr) && desktop)
            TestDriveDesktopShortcut(desktop);
    }
    OleUninitialize();
}

static void TestDesktopThisPCFind()
{
    CComHeapPtr<ITEMIDLIST> computer;
    HRESULT hr = SHGetSpecialFolderLocation(NULL, CSIDL_DRIVES, &computer);
    ok(hr == S_OK && computer, "Getting the desktop This PC item returned %#lx\n", hr);
    if (hr != S_OK || !computer)
        return;

    CComPtr<IShellFolder> desktop;
    hr = SHGetDesktopFolder(&desktop);
    ok(hr == S_OK && desktop, "SHGetDesktopFolder returned %#lx\n", hr);
    if (hr != S_OK || !desktop)
        return;

    CComPtr<IContextMenu> context;
    PCUITEMID_CHILD item = ILFindLastID(computer);
    hr = desktop->GetUIObjectOf(NULL, 1, &item, IID_IContextMenu, NULL, reinterpret_cast<void **>(&context));
    ok(hr == S_OK && context, "Getting the This PC context menu returned %#lx\n", hr);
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
        UINT open = 0, manage = 0, find = 0;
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
            if (!lstrcmpiW(label, L"Manage"))
                ++manage;
            if (!lstrcmpiW(label, L"Find") || !lstrcmpiW(label, L"Search"))
                ++find;
        }
        ok(open == 1, "Expected one Open entry, found %u\n", open);
        ok(manage == 1, "Expected one Manage entry, found %u\n", manage);
        ok(find == 0, "Expected no Find or Search entry, found %u\n", find);
    }
    DestroyMenu(menu);
}

START_TEST(DesktopThisPCFind)
{
    if (PRIMARYLANGID(GetUserDefaultUILanguage()) != LANG_ENGLISH)
    {
        skip("The This PC menu labels are checked on an English desktop\n");
        return;
    }
    const HRESULT hr = OleInitialize(NULL);
    ok(SUCCEEDED(hr), "OleInitialize returned %#lx\n", hr);
    if (FAILED(hr))
        return;
    TestDesktopThisPCFind();
    OleUninitialize();
}
