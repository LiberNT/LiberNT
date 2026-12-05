#define COBJMACROS
#define CONST_VTABLE
#define WIDL_C_INLINE_WRAPPERS
#include <apitest.h>
#include <initguid.h>
#include <dwrite_3.h>

static void check_ranked_font(IDWriteFontFamily *family, DWRITE_FONT_WEIGHT weight, DWRITE_FONT_STYLE style)
{
    IDWriteFont *first = NULL, *ranked = NULL;
    IDWriteFont3 *ranked1 = NULL;
    IDWriteFontList *list = NULL;
    IDWriteFontList1 *list1 = NULL;
    UINT32 count;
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
        ranked = (void *)0xdeadbeef;
        hr = IDWriteFontList_GetFont(list, count, &ranked);
        ok(hr == E_FAIL && !ranked, "GetFont beyond the ranked list returned %#lx, font %p.\n", hr, ranked);

        hr = IDWriteFontList_QueryInterface(list, &IID_IDWriteFontList1, (void **)&list1);
        if (hr == E_NOINTERFACE)
            skip("IDWriteFontList1 is unavailable.\n");
        else
            ok(hr == S_OK && list1, "QueryInterface returned %#lx, list %p.\n", hr, list1);
        if (list1)
        {
            IDWriteFontFaceReference *reference;
            IDWriteFontFace3 *face;

            ok(IDWriteFontList1_GetFontLocality(list1, 0) == DWRITE_LOCALITY_LOCAL,
               "The first ranked font is not local.\n");
            ok(IDWriteFontList1_GetFontLocality(list1, count - 1) == DWRITE_LOCALITY_LOCAL,
               "The last ranked font is not local.\n");
            ok(IDWriteFontList1_GetFontLocality(list1, count) == DWRITE_LOCALITY_REMOTE,
               "The first index beyond the ranked list is local.\n");
            ok(IDWriteFontList1_GetFontLocality(list1, count + 1) == DWRITE_LOCALITY_REMOTE,
               "The second index beyond the ranked list is local.\n");
            hr = IDWriteFontList1_GetFont(list1, 0, &ranked1);
            ok(hr == S_OK && ranked1, "IDWriteFontList1_GetFont returned %#lx, font %p.\n", hr, ranked1);
            if (ranked1)
            {
                ok(IDWriteFont3_GetWeight(ranked1) == IDWriteFont_GetWeight(first),
                   "Ranked weight %u differs from first match %u for request %u.\n",
                   IDWriteFont3_GetWeight(ranked1), IDWriteFont_GetWeight(first), weight);
                ok(IDWriteFont3_GetStyle(ranked1) == IDWriteFont_GetStyle(first),
                   "Ranked style %u differs from first match %u for request %u.\n",
                   IDWriteFont3_GetStyle(ranked1), IDWriteFont_GetStyle(first), style);
                IDWriteFont3_Release(ranked1);
            }
            reference = (void *)0xdeadbeef;
            hr = IDWriteFontList1_GetFontFaceReference(list1, count, &reference);
            ok(hr == E_FAIL && !reference, "GetFontFaceReference beyond the list returned %#lx, reference %p.\n",
               hr, reference);
            hr = IDWriteFontList1_GetFontFaceReference(list1, 0, &reference);
            ok(hr == S_OK && reference, "Getting the first ranked face reference returned %#lx, pointer %p.\n",
               hr, reference);
            if (hr == S_OK && reference)
            {
                hr = IDWriteFontFaceReference_CreateFontFace(reference, &face);
                ok(hr == S_OK && face, "Creating the first ranked face returned %#lx, pointer %p.\n", hr, face);
                if (hr == S_OK && face)
                {
                    ok(IDWriteFontFace3_GetWeight(face) == IDWriteFont_GetWeight(first),
                       "The first ranked face has a different weight.\n");
                    ok(IDWriteFontFace3_GetStyle(face) == IDWriteFont_GetStyle(first),
                       "The first ranked face has a different style.\n");
                    IDWriteFontFace3_Release(face);
                }
                IDWriteFontFaceReference_Release(reference);
            }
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
            IDWriteFontFamily_Release(family);
        }
        IDWriteFontCollection_Release(collection);
    }
    IDWriteFactory_Release(factory);
}
