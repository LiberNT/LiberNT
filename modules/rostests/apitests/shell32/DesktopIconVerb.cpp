/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which verb a double click on the icons of the desktop runs
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "shelltest.h"

static void TestDefaultVerb(PCWSTR Name, UINT Flags)
{
    CComHeapPtr<ITEMIDLIST> Item;
    CComPtr<IShellFolder> Folder;
    CComPtr<IContextMenu> Menu;
    PCUITEMID_CHILD Child;
    WCHAR Verb[64] = L"";
    HMENU Commands;
    HRESULT hr;
    UINT Id;

    hr = SHParseDisplayName(Name, NULL, &Item, 0, NULL);
    ok(hr == S_OK, "%S: hr 0x%lx\n", Name, hr);
    if (FAILED(hr))
        return;
    hr = SHBindToParent(Item, IID_PPV_ARGS(&Folder), &Child);
    ok(hr == S_OK, "%S: hr 0x%lx\n", Name, hr);
    if (FAILED(hr))
        return;
    hr = Folder->GetUIObjectOf(NULL, 1, &Child, IID_IContextMenu, NULL, (void **)&Menu);
    ok(hr == S_OK, "%S: hr 0x%lx\n", Name, hr);
    if (FAILED(hr))
        return;

    Commands = CreatePopupMenu();
    ok(Commands != NULL, "No menu\n");
    hr = Menu->QueryContextMenu(Commands, 0, 1, 0x7fff, Flags);
    ok(SUCCEEDED(hr), "%S, flags 0x%x: hr 0x%lx\n", Name, Flags, hr);
    Id = GetMenuDefaultItem(Commands, FALSE, 0);
    ok(Id != ~0U, "%S, flags 0x%x: no default verb\n", Name, Flags);
    if (Id != ~0U)
    {
        hr = Menu->GetCommandString(Id - 1, GCS_VERBW, NULL, (LPSTR)Verb, _countof(Verb));
        ok(hr == S_OK, "%S, flags 0x%x: hr 0x%lx\n", Name, Flags, hr);
        ok(!_wcsicmp(Verb, L"open"), "%S, flags 0x%x: the default verb is '%S'\n", Name, Flags, Verb);
    }
    DestroyMenu(Commands);
}

/* Both classes have verbs, but none of them is the default one */
static void TestNoDefault(PCWSTR Key)
{
    WCHAR Text[32] = L"";
    DWORD Size = sizeof(Text);
    LSTATUS Error;

    Error = RegGetValueW(HKEY_CLASSES_ROOT, Key, NULL, RRF_RT_REG_SZ, NULL, Text, &Size);
    ok(Error == ERROR_SUCCESS, "%S: error %ld\n", Key, Error);
    ok(!wcscmp(Text, L"none"), "%S: '%S'\n", Key, Text);
}

START_TEST(DesktopIconVerb)
{
    static const PCWSTR Names[] =
    {
        L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}", /* This PC */
        L"::{645FF040-5081-101B-9F08-00AA002F954E}", /* Recycle Bin */
        L"shell:NetworkPlacesFolder",
        L"::{59031A47-3F72-44A7-89C5-5595FE6B30EE}", /* The files of the user */
        L"::{5399E694-6CE5-4D6C-8FCE-1D8870FDCBA0}", /* Control Panel */
    };
    HRESULT hr;

    hr = OleInitialize(NULL);
    ok_hr(hr, S_OK);
    for (UINT i = 0; i < _countof(Names); i++)
    {
        TestDefaultVerb(Names[i], CMF_DEFAULTONLY);
        TestDefaultVerb(Names[i], CMF_NORMAL);
    }
    TestNoDefault(L"CLSID\\{20D04FE0-3AEA-1069-A2D8-08002B30309D}\\shell");
    TestNoDefault(L"CLSID\\{208D2C60-3AEA-1069-A2D7-08002B30309D}\\shell");
    OleUninitialize();
}
