/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the names of shortcuts made by the Create shortcut command
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "shelltest.h"
#include <shellutils.h>
#include <strsafe.h>

static HRESULT InvokeLink(IShellFolder *Folder, PCUITEMID_CHILD Child)
{
    CComPtr<IContextMenu> Menu;
    CMINVOKECOMMANDINFOEX Info = { sizeof(Info) };
    HMENU Popup;
    HRESULT hr;

    hr = Folder->GetUIObjectOf(NULL, 1, &Child, IID_NULL_PPV_ARG(IContextMenu, &Menu));
    if (FAILED(hr))
        return hr;
    Popup = CreatePopupMenu();
    hr = Menu->QueryContextMenu(Popup, 0, 1, 0x7fff, CMF_NORMAL);
    DestroyMenu(Popup);
    if (FAILED(hr))
        return hr;
    Info.fMask = CMIC_MASK_FLAG_NO_UI | CMIC_MASK_UNICODE;
    Info.lpVerb = "link";
    Info.lpVerbW = L"link";
    Info.nShow = SW_SHOWNORMAL;
    return Menu->InvokeCommand((LPCMINVOKECOMMANDINFO)&Info);
}

static BOOL FileExists(PCWSTR Directory, PCWSTR Name)
{
    WCHAR Path[MAX_PATH];

    PathCombineW(Path, Directory, Name);
    return GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES;
}

static void RemoveFile(PCWSTR Directory, PCWSTR Name)
{
    WCHAR Path[MAX_PATH];

    PathCombineW(Path, Directory, Name);
    DeleteFileW(Path);
}

static void TestFileShortcut(void)
{
    WCHAR Temp[MAX_PATH], Directory[MAX_PATH], Path[MAX_PATH];
    CComHeapPtr<ITEMIDLIST> Pidl;
    CComPtr<IShellFolder> Folder;
    PCUITEMID_CHILD Child;
    HRESULT hr;

    GetTempPathW(_countof(Temp), Temp);
    PathCombineW(Directory, Temp, L"ShortcutNames");
    CreateDirectoryW(Directory, NULL);
    PathCombineW(Path, Directory, L"probe.txt");
    CloseHandle(CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL));

    hr = SHParseDisplayName(Path, NULL, &Pidl, 0, NULL);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    hr = SHBindToParent(Pidl, IID_PPV_ARG(IShellFolder, &Folder), &Child);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;

    ok_hex(InvokeLink(Folder, Child), S_OK);
    ok(FileExists(Directory, L"probe.txt - Shortcut.lnk"), "probe.txt - Shortcut.lnk was not created\n");
    ok(!FileExists(Directory, L"probe.txt.lnk"), "probe.txt.lnk was created\n");
    ok_hex(InvokeLink(Folder, Child), S_OK);
    ok(FileExists(Directory, L"probe.txt - Shortcut (2).lnk"), "probe.txt - Shortcut (2).lnk was not created\n");

    {
        WCHAR LinkPath[MAX_PATH];
        CComHeapPtr<ITEMIDLIST> LinkPidl;
        CComPtr<IShellFolder> LinkFolder;
        PCUITEMID_CHILD LinkChild;
        PathCombineW(LinkPath, Directory, L"probe.txt - Shortcut.lnk");
        hr = SHParseDisplayName(LinkPath, NULL, &LinkPidl, 0, NULL);
        ok_hex(hr, S_OK);
        if (SUCCEEDED(hr) && SUCCEEDED(SHBindToParent(LinkPidl, IID_PPV_ARG(IShellFolder, &LinkFolder), &LinkChild)))
        {
            ok_hex(InvokeLink(LinkFolder, LinkChild), S_OK);
            ok(FileExists(Directory, L"probe.txt - Shortcut (3).lnk"), "probe.txt - Shortcut (3).lnk was not created\n");
            ok(!FileExists(Directory, L"probe.txt - Shortcut - Shortcut.lnk"), "a shortcut to a shortcut got a second suffix\n");
        }
    }

    RemoveFile(Directory, L"probe.txt - Shortcut.lnk");
    RemoveFile(Directory, L"probe.txt - Shortcut (2).lnk");
    RemoveFile(Directory, L"probe.txt - Shortcut (3).lnk");
    RemoveFile(Directory, L"probe.txt - Shortcut - Shortcut.lnk");
    RemoveFile(Directory, L"probe.txt.lnk");
    RemoveFile(Directory, L"probe.txt (2).lnk");
    DeleteFileW(Path);
    RemoveDirectoryW(Directory);
}

static void TestDriveShortcut(void)
{
    WCHAR Desktop[MAX_PATH], Root[MAX_PATH], Name[MAX_PATH], Expected[MAX_PATH], Path[MAX_PATH];
    CComHeapPtr<ITEMIDLIST> Pidl;
    CComPtr<IShellFolder> Folder;
    PCUITEMID_CHILD Child;
    STRRET Str;
    HRESULT hr;
    PWSTR Src, Dst;

    hr = SHGetFolderPathW(NULL, CSIDL_DESKTOPDIRECTORY | CSIDL_FLAG_CREATE, NULL, SHGFP_TYPE_CURRENT, Desktop);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    GetWindowsDirectoryW(Root, _countof(Root));
    PathStripToRootW(Root);
    hr = SHParseDisplayName(Root, NULL, &Pidl, 0, NULL);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    hr = SHBindToParent(Pidl, IID_PPV_ARG(IShellFolder, &Folder), &Child);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    hr = Folder->GetDisplayNameOf(Child, SHGDN_NORMAL | SHGDN_INFOLDER, &Str);
    ok_hex(hr, S_OK);
    if (FAILED(hr) || FAILED(StrRetToBufW(&Str, Child, Name, _countof(Name))))
        return;
    for (Src = Dst = Name; *Src; Src++)
    {
        if (!wcschr(L"\\/:*?\"<>|", *Src))
            *Dst++ = *Src;
    }
    *Dst = UNICODE_NULL;
    StringCchPrintfW(Expected, _countof(Expected), L"%s - Shortcut.lnk", Name);
    if (FileExists(Desktop, Expected))
    {
        skip("The desktop already has %ls\n", Expected);
        return;
    }

    ok_hex(InvokeLink(Folder, Child), S_OK);
    ok(FileExists(Desktop, Expected), "%ls was not created on the desktop\n", Expected);
    RemoveFile(Desktop, Expected);
    PathCombineW(Path, Desktop, Name);
    StringCchCatW(Path, _countof(Path), L".lnk");
    DeleteFileW(Path);
}

static void TestNamespaceShortcut(void)
{
    static const PCWSTR Items[] =
    {
        L"::{845B0FB2-66E0-416B-8F91-314E23F7C12D}",
        L"::{1C6D6E08-2332-4A7B-A94D-6432DB2B5AE6}"
    };
    WCHAR Desktop[MAX_PATH], Name[MAX_PATH], Expected[MAX_PATH];
    CComHeapPtr<ITEMIDLIST> Computer;
    CComPtr<IShellFolder> Folder;
    HRESULT hr = SHGetFolderPathW(NULL, CSIDL_DESKTOPDIRECTORY | CSIDL_FLAG_CREATE, NULL,
                                  SHGFP_TYPE_CURRENT, Desktop);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    hr = SHGetFolderLocation(NULL, CSIDL_DRIVES, NULL, 0, &Computer);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    hr = SHBindToObject(NULL, Computer, NULL, IID_PPV_ARG(IShellFolder, &Folder));
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;

    for (UINT i = 0; i < _countof(Items); ++i)
    {
        CComHeapPtr<ITEMIDLIST> Child;
        STRRET Str;
        ULONG Eaten = 0;

        hr = Folder->ParseDisplayName(NULL, NULL, const_cast<LPWSTR>(Items[i]), &Eaten, &Child, NULL);
        if (FAILED(hr))
        {
            skip("%ls is not registered\n", Items[i]);
            continue;
        }
        hr = Folder->GetDisplayNameOf(Child, SHGDN_NORMAL | SHGDN_INFOLDER, &Str);
        ok_hex(hr, S_OK);
        if (FAILED(hr) || FAILED(StrRetToBufW(&Str, Child, Name, _countof(Name))))
            continue;

        StringCchPrintfW(Expected, _countof(Expected), L"%s - Shortcut.lnk", Name);
        if (FileExists(Desktop, Expected))
        {
            skip("The desktop already has %ls\n", Expected);
            continue;
        }

        ok_hex(InvokeLink(Folder, Child), S_OK);
        ok(FileExists(Desktop, Expected), "%ls was not created on the desktop\n", Expected);
        RemoveFile(Desktop, Expected);
    }
}

START_TEST(ShortcutNames)
{
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    ok_hex(hr, S_OK);
    TestFileShortcut();
    TestDriveShortcut();
    TestNamespaceShortcut();
    CoUninitialize();
}
