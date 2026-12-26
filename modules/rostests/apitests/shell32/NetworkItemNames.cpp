/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the names the desktop folder gives servers, shares and what is below them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelltest.h"

static void
CheckName(PCWSTR Path, DWORD Flags, PCWSTR Expected)
{
    CComPtr<IShellFolder> Desktop;
    LPITEMIDLIST Pidl = SHSimpleIDListFromPath(Path);
    WCHAR Text[MAX_PATH] = L"";
    STRRET Result;
    HRESULT hr;

    ok(Pidl != NULL, "%ls: no item list\n", Path);
    if (!Pidl)
        return;
    hr = SHGetDesktopFolder(&Desktop);
    ok_hex(hr, S_OK);
    if (hr == S_OK)
    {
        Result.uType = STRRET_CSTR;
        Result.cStr[0] = ANSI_NULL;
        hr = Desktop->GetDisplayNameOf((PCUITEMID_CHILD)Pidl, Flags, &Result);
        if (hr == S_OK)
            hr = StrRetToBufW(&Result, NULL, Text, _countof(Text));
        ok(hr == S_OK, "%ls: %04lx gives hr 0x%lx\n", Path, Flags, hr);
        ok(!wcscmp(Text, Expected), "%ls: %04lx gives \"%ls\", expected \"%ls\"\n", Path, Flags, Text, Expected);
    }
    ILFree(Pidl);
}

START_TEST(NetworkItemNames)
{
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    ok(SUCCEEDED(hr), "hr 0x%lx\n", hr);
    CheckName(L"\\\\lntnames\\data", SHGDN_FORPARSING, L"\\\\lntnames\\data");
    CheckName(L"\\\\lntnames\\data", SHGDN_NORMAL, L"data (\\\\lntnames)");
    CheckName(L"\\\\lntnames\\data", SHGDN_INFOLDER, L"data");
    CheckName(L"\\\\lntnames\\data\\one", SHGDN_FORPARSING, L"\\\\lntnames\\data\\one");
    CheckName(L"\\\\lntnames\\data\\one", SHGDN_FORPARSING | SHGDN_FORADDRESSBAR, L"\\\\lntnames\\data\\one");
    CheckName(L"\\\\lntnames\\data\\one", SHGDN_NORMAL, L"one");
    CheckName(L"\\\\lntnames\\data\\one", SHGDN_INFOLDER, L"one");
    CheckName(L"\\\\lntnames\\data\\one", SHGDN_INFOLDER | SHGDN_FORPARSING, L"one");
    CheckName(L"\\\\lntnames\\data\\one\\two.txt", SHGDN_FORPARSING, L"\\\\lntnames\\data\\one\\two.txt");
    CheckName(L"\\\\lntnames\\data\\one\\two.txt", SHGDN_INFOLDER | SHGDN_FORPARSING, L"two.txt");
    if (SUCCEEDED(hr))
        CoUninitialize();
}
