/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Descriptions of component categories in languages with short and long identifiers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <windows.h>
#include <objbase.h>
#include <comcat.h>

static const CATID Category = {0x6b1c3e52, 0x8f0d, 0x4a7e, {0x9c, 0x31, 0x52, 0x1e, 0x7d, 0x40, 0xa6, 0x18}};

static const struct
{
    LCID Language;
    PCWSTR Description;
} Descriptions[] =
{
    { 0x409, L"English, United States" },
    { 0x10407, L"German, phone book order" },
    { 0x1040e, L"Hungarian, technical order" },
    { 0x30404, L"Chinese, bopomofo order" },
    { 0x7fffffff, L"The longest identifier" },
};

START_TEST(CategoryDescription)
{
    ICatRegister *Register;
    ICatInformation *Information;
    IEnumCATEGORYINFO *Enum;
    CATEGORYINFO Info;
    LPWSTR Text;
    HRESULT hr;
    ULONG i, Count;
    BOOL Found;

    hr = CoInitialize(NULL);
    ok_hex(hr, S_OK);

    hr = CoCreateInstance(&CLSID_StdComponentCategoriesMgr, NULL, CLSCTX_INPROC_SERVER, &IID_ICatRegister, (void **)&Register);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
    {
        CoUninitialize();
        return;
    }
    hr = ICatRegister_QueryInterface(Register, &IID_ICatInformation, (void **)&Information);
    ok_hex(hr, S_OK);

    for (i = 0; i < _countof(Descriptions); i++)
    {
        ZeroMemory(&Info, sizeof(Info));
        Info.catid = Category;
        Info.lcid = Descriptions[i].Language;
        lstrcpynW(Info.szDescription, Descriptions[i].Description, _countof(Info.szDescription));
        hr = ICatRegister_RegisterCategories(Register, 1, &Info);
        ok(hr == S_OK, "0x%lx: RegisterCategories returned 0x%lx\n", Descriptions[i].Language, hr);
    }

    for (i = 0; i < _countof(Descriptions); i++)
    {
        Text = NULL;
        hr = ICatInformation_GetCategoryDesc(Information, (REFCATID)&Category, Descriptions[i].Language, &Text);
        ok(hr == S_OK, "0x%lx: GetCategoryDesc returned 0x%lx\n", Descriptions[i].Language, hr);
        ok(Text && !lstrcmpW(Text, Descriptions[i].Description), "0x%lx: got %s\n", Descriptions[i].Language, wine_dbgstr_w(Text));
        CoTaskMemFree(Text);

        Enum = NULL;
        hr = ICatInformation_EnumCategories(Information, Descriptions[i].Language, &Enum);
        ok(hr == S_OK, "0x%lx: EnumCategories returned 0x%lx\n", Descriptions[i].Language, hr);
        Found = FALSE;
        while (Enum && !Found && IEnumCATEGORYINFO_Next(Enum, 1, &Info, &Count) == S_OK)
            Found = IsEqualGUID(&Info.catid, &Category);
        ok(Found, "0x%lx: the category is missing\n", Descriptions[i].Language);
        if (Found)
            ok(!lstrcmpW(Info.szDescription, Descriptions[i].Description), "0x%lx: got %s\n", Descriptions[i].Language, wine_dbgstr_w(Info.szDescription));
        if (Enum)
            IEnumCATEGORYINFO_Release(Enum);
    }

    hr = ICatRegister_UnRegisterCategories(Register, 1, (CATID *)&Category);
    ok_hex(hr, S_OK);

    ICatInformation_Release(Information);
    ICatRegister_Release(Register);
    CoUninitialize();
}
