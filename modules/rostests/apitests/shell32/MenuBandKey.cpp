/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test who closes the key that a menu band gets with its folder
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelltest.h"
#include <shlwapi.h>
#include <shellutils.h>

#define TEST_KEY L"Software\\LiberNT MenuBandKey"

/* So many values tell the key of the test from one that got the same handle later */
#define VALUES 13

static HKEY OpenTestKey()
{
    HKEY Key = NULL;
    LSTATUS Status = RegCreateKeyExW(HKEY_CURRENT_USER, TEST_KEY, 0, NULL, REG_OPTION_VOLATILE, KEY_READ | KEY_WRITE, NULL, &Key, NULL);
    WCHAR Name[2] = L"a";

    ok(Status == ERROR_SUCCESS, "RegCreateKeyExW gave %ld\n", Status);
    for (; Name[0] < L'a' + VALUES; Name[0]++)
        RegSetValueExW(Key, Name, 0, REG_SZ, reinterpret_cast<const BYTE *>(L""), sizeof(WCHAR));
    return Key;
}

static BOOL IsOpen(HKEY Key)
{
    DWORD Values = 0;

    return RegQueryInfoKeyW(Key, NULL, NULL, NULL, NULL, NULL, NULL, &Values, NULL, NULL, NULL, NULL) == ERROR_SUCCESS && Values == VALUES;
}

static HRESULT OpenFolder(int Id, IShellFolder **Folder, LPITEMIDLIST *Location)
{
    CComPtr<IShellFolder> Desktop;
    HRESULT hr = SHGetSpecialFolderLocation(NULL, Id, Location);

    if (SUCCEEDED(hr))
        hr = SHGetDesktopFolder(&Desktop);
    return FAILED(hr) ? hr : Desktop->BindToObject(*Location, NULL, IID_PPV_ARG(IShellFolder, Folder));
}

static HRESULT CreateMenu(IShellMenu **Menu)
{
    HRESULT hr = CoCreateInstance(CLSID_MenuBand, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IShellMenu, Menu));

    return FAILED(hr) ? hr : (*Menu)->Initialize(NULL, 11, 22, SMINIT_VERTICAL);
}

/* The menu takes the key with its first folder, and closes it when it goes */
static void TestClosed(IShellFolder *Folder, LPCITEMIDLIST Location)
{
    CComPtr<IShellMenu> Menu;
    HKEY Key = OpenTestKey();
    HRESULT hr = CreateMenu(&Menu);

    ok(hr == S_OK, "Creating the menu gave %#lx\n", hr);
    if (FAILED(hr))
        return;
    hr = Menu->SetShellFolder(Folder, Location, Key, SMSET_TOP);
    ok(hr == S_OK, "SetShellFolder gave %#lx\n", hr);
    ok(IsOpen(Key), "The key is closed while the menu lives\n");
    Menu.Release();
    ok(!IsOpen(Key), "The key is still open without the menu\n");
}

/* A later folder brings no key and no flags: both stay those of the first, and the new key stays with the caller */
static void TestSecond(IShellFolder *Folder, LPCITEMIDLIST Location, IShellFolder *Other, LPCITEMIDLIST OtherLocation)
{
    CComPtr<IShellMenu> Menu;
    CComHeapPtr<ITEMIDLIST> Current;
    CComPtr<IShellFolder> CurrentFolder;
    HKEY First = OpenTestKey(), Second = OpenTestKey();
    DWORD Flags = 0;
    HRESULT hr = CreateMenu(&Menu);

    ok(hr == S_OK, "Creating the menu gave %#lx\n", hr);
    if (FAILED(hr))
        return;
    hr = Menu->SetShellFolder(Folder, Location, First, SMSET_TOP);
    ok(hr == S_OK, "The first SetShellFolder gave %#lx\n", hr);
    hr = Menu->SetShellFolder(Other, OtherLocation, Second, SMSET_BOTTOM);
    ok(hr == S_OK, "The second SetShellFolder gave %#lx\n", hr);
    ok(IsOpen(First) && IsOpen(Second), "A key is closed while the menu lives\n");
    hr = Menu->GetShellFolder(&Flags, &Current, IID_PPV_ARG(IShellFolder, &CurrentFolder));
    ok(hr == S_OK && CurrentFolder, "GetShellFolder gave %#lx\n", hr);
    ok(Current && ILIsEqual(Current, OtherLocation), "The menu does not have the second folder\n");
    ok(Flags == SMSET_TOP, "The flags are %#lx\n", Flags);
    CurrentFolder.Release();
    Menu.Release();
    ok(!IsOpen(First), "The first key is still open without the menu\n");
    ok(IsOpen(Second), "The second key is closed\n");
    RegCloseKey(Second);
}

/* The key of a call that fails stays with the caller */
static void TestRefused(IShellFolder *Folder, LPCITEMIDLIST Location)
{
    CComPtr<IShellMenu> Menu;
    HKEY First = OpenTestKey(), Key = OpenTestKey();
    DWORD Flags = 0x55;
    HRESULT hr = CreateMenu(&Menu);

    ok(hr == S_OK, "Creating the menu gave %#lx\n", hr);
    if (FAILED(hr))
        return;
    hr = Menu->GetShellFolder(&Flags, NULL, IID_NULL, NULL);
    ok(hr == E_FAIL, "GetShellFolder without a folder gave %#lx\n", hr);
    hr = Menu->SetShellFolder(Folder, Location, First, SMSET_TOP);
    ok(hr == S_OK, "SetShellFolder gave %#lx\n", hr);
    hr = Menu->SetShellFolder(NULL, NULL, Key, SMSET_TOP);
    ok(hr == E_INVALIDARG, "SetShellFolder without a folder gave %#lx\n", hr);
    Menu.Release();
    ok(!IsOpen(First), "The key of the menu is still open without it\n");
    ok(IsOpen(Key), "The key of the caller is closed\n");
    RegCloseKey(Key);
}

/* A caller can ask for the flags alone */
static void TestFlags(IShellFolder *Folder, LPCITEMIDLIST Location)
{
    CComPtr<IShellMenu> Menu;
    DWORD Flags = 0;
    HRESULT hr = CreateMenu(&Menu);

    ok(hr == S_OK, "Creating the menu gave %#lx\n", hr);
    if (FAILED(hr))
        return;
    Menu->SetShellFolder(Folder, Location, NULL, SMSET_BOTTOM);
    hr = Menu->GetShellFolder(&Flags, NULL, IID_NULL, NULL);
    ok(hr == S_OK && Flags == SMSET_BOTTOM, "GetShellFolder gave %#lx, flags %#lx\n", hr, Flags);
}

START_TEST(MenuBandKey)
{
    CComPtr<IShellFolder> Windows, Drives;
    CComHeapPtr<ITEMIDLIST> WindowsLocation, DrivesLocation;
    HRESULT hr = OleInitialize(NULL);

    ok(SUCCEEDED(hr), "OleInitialize gave %#lx\n", hr);
    hr = OpenFolder(CSIDL_WINDOWS, &Windows, &WindowsLocation);
    ok(hr == S_OK, "The Windows folder gave %#lx\n", hr);
    if (SUCCEEDED(hr))
        hr = OpenFolder(CSIDL_DRIVES, &Drives, &DrivesLocation);
    ok(hr == S_OK, "The folder of the drives gave %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        TestClosed(Windows, WindowsLocation);
        TestSecond(Windows, WindowsLocation, Drives, DrivesLocation);
        TestRefused(Windows, WindowsLocation);
        TestFlags(Windows, WindowsLocation);
    }
    RegDeleteKeyW(HKEY_CURRENT_USER, TEST_KEY);
    Windows.Release();
    Drives.Release();
    OleUninitialize();
}
