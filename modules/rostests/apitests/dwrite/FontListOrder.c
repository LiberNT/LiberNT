/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Ranked DirectWrite font list entries and index boundaries
 */

#define COBJMACROS
#define CONST_VTABLE
#define WIDL_C_INLINE_WRAPPERS
#include <apitest.h>
#include <initguid.h>
#include <dwrite_3.h>

static void check_ranked_entry(IDWriteFontList *list, IDWriteFontList1 *list1, UINT32 index)
{
    IDWriteFontFaceReference *reference = NULL;
    IDWriteFontFace3 *face = NULL;
    IDWriteFont3 *font1 = NULL;
    IDWriteFont *font = NULL;
    HRESULT hr;

    hr = IDWriteFontList_GetFont(list, index, &font);
    ok(hr == S_OK && font, "GetFont(%u) returned %#lx, font %p.\n", index, hr, font);
    if (!font)
        return;

    hr = IDWriteFontList1_GetFont(list1, index, &font1);
    ok(hr == S_OK && font1, "IDWriteFontList1::GetFont(%u) returned %#lx, font %p.\n", index, hr, font1);
    if (font1)
    {
        ok(IDWriteFont3_GetWeight(font1) == IDWriteFont_GetWeight(font), "Font %u has a different weight.\n", index);
        ok(IDWriteFont3_GetStretch(font1) == IDWriteFont_GetStretch(font), "Font %u has a different stretch.\n", index);
        ok(IDWriteFont3_GetStyle(font1) == IDWriteFont_GetStyle(font), "Font %u has a different style.\n", index);
        ok(IDWriteFont3_GetSimulations(font1) == IDWriteFont_GetSimulations(font),
                "Font %u has different simulations.\n", index);
        IDWriteFont3_Release(font1);
    }

    ok(IDWriteFontList1_GetFontLocality(list1, index) == DWRITE_LOCALITY_LOCAL, "Font %u is not local.\n", index);
    hr = IDWriteFontList1_GetFontFaceReference(list1, index, &reference);
    ok(hr == S_OK && reference, "GetFontFaceReference(%u) returned %#lx, reference %p.\n", index, hr, reference);
    if (reference)
    {
        hr = IDWriteFontFaceReference_CreateFontFace(reference, &face);
        ok(hr == S_OK && face, "CreateFontFace for font %u returned %#lx, face %p.\n", index, hr, face);
        if (face)
        {
            ok(IDWriteFontFace3_GetWeight(face) == IDWriteFont_GetWeight(font),
                    "The face for font %u has a different weight.\n", index);
            ok(IDWriteFontFace3_GetStretch(face) == IDWriteFont_GetStretch(font),
                    "The face for font %u has a different stretch.\n", index);
            if (!(IDWriteFont_GetSimulations(font) & DWRITE_FONT_SIMULATIONS_OBLIQUE))
                ok(IDWriteFontFace3_GetStyle(face) == IDWriteFont_GetStyle(font),
                        "The face for font %u has a different style.\n", index);
            ok(IDWriteFontFace3_GetSimulations(face) == IDWriteFont_GetSimulations(font),
                    "The face for font %u has different simulations.\n", index);
            IDWriteFontFace3_Release(face);
        }
        IDWriteFontFaceReference_Release(reference);
    }
    IDWriteFont_Release(font);
}

static void check_outside_ranked_list(IDWriteFontList *list, IDWriteFontList1 *list1, UINT32 index)
{
    IDWriteFontFaceReference *reference = (void *)0xdeadbeef;
    IDWriteFont3 *font1 = (void *)0xdeadbeef;
    IDWriteFont *font = (void *)0xdeadbeef;
    HRESULT hr;

    hr = IDWriteFontList_GetFont(list, index, &font);
    ok(hr == E_FAIL && !font, "GetFont(%u) returned %#lx, font %p.\n", index, hr, font);
    hr = IDWriteFontList1_GetFont(list1, index, &font1);
    ok(hr == E_FAIL && !font1, "IDWriteFontList1::GetFont(%u) returned %#lx, font %p.\n", index, hr, font1);
    hr = IDWriteFontList1_GetFontFaceReference(list1, index, &reference);
    ok(hr == E_FAIL && !reference, "GetFontFaceReference(%u) returned %#lx, reference %p.\n", index, hr, reference);
    ok(IDWriteFontList1_GetFontLocality(list1, index) == DWRITE_LOCALITY_REMOTE, "Index %u is not remote.\n", index);
}

static void check_ranked_font(IDWriteFontFamily *family, DWRITE_FONT_WEIGHT weight, DWRITE_FONT_STYLE style)
{
    IDWriteFont *first = NULL, *ranked = NULL;
    IDWriteFontList *list = NULL;
    IDWriteFontList1 *list1 = NULL;
    UINT32 count, i;
    HRESULT hr;

    hr = IDWriteFontFamily_GetFirstMatchingFont(family, weight, DWRITE_FONT_STRETCH_NORMAL, style, &first);
    ok(hr == S_OK && first, "GetFirstMatchingFont(%u, %u) returned %#lx, font %p.\n", weight, style, hr, first);
    if (!first)
        return;

    hr = IDWriteFontFamily_GetMatchingFonts(family, weight, DWRITE_FONT_STRETCH_NORMAL, style, &list);
    ok(hr == S_OK && list, "GetMatchingFonts(%u, %u) returned %#lx, list %p.\n", weight, style, hr, list);
    if (!list)
    {
        IDWriteFont_Release(first);
        return;
    }

    count = IDWriteFontList_GetFontCount(list);
    ok(count > 0, "No ranked fonts for weight %u and style %u.\n", weight, style);
    if (count)
    {
        hr = IDWriteFontList_GetFont(list, 0, &ranked);
        ok(hr == S_OK && ranked, "GetFont returned %#lx, font %p.\n", hr, ranked);
        if (ranked)
        {
            ok(IDWriteFont_GetWeight(ranked) == IDWriteFont_GetWeight(first),
                    "Ranked weight %u differs from first match %u for request %u.\n",
                    IDWriteFont_GetWeight(ranked), IDWriteFont_GetWeight(first), weight);
            ok(IDWriteFont_GetStyle(ranked) == IDWriteFont_GetStyle(first),
                    "Ranked style %u differs from first match %u for request %u.\n",
                    IDWriteFont_GetStyle(ranked), IDWriteFont_GetStyle(first), style);
            IDWriteFont_Release(ranked);
        }

        hr = IDWriteFontList_QueryInterface(list, &IID_IDWriteFontList1, (void **)&list1);
        if (hr == E_NOINTERFACE)
            skip("IDWriteFontList1 is unavailable.\n");
        else
            ok(hr == S_OK && list1, "QueryInterface returned %#lx, list %p.\n", hr, list1);
        if (list1)
        {
            for (i = 0; i < count; ++i)
                check_ranked_entry(list, list1, i);

            check_outside_ranked_list(list, list1, count);
            check_outside_ranked_list(list, list1, count + 1);
            check_outside_ranked_list(list, list1, ~0u);
            IDWriteFontList1_Release(list1);
        }
    }
    IDWriteFontList_Release(list);
    IDWriteFont_Release(first);
}

START_TEST(FontListOrder)
{
    static const WCHAR *const names[] = { L"Tahoma", L"Arial" };
    IDWriteFactory *factory;
    IDWriteFontCollection *collection;
    IDWriteFontFamily *family;
    UINT32 i, index;
    BOOL exists;
    HRESULT hr;

    hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, &IID_IDWriteFactory, (IUnknown **)&factory);
    ok(hr == S_OK, "DWriteCreateFactory returned %#lx.\n", hr);
    if (FAILED(hr))
        return;

    hr = IDWriteFactory_GetSystemFontCollection(factory, &collection, FALSE);
    ok(hr == S_OK, "GetSystemFontCollection returned %#lx.\n", hr);
    if (SUCCEEDED(hr))
    {
        for (i = 0; i < ARRAYSIZE(names); ++i)
        {
            hr = IDWriteFontCollection_FindFamilyName(collection, names[i], &index, &exists);
            ok(hr == S_OK, "FindFamilyName returned %#lx for family %u.\n", hr, i);
            if (FAILED(hr) || !exists)
            {
                skip("System font family %u is unavailable.\n", i);
                continue;
            }
            hr = IDWriteFontCollection_GetFontFamily(collection, index, &family);
            ok(hr == S_OK, "GetFontFamily returned %#lx for family %u.\n", hr, i);
            if (FAILED(hr))
                continue;
            check_ranked_font(family, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL);
            check_ranked_font(family, DWRITE_FONT_WEIGHT_BOLD, DWRITE_FONT_STYLE_NORMAL);
            check_ranked_font(family, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_ITALIC);
            check_ranked_font(family, DWRITE_FONT_WEIGHT_BOLD, DWRITE_FONT_STYLE_ITALIC);
            IDWriteFontFamily_Release(family);
        }
        IDWriteFontCollection_Release(collection);
    }
    IDWriteFactory_Release(factory);
}
