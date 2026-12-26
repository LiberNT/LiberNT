/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Compare measured text layouts after format changes with fresh layouts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <dwrite_2.h>
#include <math.h>

static IDWriteFactory2 *Factory;

static IDWriteTextLayout2 *CreateLayout(const WCHAR *text, const WCHAR *family, FLOAT size)
{
    IDWriteTextFormat *format;
    IDWriteTextLayout *layout;
    IDWriteTextLayout2 *layout2 = NULL;
    HRESULT hr;

    hr = IDWriteFactory2_CreateTextFormat(Factory, family, NULL, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"en-us", &format);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return NULL;
    hr = IDWriteFactory2_CreateTextLayout(Factory, text, wcslen(text), format, 1000.0f, 1000.0f, &layout);
    IDWriteTextFormat_Release(format);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return NULL;
    hr = IDWriteTextLayout_QueryInterface(layout, &IID_IDWriteTextLayout2, (void **)&layout2);
    IDWriteTextLayout_Release(layout);
    ok_hex(hr, S_OK);
    return layout2;
}

static FLOAT Width(IDWriteTextLayout2 *layout)
{
    DWRITE_TEXT_METRICS1 metrics = {0};
    HRESULT hr = IDWriteTextLayout2_GetMetrics(layout, &metrics);

    ok_hex(hr, S_OK);
    ok(metrics.width > 0, "Empty layout width %f\n", metrics.width);
    return metrics.width;
}

static void TestMinimumWidth(void)
{
    static const FLOAT sizes[] = {32, 12, 48, 24, 24};
    DWRITE_TEXT_RANGE range = {0, 4};
    IDWriteTextLayout2 *layout = CreateLayout(L"WWWW", L"Tahoma", sizes[0]);
    UINT32 i;

    if (!layout)
        return;
    for (i = 0; i < ARRAYSIZE(sizes); i++)
    {
        IDWriteTextLayout2 *fresh = CreateLayout(L"WWWW", L"Tahoma", sizes[i]);
        FLOAT actual = 0, expected = 0;
        HRESULT hr;

        if (!fresh)
            break;
        hr = IDWriteTextLayout2_SetFontSize(layout, sizes[i], range);
        ok_hex(hr, S_OK);
        hr = IDWriteTextLayout2_DetermineMinWidth(fresh, &expected);
        ok_hex(hr, S_OK);
        ok(expected > 0, "Empty minimum width at %f\n", sizes[i]);
        hr = IDWriteTextLayout2_DetermineMinWidth(layout, &actual);
        ok_hex(hr, S_OK);
        ok(fabsf(actual - expected) < 0.001f, "Size %f minimum width %f, expected %f\n", sizes[i], actual, expected);
        IDWriteTextLayout2_Release(fresh);
    }
    IDWriteTextLayout2_Release(layout);
}

static void TestTabStop(void)
{
    static const FLOAT stops[] = {80, 40, 96, 96, 80};
    IDWriteTextLayout2 *layout = CreateLayout(L"\tX", L"Tahoma", 32);
    UINT32 i;

    if (!layout)
        return;
    for (i = 0; i < ARRAYSIZE(stops); i++)
    {
        IDWriteTextLayout2 *fresh = CreateLayout(L"\tX", L"Tahoma", 32);
        DWRITE_CLUSTER_METRICS clusters[2] = {0};
        FLOAT actual, expected;
        UINT32 count = 0;
        HRESULT hr;

        if (!fresh)
            break;
        hr = IDWriteTextLayout2_SetIncrementalTabStop(layout, stops[i]);
        ok_hex(hr, S_OK);
        ok(IDWriteTextLayout2_GetIncrementalTabStop(layout) == stops[i], "Expected stop %f\n", stops[i]);
        hr = IDWriteTextLayout2_SetIncrementalTabStop(fresh, stops[i]);
        ok_hex(hr, S_OK);
        hr = IDWriteTextLayout2_GetClusterMetrics(layout, clusters, ARRAYSIZE(clusters), &count);
        ok_hex(hr, S_OK);
        ok_int(count, 2);
        ok(clusters[0].width == stops[i], "Tab width %f, expected %f\n", clusters[0].width, stops[i]);
        actual = Width(layout);
        expected = Width(fresh);
        ok(fabsf(actual - expected) < 0.001f, "Stop %f width %f, expected %f\n", stops[i], actual, expected);
        IDWriteTextLayout2_Release(fresh);
    }
    IDWriteTextLayout2_Release(layout);
}

static IDWriteFontFallback *CreateFallback(FLOAT scale)
{
    static const WCHAR *families[] = {L"Arial", L"FreeSans", L"Liberation Sans", L"Noto Sans", L"Tahoma"};
    DWRITE_UNICODE_RANGE range = {L'W', L'W'};
    IDWriteFontFallbackBuilder *builder;
    IDWriteFontFallback *fallback = NULL;
    HRESULT hr;

    hr = IDWriteFactory2_CreateFontFallbackBuilder(Factory, &builder);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return NULL;
    hr = IDWriteFontFallbackBuilder_AddMapping(builder, &range, 1, families, ARRAYSIZE(families), NULL, NULL, NULL, scale);
    ok_hex(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        hr = IDWriteFontFallbackBuilder_CreateFontFallback(builder, &fallback);
        ok_hex(hr, S_OK);
    }
    IDWriteFontFallbackBuilder_Release(builder);
    return fallback;
}

static void TestFontFallback(void)
{
    static const WCHAR missing[] = L"Missing Layout Test Family";
    IDWriteTextLayout2 *layout = CreateLayout(L"WW", missing, 32);
    IDWriteFontFallback *normal = CreateFallback(1), *large = CreateFallback(2);
    IDWriteFontFallback *fallbacks[] = {normal, large, large, NULL, large, normal};
    FLOAT initial = 0;
    UINT32 i;

    if (layout && normal && large)
    {
        for (i = 0; i < ARRAYSIZE(fallbacks); i++)
        {
            IDWriteTextLayout2 *fresh = CreateLayout(L"WW", missing, 32);
            IDWriteFontFallback *current = NULL;
            FLOAT actual, expected;
            HRESULT hr;

            if (!fresh)
                break;
            hr = IDWriteTextLayout2_SetFontFallback(layout, fallbacks[i]);
            ok_hex(hr, S_OK);
            hr = IDWriteTextLayout2_GetFontFallback(layout, &current);
            ok_hex(hr, S_OK);
            ok(current == fallbacks[i], "Unexpected fallback at step %u\n", i);
            if (current)
                IDWriteFontFallback_Release(current);
            hr = IDWriteTextLayout2_SetFontFallback(fresh, fallbacks[i]);
            ok_hex(hr, S_OK);
            expected = Width(fresh);
            if (!i)
                initial = expected;
            if (fallbacks[i] == large)
                ok(expected > initial, "Fallback did not scale width %f at step %u\n", initial, i);
            actual = Width(layout);
            ok(fabsf(actual - expected) < 0.001f, "Fallback step %u width %f, expected %f\n", i, actual, expected);
            IDWriteTextLayout2_Release(fresh);
        }
    }
    if (layout)
        IDWriteTextLayout2_Release(layout);
    if (normal)
        IDWriteFontFallback_Release(normal);
    if (large)
        IDWriteFontFallback_Release(large);
}

START_TEST(LayoutChanges)
{
    HRESULT hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, &IID_IDWriteFactory2, (IUnknown **)&Factory);
    ok_hex(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        TestMinimumWidth();
        TestTabStop();
        TestFontFallback();
        IDWriteFactory2_Release(Factory);
    }
}
