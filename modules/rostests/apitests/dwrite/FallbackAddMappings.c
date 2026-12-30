/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test adding the mappings of another font fallback to a builder
 * COPYRIGHT:   Copyright 2026 LiberNT
 *              Copyright 2026 Earzu Chan <contact@earzuchan.me>
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <dwrite_2.h>

typedef struct _LOCALE_SOURCE
{
    IDWriteTextAnalysisSource IDWriteTextAnalysisSource_iface;
    const WCHAR *pszText;
    UINT32 cchText;
    const WCHAR *pszLocale;
} LOCALE_SOURCE;

static inline LOCALE_SOURCE *impl_from_source(IDWriteTextAnalysisSource *iface)
{
    return CONTAINING_RECORD(iface, LOCALE_SOURCE, IDWriteTextAnalysisSource_iface);
}

static HRESULT WINAPI Source_QueryInterface(IDWriteTextAnalysisSource *iface, REFIID riid, void **ppv)
{
    if (IsEqualIID(riid, &IID_IDWriteTextAnalysisSource) || IsEqualIID(riid, &IID_IUnknown))
    {
        *ppv = iface;
        return S_OK;
    }
    *ppv = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI Source_AddRef(IDWriteTextAnalysisSource *iface)
{
    return 2;
}

static ULONG WINAPI Source_Release(IDWriteTextAnalysisSource *iface)
{
    return 1;
}

static HRESULT WINAPI Source_GetTextAtPosition(IDWriteTextAnalysisSource *iface, UINT32 position,
                                               const WCHAR **text, UINT32 *length)
{
    LOCALE_SOURCE *This = impl_from_source(iface);

    if (position >= This->cchText)
    {
        *text = NULL;
        *length = 0;
    }
    else
    {
        *text = This->pszText + position;
        *length = This->cchText - position;
    }
    return S_OK;
}

static HRESULT WINAPI Source_GetTextBeforePosition(IDWriteTextAnalysisSource *iface, UINT32 position,
                                                   const WCHAR **text, UINT32 *length)
{
    *text = NULL;
    *length = 0;
    return S_OK;
}

static DWRITE_READING_DIRECTION WINAPI Source_GetParagraphReadingDirection(IDWriteTextAnalysisSource *iface)
{
    return DWRITE_READING_DIRECTION_LEFT_TO_RIGHT;
}

static HRESULT WINAPI Source_GetLocaleName(IDWriteTextAnalysisSource *iface, UINT32 position, UINT32 *length,
                                           const WCHAR **locale)
{
    LOCALE_SOURCE *This = impl_from_source(iface);

    *locale = This->pszLocale;
    *length = (position < This->cchText) ? This->cchText - position : 0;
    return S_OK;
}

static HRESULT WINAPI Source_GetNumberSubstitution(IDWriteTextAnalysisSource *iface, UINT32 position,
                                                   UINT32 *length, IDWriteNumberSubstitution **substitution)
{
    *substitution = NULL;
    *length = 0;
    return S_OK;
}

static IDWriteTextAnalysisSourceVtbl SourceVtbl =
{
    Source_QueryInterface,
    Source_AddRef,
    Source_Release,
    Source_GetTextAtPosition,
    Source_GetTextBeforePosition,
    Source_GetParagraphReadingDirection,
    Source_GetLocaleName,
    Source_GetNumberSubstitution,
};

static IDWriteFactory2 *Factory;
static const WCHAR *Families[] = { L"Segoe UI", L"Tahoma", L"Arial" };

static IDWriteFontFallbackBuilder *CreateBuilder(void)
{
    IDWriteFontFallbackBuilder *builder = NULL;
    HRESULT hr;

    hr = IDWriteFactory2_CreateFontFallbackBuilder(Factory, &builder);
    ok(hr == S_OK, "CreateFontFallbackBuilder returned 0x%lx\n", hr);
    return builder;
}

static void AddRange(IDWriteFontFallbackBuilder *builder, WCHAR first, WCHAR last, const WCHAR *locale, FLOAT scale)
{
    DWRITE_UNICODE_RANGE range = { first, last };
    HRESULT hr;

    hr = IDWriteFontFallbackBuilder_AddMapping(builder, &range, 1, Families, ARRAYSIZE(Families), NULL, locale, NULL, scale);
    ok(hr == S_OK, "AddMapping returned 0x%lx\n", hr);
}

static IDWriteFontFallback *Build(IDWriteFontFallbackBuilder *builder)
{
    IDWriteFontFallback *fallback = NULL;
    HRESULT hr;

    hr = IDWriteFontFallbackBuilder_CreateFontFallback(builder, &fallback);
    ok(hr == S_OK, "CreateFontFallback returned 0x%lx\n", hr);
    return fallback;
}

/* The scale tells which mapping was used; 0 stands for no font */
#define CheckMap(f, t, l, s, n) CheckMap_(__LINE__, f, t, l, s, n)
static void CheckMap_(int line, IDWriteFontFallback *fallback, const WCHAR *text, const WCHAR *locale, FLOAT expected_scale,
                      UINT32 expected_length)
{
    LOCALE_SOURCE source = { { &SourceVtbl }, text, (UINT32)wcslen(text), locale };
    IDWriteFont *font = NULL;
    UINT32 length = 0xdeadbeef;
    FLOAT scale = -1.0f;
    HRESULT hr;

    hr = IDWriteFontFallback_MapCharacters(fallback, &source.IDWriteTextAnalysisSource_iface, 0, source.cchText, NULL, NULL,
                                           DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                           &length, &font, &scale);
    ok_(__FILE__, line)(hr == S_OK, "%ls (%ls): MapCharacters returned 0x%lx\n", text, locale, hr);
    ok_(__FILE__, line)(length == expected_length, "%ls (%ls): mapped %u, expected %u\n", text, locale, length, expected_length);
    if (expected_scale == 0.0f)
    {
        ok_(__FILE__, line)(font == NULL, "%ls (%ls): a font with scale %f\n", text, locale, scale);
    }
    else
    {
        ok_(__FILE__, line)(font != NULL, "%ls (%ls): no font\n", text, locale);
        ok_(__FILE__, line)(scale == expected_scale, "%ls (%ls): scale %f, expected %f\n", text, locale, scale, expected_scale);
    }
    if (font != NULL)
        IDWriteFont_Release(font);
}

static void TestOrder(void)
{
    IDWriteFontFallbackBuilder *builder;
    IDWriteFontFallback *source, *fallback;
    HRESULT hr;

    builder = CreateBuilder();
    if (builder == NULL)
        return;
    AddRange(builder, 'A', 'C', NULL, 2.0f);
    AddRange(builder, 'E', 'E', L"ja-JP", 5.0f);
    AddRange(builder, 'A', 'A', L"ja-JP", 6.0f);
    source = Build(builder);
    IDWriteFontFallbackBuilder_Release(builder);
    if (source == NULL)
        return;
    CheckMap(source, L"A", L"en-US", 2.0f, 1);
    CheckMap(source, L"A", L"ja-JP", 2.0f, 1);
    CheckMap(source, L"E", L"en-US", 0.0f, 1);

    /* The mappings of the builder come first */
    builder = CreateBuilder();
    if (builder == NULL)
    {
        IDWriteFontFallback_Release(source);
        return;
    }
    AddRange(builder, 'A', 'A', NULL, 3.0f);
    hr = IDWriteFontFallbackBuilder_AddMappings(builder, source);
    ok(hr == S_OK, "AddMappings returned 0x%lx\n", hr);
    AddRange(builder, 'B', 'D', NULL, 4.0f);
    fallback = Build(builder);
    if (fallback != NULL)
    {
        CheckMap(fallback, L"A", L"en-US", 3.0f, 1);
        CheckMap(fallback, L"B", L"en-US", 2.0f, 1);
        CheckMap(fallback, L"C", L"en-US", 2.0f, 1);
        CheckMap(fallback, L"D", L"en-US", 4.0f, 1);
        CheckMap(fallback, L"AB", L"en-US", 3.0f, 1);
        CheckMap(fallback, L"BC", L"en-US", 2.0f, 2);
        CheckMap(fallback, L"E", L"en-US", 0.0f, 1);
        CheckMap(fallback, L"E", L"ja-JP", 5.0f, 1);
        CheckMap(fallback, L"A", L"ja-JP", 3.0f, 1);
        IDWriteFontFallback_Release(fallback);
    }

    /* The mappings are copied: neither the source nor the builder is needed any more */
    fallback = Build(builder);
    IDWriteFontFallbackBuilder_Release(builder);
    IDWriteFontFallback_Release(source);
    if (fallback != NULL)
    {
        CheckMap(fallback, L"C", L"en-US", 2.0f, 1);
        IDWriteFontFallback_Release(fallback);
    }

    /* A builder without mappings of its own */
    builder = CreateBuilder();
    if (builder == NULL)
        return;
    hr = IDWriteFontFallbackBuilder_AddMappings(builder, NULL);
    ok(hr == E_INVALIDARG, "AddMappings without a fallback returned 0x%lx\n", hr);
    source = Build(builder);
    if (source != NULL)
    {
        hr = IDWriteFontFallbackBuilder_AddMappings(builder, source);
        ok(hr == S_OK, "AddMappings of an empty fallback returned 0x%lx\n", hr);
        IDWriteFontFallback_Release(source);
    }
    IDWriteFontFallbackBuilder_Release(builder);
}

static IDWriteFont *MapOne(IDWriteFontFallback *pFallback, const WCHAR *pszText, const WCHAR *pszLocale)
{
    LOCALE_SOURCE source = { { &SourceVtbl }, pszText, (UINT32)wcslen(pszText), pszLocale };
    IDWriteFont *pFont = NULL;
    UINT32 cchMapped = 0;
    FLOAT scale = 0.0f;

    IDWriteFontFallback_MapCharacters(pFallback, &source.IDWriteTextAnalysisSource_iface, 0, source.cchText, NULL, NULL,
                                      DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                      &cchMapped, &pFont, &scale);
    return pFont;
}

static void TestLocales(void)
{
    static const struct
    {
        const WCHAR *mapping;
        const WCHAR *text;
        BOOL match;
    } tests[] =
    {
        { L"ja-JP", L"ja-JP", TRUE },
        { L"ja-JP", L"JA-jp", TRUE },
        { L"ja", L"ja-JP", TRUE },
        { L"ja-JP", L"ja", FALSE },
        { L"zh-Hans", L"zh-CN", TRUE },
        { L"zh-Hant", L"zh-TW", TRUE },
        { L"zh-Hant", L"zh-CN", FALSE },
        { L"zh", L"zh-CN", TRUE },
        { L"en", L"ja-JP", FALSE },
        { L"", L"ja-JP", TRUE },
        { L"ja-JP", L"", FALSE },
        { L"de", L"de-DE-u-co-phonebk", TRUE },
        { L"de-DE", L"de-DE-u-co-phonebk", TRUE },
        { L"en", L"en-US-u-ca-gregory", TRUE },
        { L"en", L"en-Latn-US-u-ca-gregory", TRUE },
        { L"en-Latn", L"en-Latn-US-u-ca-gregory", TRUE },
        { L"zh", L"zh-Hans-CN-u-nu-hanidec", TRUE },
        { L"zh-Hans", L"zh-Hans-CN-u-nu-hanidec", TRUE },
        { L"zh-Hans", L"zh-CN-u-nu-hanidec", TRUE },
        { L"zh-Hant", L"zh-TW-u-nu-hanidec", TRUE },
        { L"en-U", L"en-US", FALSE },
        { L"en-US-u", L"en-US", FALSE },
    };
    IDWriteFontFallbackBuilder *builder;
    IDWriteFontFallback *fallback;
    unsigned int i;

    for (i = 0; i < ARRAYSIZE(tests); i++)
    {
        builder = CreateBuilder();
        if (builder == NULL)
            return;
        AddRange(builder, 'A', 'A', tests[i].mapping, 2.0f);
        AddRange(builder, 'A', 'A', NULL, 3.0f);
        fallback = Build(builder);
        IDWriteFontFallbackBuilder_Release(builder);
        if (fallback == NULL)
            return;
        winetest_push_context("mapping %ls", tests[i].mapping);
        CheckMap(fallback, L"A", tests[i].text, tests[i].match ? 2.0f : 3.0f, 1);
        winetest_pop_context();
        IDWriteFontFallback_Release(fallback);
    }
}

static void GetFamily(IDWriteFontFallback *fallback, const WCHAR *text, const WCHAR *locale, WCHAR *name, UINT32 size)
{
    IDWriteLocalizedStrings *names;
    IDWriteFontFamily *family;
    IDWriteFont *font;

    wcscpy(name, L"none");
    font = MapOne(fallback, text, locale);
    if (font == NULL)
        return;
    if (SUCCEEDED(IDWriteFont_GetFontFamily(font, &family)))
    {
        if (SUCCEEDED(IDWriteFontFamily_GetFamilyNames(family, &names)))
        {
            IDWriteLocalizedStrings_GetString(names, 0, name, size);
            IDWriteLocalizedStrings_Release(names);
        }
        IDWriteFontFamily_Release(family);
    }
    IDWriteFont_Release(font);
}

static void TestSystemMappings(void)
{
    static const WCHAR *const texts[] = { L"x", L"\x0416", L"\x05D0", L"\x0E01", L"\x3042", L"\x4E2D", L"\xAC00", L"\x2603" };
    static const WCHAR *const locales[] = { L"en-US", L"zh-CN", L"zh-TW", L"ja-JP", L"ko-KR" };
    IDWriteFontFallbackBuilder *builder;
    IDWriteFontFallback *system, *fallback;
    WCHAR expected[128], name[128];
    unsigned int i, j;
    HRESULT hr;

    hr = IDWriteFactory2_GetSystemFontFallback(Factory, &system);
    ok(hr == S_OK, "GetSystemFontFallback returned 0x%lx\n", hr);
    if (FAILED(hr))
        return;
    builder = CreateBuilder();
    if (builder != NULL)
    {
        AddRange(builder, 'A', 'A', NULL, 3.0f);
        hr = IDWriteFontFallbackBuilder_AddMappings(builder, system);
        ok(hr == S_OK, "AddMappings returned 0x%lx\n", hr);
        fallback = Build(builder);
        IDWriteFontFallbackBuilder_Release(builder);
        if (fallback != NULL)
        {
            CheckMap(fallback, L"A", L"en-US", 3.0f, 1);
            CheckMap(fallback, L"A", L"zh-CN", 3.0f, 1);
            CheckMap(fallback, L"Ax", L"en-US", 3.0f, 1);
            CheckMap(fallback, L"xyA", L"en-US", 1.0f, 2);
            for (i = 0; i < ARRAYSIZE(texts); i++)
            {
                for (j = 0; j < ARRAYSIZE(locales); j++)
                {
                    GetFamily(system, texts[i], locales[j], expected, ARRAYSIZE(expected));
                    GetFamily(fallback, texts[i], locales[j], name, ARRAYSIZE(name));
                    ok(!wcscmp(name, expected), "U+%04X (%ls): %ls, the system uses %ls\n", texts[i][0], locales[j], name, expected);
                }
            }
            IDWriteFontFallback_Release(fallback);
        }
    }
    IDWriteFontFallback_Release(system);
}

START_TEST(FallbackAddMappings)
{
    HRESULT hr;

    hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, &IID_IDWriteFactory2, (IUnknown **)&Factory);
    ok(hr == S_OK, "DWriteCreateFactory returned 0x%lx\n", hr);
    if (FAILED(hr))
        return;
    TestOrder();
    TestLocales();
    TestSystemMappings();
    IDWriteFactory2_Release(Factory);
}
