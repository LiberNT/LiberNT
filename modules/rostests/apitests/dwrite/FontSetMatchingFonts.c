/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests IDWriteFontSet::GetMatchingFonts by family name, weight, stretch and style
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <dwrite_3.h>

static BOOL
GetEntryString(
    _In_ IDWriteFontSet *Set,
    _In_ UINT32 Index,
    _In_ DWRITE_FONT_PROPERTY_ID Id,
    _Out_writes_(Count) WCHAR *Buffer,
    _In_ UINT32 Count)
{
    IDWriteLocalizedStrings *Strings = NULL;
    BOOL Exists = FALSE;
    HRESULT hr;

    Buffer[0] = UNICODE_NULL;
    hr = IDWriteFontSet_GetPropertyValues(Set, Index, Id, &Exists, &Strings);
    if (FAILED(hr) || !Exists || !Strings)
        return FALSE;
    hr = IDWriteLocalizedStrings_GetString(Strings, 0, Buffer, Count);
    IDWriteLocalizedStrings_Release(Strings);
    return SUCCEEDED(hr) && Buffer[0];
}

static ULONG
GetEntryNumber(
    _In_ IDWriteFontSet *Set,
    _In_ UINT32 Index,
    _In_ DWRITE_FONT_PROPERTY_ID Id)
{
    WCHAR Buffer[16];

    return GetEntryString(Set, Index, Id, Buffer, ARRAYSIZE(Buffer)) ? wcstoul(Buffer, NULL, 10) : ~0UL;
}

static BOOL
EntryHasString(
    _In_ IDWriteFontSet *Set,
    _In_ UINT32 Index,
    _In_ DWRITE_FONT_PROPERTY_ID Id,
    _In_ PCWSTR Expected)
{
    IDWriteLocalizedStrings *Strings = NULL;
    WCHAR Buffer[256];
    BOOL Exists = FALSE, Found = FALSE;
    UINT32 i;

    if (FAILED(IDWriteFontSet_GetPropertyValues(Set, Index, Id, &Exists, &Strings)) || !Exists || !Strings)
        return FALSE;
    for (i = 0; !Found && i < IDWriteLocalizedStrings_GetCount(Strings); i++)
    {
        if (SUCCEEDED(IDWriteLocalizedStrings_GetString(Strings, i, Buffer, ARRAYSIZE(Buffer))))
            Found = !_wcsicmp(Buffer, Expected);
    }
    IDWriteLocalizedStrings_Release(Strings);
    return Found;
}

static BOOL
IsFamilyName(
    _In_ IDWriteFontSet *Set,
    _In_ PCWSTR Name)
{
    UINT32 Index, Count = IDWriteFontSet_GetFontCount(Set);

    for (Index = 0; Index < Count; Index++)
    {
        if (EntryHasString(Set, Index, DWRITE_FONT_PROPERTY_ID_WIN32_FAMILY_NAME, Name) ||
            EntryHasString(Set, Index, DWRITE_FONT_PROPERTY_ID_WEIGHT_STRETCH_STYLE_FAMILY_NAME, Name) ||
            EntryHasString(Set, Index, DWRITE_FONT_PROPERTY_ID_TYPOGRAPHIC_FAMILY_NAME, Name))
            return TRUE;
    }
    return FALSE;
}

START_TEST(FontSetMatchingFonts)
{
    IDWriteFactory3 *Factory = NULL;
    IDWriteFontSet *Set = NULL, *Matches = NULL;
    WCHAR Family[256], FullName[256];
    ULONG Weight, Stretch, Style;
    UINT32 Index, Count, Match;
    HRESULT hr;

    hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, &IID_IDWriteFactory3, (IUnknown **)&Factory);
    ok(hr == S_OK, "DWriteCreateFactory failed, hr %#lx\n", hr);
    if (FAILED(hr))
        return;
    hr = IDWriteFactory3_GetSystemFontSet(Factory, &Set);
    ok(hr == S_OK, "GetSystemFontSet failed, hr %#lx\n", hr);
    if (FAILED(hr))
    {
        IDWriteFactory3_Release(Factory);
        return;
    }

    Count = IDWriteFontSet_GetFontCount(Set);
    for (Index = 0; Index < Count; Index++)
    {
        if (GetEntryString(Set, Index, DWRITE_FONT_PROPERTY_ID_WIN32_FAMILY_NAME, Family, ARRAYSIZE(Family)) &&
            GetEntryString(Set, Index, DWRITE_FONT_PROPERTY_ID_FULL_NAME, FullName, ARRAYSIZE(FullName)))
            break;
    }
    ok(Index < Count, "No system font has a family and a full name among %u fonts\n", Count);
    if (Index < Count)
    {
        Weight = GetEntryNumber(Set, Index, DWRITE_FONT_PROPERTY_ID_WEIGHT);
        Stretch = GetEntryNumber(Set, Index, DWRITE_FONT_PROPERTY_ID_STRETCH);
        Style = GetEntryNumber(Set, Index, DWRITE_FONT_PROPERTY_ID_STYLE);
        ok(Weight != ~0UL && Stretch != ~0UL && Style != ~0UL, "Font %u has no weight, stretch or style\n", Index);

        /* A family name finds its fonts, and the font asked for exactly comes first */
        hr = IDWriteFontSet_GetMatchingFonts_(Set, Family, (DWRITE_FONT_WEIGHT)Weight, (DWRITE_FONT_STRETCH)Stretch,
                                              (DWRITE_FONT_STYLE)Style, &Matches);
        ok(hr == S_OK, "GetMatchingFonts(%S) failed, hr %#lx\n", Family, hr);
        ok(FAILED(hr) || Matches != NULL, "GetMatchingFonts(%S) returned no set\n", Family);
        if (SUCCEEDED(hr) && Matches)
        {
            ok(IDWriteFontSet_GetFontCount(Matches) >= 1, "GetMatchingFonts(%S) found no font\n", Family);
            if (IDWriteFontSet_GetFontCount(Matches) >= 1)
            {
                ok(GetEntryNumber(Matches, 0, DWRITE_FONT_PROPERTY_ID_WEIGHT) == Weight, "First match of %S has weight %lu, expected %lu\n",
                   Family, GetEntryNumber(Matches, 0, DWRITE_FONT_PROPERTY_ID_WEIGHT), Weight);
                ok(GetEntryNumber(Matches, 0, DWRITE_FONT_PROPERTY_ID_STRETCH) == Stretch, "First match of %S has stretch %lu, expected %lu\n",
                   Family, GetEntryNumber(Matches, 0, DWRITE_FONT_PROPERTY_ID_STRETCH), Stretch);
                ok(GetEntryNumber(Matches, 0, DWRITE_FONT_PROPERTY_ID_STYLE) == Style, "First match of %S has style %lu, expected %lu\n",
                   Family, GetEntryNumber(Matches, 0, DWRITE_FONT_PROPERTY_ID_STYLE), Style);
            }
            for (Match = 0; Match < IDWriteFontSet_GetFontCount(Matches); Match++)
            {
                ok(EntryHasString(Matches, Match, DWRITE_FONT_PROPERTY_ID_WIN32_FAMILY_NAME, Family),
                   "Match %u of %S belongs to another family\n", Match, Family);
            }
            IDWriteFontSet_Release(Matches);
        }
    }

    /* A full name that is not a family name finds an empty set */
    for (Index = 0; Index < Count; Index++)
    {
        if (GetEntryString(Set, Index, DWRITE_FONT_PROPERTY_ID_WIN32_FAMILY_NAME, Family, ARRAYSIZE(Family)) &&
            GetEntryString(Set, Index, DWRITE_FONT_PROPERTY_ID_FULL_NAME, FullName, ARRAYSIZE(FullName)) &&
            !IsFamilyName(Set, FullName))
            break;
    }
    ok(Index < Count, "Every full name of %u fonts is a family name\n", Count);
    if (Index < Count)
    {
        Weight = GetEntryNumber(Set, Index, DWRITE_FONT_PROPERTY_ID_WEIGHT);
        Stretch = GetEntryNumber(Set, Index, DWRITE_FONT_PROPERTY_ID_STRETCH);
        Style = GetEntryNumber(Set, Index, DWRITE_FONT_PROPERTY_ID_STYLE);
        Matches = NULL;
        hr = IDWriteFontSet_GetMatchingFonts_(Set, FullName, (DWRITE_FONT_WEIGHT)Weight, (DWRITE_FONT_STRETCH)Stretch,
                                              (DWRITE_FONT_STYLE)Style, &Matches);
        ok(hr == S_OK, "GetMatchingFonts(%S) failed, hr %#lx\n", FullName, hr);
        ok(FAILED(hr) || Matches != NULL, "GetMatchingFonts(%S) returned no set\n", FullName);
        if (SUCCEEDED(hr) && Matches)
        {
            ok(IDWriteFontSet_GetFontCount(Matches) == 0, "GetMatchingFonts(%S) of family %S found %u fonts\n",
               FullName, Family, IDWriteFontSet_GetFontCount(Matches));
            IDWriteFontSet_Release(Matches);
        }
    }

    /* An unknown family finds an empty set */
    Matches = NULL;
    hr = IDWriteFontSet_GetMatchingFonts_(Set, L"LiberNT No Such Family", DWRITE_FONT_WEIGHT_NORMAL,
                                          DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &Matches);
    ok(hr == S_OK, "GetMatchingFonts of an unknown family failed, hr %#lx\n", hr);
    ok(FAILED(hr) || Matches != NULL, "GetMatchingFonts of an unknown family returned no set\n");
    if (SUCCEEDED(hr) && Matches)
    {
        ok(IDWriteFontSet_GetFontCount(Matches) == 0, "An unknown family found %u fonts\n", IDWriteFontSet_GetFontCount(Matches));
        IDWriteFontSet_Release(Matches);
    }

    IDWriteFontSet_Release(Set);
    IDWriteFactory3_Release(Factory);
}
