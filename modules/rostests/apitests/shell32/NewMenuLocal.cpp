/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test New folder and New file in a folder of this computer: they are there when the call is back
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelltest.h"
#include <sddl.h>
#include <shellutils.h>

static ULONG Boxes;

static LRESULT CALLBACK CloseBoxes(int Code, WPARAM wParam, LPARAM lParam)
{
    WCHAR Class[16];

    if (Code == HCBT_ACTIVATE && GetClassNameW((HWND)wParam, Class, _countof(Class)) && !wcscmp(Class, L"#32770"))
    {
        Boxes++;
        PostMessageW((HWND)wParam, WM_COMMAND, IDCANCEL, 0);
        PostMessageW((HWND)wParam, WM_COMMAND, IDOK, 0);
    }
    return CallNextHookEx(NULL, Code, wParam, lParam);
}

static UINT Count(PCWSTR Folder, PWSTR Last, BOOL Files = FALSE)
{
    WCHAR Path[MAX_PATH];
    WIN32_FIND_DATAW Data;
    HANDLE Find;
    UINT Found = 0;

    PathCombineW(Path, Folder, L"*");
    Find = FindFirstFileW(Path, &Data);
    if (Find == INVALID_HANDLE_VALUE)
        return 0;
    do
    {
        if (!wcscmp(Data.cFileName, L".") || !wcscmp(Data.cFileName, L".."))
            continue;
        Found++;
        ok(((Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) == Files, "%ls has attributes 0x%lx\n", Data.cFileName,
           Data.dwFileAttributes);
        PathCombineW(Last, Folder, Data.cFileName);
    } while (FindNextFileW(Find, &Data));
    FindClose(Find);
    return Found;
}

/* the item of a menu or its submenus whose text contains the name */
static UINT FindItem(HMENU Menu, PCWSTR Name)
{
    WCHAR Text[128];
    UINT Id;
    int i;

    for (i = 0; i < GetMenuItemCount(Menu); i++)
    {
        MENUITEMINFOW Info = { sizeof(Info), MIIM_STRING | MIIM_ID | MIIM_SUBMENU };

        Info.dwTypeData = Text;
        Info.cch = _countof(Text);
        Text[0] = UNICODE_NULL;
        if (!GetMenuItemInfoW(Menu, i, TRUE, &Info))
            continue;
        if (Info.hSubMenu && (Id = FindItem(Info.hSubMenu, Name)))
            return Id;
        if (!Info.hSubMenu && wcsstr(Text, Name))
            return Info.wID;
    }
    return 0;
}

/* a folder, or a file of the class with this name */
static HRESULT NewItem(PCWSTR Folder, PCWSTR Name)
{
    CComPtr<IContextMenu> Menu;
    CComPtr<IContextMenu3> Opened;
    CComPtr<IShellExtInit> Init;
    UINT Id;
    CComHeapPtr<ITEMIDLIST> Pidl;
    CMINVOKECOMMANDINFO Info = { sizeof(Info) };
    HMENU Popup = CreatePopupMenu();
    HRESULT hr;

    hr = CoCreateInstance(CLSID_NewMenu, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IContextMenu, &Menu));
    if (SUCCEEDED(hr))
        hr = Menu->QueryInterface(IID_PPV_ARG(IShellExtInit, &Init));
    if (SUCCEEDED(hr))
        hr = SHParseDisplayName(Folder, NULL, &Pidl, 0, NULL);
    if (SUCCEEDED(hr))
        hr = Init->Initialize(Pidl, NULL, NULL);
    if (SUCCEEDED(hr))
        hr = Menu->QueryContextMenu(Popup, 0, 1, 0x7fff, CMF_NORMAL);
    ok(SUCCEEDED(hr), "There is no menu for %ls: 0x%lx\n", Folder, hr);
    if (SUCCEEDED(hr))
    {
        Info.lpVerb = CMDSTR_NEWFOLDERA;
        Info.nShow = SW_SHOWNORMAL;
        if (Name)
        {
            /* the submenu is filled when it opens */
            if (SUCCEEDED(Menu->QueryInterface(IID_PPV_ARG(IContextMenu3, &Opened))))
                Opened->HandleMenuMsg(WM_INITMENUPOPUP, (WPARAM)GetSubMenu(Popup, 0), 0);
            Id = FindItem(Popup, Name);
            ok(Id != 0, "The menu has no %ls\n", Name);
            Info.lpVerb = MAKEINTRESOURCEA(Id - 1);
            if (!Id)
                hr = E_FAIL;
        }
        if (SUCCEEDED(hr))
            hr = Menu->InvokeCommand(&Info);
    }
    DestroyMenu(Popup);
    return hr;
}

static HRESULT NewFolder(PCWSTR Folder)
{
    return NewItem(Folder, NULL);
}

static void TestNewFile(void)
{
    static const WCHAR Text[] = L"LntNewFile", Data[] = L"";
    WCHAR Folder[MAX_PATH], First[MAX_PATH], Last[MAX_PATH];
    WIN32_FILE_ATTRIBUTE_DATA Attributes;
    HRESULT hr;
    UINT i;

    SHSetValueW(HKEY_CURRENT_USER, L"Software\\Classes\\.lntnew", NULL, REG_SZ, L"lntnewfile", sizeof(L"lntnewfile"));
    SHSetValueW(HKEY_CURRENT_USER, L"Software\\Classes\\.lntnew\\ShellNew", L"NullFile", REG_SZ, Data, sizeof(Data));
    SHSetValueW(HKEY_CURRENT_USER, L"Software\\Classes\\lntnewfile", NULL, REG_SZ, Text, sizeof(Text));
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST | SHCNF_FLUSH, NULL, NULL);
    GetTempPathW(_countof(Folder), Folder);
    PathAppendW(Folder, L"lntnewfiles");
    ok(CreateDirectoryW(Folder, NULL), "The folder could not be created, error %lu\n", GetLastError());
    Boxes = 0;
    for (i = 1; i <= 3; i++)
    {
        hr = NewItem(Folder, Text);
        ok(hr == S_OK, "%u: InvokeCommand returned 0x%lx\n", i, hr);
        ok(Count(Folder, Last, TRUE) == i, "%u: There are %u files\n", i, Count(Folder, Last, TRUE));
        ok(!_wcsicmp(PathFindExtensionW(Last), L".lntnew"), "%u: The file is %ls\n", i, Last);
        ok(GetFileAttributesExW(Last, GetFileExInfoStandard, &Attributes) && !Attributes.nFileSizeLow, "%u: The file is not empty\n", i);
        if (i == 1)
            wcscpy(First, Last);
    }
    ok(DeleteFileW(First), "The first file could not be removed, error %lu\n", GetLastError());
    ok(NewItem(Folder, Text) == S_OK, "InvokeCommand failed\n");
    ok(PathFileExistsW(First), "The free name was not used\n");
    ok(Boxes == 0, "%lu messages came up\n", Boxes);
    while (Count(Folder, Last, TRUE) && DeleteFileW(Last));
    ok(RemoveDirectoryW(Folder), "The folder could not be removed, error %lu\n", GetLastError());
    SHDeleteKeyW(HKEY_CURRENT_USER, L"Software\\Classes\\.lntnew");
    SHDeleteKeyW(HKEY_CURRENT_USER, L"Software\\Classes\\lntnewfile");
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST | SHCNF_FLUSH, NULL, NULL);
}

START_TEST(NewMenuLocal)
{
    CCoInit Init;
    WCHAR Folder[MAX_PATH], First[MAX_PATH], Last[MAX_PATH];
    PSECURITY_DESCRIPTOR Descriptor;
    HHOOK Hook = SetWindowsHookExW(WH_CBT, CloseBoxes, NULL, GetCurrentThreadId());
    HRESULT hr;
    UINT i;

    ok(Hook != NULL, "SetWindowsHookExW failed with error %lu\n", GetLastError());
    GetTempPathW(_countof(Folder), Folder);
    PathAppendW(Folder, L"lntnewmenu");
    ok(CreateDirectoryW(Folder, NULL), "The folder could not be created, error %lu\n", GetLastError());

    /* the item is there when the call is back, and the next ones find their names taken */
    for (i = 1; i <= 3; i++)
    {
        hr = NewFolder(Folder);
        ok(hr == S_OK, "%u: InvokeCommand returned 0x%lx\n", i, hr);
        ok(Count(Folder, Last) == i, "%u: There are %u folders\n", i, Count(Folder, Last));
        if (i == 1)
            wcscpy(First, Last);
    }
    ok(Boxes == 0, "%lu messages came up\n", Boxes);

    /* the first free name is used again */
    ok(RemoveDirectoryW(First), "The first folder could not be removed, error %lu\n", GetLastError());
    ok(NewFolder(Folder) == S_OK, "InvokeCommand failed\n");
    ok(PathIsDirectoryW(First), "The free name was not used\n");
    ok(Count(Folder, Last) == 3, "There are %u folders\n", Count(Folder, Last));

    /* nobody may add anything here, not even an administrator */
    ok(ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(D;;0x6;;;WD)(A;OICI;GA;;;WD)", SDDL_REVISION_1, &Descriptor, NULL),
       "There is no descriptor, error %lu\n", GetLastError());
    ok(SetFileSecurityW(Folder, DACL_SECURITY_INFORMATION, Descriptor), "SetFileSecurityW failed with error %lu\n", GetLastError());
    LocalFree(Descriptor);
    Boxes = 0;
    hr = NewFolder(Folder);
    ok(FAILED(hr), "InvokeCommand returned 0x%lx\n", hr);
    ok(Boxes == 1, "%lu messages came up\n", Boxes);
    ok(Count(Folder, Last) == 3, "There are %u folders\n", Count(Folder, Last));

    while (Count(Folder, Last) && RemoveDirectoryW(Last));
    ok(RemoveDirectoryW(Folder), "The folder could not be removed, error %lu\n", GetLastError());
    TestNewFile();
    UnhookWindowsHookEx(Hook);
}
