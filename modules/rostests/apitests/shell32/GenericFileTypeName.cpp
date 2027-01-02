/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate the Simplified Chinese type name of an unassociated file
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include "shelltest.h"

START_TEST(GenericFileTypeName)
{
    const LANGID chinese = MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_SIMPLIFIED);
    const LANGID original = GetThreadUILanguage();
    const UINT flags = SHGFI_USEFILEATTRIBUTES | SHGFI_TYPENAME;
    SHFILEINFOW info = {};
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(SUCCEEDED(hr), "CoInitializeEx failed: %#lx\n", hr);
    if (FAILED(hr))
        return;

    if (SetThreadUILanguage(chinese) != chinese ||
        !SHGetFileInfoW(L"lnt-filetype-fixture", FILE_ATTRIBUTE_DIRECTORY, &info, sizeof(info), flags) ||
        wcscmp(info.szTypeName, L"\x6587\x4ef6\x5939"))
    {
        skip("Simplified Chinese shell resources are unavailable\n");
    }
    else
    {
        ZeroMemory(&info, sizeof(info));
        DWORD_PTR result = SHGetFileInfoW(L"lnt-filetype-fixture.lntfnzhtest", FILE_ATTRIBUTE_NORMAL,
                                          &info, sizeof(info), flags);
        ok(result != 0, "SHGetFileInfoW failed for the unassociated file type\n");
        if (result)
            ok(!wcscmp(info.szTypeName, L"LNTFNZHTEST \x6587\x4ef6"), "Unexpected type name %s\n",
               wine_dbgstr_w(info.szTypeName));
    }

    ok(SetThreadUILanguage(original) == original, "Could not restore the thread UI language\n");
    CoUninitialize();
}
