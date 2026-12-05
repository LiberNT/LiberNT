/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests that the system collection exposes the Segoe UI family name
 * COPYRIGHT:   Copyright 2026 larperdev <cracanak@gmail.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <dwrite_3.h>

static BOOL
ContainsFamilyName(
    _In_ IDWriteLocalizedStrings *Names,
    _In_ PCWSTR Name)
{
    UINT32 i, Count = IDWriteLocalizedStrings_GetCount(Names);

    for (i = 0; i < Count; i++)
    {
        WCHAR Buffer[128];

        if (SUCCEEDED(IDWriteLocalizedStrings_GetString(Names, i, Buffer, ARRAY_SIZE(Buffer))) &&
            !_wcsicmp(Buffer, Name))
        {
            return TRUE;
        }
    }
    return FALSE;
}

START_TEST(FontFamilySubstitution)
{
    IDWriteFactory *Factory = NULL;
    IDWriteFontCollection *Collection = NULL;
    IDWriteFontFamily *Family = NULL;
    IDWriteFont *Font = NULL;
    IDWriteFontFace *Face = NULL;
    IDWriteFontFace3 *Face3 = NULL;
    IDWriteLocalizedStrings *Names = NULL;
    UINT32 Index = 0;
    BOOL Exists = FALSE;
    HRESULT hr;

    hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, &IID_IDWriteFactory, (IUnknown **)&Factory);
    ok(hr == S_OK, "DWriteCreateFactory failed, hr %#lx\n", hr);
    if (FAILED(hr))
        return;

    hr = IDWriteFactory_GetSystemFontCollection(Factory, &Collection, FALSE);
    ok(hr == S_OK, "GetSystemFontCollection failed, hr %#lx\n", hr);
    if (FAILED(hr))
        goto done;

    hr = IDWriteFontCollection_FindFamilyName(Collection, L"Segoe UI", &Index, &Exists);
    ok(hr == S_OK, "FindFamilyName failed, hr %#lx\n", hr);
    ok(Exists, "The system collection has no Segoe UI family\n");
    if (FAILED(hr) || !Exists)
        goto done;

    hr = IDWriteFontCollection_GetFontFamily(Collection, Index, &Family);
    ok(hr == S_OK, "GetFontFamily failed, hr %#lx\n", hr);
    if (FAILED(hr))
        goto done;

    hr = IDWriteFontFamily_GetFamilyNames(Family, &Names);
    ok(hr == S_OK, "GetFamilyNames failed, hr %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        ok(ContainsFamilyName(Names, L"Segoe UI"),
           "The family found for Segoe UI does not report that name\n");
        IDWriteLocalizedStrings_Release(Names);
        Names = NULL;
    }

    hr = IDWriteFontFamily_GetFirstMatchingFont(Family, DWRITE_FONT_WEIGHT_NORMAL,
                                                DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                                                &Font);
    ok(hr == S_OK, "GetFirstMatchingFont failed, hr %#lx\n", hr);
    if (FAILED(hr))
        goto done;

    hr = IDWriteFont_CreateFontFace(Font, &Face);
    ok(hr == S_OK, "CreateFontFace failed, hr %#lx\n", hr);
    if (FAILED(hr))
        goto done;

    hr = IDWriteFontFace_QueryInterface(Face, &IID_IDWriteFontFace3, (void **)&Face3);
    ok(hr == S_OK, "IDWriteFontFace3 is not available, hr %#lx\n", hr);
    if (FAILED(hr))
        goto done;

    hr = IDWriteFontFace3_GetFamilyNames(Face3, &Names);
    ok(hr == S_OK, "IDWriteFontFace3::GetFamilyNames failed, hr %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        ok(ContainsFamilyName(Names, L"Segoe UI"),
           "The face selected for Segoe UI does not report that family name\n");
        IDWriteLocalizedStrings_Release(Names);
        Names = NULL;
    }

done:
    if (Names) IDWriteLocalizedStrings_Release(Names);
    if (Face3) IDWriteFontFace3_Release(Face3);
    if (Face) IDWriteFontFace_Release(Face);
    if (Font) IDWriteFont_Release(Font);
    if (Family) IDWriteFontFamily_Release(Family);
    if (Collection) IDWriteFontCollection_Release(Collection);
    if (Factory) IDWriteFactory_Release(Factory);
}
