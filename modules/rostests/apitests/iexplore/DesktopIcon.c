/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Simple Web Browser icon of the desktop
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <shlobj.h>
#include <shlwapi.h>

static BOOL
IsHidden(HKEY Root, PCWSTR Menu)
{
    WCHAR Key[MAX_PATH] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\HideDesktopIcons\\";
    DWORD Hidden = 0, Size = sizeof(Hidden);

    StrCatBuffW(Key, Menu, ARRAYSIZE(Key));
    return SHGetValueW(Root, Key, L"{871C5380-42A0-1069-A2EA-08002B30309D}", NULL, &Hidden, &Size) == ERROR_SUCCESS && Hidden;
}

START_TEST(DesktopIcon)
{
    static const WCHAR Internet[] = L"::{871C5380-42A0-1069-A2EA-08002B30309D}";
    IShellFolder *Desktop = NULL;
    PIDLIST_RELATIVE Item = NULL;
    WCHAR Text[MAX_PATH];
    STRRET Name;
    HRESULT hr, Initialized;

    Initialized = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    hr = SHGetDesktopFolder(&Desktop);
    ok(hr == S_OK, "SHGetDesktopFolder returned 0x%08lx\n", hr);
    if (FAILED(hr))
        return;

    hr = IShellFolder_ParseDisplayName(Desktop, NULL, NULL, (PWSTR)Internet, NULL, &Item, NULL);
    ok(hr == S_OK, "The desktop does not know %ls: 0x%08lx\n", Internet, hr);
    if (SUCCEEDED(hr))
    {
        Text[0] = 0;
        hr = IShellFolder_GetDisplayNameOf(Desktop, (PCUITEMID_CHILD)Item, SHGDN_NORMAL, &Name);
        ok(hr == S_OK, "GetDisplayNameOf returned 0x%08lx\n", hr);
        if (SUCCEEDED(hr))
            StrRetToBufW(&Name, (PCUITEMID_CHILD)Item, Text, ARRAYSIZE(Text));
        if (PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_ENGLISH)
            ok(!wcscmp(Text, L"Simple Web Browser"), "The icon is named \"%ls\"\n", Text);
        else
            skip("The icon name is checked in English only\n");
        CoTaskMemFree(Item);
    }

    ok(!IsHidden(HKEY_LOCAL_MACHINE, L"NewStartPanel"), "The icon is hidden for every user\n");
    ok(!IsHidden(HKEY_LOCAL_MACHINE, L"ClassicStartMenu"), "The icon is hidden for every user of the classic Start menu\n");
    ok(!IsHidden(HKEY_CURRENT_USER, L"NewStartPanel"), "The icon is hidden for this user\n");
    ok(!IsHidden(HKEY_CURRENT_USER, L"ClassicStartMenu"), "The icon is hidden for this user of the classic Start menu\n");

    IShellFolder_Release(Desktop);
    if (SUCCEEDED(Initialized))
        CoUninitialize();
}
