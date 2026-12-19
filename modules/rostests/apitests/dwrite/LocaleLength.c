/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test locale names longer than LOCALE_NAME_MAX_LENGTH in DirectWrite text formats and layouts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <dwrite.h>

static const ULONG Lengths[] = { 5, 20, 85, 86, 200, 1000 };

static
VOID
MakeLocale(
    _Out_writes_(Length + 1) PWSTR Locale,
    _In_ ULONG Length)
{
    ULONG i;

    for (i = 0; i < Length; i++)
        Locale[i] = (i == 2 || (i > 2 && (i - 2) % 9 == 0)) ? L'-' : L'a';
    Locale[Length] = 0;
}

START_TEST(LocaleLength)
{
    HRESULT (WINAPI *pDWriteCreateFactory)(DWRITE_FACTORY_TYPE, REFIID, IUnknown **);
    IDWriteFactory *Factory = NULL;
    HMODULE Module = LoadLibraryW(L"dwrite.dll");
    WCHAR Locale[1001], Back[1001];
    ULONG i;
    HRESULT hr;

    pDWriteCreateFactory = Module ? (PVOID)GetProcAddress(Module, "DWriteCreateFactory") : NULL;
    if (!pDWriteCreateFactory)
    {
        skip("dwrite.dll is not available\n");
        return;
    }
    hr = pDWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, &IID_IDWriteFactory, (IUnknown **)&Factory);
    ok(hr == S_OK, "DWriteCreateFactory returned 0x%lx\n", hr);
    if (FAILED(hr))
        return;

    for (i = 0; i < ARRAYSIZE(Lengths); i++)
    {
        IDWriteTextFormat *Format = NULL;
        IDWriteTextLayout *Layout = NULL;
        UINT32 Length;

        MakeLocale(Locale, Lengths[i]);
        hr = IDWriteFactory_CreateTextFormat(Factory, L"Arial", NULL, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                                             DWRITE_FONT_STRETCH_NORMAL, 12.0f, Locale, &Format);
        ok(hr == S_OK, "length %lu: CreateTextFormat returned 0x%lx\n", Lengths[i], hr);
        if (FAILED(hr))
            continue;

        Length = IDWriteTextFormat_GetLocaleNameLength(Format);
        ok(Length == Lengths[i], "length %lu: GetLocaleNameLength returned %u\n", Lengths[i], Length);
        hr = IDWriteFactory_CreateTextLayout(Factory, L"abc", 3, Format, 100.0f, 100.0f, &Layout);
        ok(hr == S_OK, "length %lu: CreateTextLayout returned 0x%lx\n", Lengths[i], hr);
        if (SUCCEEDED(hr))
        {
            memset(Back, 0, sizeof(Back));
            hr = IDWriteTextLayout_GetLocaleName(Layout, 1, Back, ARRAYSIZE(Back), NULL);
            ok(hr == S_OK, "length %lu: GetLocaleName returned 0x%lx\n", Lengths[i], hr);
            ok(!wcscmp(Back, Locale), "length %lu: layout locale %u characters\n", Lengths[i], (unsigned)wcslen(Back));
            {
                DWRITE_TEXT_RANGE Range = { 1, 1 };
                WCHAR Other[1001];

                MakeLocale(Other, Lengths[ARRAYSIZE(Lengths) - 1 - i]);
                hr = IDWriteTextLayout_SetLocaleName(Layout, Other, Range);
                ok(hr == S_OK, "length %lu: SetLocaleName(%lu) returned 0x%lx\n", Lengths[i], Lengths[ARRAYSIZE(Lengths) - 1 - i], hr);
                memset(Back, 0, sizeof(Back));
                hr = IDWriteTextLayout_GetLocaleName(Layout, 1, Back, ARRAYSIZE(Back), NULL);
                ok(hr == S_OK && !wcscmp(Back, Other), "length %lu: range locale %u characters, expected %lu (0x%lx)\n", Lengths[i], (unsigned)wcslen(Back), Lengths[ARRAYSIZE(Lengths) - 1 - i], hr);
                memset(Back, 0, sizeof(Back));
                hr = IDWriteTextLayout_GetLocaleName(Layout, 0, Back, ARRAYSIZE(Back), NULL);
                ok(hr == S_OK && !wcscmp(Back, Locale), "length %lu: first character's locale changed\n", Lengths[i]);
            }
            IDWriteTextLayout_Release(Layout);
        }
        IDWriteTextFormat_Release(Format);
    }

    {
        static const struct { PCWSTR Name; HRESULT Expected; } Names[] =
        {
            { L"", S_OK }, { L"abcdefgh", S_OK }, { L"en-abcdefgh", S_OK }, { L"en-US-u-nu-thai", S_OK },
            { L"abcdefghi", E_INVALIDARG }, { L"en-abcdefghi", E_INVALIDARG }, { L"abcdefghi-en", E_INVALIDARG },
            { L"abcdabcdabcdabcdabcdabcdabcdabcdabcdabcdabcdabcdabcdabcdabcdabcdabcdabcdabcdabcdabcdabcd", E_INVALIDARG },
            { L"en--us", E_INVALIDARG }, { L"-en", E_INVALIDARG }, { L"en-", E_INVALIDARG },
        };
        IDWriteTextFormat *Format = NULL;
        IDWriteTextLayout *Layout = NULL;
        DWRITE_TEXT_RANGE Range = { 0, 1 };

        hr = IDWriteFactory_CreateTextFormat(Factory, L"Arial", NULL, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                                             DWRITE_FONT_STRETCH_NORMAL, 12.0f, L"en-us", &Format);
        ok(hr == S_OK, "CreateTextFormat returned 0x%lx\n", hr);
        if (SUCCEEDED(hr))
            hr = IDWriteFactory_CreateTextLayout(Factory, L"abc", 3, Format, 100.0f, 100.0f, &Layout);
        ok(hr == S_OK, "CreateTextLayout returned 0x%lx\n", hr);
        for (i = 0; Layout && i < ARRAYSIZE(Names); i++)
        {
            hr = IDWriteTextLayout_SetLocaleName(Layout, Names[i].Name, Range);
            ok(hr == Names[i].Expected, "SetLocaleName(%ls) returned 0x%lx\n", Names[i].Name, hr);
        }
        if (Layout)
            IDWriteTextLayout_Release(Layout);
        if (Format)
            IDWriteTextFormat_Release(Format);
    }

    IDWriteFactory_Release(Factory);
}
