/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test the User's Files folder of the desktop namespace
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "shelltest.h"
#include <shellutils.h>

START_TEST(UsersFilesFolder)
{
    WCHAR szProfile[MAX_PATH];
    CComHeapPtr<ITEMIDLIST> pidlUsersFiles, pidlProfile, pidlDocuments;
    CComHeapPtr<WCHAR> pszUsersFiles, pszProfile;
    CComPtr<IShellFolder> psfDesktop, psfUsersFiles;
    CComPtr<IEnumIDList> penum;
    SFGAOF Attributes;
    HRESULT hr;

    hr = CoInitialize(NULL);
    ok_hr(hr, S_OK);

    Attributes = SFGAO_FOLDER | SFGAO_FILESYSTEM | SFGAO_NONENUMERATED;
    hr = SHParseDisplayName(L"::{59031a47-3f72-44a7-89c5-5595fe6b30ee}", NULL, &pidlUsersFiles, Attributes,
                            &Attributes);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        ok(Attributes & SFGAO_FOLDER, "User's Files is not a folder (0x%lx)\n", Attributes);
        ok(Attributes & SFGAO_FILESYSTEM, "User's Files is not in the file system (0x%lx)\n", Attributes);
        ok(!(Attributes & SFGAO_NONENUMERATED), "User's Files is not enumerated (0x%lx)\n", Attributes);

        ok(SHGetSpecialFolderPathW(NULL, szProfile, CSIDL_PROFILE, FALSE), "No profile folder\n");
        hr = SHParseDisplayName(szProfile, NULL, &pidlProfile, 0, NULL);
        ok_hr(hr, S_OK);
        hr = SHGetNameFromIDList(pidlUsersFiles, SIGDN_NORMALDISPLAY, &pszUsersFiles);
        ok_hr(hr, S_OK);
        if (pidlProfile)
        {
            hr = SHGetNameFromIDList(pidlProfile, SIGDN_NORMALDISPLAY, &pszProfile);
            ok_hr(hr, S_OK);
        }
        if (pszUsersFiles && pszProfile)
            ok(!wcscmp(pszUsersFiles, pszProfile), "User's Files is named '%S', the profile folder '%S'\n",
               (PWSTR)pszUsersFiles, (PWSTR)pszProfile);

        hr = SHGetDesktopFolder(&psfDesktop);
        ok_hr(hr, S_OK);
        if (psfDesktop)
        {
            hr = psfDesktop->BindToObject(pidlUsersFiles, NULL, IID_PPV_ARG(IShellFolder, &psfUsersFiles));
            ok_hr(hr, S_OK);
        }
        if (psfUsersFiles)
        {
            hr = psfUsersFiles->EnumObjects(NULL, SHCONTF_FOLDERS | SHCONTF_NONFOLDERS, &penum);
            ok_hr(hr, S_OK);
        }
    }

    Attributes = SFGAO_NONENUMERATED;
    hr = SHParseDisplayName(L"::{450D8FBA-AD25-11D0-98A8-0800361B1103}", NULL, &pidlDocuments, Attributes,
                            &Attributes);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
        ok(Attributes & SFGAO_NONENUMERATED, "Documents is enumerated on the desktop (0x%lx)\n", Attributes);

    CoUninitialize();
}

static void CheckDesktopRenameAvailability(IShellFolder *desktop, PCWSTR parsingName, BOOL expected)
{
    CComHeapPtr<ITEMIDLIST> pidl;
    HRESULT hr = SHParseDisplayName(parsingName, NULL, &pidl, 0, NULL);
    ok(SUCCEEDED(hr) && pidl, "Could not parse %S: %#lx\n", parsingName, hr);
    if (FAILED(hr) || !pidl)
        return;

    PCUITEMID_CHILD child = pidl;
    SFGAOF attributes = SFGAO_CANRENAME;
    hr = desktop->GetAttributesOf(1, &child, &attributes);
    ok_hr(hr, S_OK);
    ok(!!(attributes & SFGAO_CANRENAME) == expected, "Unexpected Rename attribute for %S: %#lx\n",
       parsingName, attributes);

    CComPtr<IContextMenu> menu;
    hr = desktop->GetUIObjectOf(NULL, 1, &child, IID_IContextMenu, NULL, reinterpret_cast<void **>(&menu));
    ok(SUCCEEDED(hr) && menu, "Could not obtain context menu for %S: %#lx\n", parsingName, hr);
    if (FAILED(hr) || !menu)
        return;

    HMENU popup = CreatePopupMenu();
    ok(popup != NULL, "Could not create popup menu\n");
    if (!popup)
        return;

    hr = menu->QueryContextMenu(popup, 0, 1, 0x7fff, CMF_CANRENAME);
    ok(SUCCEEDED(hr), "QueryContextMenu failed for %S: %#lx\n", parsingName, hr);
    if (SUCCEEDED(hr))
    {
        UINT matches = 0;
        const INT count = GetMenuItemCount(popup);
        for (INT index = 0; index < count; ++index)
        {
            WCHAR caption[64];
            INT length = GetMenuStringW(popup, index, caption, _countof(caption), MF_BYPOSITION);
            if (!length)
                continue;
            WCHAR *marker = wcschr(caption, L'&');
            if (marker)
                memmove(marker, marker + 1, (caption + length - marker) * sizeof(*marker));
            if (!_wcsicmp(caption, L"Rename"))
                ++matches;
        }
        ok(matches == static_cast<UINT>(expected), "Unexpected Rename menu count for %S: %u\n",
           parsingName, matches);
    }
    DestroyMenu(popup);
}

START_TEST(DesktopRenameAvailability)
{
    if (GetUserDefaultUILanguage() != MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US))
    {
        skip("Rename menu text requires US English\n");
        return;
    }
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(SUCCEEDED(hr), "Could not initialize COM: %#lx\n", hr);
    if (FAILED(hr))
        return;
    {
        CComPtr<IShellFolder> desktop;
        hr = SHGetDesktopFolder(&desktop);
        ok(SUCCEEDED(hr) && desktop, "Could not get the desktop folder: %#lx\n", hr);
        if (SUCCEEDED(hr) && desktop)
        {
            CheckDesktopRenameAvailability(desktop, L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}", TRUE);
            CheckDesktopRenameAvailability(desktop, L"::{208D2C60-3AEA-1069-A2D7-08002B30309D}", TRUE);
            CheckDesktopRenameAvailability(desktop, L"::{645FF040-5081-101B-9F08-00AA002F954E}", TRUE);
            CheckDesktopRenameAvailability(desktop, L"::{59031A47-3F72-44A7-89C5-5595FE6B30EE}", FALSE);
            CheckDesktopRenameAvailability(desktop, L"::{5399E694-6CE5-4D6C-8FCE-1D8870FDCBA0}", FALSE);
        }
    }
    CoUninitialize();
}
